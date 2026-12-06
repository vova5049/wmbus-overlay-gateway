# Deployment: Raspberry Pi, MQTT, Home Assistant

**English** · [Polski](../pl/wdrozenie.md)

The gateway runs as a systemd service on a Raspberry Pi (Raspberry Pi OS 64-bit, Debian 13).
A udev rule starts the service when the ST-LINK/V2 is plugged in and stops it when it is removed.

```
OpenOCD (SWIM, RAM 0x0400) ─rtlwmbus─▶ wmbusmeters (apator162) ─JSON─▶ publish_mqtt.py ─▶ mosquitto_pub
```

## Requirements

- `openocd` 0.12 or newer with STM8/SWIM support, `mosquitto-clients`, `python3`.
- `wmbusmeters` with the `apator162` driver. On Debian 13 the package is in
  `trixie-backports`. You can also cross-build it on a PC (below).
- The MQTT broker that Home Assistant uses, and an account that can publish to
  `watermeters/#` and `homeassistant/sensor/apator_wmbus/#`.

### `wmbusmeters` for aarch64 without a build on the Raspberry Pi

A build on a Raspberry Pi with 1 GB RAM can run out of memory (**MEASURED**: watchdog
reboot). Build the binary on a PC:

```bash
# zig 0.13 as the cross compiler, glibc compatible with Debian 13
export CC="zig cc -target aarch64-linux-gnu.2.36" CXX="zig c++ -target aarch64-linux-gnu.2.36"
./configure --host=aarch64-linux-gnu --without-rtlsdr --without-libusb
make    # the host strip step fails, the binary build/wmbusmeters is ready
```

## Installation

```bash
sudo ./deploy/rpi/install
sudoedit /etc/apator-gateway/gateway.env        # STLINK_SERIAL
sudo install -m 0640 -g apator-gateway ca.crt /etc/apator-gateway/ca.crt   # broker CA (TLS)
sudoedit /etc/apator-gateway/mosquitto_pub      # broker: -h, -p 8883, --cafile, -u, -P
sudoedit /etc/apator-gateway/wmbusmeters.d/apator.conf
```

The installer creates the account `apator-gateway` and the directory `/etc/apator-gateway/`
(0750, files 0640). It does not overwrite existing configuration. Make one file in
`wmbusmeters.d/` for each overlay:

```
name=Woda
driver=apator162
id=12345678
key=<AES_KEY>
```

Read only meters that you have the right to read (your own, or with the owner's permission).
The owner or operator (water supplier) of the overlay gives you its ID and AES key.
The ID is also on the overlay housing.

The raw telegram log is off by default. It contains all received devices, also other
people's. For a short diagnosis, set `RAW_LOG` in `gateway.env` (file
`/var/lib/apator-gateway/telegrams.rtlwmbus`, weekly rotation, directory 0750), and
after the diagnosis: remove the setting from `gateway.env`, stop the service, remove the
file and its rotated copies, and start the service again:
`sudo systemctl stop apator-wmbus-gateway && sudo rm -f /var/lib/apator-gateway/telegrams.rtlwmbus* && sudo systemctl start apator-wmbus-gateway`.

The service journal (`journalctl`) can also contain a full telegram: `wmbusmeters` prints it
when decoding fails. Do not publish such an entry (for example in a bug report) before you remove
the ID and the data. Set a persistent retention with `MaxRetentionSec=14day` in the `[Journal]`
section of `/etc/systemd/journald.conf`, then run `sudo systemctl restart systemd-journald`.
The setting applies to the whole system journal, also to other services. `journalctl --vacuum-time=14d`
removes only archived journal files older than 14 days, once.

Check the service:

```bash
journalctl -u apator-wmbus-gateway -f
mosquitto_sub -h <broker> -p 8883 --cafile ca.crt -u <read_account> -P <password> -t 'watermeters/#' -v
```

## Home Assistant

The service publishes the state on `watermeters/<id>/state` and the MQTT Discovery
configuration on `homeassistant/sensor/apator_wmbus/apator_<id>_total_m3/config`
(retained). The sensor has `device_class: water`, `unit_of_measurement: m³` and
`state_class: total_increasing`. The attributes include `timestamp` and `rssi_dbm`.

1. Enable the MQTT integration with the same broker.
2. Settings → Dashboards → Energy → Water consumption: add the main meter as a source.
   Add the flat meters as devices with water consumption.
3. Dashboard: example `deploy/ha/dashboard-example.yaml` (Polish labels). The reception card
   shows the age of the last telegram and the RSSI of each overlay.

### Names

`/etc/apator-gateway/names`: lines `<id> <name>`. The name goes to the HA device.

### Calibration to the dial

The counter in the overlay telegram is a separate register. After the overlay is fitted,
it can differ from the meter dial. Write in `/etc/apator-gateway/calibration`:

```
<id> <dial_reading_m3> <overlay_counter_m3_at_the_same_time>
```

The service publishes `total_m3 = dial + (overlay − overlay_at_dial_reading)`, and the
raw value in `overlay_total_m3`. A reading lower than the highest one since the service
started is skipped: a meter does not run back, and HA would count a drop as a new cycle.

**OBSERVED** — some older overlays send a counter that does not increase when water
flows (the 12 history values in the telegram are equal). For this reason a calibrated
overlay goes to HA only after the first increase of its counter. Until then the log
shows „czekam na przyrost” (waiting for an increase).

### Virtual meter

`/etc/apator-gateway/virtual`: `<id> <main_meter> <sub_meter>...`. The value is the main
meter minus the sum of the sub-meters (after calibration), with `state_class: total`.
Example use: an outlet without its own meter (for example the hot water of one flat).
The service publishes the value only when each input meter sent a reading in the last
`VIRTUAL_MAX_AGE` seconds (default 3600) and none waits for its first increase.
The attribute `max_input_age_s` gives the age of the oldest reading.

## Entity change and HA statistics

When a new entity takes over the `unique_id` of an old one, the long-term statistics can
show a jump by the full meter value. Correct it through the WebSocket API:
`recorder/adjust_sum_statistics` with a negative change in the hour of the jump.
