// Firmware of the XDL-V1.6 board for the mower: one wheel, commanded by serial.
//
// Serial port on PA2 (TX) / PA3 (RX), 4800 baud, same frames as the rear
// boards (RoboDurden Gen2.x "RemoteUart"):
//   command  : '/' speed(int16) steer(int16) stateMaster stateSlave crc16
//   feedback : 0xABCD speedL speedR volt ampL ampR odomL(int32) odomR(int32) crc16
// The Arduino transmit wire goes to both front boards. Each board drives its
// own wheel: speed + steer on the left wheel, speed - steer on the right one.
//
// The command wire may be plugged into either of the two serial pins of the
// connector: after reset both are inputs, and the one that shows traffic
// becomes the receive line. On PA3 the port runs normally and PA2 sends the
// feedback. On PA2 the port runs in single-wire mode and nothing is sent.
//
// The wheel stops when no valid command arrives for COMMAND_TIMEOUT_MS, when
// the Hall sensors give an invalid reading or when the current input moves too
// far from rest. The debugger can also run the motor for a limited time
// (command words in the status block), for bench tests without the Arduino.
//
// Drive scheme: sine-shaped voltage on the three legs. The Hall sensors give
// the 60-degree sector and the time of the previous sector fills in the angle
// inside it. While the wheel is too slow for that (start, stall), the angle
// stays at the middle of the sector. High and low side of each leg are
// switched by TIM1 as a complementary pair with dead time.
#include "board.h"
#include "cos_table.h"

#define WHEEL_LEFT 1               // 1 = left wheel board, 0 = right wheel board

#define STATUS_MAGIC 0x58444C34u   // "XDL4"
#define COMMAND_KEY 0xC0DE0001u
#define PWM_PERIOD 3000u           // 48 MHz / 3000 = 16 kHz
// Top duty. Kept below full power until the current limiter is proven on the bench.
#define MAX_DUTY_PERMILLE 600
#define MAX_RUN_MS 12000u
// Current is read as the voltage drop over the low-side MOSFET of the leg that
// is held on (this board has no shunt resistor). Counts above the reading at
// zero current; about 4.3 counts per ampere with the 6.8 mOhm of the PAS70N068
// and the 2:1 divider seen on the phase inputs. Not checked against a meter.
#define CURRENT_SOFT 65            // about 15 A: the drive is pulled back
#define CURRENT_TRIP 200           // about 45 A: the wheel is switched off
#define ADC_CH_PHASE_BLUE 8        // PB0
#define ADC_CH_PHASE_GREEN 9       // PB1
#define COMMAND_TIMEOUT_MS 300u
#define COMMAND_DEADBAND 50        // same stand-still threshold as the rear boards
#define RAMP_PERIODS 16            // PWM periods per count of duty change
#define FEEDBACK_ENABLED 0     // 1 = this board answers on PA2 (only one board on the cable may)
#define FEEDBACK_MS 100u
#define DEAD_TIME 60               // timer counts (1.25 us), same as the sibling board
#define SECTOR_MAX_US 40000u       // slower than this per sector: no angle fill-in

enum { FAULT_NONE = 0, FAULT_HALL = 1, FAULT_CURRENT = 2 };

typedef struct {
    uint32_t magic;          // 0x00
    uint32_t loops;          // 0x04
    uint32_t hall;           // 0x08
    uint32_t fault;          // 0x0C
    int32_t drive;           // 0x10 timer counts being applied, signed
    uint32_t currentRest;    // 0x14 zero-current reading: blue in the low half, green in the high half
    int32_t currentNow;      // 0x18 filtered, relative to rest
    int32_t currentMin;      // 0x1C raw extremes since the last start
    int32_t currentMax;      // 0x20
    uint32_t battery;        // 0x24 raw
    int32_t odometer;        // 0x28 Hall steps, signed
    uint32_t ticksLeft;      // 0x2C debugger run: PWM periods left
    uint32_t commandKey;     // 0x30 written by the debugger
    uint32_t commandDuty;    // 0x34 per mille
    uint32_t commandReverse; // 0x38
    uint32_t commandMs;      // 0x3C
    uint32_t framesGood;     // 0x40 serial frames accepted
    uint32_t framesBad;      // 0x44 serial frames with a wrong checksum
    int32_t serialSpeed;     // 0x48 last speed and steer received
    int32_t serialSteer;     // 0x4C
    uint32_t sectorUs;       // 0x50 duration of the last Hall sector
    uint32_t smooth;         // 0x54 1 while the angle is being filled in
    uint16_t scan[10];       // 0x58 filtered raw reading of every analog channel (diagnostics)
    uint16_t scanRest[10];   // 0x6C the same, frozen while the bridge is off
    uint16_t rawMin[10];     // 0x80 raw extremes of every channel since the last start
    uint16_t rawMax[10];     // 0x94
    uint32_t limiting;       // 0xA8 1 while the current limiter is holding the drive back
    int32_t peakCurrent;     // 0xAC highest filtered current since the last start
    uint32_t limitedTicks;   // 0xB0 ramp steps taken back by the limiter since the last start
    int32_t peakDrive;       // 0xB4 highest drive reached since the last start
    uint32_t lowBattery;     // 0xB8 lowest battery reading since the last start
    uint32_t serialMode;     // 0xBC 0 = waiting for traffic, 1 = command on PA3, 2 = command on PA2
} Status;

