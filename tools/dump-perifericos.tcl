# Read-only: saves the peripheral registers of the running stock firmware,
# so its configuration (timers, ADC, serial, pins) is kept before any erase.
source [find interface/stlink.cfg]
transport select swd
adapter speed 200
set CHIPNAME chip
set CPUTAPID 0
source [find target/stm32f1x.cfg]
chip.cpu configure -event examine-end {}
chip.cpu configure -event reset-init {}
proc dump {label address count} {
    if {[catch {set value [read_memory $address 32 $count]} message]} {
        echo [format "%s 0x%08X nao leu" $label $address]
        return
    }
    set i 0
    foreach word $value {
        echo [format "%s 0x%08X = %08X" $label [expr {$address + 4 * $i}] $word]
        incr i
    }
}
init
echo "===== DUMP ====="
dump BEEPER 0x40000000 8
dump TIM3   0x40000400 24
dump TIM6   0x40001000 24
dump OPAMP  0x40002000 8
dump COMP   0x40002400 12
dump IWDG   0x40003000 4
dump USART2 0x40004400 8
dump LPUART 0x40004800 8
dump I2C1   0x40005400 12
dump I2C2   0x40005800 12
dump PWR    0x40007000 4
dump AFIO   0x40010000 8
dump EXTI   0x40010400 8
dump GPIOA  0x40010800 12
dump GPIOB  0x40010C00 12
dump GPIOC  0x40011000 12
dump GPIOF  0x40011C00 12
dump SPI1   0x40012000 10
dump TIM1   0x40012C00 24
dump TIM8   0x40013400 24
dump USART1 0x40013800 8
dump DMA    0x40020000 32
dump SQRT   0x40020400 4
dump ADC    0x40020800 40
dump RCC    0x40021000 13
dump FLASH  0x40022000 10
dump HDIV   0x40028000 6
dump NVIC_ISER 0xE000E100 1
dump NVIC_IPR  0xE000E400 8
dump SYSTICK   0xE000E010 4
dump RAM    0x20000000 2048
echo "===== FIM ====="
shutdown
