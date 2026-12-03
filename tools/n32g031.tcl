# OpenOCD helpers for the Nations N32G031 on the XDL-V1.6 board.
# OpenOCD has no flash driver for this chip, so the flash controller is driven
# register by register, following the vendor library (n32g031_flash.c).
#
# Usage: openocd -f tools/n32g031.tcl -c "<command>" -c shutdown
#   n32_info                 read-only: protection state and first flash words
#   n32_unprotect            removes read protection. ERASES THE WHOLE CHIP.
#   n32_program <words.tcl>  mass erase, program, verify, reset and run
#   n32_status               read-only: status block of the test firmware

source [find interface/stlink.cfg]
transport select swd
adapter speed 400

set CHIPNAME chip
set CPUTAPID 0
source [find target/stm32f1x.cfg]
chip.cpu configure -event examine-end {}
chip.cpu configure -event reset-init {}
# The chip is reset through the core (SYSRESETREQ); the board has no reset wire.
reset_config none

set FLASH_KEY   0x40022004
set FLASH_OPTKEY 0x40022008
set FLASH_STS   0x4002200C
set FLASH_CTRL  0x40022010
set FLASH_ADD   0x40022014
set FLASH_OBR   0x4002201C
set OB_USER_RDP 0x1FFFF600

proc rd {address} { return [lindex [read_memory $address 32 1] 0] }

proc n32_wait {} {
    global FLASH_STS
    for {set i 0} {$i < 2000} {incr i} {
        set sts [rd $FLASH_STS]
        if {($sts & 1) == 0} {
            if {$sts & 0x14} { error [format "erro da flash, STS=0x%08X" $sts] }
            return
        }
    }
    error "flash ocupada por tempo demais"
}

proc n32_unlock_flash {} {
    global FLASH_KEY FLASH_CTRL FLASH_STS
    if {[rd $FLASH_CTRL] & 0x80} {
        mww $FLASH_KEY 0x45670123
        mww $FLASH_KEY 0xCDEF89AB
    }
    if {[rd $FLASH_CTRL] & 0x80} { error "nao consegui destravar o controlador da flash" }
    mww $FLASH_STS 0x34
}

proc n32_info {} {
    global FLASH_OBR FLASH_CTRL
    init
    set obr [rd $FLASH_OBR]
    echo [format "OBR = 0x%08X  protecao de leitura nivel 1: %s, nivel 2: %s" $obr \
        [expr {($obr & 2) ? "LIGADA" : "desligada"}] [expr {($obr & 0x80000000) ? "LIGADA" : "desligada"}]]
    echo [format "CTRL = 0x%08X" [rd $FLASH_CTRL]]
    if {[catch {set words [read_memory 0x08000000 32 4]}]} {
        echo "flash: nao leu (protegida)"
    } else {
        echo "flash 0x08000000: $words"
    }
}

proc n32_unprotect {} {
    global FLASH_OPTKEY FLASH_CTRL FLASH_OBR OB_USER_RDP
    init
    halt
    set obr [rd $FLASH_OBR]
    if {$obr & 0x80000000} { error "protecao nivel 2: este chip nao pode ser destravado" }
    n32_unlock_flash
    mww $FLASH_OPTKEY 0x45670123
    mww $FLASH_OPTKEY 0xCDEF89AB
    # erase the option bytes
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] | 0x20}]
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] | 0x40}]
    n32_wait
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] & ~0x20}]
    # program read protection off (0xA5), keeping the user bits at their default
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] | 0x10}]
    mww $OB_USER_RDP 0x003F00A5
    n32_wait
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] & ~0x10}]
    echo [format "bytes de opcao gravados; OBR agora = 0x%08X (so vale depois de religar)" [rd $FLASH_OBR]]
    echo "Tire e recoloque o ST-Link da USB e rode n32_info."
}

