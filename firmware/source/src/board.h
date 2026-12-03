// Pin map of the XDL-V1.6 board (Nations N32G031, 48 pins).
// Read from the stock firmware's port configuration on 2026-12-02 and matched
// against the Gen2.3.2 layout of RoboDurden/Hoverboard-Firmware-Hack-Gen2.x.
#ifndef BOARD_H
#define BOARD_H

#include "n32g031.h"

// Motor bridge. High side: logic high turns the MOSFET on.
// Low side: logic LOW turns the MOSFET on (inverted gate driver input).
// Everything off = high-side pins low, low-side pins high.
#define BRIDGE_HIGH_PORT GPIOA
#define BRIDGE_HIGH_PINS (GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10)     // yellow, blue, green
#define BRIDGE_LOW_PORT GPIOB
#define BRIDGE_LOW_PINS (GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15)    // yellow, blue, green

// Hall sensors
#define HALL_A_PORT GPIOC
#define HALL_A_PIN GPIO_PIN_14
#define HALL_B_PORT GPIOB
#define HALL_B_PIN GPIO_PIN_11
#define HALL_C_PORT GPIOA
#define HALL_C_PIN GPIO_PIN_1

// Power latch: high keeps the board on after the button is released
#define HOLD_PORT GPIOB
#define HOLD_PIN GPIO_PIN_2

// LED pins of the sibling Gen2.3.2 layout. The XDL-V1.6 has no LEDs fitted;
// these pins end at the unused light connectors.
#define LED_GREEN_PORT GPIOB
#define LED_GREEN_PIN GPIO_PIN_3
#define LED_RED_PORT GPIOB
#define LED_RED_PIN GPIO_PIN_4
#define LED_LOWER_PORT GPIOB
#define LED_LOWER_PIN GPIO_PIN_5
#define LED_ORANGE_PORT GPIOA
#define LED_ORANGE_PIN GPIO_PIN_15
#define LED_UPPER_PORT GPIOF
#define LED_UPPER_PIN GPIO_PIN_1
#define BUZZER_PORT GPIOF
#define BUZZER_PIN GPIO_PIN_0

// Serial port on the board-to-board connector: PA2 = TX, PA3 = RX (USART1)
#define UART_PORT GPIOA
#define UART_TX_PIN GPIO_PIN_2
#define UART_RX_PIN GPIO_PIN_3

// Analog inputs (ADC channel = pin number on port A; PB0 = 8, PB1 = 9)
#define ADC_CH_VBATT ADC_CH_4_PA4
// Sibling layout. On this board PA6 does not follow the motor current: there is
// no shunt, and main_cortador.c reads the low-side MOSFET drop on PB0 / PB1.
#define ADC_CH_CURRENT ADC_CH_6_PA6
#define ADC_CH_BUTTON ADC_CH_5_PA5

#endif
