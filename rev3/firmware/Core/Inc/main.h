/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32h7xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

#define MEDIA_SHIFTING 10000
#define HOLDTAP_SHIFTING 30000
#define HOLDTAP_SHIFTING2 50000

/* ========================================================================== */
/*                         QMK HID Standard Keycodes                          */
/* ========================================================================== */
// Alphabets
#define KC_A    0x04
#define KC_B    0x05
#define KC_C    0x06
#define KC_D    0x07
#define KC_E    0x08
#define KC_F    0x09
#define KC_G    0x0A
#define KC_H    0x0B
#define KC_I    0x0C
#define KC_J    0x0D
#define KC_K    0x0E
#define KC_L    0x0F
#define KC_M    0x10
#define KC_N    0x11
#define KC_O    0x12
#define KC_P    0x13
#define KC_Q    0x14
#define KC_R    0x15
#define KC_S    0x16
#define KC_T    0x17
#define KC_U    0x18
#define KC_V    0x19
#define KC_W    0x1A
#define KC_X    0x1B
#define KC_Y    0x1C
#define KC_Z    0x1D

// Numbers
#define KC_1    0x1E
#define KC_2    0x1F
#define KC_3    0x20
#define KC_4    0x21
#define KC_5    0x22
#define KC_6    0x23
#define KC_7    0x24
#define KC_8    0x25
#define KC_9    0x26
#define KC_0    0x27

// Special & Control Keys
#define KC_ENT   0x28 // Enter
#define KC_ESC   0x29 // Escape
#define KC_BSPC  0x2A // Backspace
#define KC_TAB   0x2B // Tab
#define KC_SPC   0x2C // Spacebar
#define KC_MINS  0x2D // - _
#define KC_EQL   0x2E // = +
#define KC_LBRC  0x2F // [ {
#define KC_RBRC  0x30 // ] }
#define KC_BSLS  0x31 // \ |
#define KC_SCLN  0x33 // ; :
#define KC_QUOT  0x34 // ' "
#define KC_GRAVE 0x35 // ` ~
#define KC_COMM  0x36 // , <
#define KC_DOT   0x37 // . >
#define KC_SLSH  0x38 // / ?
#define KC_CAPS  0x39 // Caps Lock
#define KC_LANG1 0x90 // Korean/English (한/영)
#define KC_LANG2 0x91 // Hanja (한자)
#define KC_NUHS  0x32 // Non-US # ~
#define KC_NUBS  0x64 // Non-US \ |
#define KC_APP   0x65 // Application / Context Menu

// Function Keys
#define KC_F1    0x3A
#define KC_F2    0x3B
#define KC_F3    0x3C
#define KC_F4    0x3D
#define KC_F5    0x3E
#define KC_F6    0x3F
#define KC_F7    0x40
#define KC_F8    0x41
#define KC_F9    0x42
#define KC_F10   0x43
#define KC_F11   0x44
#define KC_F12   0x45

// Extended Function Keys
#define KC_F13   0x68
#define KC_F14   0x69
#define KC_F15   0x6A
#define KC_F16   0x6B
#define KC_F17   0x6C
#define KC_F18   0x6D
#define KC_F19   0x6E
#define KC_F20   0x6F
#define KC_F21   0x70
#define KC_F22   0x71
#define KC_F23   0x72
#define KC_F24   0x73

// Navigation Cluster
#define KC_INS   0x49
#define KC_HOME  0x4A
#define KC_PGUP  0x4B
#define KC_DEL   0x4C
#define KC_END   0x4D
#define KC_PGDN  0x4E
#define KC_RGHT  0x4F // Right Arrow
#define KC_LEFT  0x50 // Left Arrow
#define KC_DOWN  0x51 // Down Arrow
#define KC_UP    0x52 // Up Arrow

// System / Lock Keys
#define KC_PSCR  0x46 // PrintScreen
#define KC_SCRL  0x47 // Scroll Lock
#define KC_PAUS  0x48 // Pause / Break
#define KC_NUM   0x53 // Num Lock

// Numpad
#define KC_PSLS  0x54 // Keypad /
#define KC_PAST  0x55 // Keypad *
#define KC_PMNS  0x56 // Keypad -
#define KC_PPLS  0x57 // Keypad +
#define KC_PENT  0x58 // Keypad Enter
#define KC_P1    0x59
#define KC_P2    0x5A
#define KC_P3    0x5B
#define KC_P4    0x5C
#define KC_P5    0x5D
#define KC_P6    0x5E
#define KC_P7    0x5F
#define KC_P8    0x60
#define KC_P9    0x61
#define KC_P0    0x62
#define KC_PDOT  0x63 // Keypad .
#define KC_PEQL  0x67 // Keypad =

