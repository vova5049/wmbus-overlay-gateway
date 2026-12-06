# Płytka nakładki i przeróbka

[English](../en/hardware.md) · **Polski**

Dokument opisuje płytkę nakładki radiowej Apator AT-WMBUS-16-2 i to, co trzeba
zrobić, aby uruchomić na niej firmware bramki. Statusy dowodów:
**MEASURED** (pomiar na egzemplarzu), **DATASHEET** (dokumentacja producenta układu),
**OBSERVED** (zdjęcie), **INFERRED** (wniosek), **UNVERIFIED** (do sprawdzenia).
Wszystkie pomiary pochodzą z jednego egzemplarza próbnego. Inne egzemplarze porównaj
ze zdjęciami przed lutowaniem.

## Układy

| Element | Opis | Status |
|---|---|---|
| U1 | STM8L052C6T6, LQFP48, 32 KB Flash, 2 KB RAM | OBSERVED, DATASHEET |
| U2 | ST SPIRIT1 (nadruk SP01), odczyt `DEVICE_INFO = 01 30` | MEASURED |
| Rezonator U2 | 26 MHz | MEASURED |
| Y1 | 32,768 kHz (LSE) przy PC5/PC6 | MEASURED (RTC) |
| Optyka | 3 fotodetektory i dioda nadawcza (tor przez PE7) | MEASURED (częściowo) |
| Antena | pętla przewodu, luty ANT1/ANT2 | OBSERVED |
| Zasilanie | ogniwo litowe 1/2 AA, lutowane | OBSERVED |

![Strona elementów](../img/pcb-front.jpg)

![Rewers](../img/pcb-back.jpg)

![Wyprowadzenia U1 i U2](../img/pcb-u1-pins.jpg)

## Połączenia STM8 ↔ SPIRIT1

| SPIRIT1 | STM8L052C6 | Funkcja w firmware | Status |
|---|---|---|---|
| U2.5 CSn | U1.28 PB4 | CS (programowy) | MEASURED |
| U2.4 SCLK | U1.29 PB5 | SPI1_SCK | MEASURED |
| U2.3 MOSI | U1.30 PB6 | SPI1_MOSI | MEASURED |
| U2.2 MISO | U1.31 PB7 | SPI1_MISO | MEASURED |
| U2.15 SDN | U1.36 PD7 | wyłączenie radia (wysoki = SDN) | MEASURED |
| U2.1 GPIO0 | U1.32 PF0 | nieużywany | MEASURED |
| U2.20 GPIO1 | U1.33 PD4 | nieużywany | MEASURED |
| U2.19 GPIO2 | U1.34 PD5 | nieużywany | MEASURED |
| U2.18 GPIO3 | ? | nieużywany | UNVERIFIED |

Uwaga z pomiarów: przy przywracaniu PD7 ze stanu wyjścia zapisz najpierw `CR1`,
potem `DDR`. Odwrotna kolejność na chwilę włącza podciąganie i wybudza radio.

## Programowanie przez SWIM

