/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file           : main.c
 * @brief          : Main program body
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
 */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "usb_device.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "usbd_hid.h"
#include "main.h"
#include <stdio.h>
#include "stm32h7xx_hal_uart.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "stm32h7xx_hal.h"
#include "stm32h7xx.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* ========================================================================== */
/*                        USB HID 리포트 구조체 정의                          */
/*  키보드가 호스트로 전송하는 8바이트 HID 리포트 포맷.                        */
/*  MODIFIER(1B) + RESERVED(1B) + Keycode1~6(6B) = USB HID Boot Keyboard 표준  */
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




/* 실제 USB로 전송되는 HID 리포트 본체. Set/ResetKeycode()가 매 스캔마다 이 값을 갱신함 */
HID_SendKeycode keyboardReport = { .ReportID = 1 };
HID_ConsumerReport consumerReport = { .ReportID = 2 };

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* ========================================================================== */
/*                        키보드 동작 타이밍 상수                             */
/* ========================================================================== */
#define KEY_NUMBER 71    // 매트릭스에 실제로 연결된 스위치 개수 (SW1~SW70, PinMap 인덱스 범위와 일치)
#define HOLD_TIME 250    // (ms) 홀드탭 키를 이 시간 이상 누르고 있으면 "Hold"로 판정
#define DEBOUNCE_TIME 20  // (ms) 같은 스위치가 이 시간 내에 다시 바뀌면 채터링으로 간주하고 무시
#define TAP_DELAY 5     // (ms) 홀드탭 "Tap" 전송 시 키다운 -> 키업 사이 유지 시간

// Keycode are in main.h

/* ========================================================================== */
/*                모디파이어 키 비트 플래그 (HID Modifier Byte)               */
/*  HID 리포트의 MODIFIER 바이트(1바이트)에서 각 비트가 의미하는 수정키.       */
/*  PressKeycodes/ReleaseKeycodes에서 Modifier_Sum과 OR/AND-NOT 연산에 사용됨  */
/* ========================================================================== */
#define BIT_LCTL 0b00000001
#define BIT_LSFT 0b00000010
#define BIT_LALT 0b00000100
#define BIT_LGUI 0b00001000
#define BIT_RCTL 0b00010000
#define BIT_RSFT 0b00100000
#define BIT_RALT 0b01000000
#define BIT_RGUI 0b10000000

/* ========================================================================== */
/*           GPIO Pin Bitmasks (16-bit Binary: Pin 15 -> Pin 0)               */
/*  포트별로 "실제 스위치가 물려있는 핀"만 1로 표시한 마스크.                  */
/*  MatrixScan()에서 IDR 레지스터를 읽자마자 이 마스크로 AND 처리해서,         */
/*  USB PHY(CLK/DATA 등)처럼 계속 토글되는 무관한 핀이 스캔 대상에             */
/*  아예 안 잡히도록(=changed 비트로 감지되지 않도록) 원천 차단한다.           */
/* ========================================================================== */
#define MASK_A 0b1000011100000001 // Pin 15, 10, 9, 8, 0 활성화
#define MASK_B 0b1100001111011000 // Pin 15, 14, 9, 8, 7, 6, 4, 3 활성화
#define MASK_C 0b1111111111000000 // Pin 15 ~ 6 활성화
#define MASK_D 0b1111101111111111 // Pin 10 제외 전체(15~11, 9~0) 활성화
#define MASK_E 0b0010000001111111 // Pin 13, 6 ~ 0 활성화
#define MASK_F 0b0100011111111111 // 기존 Pin 10~0 + Pin 14(LATENCY_SWITCH_PIN) 활성화
#define MASK_G 0b1111111111111000 // Pin 15 ~ 3 활성화

/* ========================================================================== */
/*                      컴파일러 분기 예측 힌트 매크로                        */
/*  __builtin_expect로 "이 조건이 거의 항상 참/거짓"이라는 힌트를 컴파일러에   */
/*  전달함. MatrixScan()의 "변화 없음" 조기 종료 분기에서 사용.               */
/* ========================================================================== */
#define likely(x)      __builtin_expect(!!(x), 1)
#define unlikely(x)    __builtin_expect(!!(x), 0)

