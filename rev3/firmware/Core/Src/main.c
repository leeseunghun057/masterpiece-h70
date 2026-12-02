/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file           : main.c
 * @brief          : Main program body (MasterPiece H70 REV3)
 ******************************************************************************
 * @attention
 *
 * Copyright (c) 2025 STMicroelectronics.
 * All rights reserved.
 *
 * This software is licensed under terms that can be found in the LICENSE file
 * in the root directory of this software component.
 * If no LICENSE file comes with this software, it is provided AS-IS.
 *
 ******************************************************************************
 *
 * REV3 보드 기준 변경 사항 (REV2 펌웨어 대비)
 *  - USB 먹스 선택 핀: PA7 -> PA1 (USB_SEL, 보드에 10k 풀업. Low = HS(USB3300), High = FS(PA11/PA12))
 *  - PA6 백라이트 PWM(TIM3) 제거: PA2/PA4/PA6/PA7/PC4/PC5/PB2/PF11/PF12는 F072 LED 버스(MOSI_H, MOSI0~7)
 *  - PF14/PF15는 I2C(SCL/SDA) 용도라 스캔·출력에서 제외
 *  - SW71(MX75) = PG2 추가
 *
 * 버그 수정
 *  - DTCM/ITCM 배치가 실제로 적용되도록 링커 섹션 + 시작 시 복사(TcmInit)
 *  - USB 리포트 큐: 전송 중인 버퍼를 덮어쓰지 않고, BUSY여도 리포트를 잃지 않음
 *  - 누를 때 결정된 키코드를 키별로 기억해 뗄 때 그대로 해제 (레이어 전환 시 키 끼임 방지)
 *  - 홀드탭 타이머를 키별로 분리
 *  - 부트로더 진입: 매직 값 + 리셋 후 깨끗한 상태에서 시스템 부트로더로 점프
 */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "usb_device.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "usbd_hid.h"
#include <stdbool.h>
#include <string.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* ========================================================================== */
/*                        USB HID 리포트 구조체 정의                          */
/*  키보드: ReportID(1) + MODIFIER(1) + RESERVED(1) + 256비트 NKRO 비트맵(32)  */
/*  미디어: ReportID(2) + Consumer usage(2)                                    */
/* ========================================================================== */
typedef struct
{
    uint8_t ReportID;    // 항상 1
    uint8_t MODIFIER;
    uint8_t RESERVED;
    uint8_t bitmap[32];
} HID_SendKeycode;       // 35 bytes

typedef struct __attribute__((packed))
{
    uint8_t  ReportID;   // 항상 2
    uint16_t Usage;      // Consumer usage code, 0 = 눌린 키 없음
} HID_ConsumerReport;    // 3 bytes

_Static_assert(sizeof(HID_SendKeycode) == HID_EPIN_SIZE, "키보드 리포트 길이가 HID_EPIN_SIZE와 달라짐");

/* 전송 대기열의 한 칸: 리포트를 통째로 복사해 둔다 */
typedef struct
{
    uint8_t len;
    uint8_t data[sizeof(HID_SendKeycode)];
} HidReportSlot;

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* ========================================================================== */
/*                        키보드 동작 타이밍 상수                             */
/* ========================================================================== */
#define KEY_NUMBER        71    // SW1~SW71 (PinMap 인덱스 0~70)
#define HOLD_TIME         250   // (ms) 홀드탭 키를 이 시간보다 오래 누르면 "Hold"
#define DEBOUNCE_TIME     20    // (ms) 상태 변화 인정 후 이 시간 동안 같은 스위치의 변화 무시
#define BOOT_IGNORE_TIME  1500  // (ms) 전원 인가 직후 이 시간 동안 키 입력 무시

// Keycode are in main.h

/* ========================================================================== */
/*           GPIO Pin Bitmasks (16-bit Binary: Pin 15 -> Pin 0)               */
/*  포트별로 "실제 스위치가 물려있는 핀"만 1. USB PHY·LED 버스·I2C 등은 0.     */
/* ========================================================================== */
#define MASK_A 0b1000011100000001 // Pin 15, 10, 9, 8, 0
#define MASK_B 0b1100001111011000 // Pin 15, 14, 9, 8, 7, 6, 4, 3
#define MASK_C 0b1111111111000000 // Pin 15 ~ 6
#define MASK_D 0b1111101111111111 // Pin 10 제외 전체 (PD10은 회로도에 SW72 라벨만 있고 스위치 없음)
#define MASK_E 0b0010000001111111 // Pin 13, 6 ~ 0
#define MASK_F 0b0000011111111111 // Pin 10 ~ 0 (PF14/PF15는 REV3에서 I2C)
#define MASK_G 0b1111111111111100 // Pin 15 ~ 2 (PG2 = SW71/MX75, REV3 추가)

