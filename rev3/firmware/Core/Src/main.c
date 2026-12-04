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
#define HOLD_TIME         250   // (ms) 기본값: 홀드탭 키를 이 시간보다 오래 누르면 "Hold" (설정 채널로 변경 가능)
#define DEBOUNCE_TIME     20    // (ms) 기본값: 상태 변화 인정 후 이 시간 동안 같은 스위치의 변화 무시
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
/*  KC_BOOT -> RTC 백업 레지스터(BKP0R)에 매직 기록 -> 리셋 -> main() 맨 앞에서 확인 후 점프 */
/*  (DTCM은 ECC 때문에 쓰기 직후 리셋하면 값이 사라져서 쓰지 않는다. 실물에서 확인)          */
/*  리셋 직후라 클럭·캐시·인터럽트·USB가 모두 초기 상태여서 점프가 안전하다.   */
/*  REV3는 USB_SEL에 풀업이 있어 리셋 후 FS 경로(PA11/PA12)가 기본으로 잡힌다. */
/* ========================================================================== */
#define SYSMEM_BOOTLOADER_ADDR 0x1FF09800UL                     // STM32H72x/73x 시스템 부트로더 시작 주소
#define BOOT_MAGIC             0xB00710ADUL

#define REPORT_QUEUE_LEN 32

/* USB3300 깨우기: STP를 올린 뒤 ULPI 클럭(CLKOUT -> PA5)이 토글될 때까지 기다리는 최대 시간 */
#define ULPI_WAKE_TIMEOUT_MS 200U  // 전원 인가 직후 USB3300 시작이 늦을 수 있어 넉넉히 (클럭이 보이면 바로 끝남)
#define ERROR_RETRY_MAX      5U    // 초기화 실패 시 리셋 재시도 횟수 (RTC BKP1R로 셈)
#define USB_FS_MAGIC         0x46534655UL // RTC BKP2R: 이 값이면 USB를 FS로 연결 (전원을 끄면 지워짐: VBAT = +3V3)
#define USB_LINK_TIMEOUT_MS  4000U        // 첫 버스 리셋 뒤 이 시간 안에 호스트가 IN 리포트를 가져가지 않으면 HS 실패

/* 설정 채널 (키 매핑 웹앱, docs/config-protocol.md) */
#define CFG_REPORT_ID        3U
#define CFG_PAYLOAD          32U
#define CFG_PROTO_VER        1U
#define FW_VER_MAJOR         1U
#define FW_VER_MINOR         0U
#define FW_VER_PATCH         0U
#define CFG_ST_OK            0U
#define CFG_ST_UNKNOWN       1U
#define CFG_ST_BADARG        2U
#define CFG_ST_BUSY          3U
#define CFG_ST_FLASH         4U
#define CFG_DFU_MAGIC        0x44465521UL
#define CFG_FLASH_ADDR       0x080E0000UL   // 마지막 섹터 (링커 FLASH 896K 밖, 128 KB)
#define CFG_FLASH_SECTOR     FLASH_SECTOR_7
#define CFG_MAGIC            0x43303748UL   // "H70C"
#define CFG_VERSION          1U
#define PEND_RGB             (1UL << 0)
#define PEND_SAVE            (1UL << 1)
#define PEND_DFU_H723        (1UL << 2)
#define PEND_DFU_F072        (1UL << 3)