/* STM32H723 System Memory (ROM DFU) 시작 주소 */
#define SYSMEM_RESET_VECTOR 0x1FF00000




#define LATENCY_DEBUG_PORT   GPIOF
#define LATENCY_DEBUG_PIN    GPIO_PIN_15
#define LATENCY_SWITCH_PIN    GPIO_PIN_14
#define KC_DEBUG 0x1D








/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

TIM_HandleTypeDef htim3;

UART_HandleTypeDef huart7;

/* USER CODE BEGIN PV */





/* ========================================================================== */
/*                                NOTE START                                  */
/* ========================================================================== */
//
//  1. 기본 상태 - LED 제어 시 TIM3의 Prescaler = 23, Period = 9999
//  2. 측정 상태 - 스캔 측정 시 TIM3의 Presclaer = 55199, Period = 49999 ( 10s )
//
//
/* ========================================================================== */
/*                                 NOTE END                                   */
/* ========================================================================== */



/* ========================================================================== */
/*                         스캔레이트 측정용 변수                             */
/* ========================================================================== */
__attribute__((section(".dtcmram"), aligned(4))) volatile uint32_t Scanrate = 0; // 1초 동안 while(1) 루프가 몇 번 돌았는지 세는 카운터 (UART로 주기 출력)

/* ========================================================================== */
/*                     키 매핑 테이블 (Keycode / PinMap)                      */
/*  이 블록은 "물리적 스위치 번호(SW1~70)" <-> "실제 전송할 키코드/GPIO 핀"    */
/*  사이의 변환을 담당하는 참조 전용(const) 데이터 모음.                      */
/* ========================================================================== */

/* ---------------------------------------------------------------------------
 * Keycode[레이어][SW 인덱스(0~69)] : 각 스위치가 어떤 키코드를 내야 하는지.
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
		/* SW71 PF14 (지연측정용) */ KC_DEBUG,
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
		/* SW71 PF14 (지연측정용) */ KC_DEBUG
    }
};

/* ---------------------------------------------------------------------------
 * 핀 -> SW 인덱스(0~69) 룩업 테이블.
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
    15, 16, 32, -1, -1, -1, 70, -1
};
__attribute__((section(".dtcmram.rodata"), aligned(4))) static const int8_t PinMap_G[16] = {
    -1, -1, -1, 60, 47, 48, 49, 50,
    51, 45, 19, 20, 21, 22, 23, 24
};

/* ========================================================================== */
/*                      키보드 상태 머신 변수                                 */
/*  현재 모디파이어/레이어/타이머 상태를 추적하는 전역 변수들.                 */
/* ========================================================================== */
uint8_t Modifier_Sum = 0b00000000; // 현재 눌려있는 모디파이어들의 OR 합 (HID MODIFIER 바이트 그대로)

int LayerState = 0; // 현재 활성 레이어 (0 또는 1)

int WhichLayer[KEY_NUMBER] = {0}; // 각 SW가 "눌렸을 당시" 어느 레이어였는지 기억 (뗄 때 그 레이어 키코드로 정확히 Reset하기 위함)

int TempKeycode = 0; // Press/Release 처리 중 계산된 실제 전송 키코드를 임시로 담는 변수

uint32_t KeyTimer = 0; // 홀드탭 키를 누른 시각(ms) 기록 -> HOLD_TIME과 비교해 Hold/Tap 판정

uint8_t Index_Brightness = 0;
uint16_t List_Brightness[6] = {0,1999,3999,5999,7999,9999};

