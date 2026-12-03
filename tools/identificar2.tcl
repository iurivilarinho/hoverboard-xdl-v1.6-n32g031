# Read-only, second pass: registers that tell Cortex-M0 hoverboard chips apart
# (Nations N32G031, MM32SPIN05/MM32F031).
# Nothing is written, erased, unlocked or reset.

source [find interface/stlink.cfg]
transport select swd
adapter speed 200

set CHIPNAME chip
set CPUTAPID 0
source [find target/stm32f1x.cfg]
chip.cpu configure -event examine-end {}
chip.cpu configure -event reset-init {}

proc show {label address {count 1}} {
    if {[catch {set value [read_memory $address 32 $count]} message]} {
        echo [format "%-30s 0x%08X  nao leu" $label $address]
    } else {
        set text ""
        foreach word $value { append text [format " %08X" $word] }
        echo [format "%-30s 0x%08X  =%s" $label $address $text]
    }
}

init
echo ""
echo "===== IDENTIFICACAO 2 ====="
show "N32 DBGMCU_ID (1FFFF508)"  0x1FFFF508 1
show "N32 UID (1FFFF4FC)"        0x1FFFF4FC 3
show "N32 UCID (1FFFF4D0)"       0x1FFFF4D0 4
show "N32 HDIV (0x40028000)"     0x40028000 4
show "N32 SQRT (0x40020400)"     0x40020400 3
show "N32 ADC (0x40020800)"      0x40020800 2
show "N32 OPAMP (0x40002000)"    0x40002000 2
show "RCC (0x40021000)"          0x40021000 13
show "FLASH regs (0x40022000)"   0x40022000 10
show "GPIOA (0x40010800)"        0x40010800 12
show "GPIOB (0x40010C00)"        0x40010C00 12
show "GPIOC (0x40011000)"        0x40011000 12
show "GPIOF (0x40011C00)"        0x40011C00 12
show "AFIO (0x40010000)"         0x40010000 2
show "TIM1 (0x40012C00)"         0x40012C00 20
show "USART1 (0x40013800)"       0x40013800 7
show "USART2 (0x40004400)"       0x40004400 7
show "Bytes de opcao (1FFFF600)" 0x1FFFF600 4
show "MM32 GPIOA (0x48000000)"   0x48000000 1
echo "===== FIM ====="
shutdown
