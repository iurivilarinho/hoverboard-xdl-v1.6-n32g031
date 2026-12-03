# XDL-V1.6 hoverboard board (B-Ti-003, Nations N32G031): pinout, flashing and open firmware

*Leia em português: [README.pt-BR.md](README.pt-BR.md).*

Everything we learned turning a cheap hoverboard with **one small board per
wheel** into a radio-controlled drive: which chip is on the board, how to get
into it, the full pin map, a working motor firmware written from scratch, and
how to command it from an Arduino with two wires and no extra parts.

If your board says **XDL-V1.6** and **B-Ti-003** on the back, this is for you.
We found no documentation and no open firmware for it anywhere, so we wrote it
down.

| Front (components) | Back (solder side) |
|---|---|
| ![Front of the board](docs/img/placa-frente-recorte.jpg) | ![Back of the board](docs/img/placa-verso-recorte.jpg) |

## What works and what does not

Tested on one board (the master), wheel in the air, on a hoverboard battery:

| Item | State |
|---|---|
| Chip identified over SWD | Done: Nations N32G031, read protected |
| Read protection removed, own firmware flashed | Done (the stock firmware is erased in the process) |
| Hall sensors, phase order, both directions | Done |
| Sinusoidal drive, smooth reversal through zero | Done |
| Current limiter and overcurrent trip without a shunt | Done; scale in amps is an estimate |
| Free run | 43 % duty gave 10 km/h for 10 s, MOSFETs cold |
| Commands from an Arduino Mega over one wire | Done: 109 good frames, 0 bad, in 5 s |
| Battery voltage reading | Raw value only; the volts scale is assumed, not measured |
| Power off by the button | Not implemented; the board turns off when the battery is removed |
| The second board of the pair (auxiliary) | Not opened, not flashed, not tested |
| Riding load (on the ground, with weight) | Not tested |

