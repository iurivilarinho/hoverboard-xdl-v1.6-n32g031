# Read-only identification of an unknown hoverboard MCU over SWD.
# Nothing is written, erased, unlocked or reset.
#
# Prints the debug port id, the ARM core id and the vendor id registers used by
# the chips commonly found on these boards (GD32E230, GD32F130, GD32F103,
# STM32F0/F1, MM32SPIN05, AT32F4xx). A register that does not exist on the chip
# reads as an error, which is expected and is part of the answer.

source [find interface/stlink.cfg]
transport select swd
adapter speed 200

set CHIPNAME chip
set CPUTAPID 0
source [find target/stm32f1x.cfg]

# Do not touch the chip beyond attaching: no reset, no halt, no flash probe.
chip.cpu configure -event examine-end {}
chip.cpu configure -event reset-init {}

proc show {label address} {
    if {[catch {set value [read_memory $address 32 1]} message]} {
        echo [format "%-34s 0x%08X  nao leu" $label $address]
    } else {
        echo [format "%-34s 0x%08X  = 0x%08X" $label $address [lindex $value 0]]
    }
}

init
echo ""
echo "===== IDENTIFICACAO (copie daqui ate o fim) ====="
catch {echo "DPIDR: [chip.dap dpreg 0]"}
show "CPUID do nucleo ARM"              0xE000ED00
show "ID tipo F0 (GD32F1x0, STM32F0)"   0x40015800
show "ID tipo F1 (GD32F10x, AT32)"      0xE0042000
show "ID MM32"                          0x40013400
show "Tamanho da flash tipo F0"         0x1FFFF7CC
show "Tamanho da flash tipo F1"         0x1FFFF7E0
show "Bytes de opcao (trava)"           0x1FFFF800
show "Inicio da flash"                  0x08000000
echo "===== FIM ====="
shutdown