/* ========================================================================== */
/*                         부트로더 진입 (USB DFU)                            */
/*  KC_BOOT -> DTCM 끝에 매직 값 기록 -> 리셋 -> main() 맨 앞에서 확인 후 점프 */
/*  리셋 직후라 클럭·캐시·인터럽트·USB가 모두 초기 상태여서 점프가 안전하다.   */
/*  REV3는 USB_SEL에 풀업이 있어 리셋 후 FS 경로(PA11/PA12)가 기본으로 잡힌다. */
/* ========================================================================== */
#define SYSMEM_BOOTLOADER_ADDR 0x1FF09800UL                     // STM32H72x/73x 시스템 부트로더 시작 주소
#define BOOT_MAGIC_ADDR        ((volatile uint32_t *)0x2001FFFCUL) // DTCM 마지막 4바이트 (링커 ASSERT로 비어 있음을 보장)
#define BOOT_MAGIC             0xB00710ADUL

#define REPORT_QUEUE_LEN 32

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

UART_HandleTypeDef huart7;

/* USER CODE BEGIN PV */

/* 실제 상태를 담는 리포트. 전송은 항상 큐에 복사본을 넣어서 한다 */
static HID_SendKeycode keyboardReport = { .ReportID = 1 };
static HID_ConsumerReport consumerReport = { .ReportID = 2 };

/* ---------------------------------------------------------------------------
 * Keycode[레이어][SW 인덱스(0~70)] : 각 스위치가 어떤 키코드를 내야 하는지.
 * 인덱스는 PinMap_x 배열이 반환하는 SW 인덱스와 1:1로 대응한다.
 * (SW 번호 - 1 = 배열 인덱스, 예: SW1 -> index 0)
 * --------------------------------------------------------------------------- */
