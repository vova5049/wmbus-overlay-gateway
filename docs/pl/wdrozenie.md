# Wdrożenie: Raspberry Pi, MQTT, Home Assistant

[English](../en/deployment.md) · **Polski**

Bramka pracuje jako usługa systemd na Raspberry Pi (Raspberry Pi OS 64-bit, Debian 13).
Reguła udev uruchamia usługę po podłączeniu ST-LINK/V2 i zatrzymuje ją po odłączeniu.

```
OpenOCD (SWIM, RAM 0x0400) ─rtlwmbus─▶ wmbusmeters (apator162) ─JSON─▶ publish_mqtt.py ─▶ mosquitto_pub
```

## Wymagania

- `openocd` 0.12 lub nowszy z obsługą STM8/SWIM, `mosquitto-clients`, `python3`.
- `wmbusmeters` ze sterownikiem `apator162`. Na Debianie 13 pakiet jest w
  `trixie-backports`. Możesz też zbudować go skrośnie na PC (niżej).
- Broker MQTT, z którego korzysta Home Assistant, i konto z prawem publikacji do
  `watermeters/#` oraz `homeassistant/sensor/apator_wmbus/#`.

### `wmbusmeters` dla aarch64 bez kompilacji na Raspberry Pi

Kompilacja na Raspberry Pi z 1 GB RAM może wyczerpać pamięć (**MEASURED**: restart
przez watchdog). Zbuduj binarkę na PC:

```bash
# zig 0.13 jako kompilator skrośny, glibc zgodna z Debianem 13
export CC="zig cc -target aarch64-linux-gnu.2.36" CXX="zig c++ -target aarch64-linux-gnu.2.36"
./configure --host=aarch64-linux-gnu --without-rtlsdr --without-libusb
make    # krok strip hosta kończy się błędem, binarka build/wmbusmeters jest gotowa
```

## Instalacja

```bash
sudo ./deploy/rpi/install
sudoedit /etc/apator-gateway/gateway.env        # STLINK_SERIAL
sudo install -m 0640 -g apator-gateway ca.crt /etc/apator-gateway/ca.crt   # CA brokera (TLS)
sudoedit /etc/apator-gateway/mosquitto_pub      # broker: -h, -p 8883, --cafile, -u, -P
sudoedit /etc/apator-gateway/wmbusmeters.d/apator.conf
```

Instalator tworzy konto `apator-gateway`, katalog `/etc/apator-gateway/` (0750,
pliki 0640) i nie nadpisuje istniejącej konfiguracji. Dla każdej nakładki utwórz plik
w `wmbusmeters.d/`:

```
name=Woda
driver=apator162
id=12345678
key=<KLUCZ_AES>
```

Odczytuj tylko wodomierze, do których masz prawo (własne albo za zgodą właściciela).
Identyfikator i klucz AES nakładki podaje jej właściciel lub operator (dostawca wody).
Identyfikator jest też na obudowie nakładki.

Surowy zapis telegramów jest domyślnie wyłączony. Obejmuje on wszystkie odebrane
urządzenia, także obce. Do krótkiej diagnostyki ustaw `RAW_LOG` w `gateway.env`
(plik `/var/lib/apator-gateway/telegrams.rtlwmbus`, rotacja co tydzień, katalog 0750),
a po diagnostyce: usuń ustawienie z `gateway.env`, zatrzymaj usługę, usuń plik z kopiami
po rotacji i uruchom usługę ponownie:
`sudo systemctl stop apator-wmbus-gateway && sudo rm -f /var/lib/apator-gateway/telegrams.rtlwmbus* && sudo systemctl start apator-wmbus-gateway`.

Dziennik usługi (`journalctl`) też może zawierać pełny telegram: `wmbusmeters` wypisuje go
przy błędzie dekodowania. Nie publikuj takiego wpisu (np. w zgłoszeniu błędu) bez usunięcia
identyfikatora i danych. Stałą retencję ustawia `MaxRetentionSec=14day` w sekcji `[Journal]`
pliku `/etc/systemd/journald.conf`, a po zmianie `sudo systemctl restart systemd-journald`.
Ustawienie obejmuje cały dziennik systemu, także inne usługi. `journalctl --vacuum-time=14d`
jednorazowo usuwa tylko zarchiwizowane pliki dziennika starsze niż 14 dni.

Kontrola pracy:

```bash
journalctl -u apator-wmbus-gateway -f
mosquitto_sub -h <broker> -p 8883 --cafile ca.crt -u <konto_odczytu> -P <hasło> -t 'watermeters/#' -v
```

## Home Assistant

Usługa publikuje stan na `watermeters/<id>/state` i konfigurację MQTT Discovery na
`homeassistant/sensor/apator_wmbus/apator_<id>_total_m3/config` (z flagą retain).
Sensor ma `device_class: water`, `unit_of_measurement: m³` i
`state_class: total_increasing`. Atrybuty zawierają `timestamp` i `rssi_dbm`.

1. Włącz integrację MQTT z tym samym brokerem.
2. Ustawienia → Panele → Energia → Zużycie wody: dodaj licznik główny jako źródło.
   Liczniki mieszkań dodaj jako urządzenia z poborem wody.
3. Pulpit: wzór `deploy/ha/dashboard-example.yaml`. Karta „Odbiór radiowy” pokazuje
   wiek ostatniego telegramu i RSSI każdej nakładki.

### Nazwy

`/etc/apator-gateway/names`: wiersze `<id> <nazwa>`. Nazwa trafia do urządzenia w HA.

### Kalibracja do liczydła

Licznik w telegramie nakładki to osobny rejestr. Po montażu nakładki może różnić się
od liczydła wodomierza. W `/etc/apator-gateway/calibration` wpisz:

```
<id> <odczyt_liczydła_m3> <licznik_nakładki_m3_w_tej_samej_chwili>
```

Usługa publikuje `total_m3 = liczydło + (nakładka − nakładka_w_chwili_odczytu)`,
a surową wartość w `overlay_total_m3`. Odczyt mniejszy niż najwyższy od startu usługi
jest pomijany: wodomierz się nie cofa, a HA policzyłby spadek jako nowy cykl.

**OBSERVED** — niektóre starsze nakładki nadają licznik, który nie rośnie przy poborze
wody (12 wartości historycznych w telegramie są równe). Dlatego nakładka z kalibracją
trafia do HA dopiero po pierwszym przyroście licznika. Do tego czasu dziennik pokazuje
„czekam na przyrost”.

### Licznik wirtualny

`/etc/apator-gateway/virtual`: `<id> <licznik_główny> <podlicznik>...`. Wartość to
licznik główny minus suma podliczników (po kalibracji), z `state_class: total`.
Przykład użycia: odbiór bez własnego wodomierza (np. ciepła woda jednego mieszkania).
Usługa publikuje wartość tylko wtedy, gdy każdy licznik wejściowy przysłał odczyt w ciągu
`VIRTUAL_MAX_AGE` sekund (domyślnie 3600) i żaden nie czeka na pierwszy przyrost.
Atrybut `max_input_age_s` podaje wiek najstarszego odczytu.

## Zmiana encji a statystyki HA

Gdy nowa encja przejmuje `unique_id` starej, statystyki długoterminowe mogą pokazać
skok o całą wartość licznika. Popraw to przez WebSocket API:
`recorder/adjust_sum_statistics` z ujemną zmianą w godzinie skoku.
