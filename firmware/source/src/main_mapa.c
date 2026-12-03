// Stage 1b firmware for the XDL-V1.6 board: motor map, taken while the wheel
// is turned by hand.
//
// The high-side MOSFETs are never switched on, so no current can be driven
// through the motor. The firmware cycles through four steps of about 2 s each:
//   step 0: bridge fully off
//   step 1..3: only the low-side MOSFET of leg 0, 1 or 2 on (yellow, blue, green)
// In every step it averages the three phase-voltage inputs for each Hall state
// and counts the Hall transitions. From that the commutation table and the
// phase-sense wiring are worked out on the PC. Results sit at the start of RAM.
#include "board.h"

#define STATUS_MAGIC 0x58444C32u   // "XDL2"
#define STEP_LOOPS 12000u

typedef struct {
    uint32_t magic;
    uint32_t loops;
    uint32_t step;                  // current step, 0..3
    uint32_t count[4][8];           // samples per step and Hall state
    uint32_t sum[4][8][3];          // sum of ADC channel 0, 8, 9 per step and Hall state
    uint16_t transition[8][8];      // Hall state changes, [from][to]
} Status;

__attribute__((section(".status"), used))
volatile Status status = { STATUS_MAGIC };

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

int main(void) {
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_AFIO | RCC_APB2_PERIPH_GPIOA | RCC_APB2_PERIPH_GPIOB
                            | RCC_APB2_PERIPH_GPIOC | RCC_APB2_PERIPH_GPIOF | RCC_APB2_PERIPH_USART1, ENABLE);
    RCC_EnableAHBPeriphClk(RCC_AHB_PERIPH_ADC, ENABLE);

    // Power latch on, so the board stays on once started with the button.
    GPIO_SetBits(HOLD_PORT, HOLD_PIN);
    pins(HOLD_PORT, HOLD_PIN, GPIO_MODE_OUTPUT_PP, GPIO_NO_PULL, 0);

    GPIO_ResetBits(BUZZER_PORT, BUZZER_PIN);
    pins(BUZZER_PORT, BUZZER_PIN, GPIO_MODE_OUTPUT_PP, GPIO_NO_PULL, 0);
    pins(LED_GREEN_PORT, LED_GREEN_PIN | LED_RED_PIN | LED_LOWER_PIN, GPIO_MODE_OUTPUT_PP, GPIO_NO_PULL, 0);

    pins(HALL_A_PORT, HALL_A_PIN, GPIO_MODE_INPUT, GPIO_NO_PULL, 0);
    pins(HALL_B_PORT, HALL_B_PIN, GPIO_MODE_INPUT, GPIO_NO_PULL, 0);
    pins(HALL_C_PORT, HALL_C_PIN, GPIO_MODE_INPUT, GPIO_NO_PULL, 0);

    // Analog inputs, as the stock firmware had them.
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

    static const uint16_t lowPin[3] = { GPIO_PIN_13, GPIO_PIN_14, GPIO_PIN_15 };
    static const uint8_t channel[3] = { 0, 8, 9 };
    uint8_t lastHall = 0xFF;

    for (;;) {
        uint32_t step = (status.loops / STEP_LOOPS) & 3;
        if (step != status.step) {
            // Everything off first, then at most one low-side MOSFET on (pin low = on).
            GPIO_SetBits(BRIDGE_LOW_PORT, BRIDGE_LOW_PINS);
            delay(200);
            if (step) GPIO_ResetBits(BRIDGE_LOW_PORT, lowPin[step - 1]);
            status.step = step;
            delay(2000);
        }

        uint8_t before = (uint8_t)((GPIO_ReadInputDataBit(HALL_A_PORT, HALL_A_PIN) ? 1 : 0)
                                   | (GPIO_ReadInputDataBit(HALL_B_PORT, HALL_B_PIN) ? 2 : 0)
                                   | (GPIO_ReadInputDataBit(HALL_C_PORT, HALL_C_PIN) ? 4 : 0));
        uint16_t sample[3];
        for (uint8_t i = 0; i < 3; i++) sample[i] = adc_read(channel[i]);
        uint8_t after = (uint8_t)((GPIO_ReadInputDataBit(HALL_A_PORT, HALL_A_PIN) ? 1 : 0)
                                  | (GPIO_ReadInputDataBit(HALL_B_PORT, HALL_B_PIN) ? 2 : 0)
                                  | (GPIO_ReadInputDataBit(HALL_C_PORT, HALL_C_PIN) ? 4 : 0));

        if (lastHall != 0xFF && before != lastHall && status.transition[lastHall][before] < 0xFFFF) {
            status.transition[lastHall][before]++;
        }
        lastHall = before;
        if (before == after) {
            status.count[step][before]++;
            for (uint8_t i = 0; i < 3; i++) status.sum[step][before][i] += sample[i];
        }
        status.loops++;
    }
}
