// Stage 2 firmware for the XDL-V1.6 board: first motor run, commanded over SWD.
//
// After reset the bridge is off and stays off. The motor only runs when the
// debugger writes a command into the status block (key, duty, direction,
// time). The run stops by itself when the time is over, when the Hall sensors
// give an invalid reading or when the current input moves too far from rest.
//
// Drive scheme: six steps from the Hall sensors. The high side of one leg gets
// PWM from TIM1 (16 kHz), the low side of another leg is held on, the third
// leg floats. The low side is never switched by PWM.
//
// Commutation table measured on 2026-12-02 by turning the wheel by hand
// (docs/referencias/leitura-2026-12-02-mapa-giro-esquerda.txt).
#include "board.h"

#define STATUS_MAGIC 0x58444C33u   // "XDL3"
#define COMMAND_KEY 0xC0DE0001u
#define PWM_PERIOD 3000u           // 48 MHz / 3000 = 16 kHz
#define MAX_DUTY_PERMILLE 150u
#define MAX_RUN_MS 6000u
#define CURRENT_LIMIT 60           // filtered ADC counts away from rest

enum { FAULT_NONE = 0, FAULT_HALL = 1, FAULT_CURRENT = 2 };

typedef struct {
    uint32_t magic;          // 0x00
    uint32_t loops;          // 0x04
    uint32_t hall;           // 0x08
    uint32_t fault;          // 0x0C
    uint32_t duty;           // 0x10 timer counts being applied
    uint32_t currentRest;    // 0x14 current input with the bridge off
    int32_t currentNow;      // 0x18 filtered, relative to rest
    int32_t currentMin;      // 0x1C raw extremes during the last run, relative to rest
    int32_t currentMax;      // 0x20
    uint32_t battery;        // 0x24 raw
    uint32_t steps;          // 0x28 Hall changes during the last run
    uint32_t ticksLeft;      // 0x2C PWM periods until the run stops
    uint32_t commandKey;     // 0x30 written by the debugger
    uint32_t commandDuty;    // 0x34 per mille
    uint32_t commandReverse; // 0x38 0 = direction measured by hand, 1 = the other
    uint32_t commandMs;      // 0x3C
} Status;

__attribute__((section(".status"), used))
volatile Status status = { STATUS_MAGIC };

// Leg 0 = yellow (PA8 / PB13), 1 = blue (PA9 / PB14), 2 = green (PA10 / PB15).
// For each Hall reading: leg that gets PWM on the high side, leg with the low side on.
static const int8_t tableHigh[8] = { -1, 2, 0, 2, 1, 1, 0, -1 };
static const int8_t tableLow[8] = { -1, 0, 1, 1, 2, 0, 2, -1 };
static const uint16_t lowPin[3] = { GPIO_PIN_13, GPIO_PIN_14, GPIO_PIN_15 };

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

static void bridge_off(void) {
    TIM1->CCDAT1 = 0;
    TIM1->CCDAT2 = 0;
    TIM1->CCDAT3 = 0;
    GPIO_SetBits(BRIDGE_LOW_PORT, BRIDGE_LOW_PINS);
}

static void bridge_step(int8_t high, int8_t low, uint16_t duty) {
    // Everything that must be off goes off first; the new pair comes on after a pause.
    if (high != 0) TIM1->CCDAT1 = 0;
    if (high != 1) TIM1->CCDAT2 = 0;
    if (high != 2) TIM1->CCDAT3 = 0;
    GPIO_SetBits(BRIDGE_LOW_PORT, BRIDGE_LOW_PINS & (uint16_t)~lowPin[low]);
    delay(40);
    GPIO_ResetBits(BRIDGE_LOW_PORT, lowPin[low]);
    if (high == 0) TIM1->CCDAT1 = duty;
    if (high == 1) TIM1->CCDAT2 = duty;
    if (high == 2) TIM1->CCDAT3 = duty;
}