// Editing / System Keys
#define KC_EXEC  0x74 // Execute
#define KC_HELP  0x75 // Help
#define KC_STOP  0x78 // Stop
#define KC_AGIN  0x79 // Again (Redo)
#define KC_UNDO  0x7A // Undo
#define KC_CUT   0x7B // Cut
#define KC_COPY  0x7C // Copy
#define KC_PSTE  0x7D // Paste
#define KC_FIND  0x7E // Find

// Custom Modifiers
#define KC_LCTL  0xE0
#define KC_LSFT  0xE1
#define KC_LALT  0xE2
#define KC_LGUI  0xE3
#define KC_RCTL  0xE4
#define KC_RSFT  0xE5
#define KC_RALT  0xE6
#define KC_RGUI  0xE7

// Layer Control
#define KC_FN1   5000 // Press to Layer 1
#define KC_TD0   5001 // Switch Layer to 0
#define KC_TD1   5002 // Switch Layer to 1
#define KC_BRIU  5100
#define KC_BRID  5101
#define KC_RTOG  5102 // RGB 끄기/켜기 (밝기 0 <-> 이전 밝기)
#define KC_HUEU  5104 // RGB 색상 + (색상환 다음, 끝에서 흰색)
#define KC_HUED  5105 // RGB 색상 -
#define KC_F072_DFU 5202 // F072(RGB 컨트롤러)를 USB DFU 모드로 (SEL 펄스 명령)
#define KC_BOOT  5200
#define KC_NRST  5201

// MEDIA
#define KC_MUTE  (0x00E2 + MEDIA_SHIFTING)   // Mute
#define KC_VOLU  (0x00E9 + MEDIA_SHIFTING)   // Volume Up
#define KC_VOLD  (0x00EA + MEDIA_SHIFTING)   // Volume Down

#define KC_MNXT  (0x00B5 + MEDIA_SHIFTING)   // Next Track
#define KC_MPRV  (0x00B6 + MEDIA_SHIFTING)   // Previous Track
#define KC_MSTP  (0x00B7 + MEDIA_SHIFTING)   // Stop Track
#define KC_MPLY  (0x00CD + MEDIA_SHIFTING)   // Play/Pause Track
#define KC_MFFD  (0x00B3 + MEDIA_SHIFTING)   // Fast Forward
#define KC_MRWD  (0x00B4 + MEDIA_SHIFTING)   // Rewind
#define KC_MSEL  (0x0183 + MEDIA_SHIFTING)   // Launch Media Player
#define KC_EJCT  (0x00B8 + MEDIA_SHIFTING)   // Eject

#define KC_MPLA  (0x00B0 + MEDIA_SHIFTING)   // Play
#define KC_MPAU  (0x00B1 + MEDIA_SHIFTING)   // Pause
#define KC_MREC  (0x00B2 + MEDIA_SHIFTING)   // Record
#define KC_MRDM  (0x00B9 + MEDIA_SHIFTING)   // Random Play (Shuffle)
#define KC_MRPT  (0x00BC + MEDIA_SHIFTING)   // Repeat

#define KC_MAIL  (0x018A + MEDIA_SHIFTING)   // Launch Mail
#define KC_CALC  (0x0192 + MEDIA_SHIFTING)   // Launch Calculator
#define KC_MYCM  (0x0194 + MEDIA_SHIFTING)   // Launch My Computer
#define KC_CPNL  (0x019F + MEDIA_SHIFTING)   // Open Control Panel

#define KC_WSCH  (0x0221 + MEDIA_SHIFTING)   // Browser Search
#define KC_WHOM  (0x0223 + MEDIA_SHIFTING)   // Browser Home
#define KC_WBAK  (0x0224 + MEDIA_SHIFTING)   // Browser Back
#define KC_WFWD  (0x0225 + MEDIA_SHIFTING)   // Browser Forward
#define KC_WSTP  (0x0226 + MEDIA_SHIFTING)   // Browser Stop
#define KC_WREF  (0x0227 + MEDIA_SHIFTING)   // Browser Refresh
#define KC_WFAV  (0x022A + MEDIA_SHIFTING)   // Browser Favorites