__attribute__((section(".dtcmram.rodata"))) static const uint16_t Keycode[][KEY_NUMBER] = {
    // ---------------- Layer 0 ----------------
    {
        /* SW1  PE2  */ GPIOE2_0,
        /* SW2  PE3  */ GPIOE3_0,
        /* SW3  PE4  */ GPIOE4_0,
        /* SW4  PE5  */ GPIOE5_0,
        /* SW5  PE6  */ GPIOE6_0,
        /* SW6  PC13 */ GPIOC13_0,
        /* SW7  PC14 */ GPIOC14_0,
        /* SW8  PC15 */ GPIOC15_0,
        /* SW9  PF0  */ GPIOF0_0,
        /* SW10 PF1  */ GPIOF1_0,
        /* SW11 PF2  */ GPIOF2_0,
        /* SW12 PF3  */ GPIOF3_0,
        /* SW13 PF4  */ GPIOF4_0,
        /* SW14 PF5  */ GPIOF5_0,
        /* SW15 PF7  */ GPIOF7_0,
        /* SW16 PF8  */ GPIOF8_0,
        /* SW17 PF9  */ GPIOF9_0,
        /* SW18 PC6  */ GPIOC6_0,
        /* SW19 PE1  */ GPIOE1_0,
        /* SW20 PG10 */ GPIOG10_0,
        /* SW21 PG11 */ GPIOG11_0,
        /* SW22 PG12 */ GPIOG12_0,
        /* SW23 PG13 */ GPIOG13_0,
        /* SW24 PG14 */ GPIOG14_0,
        /* SW25 PG15 */ GPIOG15_0,
        /* SW26 PB3  */ GPIOB3_0,
        /* SW27 PB4  */ GPIOB4_0,
        /* SW28 PB6  */ GPIOB6_0,
        /* SW29 PB7  */ GPIOB7_0,
        /* SW30 PB8  */ GPIOB8_0,
        /* SW31 PE0  */ GPIOE0_0,
        /* SW32 PF6  */ GPIOF6_0,
        /* SW33 PF10 */ GPIOF10_0,
        /* SW34 PA0  */ GPIOA0_0,
        /* SW35 PC10 */ GPIOC10_0,
        /* SW36 PC11 */ GPIOC11_0,
        /* SW37 PC12 */ GPIOC12_0,
        /* SW38 PD0  */ GPIOD0_0,
        /* SW39 PD1  */ GPIOD1_0,
        /* SW40 PD2  */ GPIOD2_0,
        /* SW41 PD3  */ GPIOD3_0,
        /* SW42 PD4  */ GPIOD4_0,
        /* SW43 PD5  */ GPIOD5_0,
        /* SW44 PD6  */ GPIOD6_0,
        /* SW45 PD7  */ GPIOD7_0,
        /* SW46 PG9  */ GPIOG9_0,
        /* SW47 PB9  */ GPIOB9_0,
        /* SW48 PG4  */ GPIOG4_0,
        /* SW49 PG5  */ GPIOG5_0,
        /* SW50 PG6  */ GPIOG6_0,
        /* SW51 PG7  */ GPIOG7_0,
        /* SW52 PG8  */ GPIOG8_0,
        /* SW53 PC8  */ GPIOC8_0,
        /* SW54 PC9  */ GPIOC9_0,
        /* SW55 PA8  */ GPIOA8_0,
        /* SW56 PA9  */ GPIOA9_0,
        /* SW57 PA10 */ GPIOA10_0,
        /* SW58 PA15 */ GPIOA15_0,
        /* SW59 PC7  */ GPIOC7_0,
        /* SW60 PE13 */ GPIOE13_0,
        /* SW61 PG3  */ GPIOG3_0,
        /* SW62 PD15 */ GPIOD15_0,
        /* SW63 PD14 */ GPIOD14_0,
        /* SW64 PD13 */ GPIOD13_0,
        /* SW65 PD9  */ GPIOD9_0,
        /* SW66 PD11 */ GPIOD11_0,
        /* SW67 PD12 */ GPIOD12_0,
        /* SW68 PD8  */ GPIOD8_0,
        /* SW69 PB15 */ GPIOB15_0,
        /* SW70 PB14 */ GPIOB14_0,
		/* SW71 PG2  */ GPIOG2_0,
    },
    // ---------------- Layer 1 ----------------
    {
        /* SW1  PE2  */ GPIOE2_1,
        /* SW2  PE3  */ GPIOE3_1,
        /* SW3  PE4  */ GPIOE4_1,
        /* SW4  PE5  */ GPIOE5_1,
        /* SW5  PE6  */ GPIOE6_1,
        /* SW6  PC13 */ GPIOC13_1,
        /* SW7  PC14 */ GPIOC14_1,
        /* SW8  PC15 */ GPIOC15_1,
        /* SW9  PF0  */ GPIOF0_1,
        /* SW10 PF1  */ GPIOF1_1,
        /* SW11 PF2  */ GPIOF2_1,
        /* SW12 PF3  */ GPIOF3_1,
        /* SW13 PF4  */ GPIOF4_1,
        /* SW14 PF5  */ GPIOF5_1,
        /* SW15 PF7  */ GPIOF7_1,
        /* SW16 PF8  */ GPIOF8_1,
        /* SW17 PF9  */ GPIOF9_1,
        /* SW18 PC6  */ GPIOC6_1,
        /* SW19 PE1  */ GPIOE1_1,
        /* SW20 PG10 */ GPIOG10_1,
        /* SW21 PG11 */ GPIOG11_1,
        /* SW22 PG12 */ GPIOG12_1,
        /* SW23 PG13 */ GPIOG13_1,
        /* SW24 PG14 */ GPIOG14_1,
        /* SW25 PG15 */ GPIOG15_1,
        /* SW26 PB3  */ GPIOB3_1,
        /* SW27 PB4  */ GPIOB4_1,
        /* SW28 PB6  */ GPIOB6_1,
        /* SW29 PB7  */ GPIOB7_1,
        /* SW30 PB8  */ GPIOB8_1,
        /* SW31 PE0  */ GPIOE0_1,
        /* SW32 PF6  */ GPIOF6_1,
        /* SW33 PF10 */ GPIOF10_1,
        /* SW34 PA0  */ GPIOA0_1,
        /* SW35 PC10 */ GPIOC10_1,
        /* SW36 PC11 */ GPIOC11_1,
        /* SW37 PC12 */ GPIOC12_1,
        /* SW38 PD0  */ GPIOD0_1,
        /* SW39 PD1  */ GPIOD1_1,
        /* SW40 PD2  */ GPIOD2_1,
        /* SW41 PD3  */ GPIOD3_1,
        /* SW42 PD4  */ GPIOD4_1,
        /* SW43 PD5  */ GPIOD5_1,
        /* SW44 PD6  */ GPIOD6_1,
        /* SW45 PD7  */ GPIOD7_1,
        /* SW46 PG9  */ GPIOG9_1,
        /* SW47 PB9  */ GPIOB9_1,
        /* SW48 PG4  */ GPIOG4_1,
        /* SW49 PG5  */ GPIOG5_1,
        /* SW50 PG6  */ GPIOG6_1,
        /* SW51 PG7  */ GPIOG7_1,
        /* SW52 PG8  */ GPIOG8_1,
        /* SW53 PC8  */ GPIOC8_1,
        /* SW54 PC9  */ GPIOC9_1,
        /* SW55 PA8  */ GPIOA8_1,
        /* SW56 PA9  */ GPIOA9_1,
        /* SW57 PA10 */ GPIOA10_1,
        /* SW58 PA15 */ GPIOA15_1,
        /* SW59 PC7  */ GPIOC7_1,
        /* SW60 PE13 */ GPIOE13_1,
        /* SW61 PG3  */ GPIOG3_1,
        /* SW62 PD15 */ GPIOD15_1,
        /* SW63 PD14 */ GPIOD14_1,
        /* SW64 PD13 */ GPIOD13_1,
        /* SW65 PD9  */ GPIOD9_1,
        /* SW66 PD11 */ GPIOD11_1,
        /* SW67 PD12 */ GPIOD12_1,
        /* SW68 PD8  */ GPIOD8_1,
        /* SW69 PB15 */ GPIOB15_1,
        /* SW70 PB14 */ GPIOB14_1,
		/* SW71 PG2  */ GPIOG2_1
    }
};

