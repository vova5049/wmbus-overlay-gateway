# Firmware bramki

[English](../en/gateway.md) · **Polski**

`firmware/src/stm8_wmbus_gateway.c` uruchamia SPIRIT1 jako odbiornik Wireless M-Bus
T1 (868,95 MHz, 100 kchip/s, kodowanie 3 z 6). STM8 odbiera ramki w formacie A,
sprawdza CRC każdego bloku (EN 13757-4, wielomian `0x3D65`) i zapisuje poprawny
telegram w RAM. Komputer czyta RAM przez SWIM w trakcie pracy rdzenia (bez `halt`).
Firmware nie używa przerwań ani UART.

## Budowa

```bash
make -f firmware/Makefile test-wmbus   # test CRC bloku na komputerze (gcc)
make -f firmware/Makefile gateway      # SDCC 3.8+: build/stm8l052c6-wmbus-gateway.hex
```

**OBSERVED** — SDCC 3.8 nie ustawia wskaźnika stosu (`--stack-loc` bez skutku). Stos
startuje z `0x07FF`. Między końcem bloku nastaw (`0x0767`) a `0x07FF` zostaje ok. 150 B.
Ten sam kod może dać obraz o innej sumie SHA-256. Dowodem obrazu jest odczyt Flash.

## Interfejs RAM

Wszystkie bloki mają stały adres (`__at`). Odczyt i zapis: `tools/apator_wmbus_gateway.tcl`
i `tools/apator_rx_diag.tcl` (OpenOCD, `tools/apator_stm8l052c6.cfg`).

### `0x0400` — skrzynka telegramów (wersja 1, 796 B)

| Przesunięcie | Pole | Opis |
|---:|---|---|
| 0 | `magic[4]` | znacznik interfejsu |
| 4 | `version` | `1` |
| 5 | `status` | `0x01` start, `0x02` RX, `0x81` złe ID radia, `0x82` zegar, `0x83` VCO, `0x84` RX, `0x85` rejestr (`detail` = adres) |
| 6–7 | `radio_part`, `radio_version` | `01 30` dla SPIRIT1 |
| 8–11 | `syncs`, `good`, `invalid`, `incomplete` | liczniki 8-bit, zawijają się |
| 12–15 | `recoveries`, `state`, `detail`, `reserved` | `state = 0x33` oznacza RX |
| 16 | `slots[3]` | po 260 B: `valid` (`0xA5`), `seq` (16 bit, big-endian), `rssi`, `telegram[256]` |

Monitor czyta slot, potem ponownie `valid` i `seq`. Zmiana w trakcie odczytu = odczyt
odrzucony. Wynik trafia na stdout w formacie `rtlwmbus` dla `wmbusmeters`.

### `0x0720` — diagnostyka RX (54 B)

Liczniki 16-bit (big-endian): `syncs`, `len_bad`, `crc_bad`, `timeout`, `overflow`,
`discarded`, `ready_end`, `good`, histogramy RSSI (8 przedziałów po 2 dB od −116 dBm)
dla synchronizacji i dla dobrych ramek, `max_available` (FIFO), `early_abort`.

```bash
openocd -f tools/apator_stm8l052c6.cfg -f tools/apator_rx_diag.tcl \
  -c 'adapter serial <STLINK_SERIAL>' -c init -c 'apator_rx_point test 0x1B 0x61 0x24 1 60' -c shutdown
```

Argumenty: etykieta, `qi`, `chflt`, `rssi_th`, `early_crc`, czas w sekundach.

### `0x0760` — nastawy RX (8 B)

| Pole | Rejestr SPIRIT1 | Domyślnie |
|---|---|---|
| `qi` | `QI` (`0x3A`): SQI_TH 7:6, PQI_TH 5:2, SQI_EN, PQI_EN | `0x1B` (PQI_TH 6, próg 24) |
| `chflt` | `CHFLT` (`0x1D`) | `0x61` (325 kHz) |
| `rssi_th` | `RSSI_TH` (`0x22`), `2 × (dBm + 130)` | `0x24` |
| `early_crc` | — | `1`: sprawdzaj CRC każdego bloku w trakcie odbioru i przerwij po pierwszym błędzie |

`apator_rx_tune qi chflt rssi_th early` zapisuje nastawy i `apply = 0xA5`. Firmware
zeruje diagnostykę i ponownie uruchamia radio. Po resecie wracają wartości domyślne.
Zatrzymaj usługę bramki przed strojeniem (jeden ST-LINK, jeden OpenOCD).

## Strojenie odbiornika

**MEASURED** — 10 minut na punkt, ten sam egzemplarz i miejsce:

| Punkt | QI | CHFLT | Wczesne CRC | Synchronizacje | Dobre telegramy |
|---|---|---|---|---:|---:|
| A (start) | `0x02` | 325 kHz | nie | 30302 | 11 |
| B | `0x02` | 325 kHz | tak | 51617 | 15 |
| **C (domyślny)** | `0x1B` | 325 kHz | tak | 23 | 22 |
| D | `0x13` | 325 kHz | tak | 337 | 20 |
| E | `0x1B` | 225 kHz | tak | 16 | 14 |
| F | `0x1B` | 270 kHz | tak | 22 | 22 |

Słowo synchronizacji T1 ma tylko 10 bitów, więc szum daje ok. 50 fałszywych
synchronizacji na sekundę. Każda zajmuje odbiornik na czas ramki. Próg jakości
preambuły (PQI) odrzuca szum przed synchronizacją, a wczesne CRC skraca czas
straconego odbioru. Węższy filtr kanału (E) dał mniej telegramów. **INFERRED** — gubi ramki
nakładek z odchyłką częstotliwości (odchyłki nie mierzono).

## Ustalenia z próby sprzętowej

- **MEASURED** — SPIRIT1 nie wykonywał komend (np. `STANDBY`), gdy CSn szedł w górę
  zaraz po zgaszeniu BSY w STM8. Odczyty działały. `spi_end` ma teraz przerwę ok. 10 µs
  przed i po zboczu CSn.
- **MEASURED** — monitor z cyklem `halt`/`resume` raz wznowił rdzeń z błędnym PC.
  Monitor czyta teraz RAM bez zatrzymywania rdzenia.
- **MEASURED** — OpenOCD w pętli monitora ignoruje SIGTERM. Skrypt usługi kończy go
  sygnałem SIGKILL po krótkim czasie.
- **MEASURED** — RSSI odbieranych nakładek od −59 do −103 dBm przy płytce w pobliżu
  wodomierzy. Nakładki nadają co ok. 5–15 minut.