/* ========================================================================== */
/*                         Layer 0 GPIO Mapping                               */
/* ========================================================================== */
// Port A
#define GPIOA0_0   KC_PGDN                     // SW34
#define GPIOA1_0   0
#define GPIOA2_0   0
#define GPIOA3_0   0
#define GPIOA4_0   0
#define GPIOA5_0   0
#define GPIOA6_0   0
#define GPIOA7_0   0
#define GPIOA8_0   KC_M                        // SW55
#define GPIOA9_0   KC_COMM                     // SW56
#define GPIOA10_0  KC_DOT                      // SW57
#define GPIOA11_0  0
#define GPIOA12_0  0
#define GPIOA13_0  0
#define GPIOA14_0  0
#define GPIOA15_0  KC_SLSH                     // SW58

// Port B
#define GPIOB0_0   0
#define GPIOB1_0   0
#define GPIOB2_0   0
#define GPIOB3_0   KC_I                        // SW26
#define GPIOB4_0   KC_O                        // SW27
#define GPIOB5_0   0
#define GPIOB6_0   KC_P                        // SW28
#define GPIOB7_0   KC_LBRC                     // SW29
#define GPIOB8_0   KC_RBRC                     // SW30
#define GPIOB9_0   KC_ENT                      // SW47
#define GPIOB10_0  0
#define GPIOB11_0  0
#define GPIOB12_0  0
#define GPIOB13_0  0
#define GPIOB14_0  KC_RGHT                     // SW70
#define GPIOB15_0  KC_DOWN                     // SW69

// Port C
#define GPIOC0_0   0
#define GPIOC1_0   0
#define GPIOC2_0   0
#define GPIOC3_0   0
#define GPIOC4_0   0
#define GPIOC5_0   0
#define GPIOC6_0   KC_TAB                      // SW18
#define GPIOC7_0   KC_RSFT                     // SW59
#define GPIOC8_0   KC_B                        // SW53
#define GPIOC9_0   KC_N                        // SW54
#define GPIOC10_0  KC_RALT + HOLDTAP_SHIFTING2   // SW35
#define GPIOC11_0  KC_A                        // SW36
#define GPIOC12_0  KC_S                        // SW37
#define GPIOC13_0  KC_5 + HOLDTAP_SHIFTING     // SW6
#define GPIOC14_0  KC_6 + HOLDTAP_SHIFTING     // SW7
#define GPIOC15_0  KC_7 + HOLDTAP_SHIFTING     // SW8

// Port D
#define GPIOD0_0   KC_D                        // SW38
#define GPIOD1_0   KC_F                        // SW39
#define GPIOD2_0   KC_G                        // SW40
#define GPIOD3_0   KC_H                        // SW41
#define GPIOD4_0   KC_J                        // SW42
#define GPIOD5_0   KC_K                        // SW43
#define GPIOD6_0   KC_L                        // SW44
#define GPIOD7_0   KC_SCLN                     // SW45
#define GPIOD8_0   KC_LEFT                     // SW68
#define GPIOD9_0   KC_RALT                     // SW65
#define GPIOD10_0  0
#define GPIOD11_0  KC_8 + HOLDTAP_SHIFTING     // SW66
#define GPIOD12_0  KC_CAPS                     // SW67
#define GPIOD13_0  KC_SPC                      // SW64
#define GPIOD14_0  KC_LALT                     // SW63
#define GPIOD15_0  KC_LGUI                     // SW62

// Port E
#define GPIOE0_0   KC_BSLS                     // SW31
#define GPIOE1_0   KC_Q                        // SW19
#define GPIOE2_0   KC_ESC                      // SW1
#define GPIOE3_0   KC_1 + HOLDTAP_SHIFTING     // SW2
#define GPIOE4_0   KC_2 + HOLDTAP_SHIFTING     // SW3
#define GPIOE5_0   KC_3 + HOLDTAP_SHIFTING     // SW4
#define GPIOE6_0   KC_4 + HOLDTAP_SHIFTING     // SW5
#define GPIOE7_0   0
#define GPIOE8_0   0
#define GPIOE9_0   0
#define GPIOE10_0  0
#define GPIOE11_0  0
#define GPIOE12_0  0
#define GPIOE13_0  KC_UP                       // SW60
#define GPIOE14_0  0
#define GPIOE15_0  0