/* ---------------------------------------------------------------------------
 * 핀 -> SW 인덱스(0~70) 룩업 테이블.
 * 인덱스는 GPIO 포트의 비트 위치(0~15), 값은 대응하는 SW 인덱스.
 * 값이 -1이면 "이 핀에는 스위치가 없음"(USB PHY, UART, JTAG 등 다른 용도).
 * --------------------------------------------------------------------------- */
__attribute__((section(".dtcmram.rodata"), aligned(4))) static const int8_t PinMap_A[16] = {
    33, -1, -1, -1, -1, -1, -1, -1,
    54, 55, 56, -1, -1, -1, -1, 57
};
__attribute__((section(".dtcmram.rodata"), aligned(4))) static const int8_t PinMap_B[16] = {
    -1, -1, -1, 25, 26, -1, 27, 28,
    29, 46, -1, -1, -1, -1, 69, 68
};
__attribute__((section(".dtcmram.rodata"), aligned(4))) static const int8_t PinMap_C[16] = {
    -1, -1, -1, -1, -1, -1, 17, 58,
    52, 53, 34, 35, 36,  5,  6,  7
};
__attribute__((section(".dtcmram.rodata"), aligned(4))) static const int8_t PinMap_D[16] = {
    37, 38, 39, 40, 41, 42, 43, 44,
    67, 64, -1, 65, 66, 63, 62, 61
};
__attribute__((section(".dtcmram.rodata"), aligned(4))) static const int8_t PinMap_E[16] = {
    30, 18,  0,  1,  2,  3,  4, -1,
    -1, -1, -1, -1, -1, 59, -1, -1
};
__attribute__((section(".dtcmram.rodata"), aligned(4))) static const int8_t PinMap_F[16] = {
     8,  9, 10, 11, 12, 13, 31, 14,
    15, 16, 32, -1, -1, -1, -1, -1   // PF14/PF15 = I2C (REV3)
};
__attribute__((section(".dtcmram.rodata"), aligned(4))) static const int8_t PinMap_G[16] = {
    -1, -1, 70, 60, 47, 48, 49, 50,  // PG2 = SW71 (MX75, REV3)
    51, 45, 19, 20, 21, 22, 23, 24
};

/* ========================================================================== */
/*                      키보드 상태 (키별 기록)                               */
/* ========================================================================== */
static uint16_t ActiveCode[KEY_NUMBER]; // 누를 때 결정된 키코드. 뗄 때는 레이어와 무관하게 이 값을 해제
static uint32_t PressTime[KEY_NUMBER];  // 누른 시각(ms). 홀드탭 판정용 (키별로 따로 둠)
static uint8_t  KeyActive[KEY_NUMBER];  // 누름이 실제로 처리됐는지 (부팅 직후 무시된 키는 0)

static uint8_t  BaseLayer = 0;          // KC_TD0/KC_TD1로 고정한 레이어
static uint8_t  MomentaryCount = 0;     // 눌려 있는 KC_FN1 개수
static uint8_t  HoldLayerCount = 0;     // 눌려 있는 HOLDTAP_SHIFTING2(FN 겸 탭) 키 개수
static uint8_t  LayerState = 0;         // 현재 활성 레이어 (0 또는 1)
static bool     InputReady = false;     // BOOT_IGNORE_TIME이 지났는지

/* ========================================================================== */
/*                  USB 리포트 전송 큐                                         */
/*  큐와 TxBuffer는 메인 루프에서만 만진다. USB 인터럽트는 hhid->state만 바꾼다 */
/* ========================================================================== */
static HidReportSlot ReportQueue[REPORT_QUEUE_LEN];
static uint8_t QueueHead = 0;
static uint8_t QueueCount = 0;
static uint8_t TxBuffer[sizeof(HID_SendKeycode)] __attribute__((aligned(4))); // 전송 중에는 건드리지 않음

/* ========================================================================== */
/*                  GPIO 포트별 스캔 상태 (DTCM 배치)                         */
/* ========================================================================== */
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_A = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_B = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_C = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_D = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_E = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_F = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_G = 0;

__attribute__((section(".dtcmram"), aligned(4))) uint32_t DebounceTimer[KEY_NUMBER] = {0}; // SW별 마지막 상태 변화 인정 시각(ms)
__attribute__((section(".dtcmram"), aligned(4))) uint32_t CurrentTime = 0;                 // HAL_GetTick() 값

