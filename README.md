# wmbus-overlay-gateway

**English** · [Polski](README.pl.md)

A Wireless M-Bus receiver (T1, 868.95 MHz) built from the board of an Apator
AT-WMBUS-16-2 radio overlay. Custom STM8L052C6 firmware runs the on-board SPIRIT1
radio as a receiver. Telegrams from other overlays go through an ST-LINK/V2 (SWIM)
to `wmbusmeters`, then over MQTT to Home Assistant.

```
AT-WMBUS-16-2 overlays ──868.95 MHz T1──▶ reworked overlay (STM8L052C6 + SPIRIT1)
                                              │ RAM read over SWIM
                                              ▼
                     ST-LINK/V2 ──USB──▶ Raspberry Pi: OpenOCD → wmbusmeters → publish_mqtt.py
                                                                                  │ MQTT (TLS)
                                                                                  ▼
                                                     Home Assistant: m³ sensors, Energy dashboard
```

This project is not affiliated with Apator. The name Apator only describes hardware
compatibility.

## What works

- The gateway firmware receives T1 frames in format A and checks the CRC of every block.
  On the test unit it received telegrams from 11 overlays around the clock.
- Receiver tuning: preamble quality threshold (PQI) and an abort of reception at the first
  bad block CRC. Good telegrams doubled, and false syncs on noise practically stopped
  ([results](docs/en/gateway.md#receiver-tuning)).
- systemd service on a Raspberry Pi: starts when the ST-LINK is plugged in, restarts after an error.
- Home Assistant: sensors through MQTT Discovery (`device_class: water`), calibration to
  the meter dial, a virtual meter (main meter minus sub-meters) and an example dashboard.

## Limitations

- You must remove the readout protection (ROP) of the board. This **erases the factory
  firmware** of the overlay. The reworked overlay no longer measures the meter it was on.
- A computer reads the telegrams through the ST-LINK. The board has no data interface
  of its own (the UART is not routed out).
- Read only meters that you have the right to read. The owner or operator of the overlay
  gives you its ID and AES key.
- Older overlays can send a counter that does not increase. The gateway shows such a meter
  in HA only after the first increase ([calibration](docs/en/deployment.md#calibration-to-the-dial)).

## Documentation

| Topic | Document |
|---|---|
| Board, pinout, SWIM and ROP removal | [docs/en/hardware.md](docs/en/hardware.md) |
| Gateway firmware, RAM interface, RX tuning | [docs/en/gateway.md](docs/en/gateway.md) |
| Raspberry Pi, MQTT, Home Assistant | [docs/en/deployment.md](docs/en/deployment.md) |

## Quick start

```bash
make -f firmware/Makefile test-wmbus     # block CRC test on the host
make -f firmware/Makefile gateway        # SDCC 3.8+: build/stm8l052c6-wmbus-gateway.hex
python3 -m pytest tools/tests            # MQTT publisher tests
```

Flashing and deployment: [docs/en/hardware.md](docs/en/hardware.md) and
[docs/en/deployment.md](docs/en/deployment.md).

## License

MIT, see `LICENSE`. The license also covers the board photos in `docs/img/` (the author's photos).
Apator and AT-WMBUS-16-2 are names of the manufacturer, used only to describe compatibility.