// Port F
#define GPIOF0_0   KC_8 + HOLDTAP_SHIFTING     // SW9
#define GPIOF1_0   KC_9 + HOLDTAP_SHIFTING     // SW10
#define GPIOF2_0   KC_0 + HOLDTAP_SHIFTING     // SW11
#define GPIOF3_0   KC_MINS + HOLDTAP_SHIFTING   // SW12
#define GPIOF4_0   KC_EQL + HOLDTAP_SHIFTING   // SW13
#define GPIOF5_0   KC_BSPC                     // SW14
#define GPIOF6_0   KC_DEL                      // SW32
#define GPIOF7_0   KC_INS                      // SW15
#define GPIOF8_0   KC_HOME                     // SW16
#define GPIOF9_0   KC_PGUP                     // SW17
#define GPIOF10_0  KC_END                      // SW33
#define GPIOF11_0  0
#define GPIOF12_0  0
#define GPIOF13_0  0
#define GPIOF14_0  0
#define GPIOF15_0  0

// Port G
#define GPIOG0_0   0
#define GPIOG1_0   0
#define GPIOG2_0   KC_FN1                      // SW71 (MX75, PG2) REV3 추가: Fn (누르는 동안 레이어 1)
#define GPIOG3_0   KC_LCTL                     // SW61
#define GPIOG4_0   KC_LSFT                     // SW48
#define GPIOG5_0   KC_Z                        // SW49
#define GPIOG6_0   KC_X                        // SW50
#define GPIOG7_0   KC_C                        // SW51
#define GPIOG8_0   KC_V                        // SW52
#define GPIOG9_0   KC_QUOT                     // SW46
#define GPIOG10_0  KC_W                        // SW20
#define GPIOG11_0  KC_E                        // SW21
#define GPIOG12_0  KC_R                        // SW22
#define GPIOG13_0  KC_T                        // SW23
#define GPIOG14_0  KC_Y                        // SW24
#define GPIOG15_0  KC_U                        // SW25

/* ========================================================================== */
/*                         Layer 1 GPIO Mapping                               */
/* ========================================================================== */
#define GPIOA0_1   KC_MNXT                     // SW34
#define GPIOA1_1   0
#define GPIOA2_1   0
#define GPIOA3_1   0
#define GPIOA4_1   0
#define GPIOA5_1   0
#define GPIOA6_1   0
#define GPIOA7_1   0
#define GPIOA8_1   0                           // SW55
#define GPIOA9_1   KC_BRID                     // SW56
#define GPIOA10_1  KC_BRIU                     // SW57
#define GPIOA11_1  0
#define GPIOA12_1  0
#define GPIOA13_1  0
#define GPIOA14_1  0
#define GPIOA15_1  0                           // SW58

#define GPIOB0_1   0
#define GPIOB1_1   0
#define GPIOB2_1   0
#define GPIOB3_1   0                           // SW26
#define GPIOB4_1   0                           // SW27
#define GPIOB5_1   0
#define GPIOB6_1   0                           // SW28
#define GPIOB7_1   0                           // SW29
#define GPIOB8_1   0                           // SW30
#define GPIOB9_1   KC_ENT                      // SW47
#define GPIOB10_1  0
#define GPIOB11_1  0
#define GPIOB12_1  0
#define GPIOB13_1  0
#define GPIOB14_1  KC_WFWD                     // SW70
#define GPIOB15_1  KC_VOLD                     // SW69

#define GPIOC0_1   0
#define GPIOC1_1   0
#define GPIOC2_1   0
#define GPIOC3_1   0
#define GPIOC4_1   0
#define GPIOC5_1   0
#define GPIOC6_1   KC_TAB                      // SW18
#define GPIOC7_1   KC_RSFT                     // SW59
#define GPIOC8_1   0                           // SW53
#define GPIOC9_1   0                           // SW54
#define GPIOC10_1  0                           // SW35
#define GPIOC11_1  0                           // SW36
#define GPIOC12_1  0                           // SW37
#define GPIOC13_1  KC_F5                       // SW6
#define GPIOC14_1  KC_F6                       // SW7
#define GPIOC15_1  KC_F7                       // SW8

