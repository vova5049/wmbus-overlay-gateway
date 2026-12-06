# Overlay board and rework

**English** · [Polski](../pl/sprzet.md)

This document describes the board of the Apator AT-WMBUS-16-2 radio overlay and the
steps to run the gateway firmware on it. Evidence status:
**MEASURED** (measured on a unit), **DATASHEET** (chip vendor documentation),
**OBSERVED** (photo), **INFERRED** (conclusion), **UNVERIFIED** (to check).
All measurements come from one test unit. Compare other units with the photos
before you solder.

## Components

| Part | Description | Status |
|---|---|---|
| U1 | STM8L052C6T6, LQFP48, 32 KB Flash, 2 KB RAM | OBSERVED, DATASHEET |
| U2 | ST SPIRIT1 (marking SP01), read `DEVICE_INFO = 01 30` | MEASURED |
| U2 crystal | 26 MHz | MEASURED |
| Y1 | 32.768 kHz (LSE) on PC5/PC6 | MEASURED (RTC) |
| Optics | 3 photodetectors and an emitter LED (driven through PE7) | MEASURED (partly) |
| Antenna | wire loop, solder points ANT1/ANT2 | OBSERVED |
| Supply | 1/2 AA lithium cell, soldered | OBSERVED |

![Component side](../img/pcb-front.jpg)

![Back side](../img/pcb-back.jpg)

![U1 and U2 pins](../img/pcb-u1-pins.jpg)

The photo labels are in Polish: *strona elementów* = component side, *rewers* = back side,
*lut* = solder joint, *otwór* = hole, *górny/dolny/lewy/prawy* = top/bottom/left/right,
*kandydat SWIM* = SWIM candidate.

## STM8 ↔ SPIRIT1 connections

| SPIRIT1 | STM8L052C6 | Use in firmware | Status |
|---|---|---|---|
| U2.5 CSn | U1.28 PB4 | CS (GPIO) | MEASURED |
| U2.4 SCLK | U1.29 PB5 | SPI1_SCK | MEASURED |
| U2.3 MOSI | U1.30 PB6 | SPI1_MOSI | MEASURED |
| U2.2 MISO | U1.31 PB7 | SPI1_MISO | MEASURED |
| U2.15 SDN | U1.36 PD7 | radio shutdown (high = SDN) | MEASURED |
| U2.1 GPIO0 | U1.32 PF0 | not used | MEASURED |
| U2.20 GPIO1 | U1.33 PD4 | not used | MEASURED |
| U2.19 GPIO2 | U1.34 PD5 | not used | MEASURED |
| U2.18 GPIO3 | ? | not used | UNVERIFIED |

Note from the measurements: when you release PD7 from output mode, write `CR1` first,
then `DDR`. The opposite order enables the pull-up for a moment and wakes the radio.

## Programming over SWIM

**DATASHEET** — SWIM is U1.1 (PA0), NRST is U1.2 ([STM8L052C6, table 4](https://www.st.com/resource/en/datasheet/stm8l052c6.pdf)).
ST-LINK/V2 SWIM connector (4 pins, [UM1075](https://www.st.com/resource/en/user_manual/um1075-stsw-link007.pdf)):

| ST-LINK/V2 | Function | Point on the board |
|---:|---|---|
| 1 | VDD (level reference, not a supply) | VDD rail (BT+) |
| 2 | SWIM | point **B** near U1 — check continuity to U1.1 |
| 3 | GND | BT− |
| 4 | RESET | U1.2 — check continuity before you solder |

**MEASURED** — on the test unit, programming and RAM reads at run time work through
an ST-LINK/V2 with OpenOCD 0.12 (`tools/apator_stm8l052c6.cfg`) and `stm8flash`.

### Removing the readout protection (ROP)

The factory firmware is protected (ROP, `OPT0 = 0x00` at `0x4800`). Removing the
protection **erases Flash, DATA EEPROM and option bytes** ([ST PM0054, §4.1](https://www.st.com/resource/en/programming_manual/cd00226555-how-to-program-stm8l-and-stm8al-flash-program-memory-and-data-eeprom-stmicroelectronics.pdf)). The overlay
loses its factory program and stops measuring the meter. A person does this step by hand,
on the correct unit. Do not put it in scripts or CI.

Conditions before the erase:

1. The overlay is yours, or you have written permission from its owner. An overlay taken
   from a billing water meter can belong to the water supplier.
2. Only one programmer is connected to the computer, and only this board to it.
   `stm8flash -c stlinkv2 -L` shows the serial number of the programmer. Use it with `-S`.
3. Reading `OPT0` through this programmer gives `0x00` (protection on). If it gives `0xAA`,
   skip the erase.

Step 1 — check the programmer and the protection state. This step changes nothing.

```bash
stm8flash -c stlinkv2 -L
rm -f opt0-before.bin
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -s opt -b 1 -r opt0-before.bin && xxd opt0-before.bin
# 00 = protection on → step 2;  aa = protection off → skip step 2
# read error or no output → stop, do not erase
```

Step 2 — the erase. **Not reversible.** Do it only after step 1 gave `00` and the conditions
above are met. **UNVERIFIED** — the `-u` option of `stm8flash` was not tried on the test unit.
There an operator removed the protection by hand. Alternative: STVP, function Readout Protection OFF.

```bash
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -u
```

Step 3 — check the result.

```bash
rm -f opt0-after.bin
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -s opt -b 1 -r opt0-after.bin && xxd opt0-after.bin
# expect: aa
```

**MEASURED** — on the test unit `OPT0` changed from `0x00` to `0xAA`.

### Flashing the gateway

```bash
make -f firmware/Makefile gateway
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -s flash -w build/stm8l052c6-wmbus-gateway.hex
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -s flash -b <size> -r readback.bin
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -R      # reset, gateway starts
```

Compare `readback.bin` with the image (`objcopy -I ihex -O binary`). SDCC 3.8 builds are
not deterministic, so the Flash read-back is the proof, not a second build.

## Supply for continuous operation

**DATASHEET** — SPIRIT1 draws about 9 mA in RX ([SPIRIT1](https://www.st.com/resource/en/datasheet/spirit1.pdf)).
**INFERRED** — a 1/2 AA cell lasts only a few days of continuous operation. For permanent
use, supply the board from a 3.0–3.3 V source (BT+/BT−) or from the 3.3 V output of the
programmer after you check its current capacity. Pin 1 of the ST-LINK/V2 does not supply the board.

**Warning** — remove (desolder) the lithium cell before you apply an external voltage.
A supply in parallel with the cell charges a cell that is not rechargeable (risk of
overheating and leakage). Do not short the cell leads when you desolder it.

**MEASURED** — when the ST-LINK with the board was plugged into a Raspberry Pi, the Pi
reported an under-voltage. Use a Pi power supply with margin or a powered USB hub.

## Antenna position

**MEASURED** — moving the board a few metres lowered the RSSI of the received overlays
by 10–30 dB, and the weakest overlay was lost. The antenna is part of the board, so
place the board near the meters (a USB extension between the computer and the ST-LINK).
