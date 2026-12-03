// Reset code and vector table for the N32G031 (Cortex-M0), GCC.
#include <stdint.h>

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
extern int main(void);
extern void SystemInit(void);
extern void bridge_all_off_early(void);

// Any fault or unexpected interrupt: switch the bridge off and stay here.
void Default_Handler(void) {
    bridge_all_off_early();
    for (;;) {}
}

void Reset_Handler(void) {
    // First thing after reset: make sure no MOSFET can conduct.
    bridge_all_off_early();

    uint32_t *source = &_sidata;
    for (uint32_t *target = &_sdata; target < &_edata;) *target++ = *source++;
    for (uint32_t *target = &_sbss; target < &_ebss;) *target++ = 0;

    SystemInit();
    main();
    for (;;) {}
}

void NMI_Handler(void) __attribute__((weak, alias("Default_Handler")));
void HardFault_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SVC_Handler(void) __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SysTick_Handler(void) __attribute__((weak, alias("Default_Handler")));
void TIM1_BRK_UP_TRG_COM_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));
void USART1_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));

__attribute__((section(".isr_vector"), used))
void (*const vector_table[])(void) = {
    (void (*)(void))(&_estack),
    Reset_Handler,
    NMI_Handler,
    HardFault_Handler,
    0, 0, 0, 0, 0, 0, 0,
    SVC_Handler,
    0, 0,
    PendSV_Handler,
    SysTick_Handler,
    // External interrupts 0..31, in the order of IRQn_Type in n32g031.h
    Default_Handler,                   // 0  WWDG
    Default_Handler,                   // 1  PVD
    Default_Handler,                   // 2  RTC
    Default_Handler,                   // 3  MMU
    Default_Handler,                   // 4  FLASH
    Default_Handler,                   // 5  RCC
    Default_Handler,                   // 6  EXTI0_1
    Default_Handler,                   // 7  EXTI2_3
    Default_Handler,                   // 8  EXTI4_15
    Default_Handler,                   // 9
    Default_Handler,                   // 10
    Default_Handler,                   // 11
    Default_Handler,                   // 12
    Default_Handler,                   // 13
    Default_Handler,                   // 14
    Default_Handler,                   // 15
    Default_Handler,                   // 16
    Default_Handler,                   // 17
    Default_Handler,                   // 18
    Default_Handler,                   // 19
    Default_Handler,                   // 20
    Default_Handler,                   // 21
    Default_Handler,                   // 22
    Default_Handler,                   // 23
    Default_Handler,                   // 24
    Default_Handler,                   // 25
    Default_Handler,                   // 26
    Default_Handler,                   // 27
    Default_Handler,                   // 28
    Default_Handler,                   // 29
    Default_Handler,                   // 30
    Default_Handler,                   // 31
};