#define GPIOD0_1   KC_DEL                      // SW38
#define GPIOD1_1   0                           // SW39
#define GPIOD2_1   0                           // SW40
#define GPIOD3_1   KC_LEFT                     // SW41
#define GPIOD4_1   KC_DOWN                     // SW42
#define GPIOD5_1   KC_UP                       // SW43
#define GPIOD6_1   KC_RGHT                     // SW44
#define GPIOD7_1   0                           // SW45
#define GPIOD8_1   KC_WBAK                     // SW68
#define GPIOD9_1   KC_CALC                     // SW65
#define GPIOD10_1  0
#define GPIOD11_1  KC_F8                     // SW66
#define GPIOD12_1  KC_BOOT                     // SW67
#define GPIOD13_1  KC_SPC                      // SW64
#define GPIOD14_1  KC_LALT                     // SW63
#define GPIOD15_1  KC_LGUI                     // SW62

#define GPIOE0_1   0                           // SW31
#define GPIOE1_1   0                           // SW19
#define GPIOE2_1   KC_GRAVE                    // SW1
#define GPIOE3_1   KC_F1                       // SW2
#define GPIOE4_1   KC_F2                       // SW3
#define GPIOE5_1   KC_F3                       // SW4
#define GPIOE6_1   KC_F4                       // SW5
#define GPIOE7_1   0
#define GPIOE8_1   0
#define GPIOE9_1   0
#define GPIOE10_1  0
#define GPIOE11_1  0
#define GPIOE12_1  0
#define GPIOE13_1  KC_VOLU                     // SW60
#define GPIOE14_1  0
#define GPIOE15_1  0

#define GPIOF0_1   KC_F8                       // SW9
#define GPIOF1_1   KC_F9                       // SW10
#define GPIOF2_1   KC_F10                      // SW11
#define GPIOF3_1   KC_F11                      // SW12
#define GPIOF4_1   KC_F12                      // SW13
#define GPIOF5_1   KC_BSPC                     // SW14
#define GPIOF6_1   KC_MPRV                     // SW32
#define GPIOF7_1   KC_PSCR                     // SW15
#define GPIOF8_1   KC_SCRL                     // SW16
#define GPIOF9_1   KC_PAUS                     // SW17
#define GPIOF10_1  KC_MPLY                     // SW33
#define GPIOF11_1  0
#define GPIOF12_1  0
#define GPIOF13_1  0
#define GPIOF14_1  0
#define GPIOF15_1  0

#define GPIOG0_1   0
#define GPIOG1_1   0
#define GPIOG2_1   KC_FN1                      // SW71 (MX75, PG2) Fn
#define GPIOG3_1   KC_LCTL                     // SW61
#define GPIOG4_1   KC_LSFT                     // SW48
#define GPIOG5_1   0                           // SW49
#define GPIOG6_1   0                           // SW50
#define GPIOG7_1   0                           // SW51
#define GPIOG8_1   0                           // SW52
#define GPIOG9_1   0                           // SW46
#define GPIOG10_1  0                           // SW20
#define GPIOG11_1  0                           // SW21
#define GPIOG12_1  KC_F072_DFU                           // SW22
#define GPIOG13_1  0                           // SW23
#define GPIOG14_1  0                           // SW24
#define GPIOG15_1  0                           // SW25

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */
void H70_UsbSpeedSelect(PCD_HandleTypeDef *hpcd);
void H70_UsbLinkWatch(void);
void H70_HoldTapWatch(void);
void H70_PendSV(void);

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define USB_SEL_Pin GPIO_PIN_1
#define USB_SEL_GPIO_Port GPIOA
#define RGB_SEL_Pin GPIO_PIN_2
#define RGB_SEL_GPIO_Port GPIOA
#define RGB_D0_Pin GPIO_PIN_4
#define RGB_D0_GPIO_Port GPIOA
#define RGB_D1_Pin GPIO_PIN_6
#define RGB_D1_GPIO_Port GPIOA
#define RGB_D2_Pin GPIO_PIN_7
#define RGB_D2_GPIO_Port GPIOA
#define RGB_D3_Pin GPIO_PIN_4
#define RGB_D3_GPIO_Port GPIOC
#define RGB_D4_Pin GPIO_PIN_5
#define RGB_D4_GPIO_Port GPIOC
#define RGB_D5_Pin GPIO_PIN_2
#define RGB_D5_GPIO_Port GPIOB
#define RGB_D6_Pin GPIO_PIN_11
#define RGB_D6_GPIO_Port GPIOF
#define RGB_D7_Pin GPIO_PIN_12
#define RGB_D7_GPIO_Port GPIOF

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