proc n32_program {wordsFile} {
    global FLASH_CTRL
    source $wordsFile
    init
    halt
    n32_unlock_flash
    echo "apagando tudo..."
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] | 0x04}]
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] | 0x40}]
    n32_wait
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] & ~0x04}]
    echo "gravando [llength $words] palavras..."
    set address 0x08000000
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] | 0x01}]
    foreach word $words {
        mww $address $word
        n32_wait
        incr address 4
    }
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] & ~0x01}]
    mww $FLASH_CTRL [expr {[rd $FLASH_CTRL] | 0x80}]
    echo "conferindo..."
    set back [read_memory 0x08000000 32 [llength $words]]
    set index 0
    foreach word $words {
        if {[lindex $back $index] != $word} {
            error [format "diferenca em 0x%08X: gravado 0x%08X, lido 0x%08X" [expr {0x08000000 + 4 * $index}] $word [lindex $back $index]]
        }
        incr index
    }
    echo "gravacao conferida: $index palavras iguais"
    reset run
}

proc n32_status {} {
    init
    set w [read_memory 0x20000000 32 3]
    echo [format "magic=0x%08X loops=%d clock=%d" [lindex $w 0] [lindex $w 1] [lindex $w 2]]
    set h [read_memory 0x2000000C 16 14]
    echo [format "portA=0x%04X portB=0x%04X portC=0x%04X portF=0x%04X" [lindex $h 0] [lindex $h 1] [lindex $h 2] [lindex $h 3]]
    echo "adc0..9: [lrange $h 4 13]"
    set b [read_memory 0x20000028 8 2]
    echo "hall=[lindex $b 0] ponteDesligada=[lindex $b 1]"
}

# Read-only: follows the Hall sensors for a while and prints every change.
proc n32_watch {seconds} {
    init
    set last -1
    set seen {}
    set changes 0
    for {set i 0} {$i < [expr {$seconds * 20}]} {incr i} {
        set hall [lindex [read_memory 0x20000028 8 1] 0]
        if {$hall != $last} {
            append seen " $hall"
            incr changes
            set last $hall
        }
        sleep 50
    }
    echo "sequencia dos sensores:$seen"
    echo "mudancas: $changes"
    set h [read_memory 0x2000000C 16 14]
    echo "adc0..9: [lrange $h 4 13]"
}

# Read-only: results of the motor map firmware (main_mapa.c).
proc n32_mapa {} {
    init
    set w [read_memory 0x20000000 32 3]
    echo [format "magic=0x%08X loops=%d step=%d" [lindex $w 0] [lindex $w 1] [lindex $w 2]]
    set count [read_memory 0x2000000C 32 32]
    set sum [read_memory 0x2000008C 32 96]
    for {set step 0} {$step < 4} {incr step} {
        for {set hall 1} {$hall < 7} {incr hall} {
            set n [lindex $count [expr {$step * 8 + $hall}]]
            set line [format "step=%d hall=%d n=%d" $step $hall $n]
            for {set c 0} {$c < 3} {incr c} {
                set s [lindex $sum [expr {($step * 8 + $hall) * 3 + $c}]]
                append line [format " %5d" [expr {$n ? $s / $n : -1}]]
            }
            echo $line
        }
    }
    set tr [read_memory 0x2000020C 16 64]
    for {set from 1} {$from < 7} {incr from} {
        set line "de $from para:"
        for {set to 1} {$to < 7} {incr to} { append line [format " %d=%d" $to [lindex $tr [expr {$from * 8 + $to}]]] }
        echo $line
    }
    echo "invalidos: count0=[lindex $count 0] count7=[lindex $count 7]"
}