Read the [warnings](#warnings) before copying anything.

## Is this your board?

- Silk on the back: `XDL-V1.6` and `B-Ti-003`.
- One board per motor. The hoverboard has two: master `主板` and auxiliary `副板`,
  joined by a 4-wire cable.
- Six MOSFETs in TO-252 marked `PAS70N068` (70 V, 80 A, 6.8 mΩ typical).
- A 48-pin microcontroller **with the marking sanded off**.
- No LEDs on the board. No shunt resistor.
- Tall solder posts for battery and motor, labelled in Chinese.

Silk labels on the back and what they are:

| Label | Meaning | Pins |
|---|---|---|
| `通信` | board-to-board link (serial) | 4 |
| `霍尔` | Hall sensors of the motor | 5 |
| `PKEY` / `开机` | power button | 2 |
| `充电` / `CHG` | charger | 2 |
| `黄线 YELLOW`, `蓝线 BLUE`, `绿线 GREEN` | motor phases | posts |
| `GND SWD SCK 3V3` | programming holes | 4 |
| `叶子灯`, `跑马灯`, `4/6灯`, `射灯` | lights, unused here | |
| `蓝牙` | Bluetooth module, unused here | |

The closest documented board is layout **2.3.2** (FEM-V1.2-A, GD32E230C8T6) of
[RoboDurden/Hoverboard-Firmware-Hack-Gen2.x](https://github.com/RoboDurden/Hoverboard-Firmware-Hack-Gen2.x).
The XDL-V1.6 shares most of its pin map but **not its chip**, so those binaries
do not run on it.

## The chip: Nations N32G031

The marking is removed, so the chip was identified through the ST-Link:

- It answers as a Cortex-M0.
- The identification addresses of STM32, GD32 and MM32 parts do not match.
- The peripheral map does: the N32G031-only blocks answer at their addresses
  (hardware divider at `0x40028000`, square root at `0x40020400`), and the flash
  controller, RCC, GPIO and TIM1 registers follow the N32G031 manual.
- The option bytes at `0x1FFFF600` read `0x00FFFF00` and the flash cannot be
  read: read protection is on.

Raw readings are in [`docs/referencias/`](docs/referencias/).

Consequences:

- **OpenOCD has no flash driver for this chip.** [`tools/n32g031.tcl`](tools/n32g031.tcl)
  drives the flash controller register by register (unlock keys, mass erase,
  32-bit word programming, verify). It loads `stm32f1x.cfg` only to get a
  Cortex-M target; nothing else of that file is used.
- **The stock firmware cannot be read out.** Removing the protection mass-erases
  the chip. There is no way back to the original hoverboard behaviour.
- The vendor library (Nations SDK v1.2.0, from
  [NSING-Community/N32G031-SDK](https://github.com/NSING-Community/N32G031-SDK))
  is in `firmware/source/vendor/`, unchanged.

## Pin map

Read from the stock firmware's port configuration before erasing it, then
confirmed pin by pin with our own firmware.

| Function | Pin | Notes |
|---|---|---|
| High side yellow / blue / green | PA8 / PA9 / PA10 | TIM1 CH1-3, **AF2**, active high |
| Low side yellow / blue / green | PB13 / PB14 / PB15 | TIM1 CH1N-3N, **AF1**, **active low** |
| Hall A / B / C | PC14 / PB11 / PA1 | bit 0 / bit 1 / bit 2 |
| Power latch | PB2 | high keeps the board on |
| Buzzer | PF0 | |
| Serial TX / RX | PA2 / PA3 | USART1, AF1, on the `通信` connector |
| Battery voltage | PA4 (ADC ch 4) | 1584 counts on a partly discharged 36 V pack; scale not calibrated |
| Phase sense blue / green | PB0 / PB1 (ADC ch 8 / 9) | used as the current reading |
| SWD | PA13 / PA14 | programming holes |
| PA6, PA7 (ADC ch 6 / 7) | | do not follow the motor current on this board |

Hall sequence turning "forward" (wheel seen from the front turning left):
`1 → 3 → 2 → 6 → 4 → 5`.

Six-step table that matches it (forward):

| Hall | 1 | 3 | 2 | 6 | 4 | 5 |
|---|---|---|---|---|---|---|
| Driven | C+ A− | C+ B− | A+ B− | A+ C− | B+ C− | B+ A− |

A = yellow, B = blue, C = green.

## Things that cost us hours

1. **PB13-PB15 need AF1, not AF2.** With AF2 the pins sit low, and low means
   *on* for the low side: all three low-side MOSFETs conduct at once.
2. **The low side is active low.** Off state is high-side pins low and low-side
   pins high. `startup.c` forces that state before anything else runs, and again
   in the fault handler.
3. **There is no shunt.** Current is read as the voltage drop over the low-side
   MOSFET of the leg that is clamped to ground (blue through PB0, green through
   PB1; yellow has no sense line). The resting value is sampled at boot. About
   4.3 ADC counts per amp is our estimate from the MOSFET datasheet, not a
   measurement.
4. **SWD picks up noise when the motor draws current.** OpenOCD may print
   "clearing lockup after double fault" and lose the link while the board is
   fine. Do not poll during a high-current test (`poll off`); read latched
   results afterwards. The firmware keeps its state in a status block at the
   start of RAM for that reason.
5. **The first flashing attempt often fails to connect.** Running it again
   works.
6. **5 V logic on the serial pin is not documented as safe.** We could not find
   a statement that PA3 tolerates 5 V, so the Arduino side never drives the wire
   high (see below).
7. **19200 baud does not work with that trick.** The wire rises only through
   the chip's internal pull-up, and about four frames in five arrived damaged.
   At 4800 baud the error count is zero.

## Flashing

You need an ST-Link (a clone works), OpenOCD 0.12 and the Arm GNU toolchain.
The scripts are PowerShell and expect both under one folder; set
`XDL_TOOLS_ROOT` to that folder (see [`tools/comum.ps1`](tools/comum.ps1)).

ST-Link to the four holes in the middle of the board (labels are on the back):

| Board | ST-Link | |
|---|---|---|
| `GND` | GND | always |
| `SWD` | SWDIO | always |
| `SCK` | SWCLK | always |
| `3V3` | 3.3V | only with the battery disconnected |

```powershell
# read only: what the chip is and whether it is protected
tools\identificar.ps1

# removes the read protection. ERASES THE STOCK FIRMWARE FOR GOOD.
openocd -f tools/n32g031.tcl -c "n32_unprotect" -c shutdown

# build and flash the drive firmware
tools\compilar.ps1 cortador
tools\gravar.ps1 cortador
```

`gravar.ps1` erases, programs, verifies and starts the firmware. A prebuilt
image is in [`firmware/bin/cortador.bin`](firmware/bin/).

## Firmware

Plain C on the vendor library, no RTOS. Source in
[`firmware/source/src/`](firmware/source/src/). Each `main_*.c` is one image,
built with `compilar.ps1 <name>`; they are the steps we took, in order:

| Image | What it does |
|---|---|
| `teste` | Bridge off. Publishes Hall, ADC and button readings. Safe first flash. |
| `mapa` | Bridge off. Records the Hall sequence while you turn the wheel by hand. |
| `motor` | Six-step drive, commanded from the debugger, hard limits on duty and time. |
| `cortador` | The real one: sinusoidal drive, current limiter, serial command. |

`cortador` in short:

- 16 kHz PWM, dead time 60 timer counts, 384-step cosine table.
- Rotor angle interpolated between Hall edges; falls back to the sector centre
  when the wheel is slow or turning against the command.
- Ramp on the command, so reversing passes smoothly through zero (about 1.5 s
  from +20 % to −20 %).
- Soft current limit that backs the drive off, and a hard trip that stops it.
  A fault clears when the command returns to zero.
- Duty capped at 60 %. Stops if no valid command arrives for 300 ms.
- Status block at `0x20000000`, readable over SWD at any time
  (the `Status` struct at the top of `main_cortador.c` lists the fields).

## Serial command

Same frame as the "RemoteUart" of the Gen2.x firmware, so one Arduino sketch can
drive both kinds of board:

```c
struct Command {            // little endian, packed, 9 bytes
    uint8_t  start;         // '/'
    int16_t  speed;         // -1000 .. 1000
    int16_t  steer;         // -1000 .. 1000
    uint8_t  stateMaster;
    uint8_t  stateSlave;
    uint16_t crc;           // CRC-16, polynomial 0x1021, initial value 0
};
```

**4800 baud**, 8N1, 3.3 V. Each board computes its own wheel: `speed + steer`
on the left one, `speed - steer` on the right one (`WHEEL_LEFT` in
`main_cortador.c`). After reset the firmware listens on both serial pins of the
connector and takes the one that shows traffic, so the wire can go to either.

## Wiring an Arduino Mega: two wires, no resistor

Solder on the **back** of the master board, on the pads of the `通信` connector.
The square pad is pin 1.

| `通信` pad | What it is | Connect |
|---|---|---|
| 1 (square) | 12 to 15 V | nothing. It will destroy an Arduino pin. |
| 2 | serial (PA3) | Mega pin 14 |
| 3 | serial (PA2, by elimination) | nothing |
| 4 | GND | Mega GND |

The cable between the two boards stays plugged into the same connector from the
front, untouched.

The Mega works at 5 V and the board at 3.3 V. Instead of a level shifter, the
sketch in [`arduino/cortador_4x4/`](arduino/cortador_4x4/) bit-bangs the frame
on pin 14 as **open drain** from a timer interrupt: the pin only pulls the wire
to ground or releases it, and the pull-up inside the N32G031 brings it back to
3.3 V. Use pin 14 only with that sketch, and flash the Mega **before**
soldering the wire.

A full wiring guide with the pads marked on the real photos is in
[`docs/ligacao.html`](docs/ligacao.html) (in Portuguese). Read it online at
<https://iurivilarinho.github.io/hoverboard-xdl-v1.6-n32g031/ligacao.html>.

Pad 1 carrying 12 to 15 V comes from the annotated photo of the sibling board,
not from a measurement on ours. Pads 2 and 4 are confirmed by the working link.

## Measured on the bench

- Hold test, wheel locked by the motor itself: the limiter capped the drive at
  about 14.5 % for requests of 15, 20 and 25 %, with no fault.
- Free run: 30 % duty → 6.9 km/h; 43 % → 10.0 km/h, steady for 10 s.
- Reversal +20 % → −20 %: smooth, about 1.5 s, no trip.

Speed assumes 90 Hall steps and 0.52 m per wheel turn. Logs are in
[`docs/referencias/`](docs/referencias/).

## Warnings

- **Unprotecting erases the stock firmware and it cannot be restored.**
- A wrong bridge state shorts the battery through the MOSFETs. Test new code
  with the wheel in the air, low duty, and a way to cut the battery.
- Hoverboard packs are 36 V lithium with high short-circuit current. Fuse the
  positive lead.
- Never connect the ST-Link 3.3 V wire while the battery is connected.
- This is hobby work tested on a single board. No warranty of any kind.

## Repository layout

```
arduino/cortador_4x4/   Mega sketch: FlySky iBUS in, rear pair on Serial2, front pair on pin 14
docs/ligacao.html       wiring guide on the real photos (Portuguese)
docs/referencias/       raw readings: identification, stock port setup, bench tests
firmware/source/src/    our firmware
firmware/source/vendor/ Nations N32G031 SDK v1.2.0, unchanged
firmware/bin/           prebuilt images
tools/                  build, flash and OpenOCD routines
```

## Credits and license

- Protocol, sibling pin map and the idea that this could be done:
  [RoboDurden/Hoverboard-Firmware-Hack-Gen2.x](https://github.com/RoboDurden/Hoverboard-Firmware-Hack-Gen2.x).
- `firmware/source/vendor/` is copyright Nations Technologies Inc. and keeps its
  own license (see the file headers).
- Everything else here is released under the GNU General Public License v3.0,
  see [LICENSE](LICENSE).

Found a mistake, or have the auxiliary board working? Open an issue.