int main(void) {
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_AFIO | RCC_APB2_PERIPH_GPIOA | RCC_APB2_PERIPH_GPIOB
                            | RCC_APB2_PERIPH_GPIOC | RCC_APB2_PERIPH_GPIOF | RCC_APB2_PERIPH_TIM1, ENABLE);
    RCC_EnableAHBPeriphClk(RCC_AHB_PERIPH_ADC, ENABLE);

    GPIO_SetBits(HOLD_PORT, HOLD_PIN);
    pins(HOLD_PORT, HOLD_PIN, GPIO_MODE_OUTPUT_PP, GPIO_NO_PULL, 0);
    GPIO_ResetBits(BUZZER_PORT, BUZZER_PIN);
    pins(BUZZER_PORT, BUZZER_PIN, GPIO_MODE_OUTPUT_PP, GPIO_NO_PULL, 0);

    pins(HALL_A_PORT, HALL_A_PIN, GPIO_MODE_INPUT, GPIO_NO_PULL, 0);
    pins(HALL_B_PORT, HALL_B_PIN, GPIO_MODE_INPUT, GPIO_NO_PULL, 0);
    pins(HALL_C_PORT, HALL_C_PIN, GPIO_MODE_INPUT, GPIO_NO_PULL, 0);
    pins(GPIOA, GPIO_PIN_4 | GPIO_PIN_6, GPIO_MODE_ANALOG, GPIO_NO_PULL, 0);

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


    // PWM timer: three high-side channels, all at zero duty.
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
    channel.OutputNState = TIM_OUTPUT_NSTATE_DISABLE;
    channel.Pulse = 0;
    channel.OcPolarity = TIM_OC_POLARITY_HIGH;
    channel.OcIdleState = TIM_OC_IDLE_STATE_RESET;
    TIM_InitOc1(TIM1, &channel);
    TIM_InitOc2(TIM1, &channel);
    TIM_InitOc3(TIM1, &channel);
    TIM_Enable(TIM1, ENABLE);
    TIM_EnableCtrlPwmOutputs(TIM1, ENABLE);
    // Only now the high-side pins are handed to the timer (they come out low).
    pins(BRIDGE_HIGH_PORT, BRIDGE_HIGH_PINS, GPIO_MODE_AF_PP, GPIO_NO_PULL, GPIO_AF2_TIM1);

    uint32_t rest = 0;
    for (uint8_t i = 0; i < 64; i++) rest += adc_read(ADC_CH_CURRENT);
    status.currentRest = rest / 64;

    int32_t filtered = 0;        // 16 x the deviation
    uint16_t target = 0;
    uint8_t reverse = 0;
    uint8_t lastHall = 0xFF;
    uint8_t running = 0;

    for (;;) {
        uint8_t hall = hall_read();
        int32_t deviation = (int32_t)adc_read(ADC_CH_CURRENT) - (int32_t)status.currentRest;
        filtered += deviation - filtered / 16;
        status.currentNow = filtered / 16;
        status.hall = hall;
        status.loops++;

        if (!running) {
            if ((status.loops & 0xFF) == 0) status.battery = adc_read(ADC_CH_VBATT);
            if (status.commandKey == COMMAND_KEY) {
                status.commandKey = 0;
                uint32_t permille = status.commandDuty > MAX_DUTY_PERMILLE ? MAX_DUTY_PERMILLE : status.commandDuty;
                uint32_t ms = status.commandMs > MAX_RUN_MS ? MAX_RUN_MS : status.commandMs;
                target = (uint16_t)(permille * PWM_PERIOD / 1000);
                reverse = status.commandReverse ? 1 : 0;
                status.ticksLeft = ms * 16;
                status.fault = FAULT_NONE;
                status.steps = 0;
                status.currentMin = 0;
                status.currentMax = 0;
                status.duty = 0;
                filtered = 0;
                lastHall = 0xFF;
                running = 1;
                // Charges the high-side drivers: all low sides on for a moment.
                GPIO_ResetBits(BRIDGE_LOW_PORT, BRIDGE_LOW_PINS);
                delay(20000);
                GPIO_SetBits(BRIDGE_LOW_PORT, BRIDGE_LOW_PINS);
                delay(200);
                TIM_ClearFlag(TIM1, TIM_FLAG_UPDATE);
            }
            continue;
        }

        if (deviation < status.currentMin) status.currentMin = deviation;
        if (deviation > status.currentMax) status.currentMax = deviation;

        uint32_t fault = FAULT_NONE;
        if (hall == 0 || hall == 7) fault = FAULT_HALL;
        if (filtered / 16 > CURRENT_LIMIT || filtered / 16 < -CURRENT_LIMIT) fault = FAULT_CURRENT;

        if (TIM_GetFlagStatus(TIM1, TIM_FLAG_UPDATE) != RESET) {
            TIM_ClearFlag(TIM1, TIM_FLAG_UPDATE);
            if (status.ticksLeft) status.ticksLeft--;
            // Soft start: one count every 16 periods.
            if (status.duty < target && (status.ticksLeft & 15) == 0) {
                status.duty++;
                if (lastHall != 0xFF) {
                    int8_t high = reverse ? tableLow[lastHall] : tableHigh[lastHall];
                    if (high == 0) TIM1->CCDAT1 = (uint16_t)status.duty;
                    if (high == 1) TIM1->CCDAT2 = (uint16_t)status.duty;
                    if (high == 2) TIM1->CCDAT3 = (uint16_t)status.duty;
                }
            }
        }

        if (fault != FAULT_NONE || status.ticksLeft == 0) {
            bridge_off();
            status.fault = fault;
            status.duty = 0;
            running = 0;
            continue;
        }

        if (hall != lastHall) {
            if (lastHall != 0xFF) status.steps++;
            int8_t high = reverse ? tableLow[hall] : tableHigh[hall];
            int8_t low = reverse ? tableHigh[hall] : tableLow[hall];
            bridge_step(high, low, (uint16_t)status.duty);
            lastHall = hall;
        }
    }
}