/* ========================================================================== */
/*        F072 RGB 버스: 선택선 1개 + 데이터 8개에 "값"을 걸어 둔다           */
/*  스트로브·프레임 없음. 값이 바뀔 때 바뀐 비트의 핀만 한 번 바뀐다.         */
/*  SEL(MOSI_H)=0 -> 데이터 = 밝기 (0 = 꺼짐)                                 */
/*  SEL(MOSI_H)=1 -> 데이터 = 색상 (0~254 색상환, 255 = 흰색)                 */
/*  H723이 리셋 중이면 선이 모두 Low(F072 풀다운) = 밝기 0 = LED 꺼짐         */
/*  규격: docs/rgb-bus-protocol.md                                            */
/* ========================================================================== */
#define RGB_SEL_BRIGHT       0U
#define RGB_SEL_COLOR        1U
#define RGB_COLOR_WHITE      255U
#define RGB_SWITCH_HOLD_US   1500U // 다른 레지스터로 넘어가기 전 앞 값 유지 시간 (F072 LED 갱신 약 0.9ms보다 길게)
#define RGB_START_DELAY_MS   100U  // 전원 직후 F072가 준비될 때까지 기다림
#define RGB_BRIGHT_STEP      16U
#define RGB_HUE_STEP         8U
#define RGB_FS_BLINKS        2     // USB FS 전환 알림: 빨간색 점멸 횟수
#define RGB_FS_BLINK_MS      200U  // 켜짐/꺼짐 각 시간
#define F072_DFU_PULSES      32U   // SEL 펄스 개수 (에지 64개). F072는 400 us 안에 에지 40개 이상이면 DFU로
#define F072_DFU_HALF_NS     2500U // 펄스 반주기 2.5 us: F072 안정 판정(2 us 간격 3회)보다 짧아 레지스터 값이 안 바뀜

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
/* 펌웨어 기본 키맵 (Flash). 실제로 쓰는 표는 아래 Keycode (DTCM, 설정 채널로 바꿀 수 있음) */
static const uint16_t KeycodeDefault[2][KEY_NUMBER] = {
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

/* 실제 키맵: 부팅 때 Flash 저장값(없으면 기본값)으로 채운다. 스캔 경로에서 읽으므로 DTCM */
__attribute__((section(".dtcmram"), aligned(4))) static uint16_t Keycode[2][KEY_NUMBER];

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
static uint8_t  HoldTapInterrupted[KEY_NUMBER]; // 홀드탭(FN 겸 탭) 키를 누른 동안 다른 키가 눌렸는지 -> 뗄 때 탭 안 보냄

/* 홀드탭(HOLDTAP_SHIFTING) 자동 입력: 누른 채 HoldTimeMs가 지나면 떼기 전에 레이어 1 키를 한 번 보낸다.
 * SysTick(1 ms)이 시간이 된 것을 보면 PG0(미연결 핀, 출력)를 High로 만든다 -> 스캔 루프가 포트 G의 변화로 보고 느린 경로에
 * 들어가 HoldTap_Service()가 처리한다. 홀드탭 키를 누르지 않은 동안 SysTick은 첫 줄에서 돌아간다. */

/* 설정 채널 GET_SWITCHES(0x50)용 물리 스위치 상태 (디바운스 뒤). 비트 i = fw_index i.
 * 키 변화가 있을 때(느린 경로)만 쓴다. USB 인터럽트는 복사만 하고, SwSeen은 복사 뒤 지운다 */
static volatile uint32_t SwDown[3];   // 지금 눌림
static volatile uint32_t SwSeen[3];   // 마지막 GET_SWITCHES 뒤로 한 번이라도 눌림
static uint8_t           HoldTapPending[KEY_NUMBER]; // 1 = 누른 채 시간 대기 중
static uint8_t           HoldTapFired[KEY_NUMBER];   // 1 = 시간이 지나 이미 보냄 -> 뗄 때 아무것도 안 함
static volatile uint32_t HoldTapArmed    = 0;  // 대기 중인 키 수 (메인만 씀, SysTick은 읽기만)
static volatile uint32_t HoldTapDeadline = 0;  // 가장 이른 만료 시각(ms)
#define HOLDTAP_BELL_PORT GPIOG          // PG0: REV3 PCB에서 U4 PG0 미연결(unconnected-(U4-PG0-Pad56)). 출력으로 쓴다
#define HOLDTAP_BELL_PIN  GPIO_PIN_0

/* F072로 보내는 RGB 상태 (색상·밝기만). 핀 변경은 값이 바뀔 때 RgbApply()가 한다 */
static uint8_t  RgbColor       = 255;   // 0~254 색상환, 255 흰색 (기본값: 흰색)
static uint8_t  RgbBright      = 255;   // 0 = 꺼짐 (기본값: 최대)
static uint8_t  RgbBrightSaved = 255;   // KC_RTOG로 껐다 켤 때 돌아갈 밝기
static uint8_t  RgbMaxBright   = 255;   // 밝기 상한 (설정 채널). 실제 출력 = min(밝기, 상한)
static int16_t  RgbSentColor   = -1;    // 선에 마지막으로 건 값 (-1 = 아직 안 보냄)
static int16_t  RgbSentBright  = -1;
static uint8_t  RgbBusSel      = RGB_SEL_BRIGHT; // 지금 선에 걸린 레지스터 (초기화 직후 모두 Low = 밝기 0)
static uint32_t RgbBusLastCyc  = 0;     // 마지막으로 선을 바꾼 시각 (DWT 사이클)

/* USB HS -> FS 자동 전환 상태 (인터럽트에서 씀) */
static volatile bool     UsbLinkOk         = false;
static volatile bool     UsbLinkDecided    = false;
static volatile bool     UsbProbeSent      = false;
static volatile uint32_t UsbResetCount     = 0;
static volatile uint32_t UsbFirstResetTick = 0;
static bool              UsbForceFs        = false;

/* ========================================================================== */
/*                  USB 리포트 전송 큐                                         */
/*  메인 루프(MatrixScan)와 USB 전송 완료 인터럽트가 함께 쓴다.                  */
/*  메인 쪽은 짧게 인터럽트를 막고 만진다 (키 변화가 있을 때만).                */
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
__attribute__((section(".dtcmram"), aligned(4))) static uint32_t HoldTimeMs = HOLD_TIME;     // 설정 채널로 변경
__attribute__((section(".dtcmram"), aligned(4))) static uint32_t DebounceMs = DEBOUNCE_TIME; // 설정 채널로 변경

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
static void UsbKick(void);
static void JumpToBootloaderIfRequested(void);
static void TcmInit(void);
static void RgbInit(void);
static void RgbApply(void);
static void F072_EnterDfu(void);
static bool UlpiPhyWake(void);
static bool UlpiClockSeen(uint32_t timeoutMs);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
extern USBD_HandleTypeDef hUsbDeviceHS;

/* ========================================================================== */
/*                    TCM 초기화 / 부트로더 점프                              */
/* ========================================================================== */

/* PA5(CLKOUT)가 0과 1을 모두 보이면 클럭이 돌고 있는 것 */
static bool UlpiClockSeen(uint32_t timeoutMs)
{
    bool seen0 = false, seen1 = false;
    const uint32_t t0 = HAL_GetTick();
    while ((HAL_GetTick() - t0) < timeoutMs)
    {
        if (GPIOA->IDR & GPIO_PIN_5) seen1 = true; else seen0 = true;
        if (seen0 && seen1) return true;
    }
    return false;
}

/* USB3300이 저전력 모드(클럭 정지)에 남아 있으면 깨운다. USB 초기화 직전(MX_GPIO_Init 끝)에서 호출.
 *  USB가 서스펜드되면 HAL_PCD_SuspendCallback이 PHY 클럭을 멈추고 USB3300은 Low Power Mode로 간다.
 *  H723만 리셋되면 PHY는 그대로 남아 CLKOUT이 없어서 HAL_PCD_Init(USB_SetCurrentMode)이 시간 초과 -> Error_Handler.
 *  [USB3300 DS00001783C p.32 Warm Reset] Link가 리셋 때 STP를 High로 올리면 PHY가 Low Power Mode를 빠져나와 클럭을 켠다.
 *  [p.33 6.1.11] RESET 핀은 클럭이 멈춘 동안 해제하면 안 되므로 쓰지 않는다.
 *  반환: 클럭 토글을 봤으면 true */
static bool UlpiPhyWake(void)
{
    GPIO_InitTypeDef g = {0};

    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_0, GPIO_PIN_SET);   /* STP = High */
    g.Pin = GPIO_PIN_0;
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC, &g);

    g.Pin = GPIO_PIN_5;                                     /* CLKOUT 관찰용 입력. USB MSP가 다시 AF로 바꾼다 */
    g.Mode = GPIO_MODE_INPUT;
    HAL_GPIO_Init(GPIOA, &g);

    /* RESET 핀(PC1)은 쓰지 않는다: 클럭이 없을 때 해제하면 규격 위반이고 [p.33 6.1.11],
     * 실물에서 이 펄스 뒤 PHY가 클럭은 내지만 USB 코어 모드 전환이 계속 실패하는 상태가 됐다 (2026-12-02) */
    return UlpiClockSeen(ULPI_WAKE_TIMEOUT_MS);
}

/* ITCM 코드와 DTCM 데이터를 Flash 사본에서 복사. 시작 코드는 .data/.bss만 처리하므로 여기서 한다 */
static void TcmInit(void)
{
    memcpy(_sitcm, _siitcm, (size_t)(_eitcm - _sitcm));
    memcpy(_sdtcm, _sidtcm, (size_t)(_edtcm - _sdtcm));
    __DSB();
    __ISB();
}

/* RTC 백업 레지스터 접근: APB4의 RTCAPB 클럭 + (쓰기는) 백업 도메인 보호 해제(PWR_CR1.DBP) */
static void BootFlag_Open(void)
{
    RCC->APB4ENR |= RCC_APB4ENR_RTCAPBEN;
    (void)RCC->APB4ENR;
    PWR->CR1 |= PWR_CR1_DBP;
    while ((PWR->CR1 & PWR_CR1_DBP) == 0U) { }
}

static void BootFlag_Close(void)
{
    PWR->CR1 &= ~PWR_CR1_DBP;
    RCC->APB4ENR &= ~RCC_APB4ENR_RTCAPBEN; // 부트로더에는 리셋 직후와 같은 상태로 넘긴다
}

/* main() 맨 앞(캐시·HAL·클럭 설정 전)에서 호출 */
static void JumpToBootloaderIfRequested(void)
{
    /* 리셋 없이 들어온 시작(시스템 부트로더의 DFU "Go" 등)이면 스스로 시스템 리셋해 깨끗하게 다시 시작한다.
     * - 부트로더는 Go 전에 USB 클럭은 끄지만 VTOR(벡터 테이블)을 0x1FF09800에 남긴다(실물 확인 2026-12-03).
     *   그대로 두면 SysTick·USB 인터럽트가 부트로더 쪽으로 가서 USB가 뜨지 않는다.
     * - 진짜 리셋 직후에는 VTOR = 0, AHB1ENR = 0이고 SystemInit도 둘 다 건드리지 않는다. */
    if (((SCB->VTOR & 0xFFF00000UL) == 0x1FF00000UL) || ((RCC->AHB1ENR & RCC_AHB1ENR_USB1OTGHSEN) != 0U))
    {
        __DSB();
        NVIC_SystemReset();
    }

    BootFlag_Open();
    const bool requested = (RTC->BKP0R == BOOT_MAGIC);
    if (requested) RTC->BKP0R = 0U; // 다음 리셋은 평소대로
    BootFlag_Close();
    if (!requested)
    {
        return;
    }

    const uint32_t bootSp = *(volatile uint32_t *)SYSMEM_BOOTLOADER_ADDR;
    const uint32_t bootPc = *(volatile uint32_t *)(SYSMEM_BOOTLOADER_ADDR + 4U);

    __set_MSP(bootSp);
    ((void (*)(void))bootPc)();

    while (1) { }
}

