# wmbus-overlay-gateway

[English](README.md) · **Polski**

Odbiornik Wireless M-Bus (T1, 868,95 MHz) zbudowany z płytki nakładki radiowej
Apator AT-WMBUS-16-2. Własny firmware STM8L052C6 uruchamia na płytce układ radiowy
SPIRIT1 jako odbiornik. Telegramy innych nakładek trafiają przez ST-LINK/V2 (SWIM)
do `wmbusmeters`, a potem przez MQTT do Home Assistant.

```
nakładki AT-WMBUS-16-2 ──868,95 MHz T1──▶ przerobiona nakładka (STM8L052C6 + SPIRIT1)
                                              │ RAM odczytywany przez SWIM
                                              ▼
                     ST-LINK/V2 ──USB──▶ Raspberry Pi: OpenOCD → wmbusmeters → publish_mqtt.py
                                                                                  │ MQTT (TLS)
                                                                                  ▼
                                                     Home Assistant: sensory m³, panel Energia
```

Projekt nie jest związany z firmą Apator. Nazwa Apator służy tylko do opisu
zgodności sprzętu.

## Co działa

- Firmware bramki odbiera ramki T1 w formacie A i sprawdza CRC każdego bloku.
  Na próbnym egzemplarzu odbierał telegramy 11 nakładek przez całą dobę.
- Strojenie odbiornika: próg jakości preambuły (PQI) i przerwanie odbioru po pierwszym złym CRC
  bloku. Liczba poprawnych telegramów wzrosła dwukrotnie, a fałszywe synchronizacje
  na szumie praktycznie zniknęły ([wyniki](docs/pl/bramka.md#strojenie-odbiornika)).
- Usługa systemd na Raspberry Pi: start po podłączeniu ST-LINK, restart po błędzie.
- Home Assistant: sensory przez MQTT Discovery (`device_class: water`), kalibracja do
  liczydła wodomierza, licznik wirtualny (licznik główny minus podliczniki) i przykład
  pulpitu.

## Ograniczenia

- Płytka musi mieć usunięte zabezpieczenie odczytu (ROP). To **kasuje fabryczny
  firmware** nakładki. Przerobiona nakładka nie mierzy już wodomierza, na którym
  była zamontowana.
- Telegramy odczytuje komputer przez ST-LINK. Płytka nie ma własnego interfejsu
  danych (UART nie jest wyprowadzony).
- Odczytuj tylko wodomierze, do których masz prawo. Identyfikator i klucz AES nakładki
  podaje jej właściciel lub operator.
- Starsze nakładki mogą nadawać licznik, który nie rośnie. Bramka pokazuje taki
  wodomierz w HA dopiero po pierwszym przyroście
  ([kalibracja](docs/pl/wdrozenie.md#kalibracja-do-liczydła)).

## Dokumentacja

| Temat | Dokument |
|---|---|
| Płytka, pinout, SWIM i usunięcie ROP | [docs/pl/sprzet.md](docs/pl/sprzet.md) |
| Firmware bramki, interfejs RAM, strojenie RX | [docs/pl/bramka.md](docs/pl/bramka.md) |
| Raspberry Pi, MQTT, Home Assistant | [docs/pl/wdrozenie.md](docs/pl/wdrozenie.md) |

## Szybki start

```bash
make -f firmware/Makefile test-wmbus     # test CRC na komputerze
make -f firmware/Makefile gateway        # SDCC 3.8+: build/stm8l052c6-wmbus-gateway.hex
python3 -m pytest tools/tests            # testy publikacji MQTT
```

Wgrywanie i wdrożenie: [docs/pl/sprzet.md](docs/pl/sprzet.md) i
[docs/pl/wdrozenie.md](docs/pl/wdrozenie.md).

## Licencja

MIT, zobacz `LICENSE`. Licencja obejmuje też zdjęcia płytki w `docs/img/` (zdjęcia autora).
Apator i AT-WMBUS-16-2 to oznaczenia producenta, użyte tylko do opisu zgodności.