# Read-only: state of the motor firmware (main_motor.c).
proc n32_motor_status {} {
    init
    set w [read_memory 0x20000000 32 12]
    set s {}
    foreach v [lrange $w 6 8] { lappend s [expr {$v > 0x7FFFFFFF ? $v - 0x100000000 : $v}] }
    set drive [lindex $w 4]
    if {$drive > 0x7FFFFFFF} { set drive [expr {$drive - 0x100000000}] }
    set odo [lindex $w 10]
    if {$odo > 0x7FFFFFFF} { set odo [expr {$odo - 0x100000000}] }
    echo [format "magic=0x%08X loops=%d hall=%d falha=%d duty=%d" [lindex $w 0] [lindex $w 1] [lindex $w 2] [lindex $w 3] $drive]
    echo [format "correnteRepouso=%d agora=%d min=%d max=%d bateria=%d passos=%d ticks=%d" [lindex $w 5] [lindex $s 0] [lindex $s 1] [lindex $s 2] [lindex $w 9] $odo [lindex $w 11]]
    if {[lindex $w 0] == 0x58444C34} {
        set x [read_memory 0x20000040 32 6]
        echo [format "quadrosBons=%d quadrosRuins=%d setorUs=%d suave=%d" [lindex $x 0] [lindex $x 1] [lindex $x 4] [lindex $x 5]]
        set sc [read_memory 0x20000058 16 20]
        set line "analogicos (agora-repouso):"
        foreach ch {0 5 6 7 8 9} { append line [format " ch%d=%d(%+d)" $ch [lindex $sc $ch] [expr {[lindex $sc $ch] - [lindex $sc [expr {$ch + 10}]]}]] }
        echo $line
        echo "limitando=[rd 0x200000A8] (repouso azul=[expr {[lindex $w 5] & 0xFFFF}] verde=[expr {[lindex $w 5] >> 16}])"
        set mm [read_memory 0x20000080 16 20]
        set line "extremos:"
        foreach ch {0 6 7} { append line [format " ch%d=%d..%d" $ch [lindex $mm $ch] [lindex $mm [expr {$ch + 10}]]] }
        echo $line
    }
}

# Runs the motor: duty in per mille (firmware caps at 150), time in ms (cap 6000),
# reverse 0 or 1. Prints the state while it runs and after it stops.
proc n32_motor_run {duty ms reverse} {
    init
    set magic [rd 0x20000000]
    if {$magic != 0x58444C33 && $magic != 0x58444C34} { error "o firmware do motor nao esta na placa" }
    mww 0x20000034 $duty
    mww 0x20000038 $reverse
    mww 0x2000003C $ms
    mww 0x20000030 0xC0DE0001
    for {set t 0} {$t < $ms + 600} {incr t 500} {
        sleep 500
        n32_motor_status
    }
}

# Bench test of the current limiter: the wheel locks itself (fixed voltage angle)
# Bench test of the current limiter: the wheel locks itself (fixed voltage angle)
# at each duty in the list, 2 s each. Nothing is read while the motor is on
# (the debug wires pick up noise); the result of each step is read afterwards.
proc n32_teste_limite {duties} {
    init
    foreach duty $duties {
        poll off
        mww 0x20000034 $duty
        mww 0x20000038 2
        mww 0x2000003C 2000
        mww 0x20000030 0xC0DE0001
        sleep 3500
        poll on
        set r [read_memory 0x200000AC 32 4]
        echo [format "%d por mil: picoCorrente=%d passosLimitados=%d picoForca=%d bateriaMin=%d falha=%d" $duty [lindex $r 0] [lindex $r 1] [lindex $r 2] [lindex $r 3] [rd 0x2000000C]]
        if {[rd 0x2000000C] != 0} { echo "falha registrada, parando"; break }
        sleep 3000
    }
}

# Free run at a given duty (per mille) for some time; speed from the Hall steps.
# 90 steps per turn and 0.52 m per turn assumed.
proc n32_teste_giro {duty ms reverse} {
    init
    proc odo {} { set v [rd 0x20000028]; return [expr {$v > 0x7FFFFFFF ? $v - 0x100000000 : $v}] }
    poll off
    mww 0x20000034 $duty
    mww 0x20000038 $reverse
    mww 0x2000003C $ms
    mww 0x20000030 0xC0DE0001
    sleep 2500
    set last ""
    for {set t 2500} {$t < $ms - 600} {incr t 1000} {
        if {[catch {set a [odo]}]} { set a "" }
        sleep 1000
        if {[catch {set b [odo]}]} { set b "" }
        if {$a ne "" && $b ne ""} {
            set sps [expr {abs($b - $a)}]
            echo [format "t=%d ms: %d passos/s = %.1f km/h" [expr {$t + 1000}] $sps [expr {$sps / 90.0 * 0.52 * 3.6}]]
        } else { echo "t=$t: leitura falhou" }
    }
    sleep 3000
    poll on
    set r [read_memory 0x200000AC 32 4]
    echo [format "fim: picoCorrente=%d passosLimitados=%d picoForca=%d bateriaMin=%d falha=%d" [lindex $r 0] [lindex $r 1] [lindex $r 2] [lindex $r 3] [rd 0x2000000C]]
}
