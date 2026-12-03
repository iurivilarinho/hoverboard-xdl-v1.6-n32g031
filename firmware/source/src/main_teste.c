// Stage 1 firmware for the XDL-V1.6 board: safe pin check.
//
// The motor bridge is held off the whole time (the PWM timer is never started).
// The firmware only reads the Hall sensors, the analog inputs and the port
// inputs, and publishes them in a status block at the start of RAM, where the
// ST-Link can read them. It also sends the same values as text on the serial
// port (PA2, 19200 baud) and blinks the green LED.
#include "board.h"

#define STATUS_MAGIC 0x58444C31u   // "XDL1"

typedef struct {
    uint32_t magic;
    uint32_t loops;
    uint32_t clockHz;
    uint16_t portA;        // input levels of each port
    uint16_t portB;
    uint16_t portC;
    uint16_t portF;
    uint16_t adc[10];      // raw 12-bit readings of channels 0..9
    uint8_t hall;          // bit0 = A, bit1 = B, bit2 = C
    uint8_t bridgeOff;     // 1 while the bridge pins are in the off state
    uint16_t reserved;
} Status;

__attribute__((section(".status"), used))
volatile Status status = { STATUS_MAGIC, 0, 0, 0, 0, 0, 0, {0}, 0, 0, 0 };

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

static void uart_send(const char *text) {
    while (*text) {
        while (USART_GetFlagStatus(USART1, USART_FLAG_TXDE) == RESET) {}
        USART_SendData(USART1, (uint8_t)*text++);
    }
}

static void uart_number(uint32_t value) {
    char buffer[11];
    int index = 10;
    buffer[index] = 0;
    do {
        buffer[--index] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    uart_send(&buffer[index]);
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

    // Serial port, transmit and receive.
    pins(UART_PORT, UART_TX_PIN | UART_RX_PIN, GPIO_MODE_AF_PP, GPIO_PULL_UP, GPIO_AF1_USART1);
    USART_InitType uart;
    USART_StructInit(&uart);
    uart.BaudRate = 19200;
    uart.Mode = USART_MODE_RX | USART_MODE_TX;
    USART_Init(USART1, &uart);
    USART_Enable(USART1, ENABLE);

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

    SystemCoreClockUpdate();
    status.clockHz = SystemCoreClock;

    for (;;) {
        status.portA = (uint16_t)GPIOA->PID;
        status.portB = (uint16_t)GPIOB->PID;
        status.portC = (uint16_t)GPIOC->PID;
        status.portF = (uint16_t)GPIOF->PID;
        status.hall = (uint8_t)((GPIO_ReadInputDataBit(HALL_A_PORT, HALL_A_PIN) ? 1 : 0)
                                | (GPIO_ReadInputDataBit(HALL_B_PORT, HALL_B_PIN) ? 2 : 0)
                                | (GPIO_ReadInputDataBit(HALL_C_PORT, HALL_C_PIN) ? 4 : 0));
        for (uint8_t channel = 0; channel < 10; channel++) {
            if (channel == 1 || channel == 2 || channel == 3) continue;   // Hall and serial pins
            status.adc[channel] = adc_read(channel);
        }
        status.bridgeOff = ((BRIDGE_LOW_PORT->POD & BRIDGE_LOW_PINS) == BRIDGE_LOW_PINS
                            && (BRIDGE_HIGH_PORT->POD & BRIDGE_HIGH_PINS) == 0) ? 1 : 0;
        status.loops++;

        if ((status.loops & 7) == 0) {
            GPIO_WriteBit(LED_GREEN_PORT, LED_GREEN_PIN,
                          (Bit_OperateType)!GPIO_ReadOutputDataBit(LED_GREEN_PORT, LED_GREEN_PIN));
            uart_send("H=");
            uart_number(status.hall);
            uart_send(" VB=");
            uart_number(status.adc[4]);
            uart_send(" I=");
            uart_number(status.adc[6]);
            uart_send(" BT=");
            uart_number(status.adc[5]);
            uart_send("\r\n");
        }
        delay(60000);
    }
}
