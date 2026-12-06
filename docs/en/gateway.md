# Gateway firmware

**English** · [Polski](../pl/bramka.md)

`firmware/src/stm8_wmbus_gateway.c` runs SPIRIT1 as a Wireless M-Bus T1 receiver
(868.95 MHz, 100 kchip/s, 3-out-of-6 coding). The STM8 receives format A frames,
checks the CRC of every block (EN 13757-4, polynomial `0x3D65`) and stores a good
telegram in RAM. The computer reads the RAM over SWIM while the core runs (no `halt`).
The firmware uses no interrupts and no UART.

## Build

```bash
make -f firmware/Makefile test-wmbus   # block CRC test on the host (gcc)
make -f firmware/Makefile gateway      # SDCC 3.8+: build/stm8l052c6-wmbus-gateway.hex
```

**OBSERVED** — SDCC 3.8 does not set the stack pointer (`--stack-loc` has no effect). The
stack starts at `0x07FF`. About 150 B remain between the end of the tuning block
(`0x0767`) and `0x07FF`. The same code can give an image with a different SHA-256.
The Flash read-back is the proof of the image.

## RAM interface

All blocks have a fixed address (`__at`). Read and write them with
`tools/apator_wmbus_gateway.tcl` and `tools/apator_rx_diag.tcl` (OpenOCD,
`tools/apator_stm8l052c6.cfg`).

### `0x0400` — telegram mailbox (version 1, 796 B)

| Offset | Field | Description |
|---:|---|---|
| 0 | `magic[4]` | interface marker |
| 4 | `version` | `1` |
| 5 | `status` | `0x01` starting, `0x02` RX, `0x81` bad radio ID, `0x82` clock, `0x83` VCO, `0x84` RX, `0x85` register (`detail` = address) |
| 6–7 | `radio_part`, `radio_version` | `01 30` for SPIRIT1 |
| 8–11 | `syncs`, `good`, `invalid`, `incomplete` | 8-bit counters, wrap around |
| 12–15 | `recoveries`, `state`, `detail`, `reserved` | `state = 0x33` means RX |
| 16 | `slots[3]` | 260 B each: `valid` (`0xA5`), `seq` (16 bit, big-endian), `rssi`, `telegram[256]` |

The monitor reads a slot, then reads `valid` and `seq` again. A change during the read
discards the read. The result goes to stdout in `rtlwmbus` format for `wmbusmeters`.

### `0x0720` — RX diagnostics (54 B)

16-bit counters (big-endian): `syncs`, `len_bad`, `crc_bad`, `timeout`, `overflow`,
`discarded`, `ready_end`, `good`, RSSI histograms (8 bins of 2 dB from −116 dBm)
for syncs and for good frames, `max_available` (FIFO), `early_abort`.

```bash
openocd -f tools/apator_stm8l052c6.cfg -f tools/apator_rx_diag.tcl \
  -c 'adapter serial <STLINK_SERIAL>' -c init -c 'apator_rx_point test 0x1B 0x61 0x24 1 60' -c shutdown
```

Arguments: label, `qi`, `chflt`, `rssi_th`, `early_crc`, time in seconds.

### `0x0760` — RX settings (8 B)

| Field | SPIRIT1 register | Default |
|---|---|---|
| `qi` | `QI` (`0x3A`): SQI_TH 7:6, PQI_TH 5:2, SQI_EN, PQI_EN | `0x1B` (PQI_TH 6, threshold 24) |
| `chflt` | `CHFLT` (`0x1D`) | `0x61` (325 kHz) |
| `rssi_th` | `RSSI_TH` (`0x22`), `2 × (dBm + 130)` | `0x24` |
| `early_crc` | — | `1`: check the CRC of each block during reception and abort at the first error |

`apator_rx_tune qi chflt rssi_th early` writes the settings and `apply = 0xA5`. The
firmware clears the diagnostics and starts the radio again. After a reset the defaults
return. Stop the gateway service before tuning (one ST-LINK, one OpenOCD).

## Receiver tuning

**MEASURED** — 10 minutes per point, same unit and position:

| Point | QI | CHFLT | Early CRC | Syncs | Good telegrams |
|---|---|---|---|---:|---:|
| A (start) | `0x02` | 325 kHz | no | 30302 | 11 |
| B | `0x02` | 325 kHz | yes | 51617 | 15 |
| **C (default)** | `0x1B` | 325 kHz | yes | 23 | 22 |
| D | `0x13` | 325 kHz | yes | 337 | 20 |
| E | `0x1B` | 225 kHz | yes | 16 | 14 |
| F | `0x1B` | 270 kHz | yes | 22 | 22 |

The T1 sync word has only 10 bits, so noise gives about 50 false syncs per second.
Each one keeps the receiver busy for a frame time. The preamble quality threshold (PQI)
rejects noise before sync, and the early CRC check shortens the lost receive time.
A narrower channel filter (E) gave fewer telegrams. **INFERRED** — it loses frames from
overlays with a frequency offset (the offset was not measured).

## Findings from the hardware test

- **MEASURED** — SPIRIT1 did not execute commands (for example `STANDBY`) when CSn went
  high right after BSY cleared in the STM8. Reads worked. `spi_end` now waits about
  10 µs before and after the CSn edge.
- **MEASURED** — a monitor with a `halt`/`resume` cycle once resumed the core with a bad
  PC. The monitor now reads RAM without halting the core.
- **MEASURED** — OpenOCD in the monitor loop ignores SIGTERM. The service script stops
  it with SIGKILL after a short delay.
- **MEASURED** — RSSI of received overlays from −59 to −103 dBm with the board near the
  meters. Overlays transmit every 5–15 minutes.