/* 링커 스크립트가 만든 TCM 섹션 경계 */
extern uint8_t _sitcm[], _eitcm[], _siitcm[];
extern uint8_t _sdtcm[], _edtcm[], _sidtcm[];

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_UART7_Init(void);
/* USER CODE BEGIN PFP */
void PressKeycodes(int i);
void ReleaseKeycodes(int i);
void KeycodeSend(void);
static void UsbPump(void);
static void JumpToBootloaderIfRequested(void);
static void TcmInit(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
extern USBD_HandleTypeDef hUsbDeviceHS;

/* ========================================================================== */
/*                    TCM 초기화 / 부트로더 점프                              */
/* ========================================================================== */

/* ITCM 코드와 DTCM 데이터를 Flash 사본에서 복사. 시작 코드는 .data/.bss만 처리하므로 여기서 한다 */
static void TcmInit(void)
{
    memcpy(_sitcm, _siitcm, (size_t)(_eitcm - _sitcm));
    memcpy(_sdtcm, _sidtcm, (size_t)(_edtcm - _sdtcm));
    __DSB();
    __ISB();
}

/* main() 맨 앞(캐시·HAL·클럭 설정 전)에서 호출 */
static void JumpToBootloaderIfRequested(void)
{
    if (*BOOT_MAGIC_ADDR != BOOT_MAGIC)
    {
        return;
    }
    *BOOT_MAGIC_ADDR = 0;

    const uint32_t bootSp = *(volatile uint32_t *)SYSMEM_BOOTLOADER_ADDR;
    const uint32_t bootPc = *(volatile uint32_t *)(SYSMEM_BOOTLOADER_ADDR + 4U);

    __set_MSP(bootSp);
    ((void (*)(void))bootPc)();

    while (1) { }
}

void System_Bootloader(void)
{
    *BOOT_MAGIC_ADDR = BOOT_MAGIC; // DTCM은 캐시 대상이 아니고, 시스템 리셋에도 내용이 유지된다
    __DSB();
    __disable_irq();
    NVIC_SystemReset();
    while (1) { }
}

void System_Reset(void)
{
    __disable_irq();
    NVIC_SystemReset();
    while (1) { }
}

/* ========================================================================== */
/*                    USB 리포트 큐                                           */
/* ========================================================================== */

static bool UsbConfigured(void)
{
    return hUsbDeviceHS.dev_state == USBD_STATE_CONFIGURED;
}

/* 리포트 복사본을 큐에 넣는다. 직전에 넣은 것과 같으면 생략. 가득 차면 마지막 칸을 최신 상태로 덮어씀 */
static void QueueReport(const void *report, uint8_t len)
{
    if (!UsbConfigured())
    {
        return; // 연결 전·분리 중에는 버림. 키 상태는 keyboardReport에 남아 다음 변화 때 전송됨
    }

    if (QueueCount > 0)
    {
        HidReportSlot *last = &ReportQueue[(QueueHead + QueueCount - 1U) % REPORT_QUEUE_LEN];
        if (last->len == len && memcmp(last->data, report, len) == 0)
        {
            return;
        }
        if (QueueCount == REPORT_QUEUE_LEN)
        {
            last->len = len;
            memcpy(last->data, report, len);
            return;
        }
    }

    HidReportSlot *slot = &ReportQueue[(QueueHead + QueueCount) % REPORT_QUEUE_LEN];
    slot->len = len;
    memcpy(slot->data, report, len);
    QueueCount++;
}

void KeycodeSend(void)
{
    QueueReport(&keyboardReport, sizeof(keyboardReport));
}

static void SendConsumerReport(void)
{
    QueueReport(&consumerReport, sizeof(consumerReport));
}

/* 메인 루프에서 매번 호출: 엔드포인트가 비어 있으면 큐 맨 앞 리포트를 보낸다 */
static void UsbPump(void)
{
    if (QueueCount == 0)
    {
        return;
    }
    if (!UsbConfigured())
    {
        QueueCount = 0;
        return;
    }

    USBD_HID_HandleTypeDef *hhid =
        (USBD_HID_HandleTypeDef *)(*(void *volatile *)&hUsbDeviceHS.pClassDataCmsit[hUsbDeviceHS.classId]);
    if (hhid == NULL)
    {
        return;
    }
    /* state는 USB 인터럽트(DataIn)가 IDLE로 되돌린다. 컴파일러가 루프 밖으로 빼지 않도록 volatile로 읽음 */
    if (*(volatile USBD_HID_StateTypeDef *)&hhid->state != USBD_HID_IDLE)
    {
        return;
    }

    HidReportSlot *slot = &ReportQueue[QueueHead];
    memcpy(TxBuffer, slot->data, slot->len);
    USBD_HID_SendReport(&hUsbDeviceHS, TxBuffer, slot->len); // DMA 미사용: FIFO 복사 시점까지 TxBuffer 유지
    QueueHead = (uint8_t)((QueueHead + 1U) % REPORT_QUEUE_LEN);
    QueueCount--;
}

/* ========================================================================== */
/*                    HID 리포트 조작 헬퍼                                     */
/* ========================================================================== */

static void SetKeycode(int keycode)
{
    if (keycode >= 0xE0 && keycode <= 0xE7)
    {
        keyboardReport.MODIFIER |= (uint8_t)(1U << (keycode - 0xE0));
        return;
    }
    if (keycode <= 0 || keycode > 255) return;
    keyboardReport.bitmap[keycode / 8] |= (uint8_t)(1U << (keycode % 8));
}

static void ResetKeycode(int keycode)
{
    if (keycode >= 0xE0 && keycode <= 0xE7)
    {
        keyboardReport.MODIFIER &= (uint8_t)~(1U << (keycode - 0xE0));
        return;
    }
    if (keycode <= 0 || keycode > 255) return;
    keyboardReport.bitmap[keycode / 8] &= (uint8_t)~(1U << (keycode % 8));
}

static void UpdateLayer(void)
{
    LayerState = (MomentaryCount > 0 || HoldLayerCount > 0) ? 1 : BaseLayer;
}

/* 눌림 리포트와 뗌 리포트를 각각 큐에 넣는다 (홀드탭의 "탭" 출력) */
static void TapKey(uint16_t kc)
{
    if (kc == 0) return;

    if (kc >= MEDIA_SHIFTING && kc < HOLDTAP_SHIFTING)
    {
        consumerReport.Usage = (uint16_t)(kc - MEDIA_SHIFTING);
        SendConsumerReport();
        consumerReport.Usage = 0;
        SendConsumerReport();
    }
    else if (kc < 5000)
    {
        SetKeycode(kc);
        KeycodeSend();
        ResetKeycode(kc);
        KeycodeSend();
    }
}

/* REV3 RGB는 F072가 구동한다. H723 <-> F072 버스(MOSI_H, MOSI0~7) 프로토콜이 정해지면 여기서 구현 */
static void Rgb_StepBrightness(int8_t step)
{
    (void)step;
}

/* ========================================================================== */
/*                    키 이벤트 처리                                           */
/* ========================================================================== */

void PressKeycodes(int i)
{
    if (!InputReady)
    {
        if (CurrentTime < BOOT_IGNORE_TIME) return;
        InputReady = true;
    }

    uint16_t kc = Keycode[LayerState][i];
    ActiveCode[i] = kc;
    PressTime[i] = CurrentTime;
    KeyActive[i] = 1;
    if (kc == 0) return;

    if (kc >= HOLDTAP_SHIFTING2)
    { // 누르는 동안 레이어 1, 짧게 탭하면 기본 키코드
        HoldLayerCount++;
        UpdateLayer();
    }
    else if (kc >= HOLDTAP_SHIFTING)
    { // 판정은 뗄 때
    }
    else if (kc >= MEDIA_SHIFTING)
    {
        consumerReport.Usage = (uint16_t)(kc - MEDIA_SHIFTING);
        SendConsumerReport();
    }
    else if (kc >= 5000)
    {
        switch (kc)
        {
        case KC_FN1:  MomentaryCount++; UpdateLayer(); break;
        case KC_TD0:  BaseLayer = 0;    UpdateLayer(); break;
        case KC_TD1:  BaseLayer = 1;    UpdateLayer(); break;
        case KC_BRIU: Rgb_StepBrightness(+1); break;
        case KC_BRID: Rgb_StepBrightness(-1); break;
        case KC_BOOT: System_Bootloader(); break;
        case KC_NRST: System_Reset(); break;
        default: break;
        }
    }
    else
    {
        SetKeycode(kc);
    }
}

void ReleaseKeycodes(int i)
{
    if (!KeyActive[i]) return; // 부팅 직후 무시된 누름의 뗌
    KeyActive[i] = 0;

    uint16_t kc = ActiveCode[i]; // 누를 때 레이어 기준 키코드 (지금 레이어와 무관)
    if (kc == 0) return;

    const bool held = (CurrentTime - PressTime[i]) > HOLD_TIME;

    if (kc >= HOLDTAP_SHIFTING2)
    {
        if (HoldLayerCount > 0) HoldLayerCount--;
        UpdateLayer();
        if (!held)
        {
            TapKey((uint16_t)(kc - HOLDTAP_SHIFTING2));
        }
    }
    else if (kc >= HOLDTAP_SHIFTING)
    { // 짧게: 기본 키, 길게: 레이어 1 키코드
        TapKey(held ? Keycode[1][i] : (uint16_t)(kc - HOLDTAP_SHIFTING));
    }
    else if (kc >= MEDIA_SHIFTING)
    {
        if (consumerReport.Usage == (uint16_t)(kc - MEDIA_SHIFTING))
        {
            consumerReport.Usage = 0;
            SendConsumerReport();
        }
    }
    else if (kc >= 5000)
    {
        if (kc == KC_FN1 && MomentaryCount > 0)
        {
            MomentaryCount--;
            UpdateLayer();
        }
    }
    else
    {
        ResetKeycode(kc);
    }
}

/* ========================================================================== */
/*                    MatrixScan() - 직결 스위치 스캔                          */
/*  GPIOA~G의 IDR을 읽어 이전 승인 상태와 XOR, 바뀐 스위치만 처리한 뒤         */
/*  스캔 1회당 키보드 리포트를 최대 1번 큐에 넣는다. ITCM에서 실행.            */
/* ========================================================================== */

static inline __attribute__((always_inline))
bool ScanPort(uint32_t diff, uint32_t cur, uint32_t *lastState, const int8_t *pinMap)
{
    bool changed = false;
    while (diff)
    {
        const int bit = __builtin_ctz(diff);
        const uint32_t mask = 1UL << bit;
        diff &= diff - 1;
        const int8_t swIndex = pinMap[bit];

        if (swIndex < 0)
        {
            *lastState ^= mask; // 매핑 안 된 핀 (마스크로 걸러지므로 보통 오지 않음)
            continue;
        }
        if (CurrentTime - DebounceTimer[swIndex] < DEBOUNCE_TIME)
        {
            continue; // 락아웃 중: 상태를 승인하지 않고 다음 스캔에서 다시 확인
        }
        DebounceTimer[swIndex] = CurrentTime;
        *lastState ^= mask;

        if ((cur >> bit) & 1U) PressKeycodes(swIndex);
        else                   ReleaseKeycodes(swIndex);
        changed = true;
    }
    return changed;
}

__attribute__((section(".itcmram"), noinline))
void MatrixScan(void)
{
    // 1. 포트 입력 연속 읽기 + Active Low 반전 + 스위치 핀 마스크
    const uint32_t curA = (~GPIOA->IDR) & MASK_A;
    const uint32_t curB = (~GPIOB->IDR) & MASK_B;
    const uint32_t curC = (~GPIOC->IDR) & MASK_C;
    const uint32_t curD = (~GPIOD->IDR) & MASK_D;
    const uint32_t curE = (~GPIOE->IDR) & MASK_E;
    const uint32_t curF = (~GPIOF->IDR) & MASK_F;
    const uint32_t curG = (~GPIOG->IDR) & MASK_G;

    // 2. 이전 승인 상태와 비교
    const uint32_t diffA = curA ^ LastState_A;
    const uint32_t diffB = curB ^ LastState_B;
    const uint32_t diffC = curC ^ LastState_C;
    const uint32_t diffD = curD ^ LastState_D;
    const uint32_t diffE = curE ^ LastState_E;
    const uint32_t diffF = curF ^ LastState_F;
    const uint32_t diffG = curG ^ LastState_G;

    // 3. 변화가 없으면 즉시 종료
    if (__builtin_expect((diffA | diffB | diffC | diffD | diffE | diffF | diffG) == 0, 1))
    {
        return;
    }

    CurrentTime = HAL_GetTick();

    bool changed = false;
    changed |= ScanPort(diffA, curA, &LastState_A, PinMap_A);
    changed |= ScanPort(diffB, curB, &LastState_B, PinMap_B);
    changed |= ScanPort(diffC, curC, &LastState_C, PinMap_C);
    changed |= ScanPort(diffD, curD, &LastState_D, PinMap_D);
    changed |= ScanPort(diffE, curE, &LastState_E, PinMap_E);
    changed |= ScanPort(diffF, curF, &LastState_F, PinMap_F);
    changed |= ScanPort(diffG, curG, &LastState_G, PinMap_G);

    if (changed)
    {
        KeycodeSend(); // 직전 큐 항목과 같으면 생략됨
    }
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
  JumpToBootloaderIfRequested(); // KC_BOOT로 리셋된 경우 여기서 시스템 부트로더로 넘어감
  TcmInit();
  /* USER CODE END 1 */

  /* Enable the CPU Cache */

  /* Enable I-Cache---------------------------------------------------------*/
  SCB_EnableICache();

  /* Enable D-Cache---------------------------------------------------------*/
  SCB_EnableDCache();

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USB_DEVICE_Init();
  MX_UART7_Init();
  /* USER CODE BEGIN 2 */
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
    while (1)
    {
        MatrixScan();
        UsbPump();
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
 RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Supply configuration update enable
  */
  HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);

  /** Configure the main internal regulator output voltage
  */
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);

  while(!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI48|RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSI48State = RCC_HSI48_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 5;
  RCC_OscInitStruct.PLL.PLLN = 110;
  RCC_OscInitStruct.PLL.PLLP = 1;
  RCC_OscInitStruct.PLL.PLLQ = 1;
  RCC_OscInitStruct.PLL.PLLR = 2;
  RCC_OscInitStruct.PLL.PLLRGE = RCC_PLL1VCIRANGE_2;
  RCC_OscInitStruct.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
  RCC_OscInitStruct.PLL.PLLFRACN = 0;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2
                              |RCC_CLOCKTYPE_D3PCLK1|RCC_CLOCKTYPE_D1PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.SYSCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV2;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV2;
  RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV4;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief UART7 Initialization Function
  * @param None
  * @retval None
  */
static void MX_UART7_Init(void)
{

  /* USER CODE BEGIN UART7_Init 0 */

  /* USER CODE END UART7_Init 0 */

  /* USER CODE BEGIN UART7_Init 1 */

  /* USER CODE END UART7_Init 1 */
  huart7.Instance = UART7;
  huart7.Init.BaudRate = 115200;
  huart7.Init.WordLength = UART_WORDLENGTH_8B;
  huart7.Init.StopBits = UART_STOPBITS_1;
  huart7.Init.Parity = UART_PARITY_NONE;
  huart7.Init.Mode = UART_MODE_TX_RX;
  huart7.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart7.Init.OverSampling = UART_OVERSAMPLING_16;
  huart7.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart7.Init.ClockPrescaler = UART_PRESCALER_DIV1;
  huart7.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart7) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetTxFifoThreshold(&huart7, UART_TXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetRxFifoThreshold(&huart7, UART_RXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_DisableFifoMode(&huart7) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN UART7_Init 2 */

  /* USER CODE END UART7_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
/* USER CODE BEGIN MX_GPIO_Init_1 */
/* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOF_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOG_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_1, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(USB_SEL_GPIO_Port, USB_SEL_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pins : PE2 PE3 PE4 PE5
                           PE6 PE13 PE0 PE1 */
  GPIO_InitStruct.Pin = GPIO_PIN_2|GPIO_PIN_3|GPIO_PIN_4|GPIO_PIN_5
                          |GPIO_PIN_6|GPIO_PIN_13|GPIO_PIN_0|GPIO_PIN_1;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /*Configure GPIO pins : PC13 PC14 PC15 PC6
                           PC7 PC8 PC9 PC10
                           PC11 PC12 */
  GPIO_InitStruct.Pin = GPIO_PIN_13|GPIO_PIN_14|GPIO_PIN_15|GPIO_PIN_6
                          |GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10
                          |GPIO_PIN_11|GPIO_PIN_12;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : PF0 PF1 PF2 PF3
                           PF4 PF5 PF6 PF7
                           PF8 PF9 PF10 */
  GPIO_InitStruct.Pin = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3
                          |GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_6|GPIO_PIN_7
                          |GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOF, &GPIO_InitStruct);

  /*Configure GPIO pin : PC1 */
  GPIO_InitStruct.Pin = GPIO_PIN_1;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : PA0 PA8 PA9 PA10
                           PA15 */
  GPIO_InitStruct.Pin = GPIO_PIN_0|GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10
                          |GPIO_PIN_15;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : USB_SEL_Pin */
  GPIO_InitStruct.Pin = USB_SEL_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(USB_SEL_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : PB14 PB15 PB3 PB4
                           PB6 PB7 PB8 PB9 */
  GPIO_InitStruct.Pin = GPIO_PIN_14|GPIO_PIN_15|GPIO_PIN_3|GPIO_PIN_4
                          |GPIO_PIN_6|GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pins : PG2 PG3 PG4 PG5
                           PG6 PG7 PG8 PG9
                           PG10 PG11 PG12 PG13
                           PG14 PG15 */
  GPIO_InitStruct.Pin = GPIO_PIN_2|GPIO_PIN_3|GPIO_PIN_4|GPIO_PIN_5
                          |GPIO_PIN_6|GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9
                          |GPIO_PIN_10|GPIO_PIN_11|GPIO_PIN_12|GPIO_PIN_13
                          |GPIO_PIN_14|GPIO_PIN_15;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOG, &GPIO_InitStruct);

  /*Configure GPIO pins : PD8 PD9 PD11 PD12
                           PD13 PD14 PD15 PD0
                           PD1 PD2 PD3 PD4
                           PD5 PD6 PD7 */
  GPIO_InitStruct.Pin = GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_11|GPIO_PIN_12
                          |GPIO_PIN_13|GPIO_PIN_14|GPIO_PIN_15|GPIO_PIN_0
                          |GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3|GPIO_PIN_4
                          |GPIO_PIN_5|GPIO_PIN_6|GPIO_PIN_7;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

/* USER CODE BEGIN MX_GPIO_Init_2 */
/* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
    /* User can add his own implementation to report the HAL error return state */
    __disable_irq();
    while (1)
    {
    }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
    /* User can add his own implementation to report the file name and line number,
       ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