/* ========================================================================== */
/*                  GPIO 포트별 스캔 상태 변수 (DTCM 배치)                    */
/*  MatrixScan()이 매 스캔마다 참조/갱신하는 "직전 포트 상태" 스냅샷.          */
/*  DTCM(Zero-Wait RAM)에 배치해서 스캔 루프 접근 속도를 최대화함.             */
/* ========================================================================== */
// DTCMRAM에 올라가는 최종 변수 선언 (이것만 남기고 위쪽의 중복 선언은 다 지우세요)
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_A = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_B = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_C = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_D = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_E = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_F = 0;
__attribute__((section(".dtcmram"), aligned(4))) uint32_t LastState_G = 0;



/* ========================================================================== */
/*                     디바운스 / 시간 / USB 리포트 비교용                    */
/* ========================================================================== */
__attribute__((section(".dtcmram"), aligned(4))) uint32_t DebounceTimer[KEY_NUMBER] = {0}; // SW별 마지막 상태 변화 인정 시각(ms) - KEY_NUMBER로 크기 통일

__attribute__((section(".dtcmram"), aligned(4))) uint32_t CurrentTime = 0; // HAL_GetTick()으로 갱신되는 현재 시각(ms)

__attribute__((section(".dtcmram"), aligned(4))) uint8_t reportNeedsUpdate = 0;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_UART7_Init(void);
static void MX_TIM3_Init(void);
/* USER CODE BEGIN PFP */
void PressKeycodes(int i);
void ReleaseKeycodes(int i);
void KeycodeSend(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
extern USBD_HandleTypeDef hUsbDeviceHS;


/* ========================================================================== */
/*                    MatrixScan() - 키 매트릭스 스캔 핵심 로직               */
/*  while(1) 루프에서 매 반복 호출됨. GPIOA~G의 IDR을 읽어 이전 상태와        */
/*  비교(XOR)하고, 바뀐 비트가 있는 스위치에 한해서만 Press/ReleaseKeycodes를 */
/*  호출한 뒤, 스캔 1회당 KeycodeSend()를 최대 1번만 호출해 USB 리포트를      */
/*  전송한다(여러 키가 동시에 바뀌어도 리포트는 1번만 나감).                  */
/*  함수 전체가 ITCM(제로 웨이트 RAM)에 배치되어 있어 항상 플래시 웨이트      */
/*  스테이트 없이 실행된다.                                                   */
/* ========================================================================== */

// 변수들을 레지스터에 강제 할당하도록 유도
__attribute__((section(".itcmram")))
void MatrixScan(void)
{
    // 1. AHB4 버스 백투백 연속 Read
    register uint32_t idrA = GPIOA->IDR;
    register uint32_t idrB = GPIOB->IDR;
    register uint32_t idrC = GPIOC->IDR;
    register uint32_t idrD = GPIOD->IDR;
    register uint32_t idrE = GPIOE->IDR;
    register uint32_t idrF = GPIOF->IDR;
    register uint32_t idrG = GPIOG->IDR;

    // 2. 현재 상태 계산 (Active Low 스위치 기준: NOT -> AND MASK)
    register uint32_t curA = (~idrA) & MASK_A;
    register uint32_t curB = (~idrB) & MASK_B;
    register uint32_t curC = (~idrC) & MASK_C;
    register uint32_t curD = (~idrD) & MASK_D;
    register uint32_t curE = (~idrE) & MASK_E;
    register uint32_t curF = (~idrF) & MASK_F;
    register uint32_t curG = (~idrG) & MASK_G;

    // 3. 이전 승인 상태와 XOR하여 변화 감지
    register uint32_t diffA = curA ^ LastState_A;
    register uint32_t diffB = curB ^ LastState_B;
    register uint32_t diffC = curC ^ LastState_C;
    register uint32_t diffD = curD ^ LastState_D;
    register uint32_t diffE = curE ^ LastState_E;
    register uint32_t diffF = curF ^ LastState_F;
    register uint32_t diffG = curG ^ LastState_G;

    // 4. 변화 여부 한 방 체크
    register uint32_t anyDiff = diffA | diffB | diffC | diffD | diffE | diffF | diffG | reportNeedsUpdate;

    // 5. 변화가 없으면 0.001us 만에 즉시 return (Branch Prediction 최적화)
    if (__builtin_expect((anyDiff == 0), 1))
    {
        return;
    }

    // ==========================================================
    // --- 변화가 감지된 경우에만 실행 (QMK sym_eager_pk 적용) ---
    // ==========================================================

    CurrentTime = HAL_GetTick();

    // --- Port A ---
    if (diffA) {
        while (diffA) {
            int bit = __builtin_ctz(diffA);
            uint32_t mask = 1UL << bit;
            diffA &= diffA - 1;
            int8_t swIndex = PinMap_A[bit];

            if (swIndex >= 0) {
                // 락아웃 쿨타임 검사 (이전 이벤트 발생 후 DEBOUNCE_TIME 지났는지)
                if (CurrentTime - DebounceTimer[swIndex] >= DEBOUNCE_TIME) {
                    DebounceTimer[swIndex] = CurrentTime; // 쿨타임 리셋
                    LastState_A ^= mask;                  // 승인된 상태 반전

                    // 0ms 반응: Press / Release 즉시 처리
                    if ((curA >> bit) & 1) PressKeycodes(swIndex);
                    else ReleaseKeycodes(swIndex);

                    reportNeedsUpdate = 1;
                }
            } else {
                LastState_A ^= mask; // 매핑 안 된 핀 노이즈 제거
            }
        }
    }

    // --- Port B ---
    if (diffB) {
        while (diffB) {
            int bit = __builtin_ctz(diffB);
            uint32_t mask = 1UL << bit;
            diffB &= diffB - 1;
            int8_t swIndex = PinMap_B[bit];

            if (swIndex >= 0) {
                if (CurrentTime - DebounceTimer[swIndex] >= DEBOUNCE_TIME) {
                    DebounceTimer[swIndex] = CurrentTime;
                    LastState_B ^= mask;

                    if ((curB >> bit) & 1) PressKeycodes(swIndex);
                    else ReleaseKeycodes(swIndex);

                    reportNeedsUpdate = 1;
                }
            } else {
                LastState_B ^= mask;
            }
        }
    }

    // --- Port C ---
    if (diffC) {
        while (diffC) {
            int bit = __builtin_ctz(diffC);
            uint32_t mask = 1UL << bit;
            diffC &= diffC - 1;
            int8_t swIndex = PinMap_C[bit];

            if (swIndex >= 0) {
                if (CurrentTime - DebounceTimer[swIndex] >= DEBOUNCE_TIME) {
                    DebounceTimer[swIndex] = CurrentTime;
                    LastState_C ^= mask;

                    if ((curC >> bit) & 1) PressKeycodes(swIndex);
                    else ReleaseKeycodes(swIndex);

                    reportNeedsUpdate = 1;
                }
            } else {
                LastState_C ^= mask;
            }
        }
    }

    // --- Port D ---
    if (diffD) {
        while (diffD) {
            int bit = __builtin_ctz(diffD);
            uint32_t mask = 1UL << bit;
            diffD &= diffD - 1;
            int8_t swIndex = PinMap_D[bit];

            if (swIndex >= 0) {
                if (CurrentTime - DebounceTimer[swIndex] >= DEBOUNCE_TIME) {
                    DebounceTimer[swIndex] = CurrentTime;
                    LastState_D ^= mask;


                    if ((curD >> bit) & 1) PressKeycodes(swIndex);
                    else ReleaseKeycodes(swIndex);

                    reportNeedsUpdate = 1;
                }
            } else {
                LastState_D ^= mask;
            }
        }
    }

    // --- Port E ---
    if (diffE) {
        while (diffE) {
            int bit = __builtin_ctz(diffE);
            uint32_t mask = 1UL << bit;
            diffE &= diffE - 1;
            int8_t swIndex = PinMap_E[bit];

            if (swIndex >= 0) {
                if (CurrentTime - DebounceTimer[swIndex] >= DEBOUNCE_TIME) {
                    DebounceTimer[swIndex] = CurrentTime;
                    LastState_E ^= mask;

                    if ((curE >> bit) & 1) PressKeycodes(swIndex);
                    else ReleaseKeycodes(swIndex);

                    reportNeedsUpdate = 1;
                }
            } else {
                LastState_E ^= mask;
            }
        }
    }

    // --- Port F ---
    if (diffF) {
        while (diffF) {
            int bit = __builtin_ctz(diffF);
            uint32_t mask = 1UL << bit;
            diffF &= diffF - 1;
            int8_t swIndex = PinMap_F[bit];

            if (swIndex >= 0) {
                if (CurrentTime - DebounceTimer[swIndex] >= DEBOUNCE_TIME) {
                    DebounceTimer[swIndex] = CurrentTime;
                    LastState_F ^= mask;

                    if ((curF >> bit) & 1) PressKeycodes(swIndex);
                    else ReleaseKeycodes(swIndex);

                    reportNeedsUpdate = 1;
                }
            } else {
                LastState_F ^= mask;
            }
        }
    }

    // --- Port G ---
    if (diffG) {
        while (diffG) {
            int bit = __builtin_ctz(diffG);
            uint32_t mask = 1UL << bit;
            diffG &= diffG - 1;
            int8_t swIndex = PinMap_G[bit];

            if (swIndex >= 0) {
                if (CurrentTime - DebounceTimer[swIndex] >= DEBOUNCE_TIME) {
                    DebounceTimer[swIndex] = CurrentTime;
                    LastState_G ^= mask;

                    if ((curG >> bit) & 1) PressKeycodes(swIndex);
                    else ReleaseKeycodes(swIndex);

                    reportNeedsUpdate = 1;
                }
            } else {
                LastState_G ^= mask;
            }
        }
    }

    // 변경사항이 확정되었을 때만 USB 전송 요청
    if (reportNeedsUpdate) {
        KeycodeSend();
    }
}



/* ========================================================================== */
/*              키보드 리셋&부트로더: System_Bootloader() / System_Reset()         */
/* ========================================================================== */


//
//#define SYSTEM_MEM_ADDR 0x1FF09800  // STM32H723 시스템 부트로더 주소
//
//typedef void (*pFunction)(void);

void System_Bootloader(void)
{
//    /* 1. Mux를 FS 경로로 전환 (부트로더는 FS만 지원하므로 PA7을 LOW로 설정) */
//    // LOW = FS 선택
//    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_7, GPIO_PIN_SET);
//    HAL_Delay(500); // 호스트가 디스커넥트 및 재커넥트를 인지할 대기 시간
//
//    /* 2. 인터럽트 정리 */
//    __disable_irq();
//    for (uint8_t i = 0; i < 8; i++) {
//        NVIC->ICER[i] = 0xFFFFFFFF;
//        NVIC->ICPR[i] = 0xFFFFFFFF;
//    }
//
//    /* 3. SysTick 끄기 */
//    SysTick->CTRL = 0;
//    SysTick->LOAD = 0;
//    SysTick->VAL  = 0;
//
//    /* 4. 캐시 비활성화 (★ 이게 빠졌던 부분 - Disable 함수가 내부적으로 Clean+Invalidate까지 해줌) */
//    SCB_DisableDCache();
//    SCB_DisableICache();
//
//    __enable_irq();
//
//    /* 5. 주변장치/클럭 리셋 */
//    HAL_RCC_DeInit();
//    HAL_DeInit();
//
//    /* 6. 부트로더로 점프 */
//    uint32_t bootAddr = SYSTEM_MEM_ADDR;
//    pFunction JumpToBootloader = (pFunction)(*(__IO uint32_t*)(bootAddr + 4));
//    __set_MSP(*(__IO uint32_t*)bootAddr);
//    JumpToBootloader();

    while (1);
}


void System_Reset(void)
{
    /* 모든 인터럽트를 끄고 시스템 소프트웨어 리셋 실행 */
    __disable_irq();
    NVIC_SystemReset();

    while(1); // 리셋이 실행되는 동안 대기
}




/* ========================================================================== */
/*              HID 리포트 조작 헬퍼: SetKeycode() / ResetKeycode()           */
/*  keyboardReport의 Keycode1~6 슬롯 6개 중 빈 자리를 찾아 채우거나(Set),      */
/*  일치하는 슬롯을 찾아 비우는(Reset) 역할. 최대 6키 동시 입력(6KRO) 지원.    */
/* ========================================================================== */

static void SetKeycode(int keycode)
{
    if (keycode >= 0xE0 && keycode <= 0xE7)
    { // MODIFIER (real HID usage)
        keyboardReport.MODIFIER |= (1 << (keycode - 0xE0));
        return;
    }
    if (keycode < 0 || keycode > 255) return;
    keyboardReport.bitmap[keycode / 8] |= (1 << (keycode % 8));
}

static void ResetKeycode(int keycode)
{
    if (keycode >= 0xE0 && keycode <= 0xE7)
    {
        keyboardReport.MODIFIER &= ~(1 << (keycode - 0xE0));
        return;
    }
    if (keycode < 0 || keycode > 255) return;
    keyboardReport.bitmap[keycode / 8] &= ~(1 << (keycode % 8));
}

















/* ========================================================================== */
/*        키 이벤트
 * 처리: KeycodeSend() / PressKeycodes() / ReleaseKeycodes() */
/*  MatrixScan()이 스위치 변화를 감지했을 때 실제로 호출하는 세 함수.         */
/*  - KeycodeSend    : keyboardReport를 USB HID 리포트로 전송                 */
/*  - PressKeycodes  : 스위치가 눌렸을 때 - 일반 키/모디파이어/레이어/홀드탭   */
/*                      키코드 값 범위(kc)에 따라 분기 처리                    */
/*  - ReleaseKeycodes: 스위치가 떼어졌을 때 - 위와 대칭되는 처리 +        22    */
/*                      홀드탭의 Hold/Tap 최종 판정이 이 시점에 이루어짐       */
/* ========================================================================== */


void KeycodeSend(void)
{
	reportNeedsUpdate = 1;

/*

    // 1. USB 연결 및 상태 체크
    if (hUsbDeviceHS.dev_state != USBD_STATE_CONFIGURED)
    {
//        HAL_UART_Transmit(&huart7, (uint8_t *)"[HID] Not Configured\r\n", 22, 10);
        return;
    }

    USBD_HID_HandleTypeDef *hhid = (USBD_HID_HandleTypeDef *)hUsbDeviceHS.pClassData;
    if (hhid == NULL)
    {
//        HAL_UART_Transmit(&huart7, (uint8_t *)"[HID] ClassData Null\r\n", 22, 10);
        return;
    }

*/
	USBD_HID_HandleTypeDef *hhid = (USBD_HID_HandleTypeDef *)hUsbDeviceHS.pClassData;

    if (hhid->state != USBD_HID_BUSY)
    {






        // STM32H7 D-Cache Clean (메모리 동기화)
        SCB_CleanDCache_by_Addr((uint32_t *)&keyboardReport, sizeof(keyboardReport));

        // USB HID 전송 수행
        USBD_HID_SendReport(&hUsbDeviceHS, (uint8_t *)&keyboardReport, sizeof(keyboardReport));
        reportNeedsUpdate = 0;

//        // T1 마커: KC_LTEST 비트의 현재 상태를 그대로 미러링 (레벨 기반, 히스토리 의존 X)
//        HAL_GPIO_WritePin(LATENCY_DEBUG_PORT, LATENCY_DEBUG_PIN, GPIO_PIN_SET);
//        HAL_Delay(1);
//        HAL_GPIO_WritePin(LATENCY_DEBUG_PORT, LATENCY_DEBUG_PIN, GPIO_PIN_RESET);
    }
}

void SendConsumerReport(void)
{
    USBD_HID_HandleTypeDef *hhid = (USBD_HID_HandleTypeDef *)hUsbDeviceHS.pClassData;
    if (hhid->state != USBD_HID_BUSY)
    {
        SCB_CleanDCache_by_Addr((uint32_t *)&consumerReport, sizeof(consumerReport));
        USBD_HID_SendReport(&hUsbDeviceHS, (uint8_t *)&consumerReport, sizeof(consumerReport));
    }
}








void PressKeycodes(int i)
{
    if (CurrentTime < 1500) return;

    uint16_t kc = Keycode[LayerState][i];
    if (kc == 0) return;

    //Key Process
    if (kc >= HOLDTAP_SHIFTING2)
    {
    	LayerState = 1;
        KeyTimer = CurrentTime;
    }
    else if (kc >= HOLDTAP_SHIFTING)
    {
        KeyTimer = CurrentTime;
    }
    else if (kc >= MEDIA_SHIFTING)
    { // MEDIA KEY
        consumerReport.Usage = (uint16_t)(kc - 10000);
        SendConsumerReport();
    }
    else if (kc >= 5000)
    { // LAYER
        if (kc == KC_FN1)
        {
        	LayerState = 1;
        }
        else if (kc == KC_TD0)
        {
        	LayerState = 0;
        }
        else if (kc == KC_TD1)
        {
        	LayerState = 1;
        }
        else if (kc == KC_BRIU)
        {
        	if (Index_Brightness <= 4)
        	{
        		Index_Brightness = Index_Brightness + 1;
        	}
        	__HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, List_Brightness[Index_Brightness]);
        }
        else if (kc == KC_BRID)
        {
        	if (Index_Brightness >= 1)
        	{
        		Index_Brightness = Index_Brightness - 1;
        	}
        	__HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, List_Brightness[Index_Brightness]);
        }
        else if (kc == KC_BOOT)
        {
        	System_Bootloader();
        }
        else if (kc == KC_NRST)
        {
        	System_Reset();
        }
    }
    else
    { // NORMAL KEY
        SetKeycode(kc);
        WhichLayer[i] = LayerState;
    }
}