void System_Bootloader(void)
{
    BootFlag_Open();
    RTC->BKP0R = BOOT_MAGIC;   // 백업 도메인 레지스터는 시스템 리셋에도 유지된다 (ECC 없음)
    (void)RTC->BKP0R;          // 쓰기 완료를 읽어서 확인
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

    const uint32_t primask = __get_PRIMASK();
    __disable_irq(); // USB 인터럽트(UsbKick)와 큐를 같이 만지지 않도록 잠깐 막음

    if (QueueCount > 0)
    {
        HidReportSlot *last = &ReportQueue[(QueueHead + QueueCount - 1U) % REPORT_QUEUE_LEN];
        if (last->len == len && memcmp(last->data, report, len) == 0)
        {
            __set_PRIMASK(primask);
            return;
        }
        if (QueueCount == REPORT_QUEUE_LEN)
        {
            last->len = len;
            memcpy(last->data, report, len);
            __set_PRIMASK(primask);
            return;
        }
    }

    HidReportSlot *slot = &ReportQueue[(QueueHead + QueueCount) % REPORT_QUEUE_LEN];
    slot->len = len;
    memcpy(slot->data, report, len);
    QueueCount++;
    UsbKick(); // 엔드포인트가 비어 있으면 바로 전송
    __set_PRIMASK(primask);
}

void KeycodeSend(void)
{
    QueueReport(&keyboardReport, sizeof(keyboardReport));
}

static void SendConsumerReport(void)
{
    QueueReport(&consumerReport, sizeof(consumerReport));
}

/* 엔드포인트가 비어 있으면 큐 맨 앞 리포트를 보낸다.
 * 호출: QueueReport(인터럽트 막은 상태) 또는 USB 전송 완료 인터럽트. 메인 루프에서는 돌지 않는다 */
static void UsbKick(void)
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
/*        설정 채널 (WebHID Feature Report 3) - 1단계: ECHO, GET_INFO          */
/*  USB 인터럽트(EP0) 문맥에서 실행된다. 짧은 일만 하고, 무거운 일은 다음 단계에서 PendSV로 넘긴다. */
/* ========================================================================== */
static uint8_t CfgResp[1U + CFG_PAYLOAD];   // [0]=Report ID, [1]=cmd, [2]=status, [3..]=데이터

/* ---- Flash 저장 이미지 ---- */
typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    uint16_t keymap[2][KEY_NUMBER];
    uint8_t  rgbColor, rgbBright, rgbMax, rsv;
    uint16_t holdMs, debounceMs;
    uint32_t crc;                           // magic부터 crc 앞까지 CRC32
} CfgImage;
#define CFG_IMAGE_PADDED  ((sizeof(CfgImage) + 31U) & ~31U)   // Flash 쓰기 단위 32바이트
static union { CfgImage img; uint8_t raw[CFG_IMAGE_PADDED]; } CfgBuf __attribute__((aligned(32)));

static volatile uint32_t CfgPendFlags = 0;
static volatile bool     CfgBusy      = false;
static volatile bool     CfgDirty     = false;
static volatile uint8_t  CfgSource    = 0;   // 0 = 기본값, 1 = Flash 저장값

static uint32_t Crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFUL;
    while (n--)
    {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1UL)));
    }
    return ~c;
}

/* 무거운 일은 PendSV(가장 낮은 우선순위)로 넘긴다. 메인 루프(스캔)는 건드리지 않는다 */
static void Cfg_Pend(uint32_t what)
{
    __atomic_fetch_or(&CfgPendFlags, what, __ATOMIC_RELAXED);
    SCB->ICSR = SCB_ICSR_PENDSVSET_Msk;
}

static void Cfg_DefaultsToRam(void)
{
    memcpy(Keycode, KeycodeDefault, sizeof(Keycode));
    HoldTimeMs = HOLD_TIME;
    DebounceMs = DEBOUNCE_TIME;
    RgbColor = 255U; RgbBright = 255U; RgbBrightSaved = 255U; RgbMaxBright = 255U;
}

static bool Cfg_LoadFlash(void)
{
    const CfgImage *f = (const CfgImage *)CFG_FLASH_ADDR;
    if (f->magic != CFG_MAGIC || f->version != CFG_VERSION || f->size != sizeof(CfgImage)) return false;
    if (Crc32((const uint8_t *)f, (uint32_t)offsetof(CfgImage, crc)) != f->crc) return false;
    memcpy(Keycode, f->keymap, sizeof(Keycode));
    HoldTimeMs = f->holdMs;
    DebounceMs = f->debounceMs;
    RgbColor = f->rgbColor; RgbBright = f->rgbBright; RgbMaxBright = f->rgbMax;
    if (RgbBright > 0U) RgbBrightSaved = RgbBright;
    return true;
}

/* 부팅 때 한 번 (스캔 시작 전): 저장값이 있으면 쓰고, 없으면 기본값 */
static void Cfg_Init(void)
{
    Cfg_DefaultsToRam();
    CfgSource = Cfg_LoadFlash() ? 1U : 0U;
    CfgDirty = false;
}

/* PendSV에서 실행: 섹터를 지우고 다시 쓴다 (1~2초 동안 Flash 접근이 멈춘다) */
static bool Cfg_SaveFlash(void)
{
    memset(CfgBuf.raw, 0xFF, sizeof(CfgBuf.raw));
    CfgImage *m = &CfgBuf.img;
    m->magic = CFG_MAGIC; m->version = CFG_VERSION; m->size = (uint16_t)sizeof(CfgImage);
    memcpy(m->keymap, Keycode, sizeof(Keycode));
    m->rgbColor = RgbColor; m->rgbBright = RgbBright; m->rgbMax = RgbMaxBright; m->rsv = 0U;
    m->holdMs = (uint16_t)HoldTimeMs; m->debounceMs = (uint16_t)DebounceMs;
    m->crc = Crc32((const uint8_t *)m, (uint32_t)offsetof(CfgImage, crc));

    bool ok = (HAL_FLASH_Unlock() == HAL_OK);
    if (ok)
    {
        FLASH_EraseInitTypeDef e = {0};
        uint32_t err = 0;
        e.TypeErase = FLASH_TYPEERASE_SECTORS;
        e.Banks = FLASH_BANK_1;
        e.Sector = CFG_FLASH_SECTOR;
        e.NbSectors = 1;
        e.VoltageRange = FLASH_VOLTAGE_RANGE_3;
        ok = (HAL_FLASHEx_Erase(&e, &err) == HAL_OK);
        for (uint32_t off = 0; ok && off < sizeof(CfgBuf.raw); off += 32U)
        {
            ok = (HAL_FLASH_Program(FLASH_TYPEPROGRAM_FLASHWORD, CFG_FLASH_ADDR + off, (uint32_t)&CfgBuf.raw[off]) == HAL_OK);
        }
        (void)HAL_FLASH_Lock();
    }
    SCB_InvalidateDCache_by_Addr((void *)CFG_FLASH_ADDR, (int32_t)sizeof(CfgBuf.raw));
    return ok && (memcmp((const void *)CFG_FLASH_ADDR, CfgBuf.raw, sizeof(CfgImage)) == 0);
}