__attribute__((section(".status"), used))
volatile Status status = { STATUS_MAGIC };

typedef struct __attribute__((packed)) {
    uint8_t start;
    int16_t speed;
    int16_t steer;
    uint8_t stateMaster;
    uint8_t stateSlave;
    uint16_t checksum;
} SerialCommand;

typedef struct __attribute__((packed)) {
    uint16_t start;
    int16_t speedLeft;       // 100 * km/h
    int16_t speedRight;
    uint16_t volt;           // 100 * V
    int16_t ampLeft;
    int16_t ampRight;
    int32_t odomLeft;
    int32_t odomRight;
    uint16_t checksum;
} SerialFeedback;

static uint16_t crc16(const uint8_t *data, uint32_t count) {
    uint16_t crc = 0;
    while (count--) {
        crc ^= (uint16_t)(*data++) << 8;
        for (uint8_t i = 0; i < 8; i++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

// Called from the reset handler before anything else, so it only uses registers.
void bridge_all_off_early(void) {
    RCC->APB2PCLKEN |= RCC_APB2_PERIPH_GPIOA | RCC_APB2_PERIPH_GPIOB;
    BRIDGE_LOW_PORT->PBSC = BRIDGE_LOW_PINS;     // low side inputs high = off
    BRIDGE_HIGH_PORT->PBC = BRIDGE_HIGH_PINS;    // high side inputs low = off
    // Mode field is 2 bits per pin: 01 = push-pull output.
    BRIDGE_LOW_PORT->POTYPE &= ~BRIDGE_LOW_PINS;
    BRIDGE_HIGH_PORT->POTYPE &= ~BRIDGE_HIGH_PINS;
    BRIDGE_LOW_PORT->PMODE = (BRIDGE_LOW_PORT->PMODE & ~((3u << 26) | (3u << 28) | (3u << 30)))
                             | (1u << 26) | (1u << 28) | (1u << 30);
    BRIDGE_HIGH_PORT->PMODE = (BRIDGE_HIGH_PORT->PMODE & ~((3u << 16) | (3u << 18) | (3u << 20)))
                              | (1u << 16) | (1u << 18) | (1u << 20);
}

static void pins(GPIO_Module *port, uint32_t pinMask, uint32_t mode, uint32_t pull, uint32_t alternate) {
    GPIO_InitType init;
    GPIO_InitStruct(&init);
    init.Pin = pinMask;
    init.GPIO_Mode = mode;
    init.GPIO_Pull = pull;
    init.GPIO_Alternate = alternate;
    GPIO_InitPeripheral(port, &init);
}

static void delay(volatile uint32_t count) {
    while (count--) {}
}

static uint16_t adc_read(uint8_t channel) {
    ADC_ConfigRegularChannel(ADC, channel, 1, ADC_SAMP_TIME_56CYCLES5);
    ADC_EnableSoftwareStartConv(ADC, ENABLE);
    uint32_t guard = 200000;
    while (ADC_GetFlagStatus(ADC, ADC_FLAG_ENDC_ANY) == RESET && --guard) {}
    ADC_ClearFlag(ADC, ADC_FLAG_ENDC_ANY);
    ADC_ClearFlag(ADC, ADC_FLAG_STR);
    return ADC_GetDat(ADC);
}


static uint8_t hall_read(void) {
    return (uint8_t)((GPIO_ReadInputDataBit(HALL_A_PORT, HALL_A_PIN) ? 1 : 0)
                     | (GPIO_ReadInputDataBit(HALL_B_PORT, HALL_B_PIN) ? 2 : 0)
                     | (GPIO_ReadInputDataBit(HALL_C_PORT, HALL_C_PIN) ? 4 : 0));
}

// Leg 0 = yellow (PA8 / PB13), 1 = blue (PA9 / PB14), 2 = green (PA10 / PB15).
// Pin mode field: 01 = plain output, 10 = timer.
#define HIGH_MODE_MASK (0x3Fu << 16)
#define LOW_MODE_MASK (0x3Fu << 26)

// All six MOSFETs off: the pins go back to plain outputs at their off level.
static void bridge_float(void) {
    GPIO_SetBits(BRIDGE_LOW_PORT, BRIDGE_LOW_PINS);
    GPIO_ResetBits(BRIDGE_HIGH_PORT, BRIDGE_HIGH_PINS);
    BRIDGE_LOW_PORT->PMODE = (BRIDGE_LOW_PORT->PMODE & ~LOW_MODE_MASK) | (0x15u << 26);
    BRIDGE_HIGH_PORT->PMODE = (BRIDGE_HIGH_PORT->PMODE & ~HIGH_MODE_MASK) | (0x15u << 16);
    TIM1->CCDAT1 = 0;
    TIM1->CCDAT2 = 0;
    TIM1->CCDAT3 = 0;
}

// Pins handed to the timer with zero duty: the three low sides are on, which
// also charges the high-side drivers.
static void bridge_timer(void) {
    TIM1->CCDAT1 = 0;
    TIM1->CCDAT2 = 0;
    TIM1->CCDAT3 = 0;
    BRIDGE_LOW_PORT->PMODE = (BRIDGE_LOW_PORT->PMODE & ~LOW_MODE_MASK) | (0x2Au << 26);
    BRIDGE_HIGH_PORT->PMODE = (BRIDGE_HIGH_PORT->PMODE & ~HIGH_MODE_MASK) | (0x2Au << 16);
}

// Position of a Hall reading in the turn measured by hand (1, 3, 2, 6, 4, 5).
static const int8_t hallOrder[8] = { -1, 0, 2, 1, 4, 5, 3, -1 };

int main(void) {
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_AFIO | RCC_APB2_PERIPH_GPIOA | RCC_APB2_PERIPH_GPIOB
                            | RCC_APB2_PERIPH_GPIOC | RCC_APB2_PERIPH_GPIOF | RCC_APB2_PERIPH_TIM1
                            | RCC_APB2_PERIPH_USART1, ENABLE);
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_TIM3, ENABLE);
    RCC_EnableAHBPeriphClk(RCC_AHB_PERIPH_ADC, ENABLE);

    GPIO_SetBits(HOLD_PORT, HOLD_PIN);
    pins(HOLD_PORT, HOLD_PIN, GPIO_MODE_OUTPUT_PP, GPIO_NO_PULL, 0);
    GPIO_ResetBits(BUZZER_PORT, BUZZER_PIN);
    pins(BUZZER_PORT, BUZZER_PIN, GPIO_MODE_OUTPUT_PP, GPIO_NO_PULL, 0);

    pins(HALL_A_PORT, HALL_A_PIN, GPIO_MODE_INPUT, GPIO_NO_PULL, 0);
    pins(HALL_B_PORT, HALL_B_PIN, GPIO_MODE_INPUT, GPIO_NO_PULL, 0);
    pins(HALL_C_PORT, HALL_C_PIN, GPIO_MODE_INPUT, GPIO_NO_PULL, 0);
    pins(GPIOA, GPIO_PIN_0 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7, GPIO_MODE_ANALOG, GPIO_NO_PULL, 0);
    pins(GPIOB, GPIO_PIN_0 | GPIO_PIN_1, GPIO_MODE_ANALOG, GPIO_NO_PULL, 0);

    // ADC: one conversion at a time, started by software.
    RCC_ConfigAdc1mClk(RCC_ADC1MCLK_SRC_HSI, RCC_ADC1MCLK_DIV8);
    ADC_ConfigClk(ADC_CTRL3_CKMOD_AHB, RCC_ADCHCLK_DIV16);
    ADC_InitType adc;
    ADC_InitStruct(&adc);
    adc.MultiChEn = DISABLE;
    adc.ContinueConvEn = DISABLE;
    adc.ExtTrigSelect = ADC_EXT_TRIGCONV_NONE;
    adc.DatAlign = ADC_DAT_ALIGN_R;
    adc.ChsNumber = 1;
    ADC_Init(ADC, &adc);
    ADC_Enable(ADC, ENABLE);
    uint32_t guard = 2000000;
    while (ADC_GetFlagStatusNew(ADC, ADC_FLAG_RDY) == RESET && --guard) {}
    guard = 2000000;
    while (ADC_GetFlagStatusNew(ADC, ADC_FLAG_PD_RDY) && --guard) {}


    // PWM timer: three complementary pairs, all at zero duty. The pins stay as
    // plain outputs (bridge off) until the wheel is commanded.
    TIM_TimeBaseInitType base;
    TIM_InitTimBaseStruct(&base);
    base.Prescaler = 0;
    base.CntMode = TIM_CNT_MODE_UP;
    base.Period = PWM_PERIOD - 1;
    base.ClkDiv = TIM_CLK_DIV1;
    base.RepetCnt = 0;
    TIM_InitTimeBase(TIM1, &base);
    OCInitType channel;
    TIM_InitOcStruct(&channel);
    channel.OcMode = TIM_OCMODE_PWM1;
    channel.OutputState = TIM_OUTPUT_STATE_ENABLE;
    channel.OutputNState = TIM_OUTPUT_NSTATE_ENABLE;
    channel.Pulse = 0;
    channel.OcPolarity = TIM_OC_POLARITY_HIGH;
    channel.OcNPolarity = TIM_OCN_POLARITY_LOW;      // low side: pin low = MOSFET on
    channel.OcIdleState = TIM_OC_IDLE_STATE_RESET;
    TIM_InitOc1(TIM1, &channel);
    TIM_InitOc2(TIM1, &channel);
    TIM_InitOc3(TIM1, &channel);
    TIM1->BKDT = DEAD_TIME;
    TIM_Enable(TIM1, ENABLE);
    TIM_EnableCtrlPwmOutputs(TIM1, ENABLE);
    // Timer function of the bridge pins, checked on this board: PA8..10 are
    // function 2 (channels 1..3), PB13..15 are function 1 (channels 1N..3N).
    GPIOA->AFH = (GPIOA->AFH & ~0x00000FFFu) | 0x00000222u;
    GPIOB->AFH = (GPIOB->AFH & ~0xFFF00000u) | 0x11100000u;

    // Free-running microsecond counter for the Hall timing.
    TIM3->PSC = 47;
    TIM3->AR = 0xFFFF;
    TIM3->EVTGEN = 1;
    TIM3->CTRL1 |= 1;

    // Zero-current reading of the two phase inputs: low sides on, wheel at rest.
    bridge_timer();
    delay(40000);
    uint32_t restBlue = 0;
    uint32_t restGreen = 0;
    for (uint8_t i = 0; i < 64; i++) {
        restBlue += adc_read(ADC_CH_PHASE_BLUE);
        restGreen += adc_read(ADC_CH_PHASE_GREEN);
    }
    bridge_float();
    restBlue /= 64;
    restGreen /= 64;
    status.currentRest = restBlue | (restGreen << 16);


    // Both serial pins start as inputs; the port gets them once the command wire is found.
    pins(UART_PORT, UART_TX_PIN | UART_RX_PIN, GPIO_MODE_INPUT, GPIO_PULL_UP, 0);
    uint32_t lowOnRx = 0;
    uint32_t lowOnTx = 0;
    USART_InitType uart;
    USART_StructInit(&uart);
    uart.BaudRate = 4800;   // slow on purpose: the wire is only pulled up to 3.3 V by this chip
    uart.Mode = USART_MODE_RX | USART_MODE_TX;
    USART_Init(USART1, &uart);

    int32_t filtered = 0;            // 32 x the deviation
    uint8_t measuredLeg = 0xFF;
    uint8_t settle = 0;
    int32_t serialTarget = 0;        // timer counts, signed
    int32_t debugTarget = 0;
    uint32_t serialAge = COMMAND_TIMEOUT_MS * 16;   // PWM periods since the last good frame
    uint32_t periods = 0;
    uint32_t elapsedUs = 0;          // time since the last Hall change
    uint16_t lastCount = 0;
    int8_t motion = 0;               // +1 / -1: direction of the last Hall step
    uint8_t previousHall = 0xFF;     // for the odometer
    uint8_t active = 0;
    uint8_t holdTest = 0;
    uint8_t clampLeg = 0xFF;         // leg whose low side is held on (0xFF: none)

    uint8_t rx[sizeof(SerialCommand)];
    uint8_t rxIndex = 0;
    SerialFeedback feedback;
    uint8_t txIndex = sizeof(SerialFeedback);
    int32_t odometerAtFeedback = 0;
    uint32_t feedbackPeriods = 0;

    for (;;) {
        uint8_t hall = hall_read();
        // Current: only readable while the blue or the green leg is the one held low.
        int32_t deviation = 0;
        uint8_t measured = 0;
        // The first readings after the held leg changes are dropped (switching noise).
        if (clampLeg != measuredLeg) {
            measuredLeg = clampLeg;
            settle = 3;
        }
        if (settle) {
            settle--;
        } else if (clampLeg == 1) {
            deviation = (int32_t)adc_read(ADC_CH_PHASE_BLUE) - (int32_t)restBlue;
            measured = 1;
        } else if (clampLeg == 2) {
            deviation = (int32_t)adc_read(ADC_CH_PHASE_GREEN) - (int32_t)restGreen;
            measured = 1;
        }
        if (measured) filtered += deviation - filtered / 32;
        status.currentNow = filtered / 32;
        int32_t current = filtered / 32 < 0 ? -(filtered / 32) : filtered / 32;
        status.hall = hall;
        status.loops++;
        if ((status.loops & 0x3FF) == 0) status.battery = adc_read(ADC_CH_VBATT);
        if ((status.loops & 7) == 0) {
            static const uint8_t scanChannel[6] = { 0, 5, 6, 7, 8, 9 };
            uint8_t channel = scanChannel[(status.loops >> 3) % 6];
            if (channel == 0) adc_read(channel);   // this input needs a second conversion to settle
            uint32_t value = adc_read(channel);
            status.scan[channel] = (uint16_t)((status.scan[channel] * 15u + value) / 16u);
            if (value < status.rawMin[channel]) status.rawMin[channel] = (uint16_t)value;
            if (value > status.rawMax[channel]) status.rawMax[channel] = (uint16_t)value;
            if (status.drive == 0) status.scanRest[channel] = status.scan[channel];
        }

        uint16_t count = (uint16_t)TIM3->CNT;
        elapsedUs += (uint16_t)(count - lastCount);
        lastCount = count;
        if (elapsedUs > 1000000u) elapsedUs = 1000000u;

        // Odometer and sector timing: one count per Hall step, signed by the direction.
        if (hall != previousHall && hallOrder[hall] >= 0) {
            motion = 0;
            if (previousHall != 0xFF) {
                int8_t move = (int8_t)((hallOrder[hall] - hallOrder[previousHall] + 6) % 6);
                if (move == 1) { status.odometer++; motion = 1; }
                if (move == 5) { status.odometer--; motion = -1; }
            }
            status.sectorUs = elapsedUs;
            elapsedUs = 0;
            previousHall = hall;
        }

        // Looks for the command wire: the pin that goes low now and then is the one.
        if (status.serialMode == 0) {
            if (GPIO_ReadInputDataBit(UART_PORT, UART_RX_PIN) == 0) lowOnRx++;
            if (GPIO_ReadInputDataBit(UART_PORT, UART_TX_PIN) == 0) lowOnTx++;
            if (lowOnRx >= 40 && lowOnRx > 4 * lowOnTx) {
                // Only the receive pin goes to the port: both boards share the cable,
                // so the other wire stays quiet until feedback is wanted.
                pins(UART_PORT, UART_RX_PIN, GPIO_MODE_AF_PP, GPIO_PULL_UP, GPIO_AF1_USART1);
                if (FEEDBACK_ENABLED) pins(UART_PORT, UART_TX_PIN, GPIO_MODE_AF_PP, GPIO_PULL_UP, GPIO_AF1_USART1);
                USART_Enable(USART1, ENABLE);
                status.serialMode = 1;
            } else if (lowOnTx >= 40 && lowOnTx > 4 * lowOnRx) {
                USART_EnableHalfDuplex(USART1, ENABLE);
                pins(UART_PORT, UART_TX_PIN, GPIO_MODE_AF_OD, GPIO_PULL_UP, GPIO_AF1_USART1);
                USART_Enable(USART1, ENABLE);
                status.serialMode = 2;
            } else if (lowOnRx + lowOnTx > 100000) {
                lowOnRx = 0;        // both busy or noise: start counting again
                lowOnTx = 0;
            }
        }

        // Serial receive: one byte per pass is more than enough.
        if (status.serialMode != 0 && (USART1->STS & (USART_FLAG_RXDNE | USART_FLAG_OREF))) {
            uint8_t value = (uint8_t)USART_ReceiveData(USART1);
            if (rxIndex == 0 && value != '/') {
                // waiting for the start of a frame
            } else {
                rx[rxIndex++] = value;
                if (rxIndex == sizeof(SerialCommand)) {
                    rxIndex = 0;
                    SerialCommand command;
                    for (uint8_t i = 0; i < sizeof(command); i++) ((uint8_t *)&command)[i] = rx[i];
                    if (crc16(rx, sizeof(command) - 2) == command.checksum) {
                        int32_t wheel = WHEEL_LEFT ? command.speed + command.steer : command.speed - command.steer;
                        if (wheel > 1000) wheel = 1000;
                        if (wheel < -1000) wheel = -1000;
                        if (wheel < COMMAND_DEADBAND && wheel > -COMMAND_DEADBAND) wheel = 0;
                        serialTarget = wheel * MAX_DUTY_PERMILLE * (int32_t)PWM_PERIOD / 1000000;
                        serialAge = 0;
                        status.framesGood++;
                        status.serialSpeed = command.speed;
                        status.serialSteer = command.steer;
                    } else {
                        status.framesBad++;
                    }
                }
            }
        }

        // Serial transmit: one byte per pass while a feedback frame is pending.
        if (FEEDBACK_ENABLED && status.serialMode == 1 && txIndex < sizeof(SerialFeedback) && (USART1->STS & USART_FLAG_TXDE)) {
            USART_SendData(USART1, ((uint8_t *)&feedback)[txIndex++]);
        }

        // Debugger command.
        if (status.commandKey == COMMAND_KEY) {
            status.commandKey = 0;
            uint32_t permille = status.commandDuty > MAX_DUTY_PERMILLE ? MAX_DUTY_PERMILLE : status.commandDuty;
            uint32_t ms = status.commandMs > MAX_RUN_MS ? MAX_RUN_MS : status.commandMs;
            debugTarget = (int32_t)(permille * PWM_PERIOD / 1000);
            if (status.commandReverse == 1) debugTarget = -debugTarget;
            // 2 = hold test: fixed voltage angle, the wheel locks in one position.
            holdTest = status.commandReverse == 2;
            status.ticksLeft = ms * 16;
            status.fault = FAULT_NONE;
        }

        uint8_t tick = 0;
        if (TIM_GetFlagStatus(TIM1, TIM_FLAG_UPDATE) != RESET) {
            TIM_ClearFlag(TIM1, TIM_FLAG_UPDATE);
            tick = 1;
            periods++;
            if (status.ticksLeft) status.ticksLeft--;
            if (serialAge < COMMAND_TIMEOUT_MS * 16) serialAge++;
            feedbackPeriods++;
        }

        int32_t target = 0;
        if (status.ticksLeft) target = debugTarget;
        else if (serialAge < COMMAND_TIMEOUT_MS * 16) target = serialTarget;

        // A fault stops the wheel until the command goes back to zero.
        if (active) {
            if (measured && deviation < status.currentMin) status.currentMin = deviation;
            if (measured && deviation > status.currentMax) status.currentMax = deviation;
            if (hall == 0 || hall == 7) status.fault = FAULT_HALL;
            if (current > CURRENT_TRIP) status.fault = FAULT_CURRENT;
            if (current > status.peakCurrent) status.peakCurrent = current;
            int32_t driveNow = status.drive < 0 ? -status.drive : status.drive;
            if (driveNow > status.peakDrive) status.peakDrive = driveNow;
            if ((status.loops & 0x3F) == 0) {
                uint32_t battery = adc_read(ADC_CH_VBATT);
                if (battery < status.lowBattery) status.lowBattery = battery;
            }
        }
        if (status.fault != FAULT_NONE) {
            if (target == 0) status.fault = FAULT_NONE;
            target = 0;
            status.drive = 0;
        }

        if (tick && (periods % RAMP_PERIODS) == 0) {
            if (current > CURRENT_SOFT && status.drive != 0) {
                // Current limiter: gives up drive until the current is back under the limit.
                // It backs off four times faster than the ramp climbs, so it does not hunt.
                int32_t step = status.drive > 0 ? status.drive : -status.drive;
                if (step > 4) step = 4;
                status.drive += status.drive > 0 ? -step : step;
                status.limiting = 1;
                status.limitedTicks++;
            } else if (status.drive != target) {
                status.drive += status.drive < target ? 1 : -1;
                if (current < CURRENT_SOFT - 10) status.limiting = 0;
            }
        }

        if (status.drive == 0) {
            if (active) {
                bridge_float();
                active = 0;
            }
            clampLeg = 0xFF;
            filtered = 0;
            status.limiting = 0;
        } else if (hallOrder[hall] >= 0) {
            if (!active) {
                bridge_timer();
                delay(20000);
                status.currentMin = 0;
                status.currentMax = 0;
                filtered = 0;
                for (uint8_t i = 0; i < 10; i++) { status.rawMin[i] = 0xFFFF; status.rawMax[i] = 0; }
                status.peakCurrent = 0;
                status.limitedTicks = 0;
                status.peakDrive = 0;
                status.lowBattery = 0xFFFF;
                active = 1;
            }
            uint8_t reverse = status.drive < 0;
            uint32_t amplitude = (uint32_t)(reverse ? -status.drive : status.drive) * 2 / 3;
            // Position inside the sector, 0..63; the middle when the speed is not known.
            uint32_t inside = 32;
            uint32_t sector = status.sectorUs;
            status.smooth = (motion == (reverse ? -1 : 1) && sector < SECTOR_MAX_US && elapsedUs < 2 * sector) ? 1 : 0;
            if (status.smooth) {
                inside = elapsedUs * 64 / sector;
                if (inside > 63) inside = 63;
            }
            // Voltage angle: a quarter turn ahead of the rotor, in the driving direction.
            uint32_t angle = reverse ? (uint32_t)(64 * hallOrder[hall] + 64 - inside)
                                     : (uint32_t)(192 + 64 * hallOrder[hall] + inside);
            if (holdTest && status.ticksLeft) { angle = 0; status.smooth = 0; }
            int32_t a = cosTable[angle % 384];
            int32_t b = cosTable[(angle + 256) % 384];
            int32_t c = cosTable[(angle + 128) % 384];
            int32_t lowest = a < b ? a : b;
            if (c < lowest) lowest = c;
            // The lowest leg stays on the low side; the other two get PWM.
            TIM1->CCDAT1 = (uint16_t)(amplitude * (uint32_t)(a - lowest) / 1024);
            TIM1->CCDAT2 = (uint16_t)(amplitude * (uint32_t)(b - lowest) / 1024);
            TIM1->CCDAT3 = (uint16_t)(amplitude * (uint32_t)(c - lowest) / 1024);
            clampLeg = a == lowest ? 0 : (b == lowest ? 1 : 2);
        }

        if (feedbackPeriods >= FEEDBACK_MS * 16 && txIndex >= sizeof(SerialFeedback)) {
            feedbackPeriods = 0;
            // 90 Hall steps per turn and 0.52 m per turn assumed (not measured):
            // steps in 100 ms x 20.7 = 100 x km/h.
            int32_t speed = (status.odometer - odometerAtFeedback) * 207 / 10;
            odometerAtFeedback = status.odometer;
            feedback.start = 0xABCD;
            feedback.speedLeft = WHEEL_LEFT ? (int16_t)speed : 0;
            feedback.speedRight = WHEEL_LEFT ? 0 : (int16_t)speed;
            // Divider of the sibling board assumed (0.025 V per count), not checked with a meter.
            feedback.volt = (uint16_t)(status.battery * 5 / 2);
            feedback.ampLeft = 0;
            feedback.ampRight = 0;
            feedback.odomLeft = WHEEL_LEFT ? status.odometer : 0;
            feedback.odomRight = WHEEL_LEFT ? 0 : status.odometer;
            feedback.checksum = crc16((const uint8_t *)&feedback, sizeof(feedback) - 2);
            txIndex = 0;
        }
    }
}