void ReleaseKeycodes(int i)
{
    if (CurrentTime < 1500) return;

    uint16_t kc = Keycode[LayerState][i];
    if (Keycode[0][i] == 0) return;

    //Key Process
    if (Keycode[0][i] >= HOLDTAP_SHIFTING2)
    {
        if (CurrentTime - KeyTimer > HOLD_TIME)
        {
        	LayerState = 0;
        }
        else
        {
        	LayerState = 0;
        	kc = Keycode[0][i];
            TempKeycode = kc - HOLDTAP_SHIFTING2;
    		SetKeycode(TempKeycode);
    		KeycodeSend();
    		ResetKeycode(TempKeycode);
        }

    }
    else if (kc >= HOLDTAP_SHIFTING)
    {
        if (CurrentTime - KeyTimer > HOLD_TIME)
        {
            TempKeycode = Keycode[LayerState + 1][i];
        }
        else
        {
            TempKeycode = kc - HOLDTAP_SHIFTING;
        }

		SetKeycode(TempKeycode);
		KeycodeSend();
		ResetKeycode(TempKeycode);
    }
    else if (kc >= MEDIA_SHIFTING)
    { // MEDIA KEY release
        consumerReport.Usage = 0;
        SendConsumerReport();
    }
    else if (kc >= 5000)
    { // LAYER
        if (kc == KC_FN1)
        {
            LayerState = 0;
        }
    }
    else
    { // NORMAL KEY
        TempKeycode = Keycode[WhichLayer[i]][i];
        ResetKeycode(TempKeycode);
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

//	SCB->VTOR = 0x08020000; /* Vector Table 주소 변경 */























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

  SCB_EnableICache();
  SCB_EnableDCache();

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USB_DEVICE_Init();
  MX_UART7_Init();
  MX_TIM3_Init();
  /* USER CODE BEGIN 2 */
  HAL_TIM_Base_Start_IT(&htim3);
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  /* USER CODE END 2 */
  /* PA6(TIM3 Channel 1) PWM 출력 시작 */
  HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_1);

  /* 초기 밝기 설정 (예: 최대 밝기 100%) */
  __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, 30000); // 0(Off) ~ 9999(Max)
  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
    while (1)
    {

    	MatrixScan();
//        Scanrate++;

    }
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */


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
  * @brief TIM3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM3_Init(void)
{

  /* USER CODE BEGIN TIM3_Init 0 */

  /* USER CODE END TIM3_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};

  /* USER CODE BEGIN TIM3_Init 1 */

  /* USER CODE END TIM3_Init 1 */
  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 23;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 9999;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim3, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_TIM_PWM_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 50;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM3_Init 2 */

  /* USER CODE END TIM3_Init 2 */
  HAL_TIM_MspPostInit(&htim3);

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
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOG_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_1, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, GPIO_PIN_2, GPIO_PIN_RESET);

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

  /*Configure GPIO pin : PF14 (예비 스위치용, 그대로 입력 유지) */
  GPIO_InitStruct.Pin = GPIO_PIN_14;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOF, &GPIO_InitStruct);

  /*Configure GPIO pin : PF15 (지연시간 측정용 디버그 출력) */
  GPIO_InitStruct.Pin = GPIO_PIN_15;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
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

  /* 2. PA7 핀을 GPIO OUTPUT (Push-Pull, No Pull, High/Low Speed)으로 설정 */
	GPIO_InitStruct.Pin = GPIO_PIN_7;
	GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP; // 푸시풀 출력 모드
	GPIO_InitStruct.Pull = GPIO_NOPULL;         // 필요에 따라 GPIO_PULLUP / GPIO_PULLDOWN 변경 가능
	GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;// 필요에 따라 FREQ_MEDIUM, FREQ_HIGH 등으로 변경
	HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : PA2 */
  GPIO_InitStruct.Pin = GPIO_PIN_2;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pins : PB14 PB15 PB3 PB4
                           PB6 PB7 PB8 PB9 */
  GPIO_InitStruct.Pin = GPIO_PIN_14|GPIO_PIN_15|GPIO_PIN_3|GPIO_PIN_4
                          |GPIO_PIN_6|GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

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

  /*Configure GPIO pins : PG3 PG4 PG5 PG6
                           PG7 PG8 PG9 PG10
                           PG11 PG12 PG13 PG14
                           PG15 */
  GPIO_InitStruct.Pin = GPIO_PIN_3|GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_6
                          |GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10
                          |GPIO_PIN_11|GPIO_PIN_12|GPIO_PIN_13|GPIO_PIN_14
                          |GPIO_PIN_15;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOG, &GPIO_InitStruct);

/* USER CODE BEGIN MX_GPIO_Init_2 */
/* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

//void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
//{
//    if (htim->Instance == TIM3)
//    {
//        // 1. 현재까지 카운트된 Scanrate 복사 후 0으로 리셋
//
//
//        // 2. 현재 시스템 경과 시간(ms) 가져오기
////        uint32_t uptime_ms = HAL_GetTick();
//
//        // 3. 메시지 생성 (시스템 경과 시간 + ScanRate)
////		char message[10];
////		int len = sprintf(message, "%u\n", (unsigned int)Scanrate);
////
////        Scanrate = 0;
//
//
////        // 2. 메시지 생성 (시스템 경과 시간 + ScanRate)
//		char message[96];
//		int len = sprintf(message, "%lu\r\n",
//						  (unsigned long)Scanrate);
//
//
////		 4. UART 전송
//    	HAL_UART_Transmit(&huart7, (uint8_t*)message, len, HAL_MAX_DELAY);
//    	Scanrate = 0;
//
//
//
//    }
//}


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