static void DelayMsDwt(uint32_t ms)
{
    const uint32_t t0 = DWT->CYCCNT;
    const uint32_t n = ms * (SystemCoreClock / 1000U);
    while ((DWT->CYCCNT - t0) < n) { }
}

/* stm32h7xx_it.c PendSV_Handler (USER CODE)에서 호출 */
void H70_PendSV(void)
{
    const uint32_t f = __atomic_exchange_n(&CfgPendFlags, 0UL, __ATOMIC_RELAXED);
    if (f & PEND_RGB) RgbApply();
    if (f & PEND_SAVE)
    {
        const bool ok = Cfg_SaveFlash();
        if (ok) { CfgSource = 1U; CfgDirty = false; }
        CfgResp[2] = ok ? CFG_ST_OK : CFG_ST_FLASH;   // SAVE 응답의 최종 상태
        CfgBusy = false;
    }
    if (f & PEND_DFU_F072) { DelayMsDwt(20U); F072_EnterDfu(); }
    if (f & PEND_DFU_H723) { DelayMsDwt(20U); System_Bootloader(); } // 제어 전송 상태 단계가 끝날 시간을 준 뒤
}

static void Cfg_Handle(const uint8_t *req, uint16_t len)
{
    memset(CfgResp, 0, sizeof(CfgResp));
    CfgResp[0] = CFG_REPORT_ID;
    CfgResp[1] = (len > 0U) ? req[0] : 0xFFU;
    uint8_t *d = &CfgResp[3];
    uint8_t st = CFG_ST_OK;
    const uint8_t *a = &req[1];                     // 인자
    const uint16_t alen = (len > 0U) ? (uint16_t)(len - 1U) : 0U;

    if (CfgBusy && CfgResp[1] != 0x00U)
    {
        CfgResp[2] = CFG_ST_BUSY;
        return;
    }

    switch (CfgResp[1])
    {
    case 0x00: /* ECHO */
        memcpy(&CfgResp[2], &req[1], (len > 1U) ? MIN(len - 1U, CFG_PAYLOAD - 1U) : 0U);
        return; /* status 자리까지 그대로 돌려준다 */
    case 0x01: /* GET_INFO */
        d[0] = CFG_PROTO_VER;
        d[1] = FW_VER_MAJOR; d[2] = FW_VER_MINOR; d[3] = FW_VER_PATCH;
        memcpy(&d[4], "H70R3", 6);                 // 6바이트, 끝 0 포함
        d[10] = KEY_NUMBER;
        d[11] = 2U;                                // 레이어 수
        d[12] = (hUsbDeviceHS.dev_speed == USBD_SPEED_HIGH) ? 0U : 1U;
        d[13] = UsbForceFs ? 1U : 0U;
        d[14] = CfgSource;
        d[15] = CfgDirty ? 1U : 0U;
        break;
    case 0x02: /* GET_KEYMAP layer, start, count(<=13) */
    case 0x03: /* SET_KEYMAP layer, start, count, codes... */
    {
        if (alen < 3U) { st = CFG_ST_BADARG; break; }
        const uint8_t layer = a[0], start = a[1], count = a[2];
        if (layer > 1U || count == 0U || count > 13U || (uint32_t)start + count > KEY_NUMBER) { st = CFG_ST_BADARG; break; }
        if (CfgResp[1] == 0x02U)
        {
            for (uint8_t k = 0; k < count; k++)
            {
                const uint16_t v = Keycode[layer][start + k];
                d[2U * k] = (uint8_t)v; d[2U * k + 1U] = (uint8_t)(v >> 8);
            }
        }
        else
        {
            if (alen < (uint16_t)(3U + 2U * count)) { st = CFG_ST_BADARG; break; }
            for (uint8_t k = 0; k < count; k++)
            {
                Keycode[layer][start + k] = (uint16_t)(a[3U + 2U * k] | ((uint16_t)a[4U + 2U * k] << 8));
            }
            CfgDirty = true;
        }
        break;
    }
    case 0x50: /* GET_SWITCHES: [0..8] 지금 눌림, [9..17] 지난 읽기 뒤 눌림(읽으면 지움), [18] 레이어 */
        for (uint32_t j = 0; j < 9U; j++)
        {
            d[j] = (uint8_t)(SwDown[j >> 2] >> ((j & 3U) * 8U));
        }
        for (uint32_t w = 0; w < 3U; w++)
        {
            const uint32_t s = SwSeen[w];
            SwSeen[w] &= ~s; // 복사한 비트만 지운다 (그 사이 새로 눌린 비트는 남김)
            for (uint32_t k = 0; k < 4U && (w * 4U + k) < 9U; k++)
            {
                d[9U + w * 4U + k] = (uint8_t)(s >> (k * 8U));
            }
        }
        d[18] = LayerState;
        break;
    case 0x10: /* GET_RGB */
        d[0] = RgbColor; d[1] = RgbBright; d[2] = RgbMaxBright;
        break;
    case 0x11: /* SET_RGB color, bright, max */
        if (alen < 3U) { st = CFG_ST_BADARG; break; }
        RgbColor = a[0]; RgbBright = a[1]; RgbMaxBright = a[2];
        if (RgbBright > 0U) RgbBrightSaved = RgbBright;
        CfgDirty = true;
        Cfg_Pend(PEND_RGB);
        break;
    case 0x20: /* GET_TIMING */
        d[0] = (uint8_t)HoldTimeMs; d[1] = (uint8_t)(HoldTimeMs >> 8);
        d[2] = (uint8_t)DebounceMs; d[3] = (uint8_t)(DebounceMs >> 8);
        break;
    case 0x21: /* SET_TIMING hold(u16 50~1000), debounce(u16 1~50) */
    {
        if (alen < 4U) { st = CFG_ST_BADARG; break; }
        const uint16_t h = (uint16_t)(a[0] | (a[1] << 8)), db = (uint16_t)(a[2] | (a[3] << 8));
        if (h < 50U || h > 1000U || db < 1U || db > 50U) { st = CFG_ST_BADARG; break; }
        HoldTimeMs = h; DebounceMs = db;
        CfgDirty = true;
        break;
    }
    case 0x30: /* SAVE: PendSV에서 Flash 쓰기. 끝날 때까지 다른 명령은 BUSY */
        CfgBusy = true;
        st = CFG_ST_BUSY;
        Cfg_Pend(PEND_SAVE);
        break;
    case 0x31: /* LOAD_DEFAULTS */
        Cfg_DefaultsToRam();
        CfgDirty = true;
        Cfg_Pend(PEND_RGB);
        break;
    case 0x32: /* RELOAD (Flash 저장값으로) */
        if (Cfg_LoadFlash()) { CfgDirty = false; CfgSource = 1U; Cfg_Pend(PEND_RGB); }
        else st = CFG_ST_FLASH;
        break;
    case 0x40: /* DFU_H723 magic */
    case 0x41: /* DFU_F072 magic */
    {
        if (alen < 4U) { st = CFG_ST_BADARG; break; }
        const uint32_t mg = (uint32_t)a[0] | ((uint32_t)a[1] << 8) | ((uint32_t)a[2] << 16) | ((uint32_t)a[3] << 24);
        if (mg != CFG_DFU_MAGIC) { st = CFG_ST_BADARG; break; }
        Cfg_Pend((CfgResp[1] == 0x40U) ? PEND_DFU_H723 : PEND_DFU_F072);
        break;
    }
    default:
        st = CFG_ST_UNKNOWN;
        break;
    }
    CfgResp[2] = st;
}