**DATASHEET** — SWIM to U1.1 (PA0), NRST to U1.2 ([STM8L052C6, tabela 4](https://www.st.com/resource/en/datasheet/stm8l052c6.pdf)).
Złącze ST-LINK/V2 (SWIM, 4 piny, [UM1075](https://www.st.com/resource/en/user_manual/um1075-stsw-link007.pdf)):

| ST-LINK/V2 | Funkcja | Punkt na płytce |
|---:|---|---|
| 1 | VDD (referencja poziomów, nie zasilanie) | szyna VDD (BT+) |
| 2 | SWIM | punkt **B** przy U1 — sprawdź ciągłość do U1.1 |
| 3 | GND | BT− |
| 4 | RESET | U1.2 — sprawdź ciągłość przed lutowaniem |

**MEASURED** — na egzemplarzu próbnym programowanie i odczyt RAM w trakcie pracy działają
przez ST-LINK/V2 z OpenOCD 0.12 (`tools/apator_stm8l052c6.cfg`) i `stm8flash`.

### Usunięcie zabezpieczenia odczytu (ROP)

Fabryczny firmware jest chroniony (ROP, `OPT0 = 0x00` pod `0x4800`). Zdjęcie ochrony
**kasuje Flash, DATA EEPROM i option bytes** ([ST PM0054, §4.1](https://www.st.com/resource/en/programming_manual/cd00226555-how-to-program-stm8l-and-stm8al-flash-program-memory-and-data-eeprom-stmicroelectronics.pdf)). Nakładka traci
fabryczny program i przestaje mierzyć wodomierz. Operację wykonuje człowiek, ręcznie,
na właściwym egzemplarzu. Nie wpisuj tego kroku do skryptów ani CI.

Warunki przed skasowaniem:

1. Nakładka jest Twoja albo masz pisemną zgodę jej właściciela. Nakładka zdjęta z
   wodomierza rozliczeniowego może należeć do dostawcy wody.
2. Do komputera jest podłączony tylko jeden programator, a do niego tylko ta płytka.
   `stm8flash -c stlinkv2 -L` pokaże numer seryjny programatora. Użyj go w opcji `-S`.
3. Odczyt `OPT0` przez ten programator daje `0x00` (ochrona włączona). Gdy daje `0xAA`,
   pomiń kasowanie.

Krok 1 — sprawdź programator i stan ochrony. Ten krok niczego nie zmienia.

```bash
stm8flash -c stlinkv2 -L
rm -f opt0-przed.bin
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -s opt -b 1 -r opt0-przed.bin && xxd opt0-przed.bin
# 00 = ochrona włączona → krok 2;  aa = ochrona wyłączona → pomiń krok 2
# błąd odczytu albo brak wyniku → stop, nie kasuj
```

Krok 2 — skasowanie. **Nieodwracalne.** Wykonaj tylko po kroku 1 z wynikiem `00` i po spełnieniu
warunków powyżej. **UNVERIFIED** — opcji `-u` programu `stm8flash` nie sprawdzono na egzemplarzu
próbnym. Tam operator zdjął ochronę ręcznie. Alternatywa: STVP, funkcja Readout Protection OFF.

```bash
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -u
```

Krok 3 — sprawdź wynik.

```bash
rm -f opt0-po.bin
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -s opt -b 1 -r opt0-po.bin && xxd opt0-po.bin
# oczekiwane: aa
```

**MEASURED** — na egzemplarzu próbnym `OPT0` zmienił się z `0x00` na `0xAA`.

### Wgrywanie bramki

```bash
make -f firmware/Makefile gateway
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -s flash -w build/stm8l052c6-wmbus-gateway.hex
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -s flash -b <rozmiar> -r readback.bin
stm8flash -c stlinkv2 -S <STLINK_SERIAL> -p stm8l052c6 -R      # reset, start bramki
```

Porównaj `readback.bin` z obrazem (`objcopy -I ihex -O binary`). SDCC 3.8 buduje
obraz niedeterministycznie, więc dowodem jest odczyt Flash, a nie ponowny build.

## Zasilanie przy pracy ciągłej

**DATASHEET** — SPIRIT1 w RX pobiera około 9 mA ([SPIRIT1](https://www.st.com/resource/en/datasheet/spirit1.pdf)).
**INFERRED** — ogniwo 1/2 AA wystarczy na kilka dni pracy ciągłej. Do stałej pracy zasil
płytkę z zasilacza 3,0–3,3 V (BT+/BT−) albo z wyjścia 3,3 V programatora po sprawdzeniu
jego wydajności. Pin 1 ST-LINK/V2 nie zasila płytki.

**Ostrzeżenie** — przed podaniem zewnętrznego napięcia wylutuj ogniwo litowe. Zasilacz
równolegle z ogniwem ładuje ogniwo nieprzeznaczone do ładowania (ryzyko przegrzania
i wycieku). Nie zwieraj wyprowadzeń ogniwa przy wylutowywaniu.

**MEASURED** — przy podłączaniu ST-LINK z płytką do Raspberry Pi wystąpił spadek
napięcia zasilania RPi. Użyj zasilacza RPi o zapasie mocy albo huba USB z zasilaniem.

## Położenie anteny

**MEASURED** — przeniesienie płytki o kilka metrów obniżyło RSSI odbieranych nakładek
o 10–30 dB, a najsłabsza nakładka przestała docierać. Antena jest częścią płytki,
więc płytkę umieść blisko wodomierzy (przedłużacz USB między komputerem a ST-LINK).