/* usbd_hid.c: SET_REPORT 데이터 수신 완료 (USB 인터럽트) */
void USBD_HID_SetReportCallback(uint8_t type, uint8_t id, const uint8_t *data, uint16_t len)
{
    if (type == 3U && id == CFG_REPORT_ID && len >= 2U)
    {
        Cfg_Handle(&data[1], (uint16_t)(len - 1U));   // data[0] = Report ID
    }
    /* type 2, id 1 = 키보드 LED(Caps Lock 등) 출력 리포트: 지금은 받기만 한다 */
}

/* usbd_hid.c: GET_REPORT (USB 인터럽트) */
uint16_t USBD_HID_GetReportCallback(uint8_t type, uint8_t id, uint8_t *data, uint16_t maxLen)
{
    if (type == 3U && id == CFG_REPORT_ID && maxLen >= sizeof(CfgResp))
    {
        memcpy(data, CfgResp, sizeof(CfgResp));
        return (uint16_t)sizeof(CfgResp);
    }
    return 0U;
}

/* USB IN 전송 완료 (usbd_hid.c DataIn에서 인터럽트 문맥으로 호출): 대기 중인 리포트를 이어 보냄 */
void USBD_HID_TxCompleteCallback(USBD_HandleTypeDef *pdev)
{
    (void)pdev;
    UsbLinkOk = true; // 호스트 HID 드라이버가 리포트를 가져감 = 연결 성공
    UsbKick();
}

/* ========================================================================== */
/*        USB HS -> FS 자동 전환                                              */
/*  HS 신호가 나쁜 케이블에서는 Code 43/10으로 인식이 실패한다 (FS는 안정, 실물 확인 2026-12-03). */
/*  HS로 시도 -> 첫 버스 리셋 뒤 USB_LINK_TIMEOUT_MS 안에 호스트가 IN 리포트를 가져가지 않으면   */
/*  RTC BKP2R에 표시하고 리셋 -> 다음 부팅은 같은 USB3300으로 FS 연결. 전원을 끄면 다시 HS부터. */
/* ========================================================================== */

/* usbd_conf.c HAL_PCD_MspInit (USER CODE)에서 호출: HAL_PCD_Init이 속도를 쓰기 전 */
void H70_UsbSpeedSelect(PCD_HandleTypeDef *hpcd)
{
    BootFlag_Open();
    UsbForceFs = (RTC->BKP2R == USB_FS_MAGIC);
    BootFlag_Close();
    if (UsbForceFs)
    {
        hpcd->Init.speed = PCD_SPEED_HIGH_IN_FULL; // USB3300(ULPI)을 쓰되 FS 신호로
    }
}

/* usbd_core.c USBD_LL_Reset에서 호출 (USB 인터럽트): 호스트가 연결을 시도했다는 표시 */
void USBD_LL_ResetHook(void)
{
    if (UsbResetCount++ == 0U)
    {
        UsbFirstResetTick = HAL_GetTick();
    }
}

/* SysTick(1 ms)에서 호출. 판정이 끝나면 첫 줄에서 바로 돌아간다 */
void H70_UsbLinkWatch(void)
{
    if (UsbLinkDecided) return;
    if (UsbLinkOk) { UsbLinkDecided = true; return; }

    if (!UsbProbeSent && hUsbDeviceHS.dev_state == USBD_STATE_CONFIGURED)
    {
        UsbProbeSent = true;
        KeycodeSend(); // 빈 키 리포트: 호스트 HID 드라이버가 시작돼야만 가져간다
    }
    if (UsbResetCount == 0U) return;                                        // 호스트 없음 (충전기 등)
    if ((HAL_GetTick() - UsbFirstResetTick) < USB_LINK_TIMEOUT_MS) return;

    UsbLinkDecided = true;
    if (UsbForceFs) return;                                                // FS로도 안 되면 더 할 것이 없다

    BootFlag_Open();
    RTC->BKP2R = USB_FS_MAGIC;
    (void)RTC->BKP2R;
    __DSB();
    NVIC_SystemReset();
}

/* SysTick(1 ms)에서 호출. 대기 중인 홀드탭 키가 없으면 첫 줄에서 돌아간다.
 * 시간이 되면 스캔 루프에 "변화 있음" 신호만 준다. 처리(리포트 전송)는 메인 쪽에서 한다.
 * 느린 경로가 신호를 끈 뒤에도 마감이 남아 있으면 1 ms 뒤 다시 켠다. */
void H70_HoldTapWatch(void)
{
    if (HoldTapArmed == 0U) return;
    if ((int32_t)(HAL_GetTick() - HoldTapDeadline) < 0) return;
    HOLDTAP_BELL_PORT->BSRR = HOLDTAP_BELL_PIN; // 신호 켬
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

/* ========================================================================== */
/*                    F072 RGB 버스                                           */
/*  보드 연결 (REV3 회로도): 데이터 D0~D7 = MOSI0~7, 스트로브 = MOSI_H         */
/*   H723  D0 PA4  D1 PA6  D2 PA7  D3 PC4  D4 PC5  D5 PB2  D6 PF11 D7 PF12  STB PA2 */
/*   F072  D0 PB9  D1 PB8  D2 PB7  D3 PB6  D4 PB5  D5 PB4  D6 PB3  D7 PA15  STB PC14 */
/*  F072는 스트로브가 High인 동안 데이터를 읽는다.                            */
/* ========================================================================== */

static inline uint32_t BsrrBit(uint32_t pin, uint32_t on)
{
    return on ? pin : (pin << 16); // BSRR: 아래 16비트 = 1로, 위 16비트 = 0으로. 이미 같은 값인 핀은 변하지 않음
}

/* 선택선과 데이터 8비트를 건다. 포트마다 BSRR 쓰기 1번 (선택선과 D0~D2는 같은 GPIOA 쓰기) */
static void RgbBus_Put(uint8_t sel, uint8_t v)
{
    RGB_D3_GPIO_Port->BSRR = BsrrBit(RGB_D3_Pin, v & 0x08U) | BsrrBit(RGB_D4_Pin, v & 0x10U);
    RGB_D5_GPIO_Port->BSRR = BsrrBit(RGB_D5_Pin, v & 0x20U);
    RGB_D6_GPIO_Port->BSRR = BsrrBit(RGB_D6_Pin, v & 0x40U) | BsrrBit(RGB_D7_Pin, v & 0x80U);
    RGB_SEL_GPIO_Port->BSRR = BsrrBit(RGB_SEL_Pin, sel)
                            | BsrrBit(RGB_D0_Pin, v & 0x01U) | BsrrBit(RGB_D1_Pin, v & 0x02U) | BsrrBit(RGB_D2_Pin, v & 0x04U);
    RgbBusSel = sel;
    RgbBusLastCyc = DWT->CYCCNT;
}

/* 다른 레지스터로 넘어갈 때는 앞 값이 F072에 반영될 시간(RGB_SWITCH_HOLD_US)이 지났는지 확인 후 건다.
 * 키 하나는 레지스터 하나만 바꾸므로 기다림은 거의 생기지 않는다 (서로 다른 RGB 키를 1.5ms 안에 연달아 누를 때만) */
static void RgbBus_PutHeld(uint8_t sel, uint8_t v)
{
    if (sel != RgbBusSel)
    {
        const uint32_t hold = RGB_SWITCH_HOLD_US * (SystemCoreClock / 1000000U);
        while ((DWT->CYCCNT - RgbBusLastCyc) < hold) { }
    }
    RgbBus_Put(sel, v);
}

/* RGB 값이 바뀐 직후 호출 (RGB 키 처리). 바뀐 레지스터만 선에 건다. 메인 루프에서는 돌지 않는다 */
static void RgbApply(void)
{
    if (RgbSentColor != (int16_t)RgbColor)
    {
        RgbBus_PutHeld(RGB_SEL_COLOR, RgbColor);
        RgbSentColor = RgbColor;
    }
    const uint8_t eff = (RgbBright < RgbMaxBright) ? RgbBright : RgbMaxBright;
    if (RgbSentBright != (int16_t)eff)
    {
        RgbBus_PutHeld(RGB_SEL_BRIGHT, eff);
        RgbSentBright = eff;
    }
}

/* 부팅 때 한 번 (메인 루프 전): F072가 준비될 시간을 기다린 뒤 색상 -> 밝기 순으로 건다 */
static void RgbInit(void)
{
    while (HAL_GetTick() < RGB_START_DELAY_MS) { }
    RgbBusLastCyc = DWT->CYCCNT - RGB_SWITCH_HOLD_US * (SystemCoreClock / 1000000U); // 첫 쓰기는 기다리지 않음

    if (UsbForceFs)
    {
        /* USB가 FS로 전환된 부팅: 빨간색 2회 점멸로 알린다 (부팅 때 한 번, 메인 루프 전) */
        RgbBus_PutHeld(RGB_SEL_COLOR, 0U);              // 색상 0 = 빨강
        for (int k = 0; k < RGB_FS_BLINKS; k++)
        {
            RgbBus_PutHeld(RGB_SEL_BRIGHT, 255U);
            HAL_Delay(RGB_FS_BLINK_MS);
            RgbBus_PutHeld(RGB_SEL_BRIGHT, 0U);
            HAL_Delay(RGB_FS_BLINK_MS);
        }
        RgbSentColor = 0;                               // 실제 선 상태를 기록해 두면 RgbApply가 원래 값으로 되돌린다
        RgbSentBright = 0;
    }
    RgbApply();
}

static void Rgb_StepBrightness(int8_t dir)
{
    const int32_t n = (int32_t)RgbBright + dir * (int32_t)RGB_BRIGHT_STEP;
    RgbBright = (uint8_t)(n < 0 ? 0 : (n > 255 ? 255 : n));
    if (RgbBright > 0) RgbBrightSaved = RgbBright;
    CfgDirty = true;
    Cfg_Pend(PEND_RGB); // 버스 쓰기는 PendSV 한 곳에서
}

/* 색상환 0~254를 RGB_HUE_STEP씩 돌고, 끝에서 흰색(255)을 거쳐 0으로 */
static uint8_t Rgb_NextColor(uint8_t c, int8_t dir)
{
    const uint8_t last = (uint8_t)(254U - (254U % RGB_HUE_STEP)); // 색상환에서 마지막 칸
    if (dir > 0)
    {
        if (c == RGB_COLOR_WHITE) return 0;
        return (c >= last) ? RGB_COLOR_WHITE : (uint8_t)(c + RGB_HUE_STEP);
    }
    if (c == RGB_COLOR_WHITE) return last;
    return (c < RGB_HUE_STEP) ? RGB_COLOR_WHITE : (uint8_t)(c - RGB_HUE_STEP);
}

/* F072를 USB DFU 모드로 보낸다: SEL(PA2 -> F072 PC14)만 빠르게 토글하고 원래 상태로 되돌린다.
 * 데이터선은 그대로라 색상·밝기는 바뀌지 않는다. 키로만 호출 (약 160 us 동안 인터럽트 막음) */
static void F072_EnterDfu(void)
{
    const uint32_t half = (SystemCoreClock / 1000000U) * F072_DFU_HALF_NS / 1000U;
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    for (uint32_t k = 0; k < F072_DFU_PULSES * 2U; k++)
    {
        const bool high = (RGB_SEL_GPIO_Port->ODR & RGB_SEL_Pin) != 0U;
        RGB_SEL_GPIO_Port->BSRR = high ? ((uint32_t)RGB_SEL_Pin << 16) : RGB_SEL_Pin; // 토글
        const uint32_t t0 = DWT->CYCCNT;
        while ((DWT->CYCCNT - t0) < half) { }
    }
    RgbBusLastCyc = DWT->CYCCNT; // 짝수 번 토글이라 SEL은 원래 상태
    __set_PRIMASK(primask);
}

static void Rgb_HandleKey(uint16_t kc)
{
    switch (kc)
    {
    case KC_RTOG:
        if (RgbBright > 0) { RgbBrightSaved = RgbBright; RgbBright = 0; }
        else               { RgbBright = RgbBrightSaved; }
        break;
    case KC_HUEU: RgbColor = Rgb_NextColor(RgbColor, +1); break;
    case KC_HUED: RgbColor = Rgb_NextColor(RgbColor, -1); break;
    default: break;
    }
    CfgDirty = true;
    Cfg_Pend(PEND_RGB); // 버스 쓰기는 PendSV 한 곳에서
}

/* ========================================================================== */
/*                    키 이벤트 처리                                           */
/* ========================================================================== */

void PressKeycodes(int i)
{
    SwDown[i >> 5] |= 1UL << (i & 31);
    SwSeen[i >> 5] |= 1UL << (i & 31);

    if (!InputReady)
    {
        if (CurrentTime < BOOT_IGNORE_TIME) return;
        InputReady = true;
    }

    uint16_t kc = Keycode[LayerState][i];
    ActiveCode[i] = kc;
    PressTime[i] = CurrentTime;
    KeyActive[i] = 1;
    HoldTapInterrupted[i] = 0;
    if (kc == 0) return;

    /* 홀드탭(FN 겸 탭) 키를 누른 채 다른 키를 누르면, 그 홀드탭 키는 FN으로 쓴 것 -> 뗄 때 탭 안 보냄 */
    if (HoldLayerCount > 0)
    {
        for (int k = 0; k < KEY_NUMBER; k++)
        {
            if (k != i && KeyActive[k] && ActiveCode[k] >= HOLDTAP_SHIFTING2)
            {
                HoldTapInterrupted[k] = 1;
            }
        }
    }


    if (kc >= HOLDTAP_SHIFTING2)
    { // 누르는 동안 레이어 1, 짧게 탭하면 기본 키코드
        HoldLayerCount++;
        UpdateLayer();
    }
    else if (kc >= HOLDTAP_SHIFTING)
    { // 짧게 뗐는지는 뗄 때 판정. 길게 누르면 HoldTap_Service가 시간이 된 순간 보낸다
        const uint32_t due = CurrentTime + HoldTimeMs + 1U; // 뗄 때 판정(> HoldTimeMs)과 같은 경계
        HoldTapFired[i] = 0;
        if (!HoldTapPending[i])
        {
            HoldTapPending[i] = 1;
            if (HoldTapArmed == 0U || (int32_t)(due - HoldTapDeadline) < 0) HoldTapDeadline = due;
            HoldTapArmed = HoldTapArmed + 1U; // 마감 시각을 먼저 쓴 뒤 개수를 올린다 (SysTick이 읽음)
        }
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
        case KC_RTOG: case KC_HUEU: case KC_HUED:
            Rgb_HandleKey(kc); break;
        case KC_F072_DFU: F072_EnterDfu(); break;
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
    SwDown[i >> 5] &= ~(1UL << (i & 31));

    if (!KeyActive[i]) return; // 부팅 직후 무시된 누름의 뗌
    KeyActive[i] = 0;

    uint16_t kc = ActiveCode[i]; // 누를 때 레이어 기준 키코드 (지금 레이어와 무관)
    if (kc == 0) return;

    const bool held = (CurrentTime - PressTime[i]) > HoldTimeMs;

    if (kc >= HOLDTAP_SHIFTING2)
    {
        if (HoldLayerCount > 0) HoldLayerCount--;
        UpdateLayer();
        if (!held && !HoldTapInterrupted[i])
        {
            TapKey((uint16_t)(kc - HOLDTAP_SHIFTING2));
        }
    }
    else if (kc >= HOLDTAP_SHIFTING)
    { // 짧게: 기본 키, 길게: 레이어 1 키코드 (시간이 됐을 때 이미 보냈으면 뗄 때는 아무것도 안 함)
        if (HoldTapPending[i])
        {
            HoldTapPending[i] = 0;
            if (HoldTapArmed > 0U) HoldTapArmed = HoldTapArmed - 1U; // 마감 시각은 남겨 둔다: 일찍 울리면 Service가 다시 계산
        }
        if (!HoldTapFired[i])
        {
            TapKey(held ? Keycode[1][i] : (uint16_t)(kc - HOLDTAP_SHIFTING));
        }
        HoldTapFired[i] = 0;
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

/* 느린 경로(변화가 있을 때)에서만 호출. 시간이 지난 홀드탭 키는 레이어 1 키를 한 번 보내고,
 * 남은 키로 다음 마감 시각과 개수를 다시 계산한다 */
static void HoldTap_Service(void)
{
    uint32_t armed = 0U, next = 0U;
    for (int k = 0; k < KEY_NUMBER; k++)
    {
        if (!HoldTapPending[k]) continue;
        const uint32_t due = PressTime[k] + HoldTimeMs + 1U;
        if ((int32_t)(CurrentTime - due) >= 0)
        {
            HoldTapPending[k] = 0;
            HoldTapFired[k] = 1;
            TapKey(Keycode[1][k]);
        }
        else
        {
            if (armed == 0U || (int32_t)(due - next) < 0) next = due;
            armed++;
        }
    }
    HoldTapDeadline = next; // 마감 시각을 먼저, 개수를 나중에
    HoldTapArmed = armed;
}

/* ========================================================================== */
/*                    MatrixScan() - 직결 스위치 스캔                          */
/*  GPIOA~G의 IDR을 읽어 이전 승인 상태와 XOR, 바뀐 스위치만 처리한 뒤         */
/*  스캔 1회당 키보드 리포트를 최대 1번 큐에 넣는다.                          */
/*  ScanLoop(ITCM) 안에 펼쳐 넣어 루프 한 바퀴에 함수 호출이 없게 한다.         */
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
        if (CurrentTime - DebounceTimer[swIndex] < DebounceMs)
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

/* 느린 경로: 키 변화(또는 홀드탭 신호)가 있을 때만 호출. 빠른 경로와 함수를 나눠서
 * 느린 경로 코드가 바뀌어도 빠른 경로가 흔들리지 않게 한다. IDR은 여기서 다시 읽는다 */
__attribute__((section(".itcmram"), noinline))
static void MatrixScanSlow(void)
{
    CurrentTime = HAL_GetTick();
    HOLDTAP_BELL_PORT->BSRR = (uint32_t)HOLDTAP_BELL_PIN << 16; // 신호 끔. HoldTap_Service보다 먼저 (그 사이 다시 켜지면 다음 회에 한 번 더 들어옴)

    const uint32_t curA = (~GPIOA->IDR) & MASK_A;
    const uint32_t curB = (~GPIOB->IDR) & MASK_B;
    const uint32_t curC = (~GPIOC->IDR) & MASK_C;
    const uint32_t curD = (~GPIOD->IDR) & MASK_D;
    const uint32_t curE = (~GPIOE->IDR) & MASK_E;
    const uint32_t curF = (~GPIOF->IDR) & MASK_F;
    const uint32_t curG = (~GPIOG->IDR) & MASK_G;

    bool changed = false;
    changed |= ScanPort(curA ^ LastState_A, curA, &LastState_A, PinMap_A);
    changed |= ScanPort(curB ^ LastState_B, curB, &LastState_B, PinMap_B);
    changed |= ScanPort(curC ^ LastState_C, curC, &LastState_C, PinMap_C);
    changed |= ScanPort(curD ^ LastState_D, curD, &LastState_D, PinMap_D);
    changed |= ScanPort(curE ^ LastState_E, curE, &LastState_E, PinMap_E);
    changed |= ScanPort(curF ^ LastState_F, curF, &LastState_F, PinMap_F);
    changed |= ScanPort(curG ^ LastState_G, curG, &LastState_G, PinMap_G);

    if (HoldTapArmed != 0U)
    {
        HoldTap_Service();
    }

    if (changed)
    {
        KeycodeSend(); // 직전 큐 항목과 같으면 생략됨
    }
}

/* 메인 루프 본체: ITCM(0 대기)에서 돌아오지 않는다.
 * 빠른 경로(어셈블리): 포트 7개 IDR을 읽어 기대값과 비교만 한다. 두 포트씩 32비트로 묶는다.
 *   A|B<<16, C|E<<16 : 계속 바뀌는 핀(ULPI, UART_RX 등)이 있어 마스크로 가린 뒤 비교
 *   D|F<<16, G       : 스위치가 아닌 핀이 평소 변하지 않아(미연결·아날로그·정적 출력) 원값 그대로 비교
 * 기대값 = 스위치 비트는 승인 상태로 만든 원값(눌림=0), 그 밖의 비교 비트는 기대값을 만들 때 읽은 원값.
 * 스위치 아닌 핀이 바뀌면(RGB 출력, PD10 등) 느린 경로에 한 번 들어가고 기대값을 다시 만든다.
 * 홀드탭 신호는 PG0(G의 비교 비트)로 받는다. 메모리 읽기 없이 포트 G 비교에 섞인다.
 * GPIO 읽기 1번이 약 14사이클이고 그동안 파이프라인이 멈추므로, 줄일 수 있는 것은 계산 명령 수뿐이다.
 * USB 전송은 키 변화 때(QueueReport)와 전송 완료 인터럽트에서, RGB는 값이 바뀔 때만 처리한다 */
#define FAST_E   (0xFFFFu & ~((1u << 7) | (1u << 8)))   // PE7 UART_RX(외부 커넥터, 떠 있을 수 있음), PE8 UART_TX 제외
#define FAST_AB  (MASK_A | (MASK_B << 16))
#define FAST_CE  (MASK_C | (FAST_E << 16))

static inline __attribute__((always_inline)) uint32_t FastExpect(uint32_t raw, uint32_t fast, uint32_t mask, uint32_t last)
{
    return (raw & fast & ~mask) | (~last & mask);   // 비교 비트: 스위치는 승인 상태, 나머지는 지금 원값
}

/* 빠른 경로 1회분 (어셈블리 문자열). 끝나면 플래그 Z=1이 변화 없음.
 * 비교는 조건부 실행(IT 블록) 사슬: A|B가 같을 때만 C|E를, 그다음 D|F와 G를 비교한다.
 * 하나라도 다르면 NE가 남고 뒤 비교는 건너뛴다. eor/orr로 모으는 것보다 계산 명령이 3개 적다(108 -> 104.5사이클) */
#ifndef SCAN_BENCH_INC
#define SCAN_BENCH_INC ""            // 측정용 빌드만 루프 카운터 명령을 넣는다
#endif
#define SCAN_BODY                                                         \
    SCAN_BENCH_INC                                                        \
    "   ldr   r0, [r12, #0x010]      \n" /* A */                          \
    "   ldr   r1, [r12, #0x410]      \n" /* B */                          \
    "   ldr   r2, [r12, #0x810]      \n" /* C */                          \
    "   orr   r0, r0, r1, lsl #16    \n"                                  \
    "   and   r0, r0, r8             \n"                                  \
    "   cmp   r0, r4                 \n" /* A|B */                        \
    "   ldr   r1, [r11, #0x010]      \n" /* E */                          \
    "   ldr   r0, [r12, #0xC10]      \n" /* D */                          \
    "   itt   eq                     \n"                                  \
    "   orreq r2, r2, r1, lsl #16    \n"                                  \
    "   andeq r2, r2, r9             \n"                                  \
    "   it    eq                     \n"                                  \
    "   cmpeq r2, r5                 \n" /* C|E */                        \
    "   ldr   r1, [r11, #0x410]      \n" /* F */                          \
    "   ldr   r2, [r11, #0x810]      \n" /* G */                          \
    "   ittt  eq                     \n"                                  \
    "   orreq r0, r0, r1, lsl #16    \n"                                  \
    "   cmpeq r0, r6                 \n" /* D|F */                        \
    "   cmpeq r2, r7                 \n" /* G (홀드탭 신호 포함) */
__attribute__((section(".itcmram"), noinline, noreturn))
static void ScanLoop(void)
{
    for (;;)
    {
        const uint32_t ra = GPIOA->IDR, rb = GPIOB->IDR, rc = GPIOC->IDR, rd = GPIOD->IDR;
        const uint32_t re = GPIOE->IDR, rf = GPIOF->IDR, rg = GPIOG->IDR;
        register uint32_t xab  __asm__("r4")  = FastExpect(ra, MASK_A, MASK_A, LastState_A) | (FastExpect(rb, MASK_B, MASK_B, LastState_B) << 16);
        register uint32_t xce  __asm__("r5")  = FastExpect(rc, MASK_C, MASK_C, LastState_C) | (FastExpect(re, FAST_E, MASK_E, LastState_E) << 16);
        register uint32_t xdf  __asm__("r6")  = FastExpect(rd, 0xFFFFu, MASK_D, LastState_D) | (FastExpect(rf, 0xFFFFu, MASK_F, LastState_F) << 16);
        register uint32_t xg   __asm__("r7")  = FastExpect(rg & ~(uint32_t)HOLDTAP_BELL_PIN, 0xFFFFu, MASK_G, LastState_G); // PG0 기대값은 0
        register uint32_t mab  __asm__("r8")  = FAST_AB;
        register uint32_t mce  __asm__("r9")  = FAST_CE;
        register uint32_t base2 __asm__("r11") = GPIOE_BASE;          // 12비트 오프셋(4095) 한계 때문에 E~G용 기준 주소
        register uint32_t base __asm__("r12") = GPIOA_BASE;          // GPIOA~G는 0x400 간격
        __asm__ volatile(
            "1:                              \n"
            SCAN_BODY "   bne   2f                     \n"   // 4번 펼침: 되돌아가는 분기를 4회에 1번으로
            SCAN_BODY "   bne   2f                     \n"
            SCAN_BODY "   bne   2f                     \n"
            SCAN_BODY "   beq   1b                     \n"
            "2:                              \n"
            :
            : "r"(xab), "r"(xce), "r"(xdf), "r"(xg), "r"(mab), "r"(mce), "r"(base2), "r"(base)
            : "r0", "r1", "r2", "cc", "memory");
        MatrixScanSlow();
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
  HOLDTAP_BELL_PORT->BSRR = (uint32_t)HOLDTAP_BELL_PIN << 16;                          // PG0 Low
  HOLDTAP_BELL_PORT->MODER = (HOLDTAP_BELL_PORT->MODER & ~3UL) | 1UL;                  // PG0 출력 (미연결 핀, .ioc HOLDTAP_BELL)
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  BootFlag_Open();          // 초기화 성공: 재시도 횟수 초기화
  RTC->BKP1R = 0U;
  BootFlag_Close();
  Cfg_Init(); // 키맵·RGB·타이밍: Flash 저장값(없으면 기본값)
  HAL_NVIC_SetPriority(PendSV_IRQn, 15, 0); // 설정 저장·RGB 적용은 가장 낮은 우선순위로
  RgbInit(); // RGB 기본값을 F072로 (부팅 때 한 번)
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
    while (1)
    {
        ScanLoop(); // ITCM 스캔 루프 (돌아오지 않음)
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
  HAL_GPIO_WritePin(GPIOA, USB_SEL_Pin|RGB_SEL_Pin|RGB_D0_Pin|RGB_D1_Pin
                          |RGB_D2_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, RGB_D3_Pin|RGB_D4_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(RGB_D5_GPIO_Port, RGB_D5_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOF, RGB_D6_Pin|RGB_D7_Pin, GPIO_PIN_RESET);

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

  /*Configure GPIO pins : USB_SEL_Pin RGB_SEL_Pin RGB_D0_Pin RGB_D1_Pin
                           RGB_D2_Pin */
  GPIO_InitStruct.Pin = USB_SEL_Pin|RGB_SEL_Pin|RGB_D0_Pin|RGB_D1_Pin
                          |RGB_D2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pins : RGB_D3_Pin RGB_D4_Pin */
  GPIO_InitStruct.Pin = RGB_D3_Pin|RGB_D4_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : RGB_D5_Pin */
  GPIO_InitStruct.Pin = RGB_D5_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(RGB_D5_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : RGB_D6_Pin RGB_D7_Pin */
  GPIO_InitStruct.Pin = RGB_D6_Pin|RGB_D7_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOF, &GPIO_InitStruct);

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
  (void)UlpiPhyWake(); /* USB 초기화 전에 USB3300 클럭 확보 */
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
    /* 초기화(USB 등)가 실패하면 멈추지 않고 리셋해 다시 시도한다. 연속 ERROR_RETRY_MAX번까지 (RTC BKP1R로 셈) */
    BootFlag_Open();
    const uint32_t tries = RTC->BKP1R;
    if (tries < ERROR_RETRY_MAX)
    {
        RTC->BKP1R = tries + 1U;
        (void)RTC->BKP1R;
        __DSB();
        NVIC_SystemReset();
    }
    BootFlag_Close();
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
