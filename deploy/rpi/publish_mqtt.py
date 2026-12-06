"""Publish local wmbusmeters readings to MQTT and Home Assistant discovery."""

import json
import math
import os
import re
import subprocess
import time
import sys


def publish(topic, payload):
    subprocess.run(
        ["mosquitto_pub", "-q", "1", "-r", "-t", topic, "-s"],
        input=payload,
        text=True,
        encoding="utf-8",
        check=True,
        timeout=15,
    )


def load_calibration(path):
    """Read lines `<id> <dial_m3> <overlay_m3>`.

    The overlay keeps its own volume register. It is not the dial value.
    Write one line after you read the dial and the overlay at the same time,
    with no water flow between the two readings."""
    calibration = {}
    try:
        with open(path, encoding="utf-8") as handle:
            for number, raw in enumerate(handle, 1):
                text = raw.split("#", 1)[0].split()
                if not text:
                    continue
                try:
                    meter_id, dial, overlay = text
                    if not re.fullmatch(r"[a-fA-F0-9]{8}", meter_id):
                        raise ValueError
                    calibration[meter_id.lower()] = (float(dial), float(overlay))
                except ValueError:
                    print(f"{path}:{number}: pominięto błędny wiersz", file=sys.stderr)
    except FileNotFoundError:
        pass
    return calibration


def load_names(path):
    """Read lines `<id> <name with spaces>` for Home Assistant device names."""
    names = {}
    try:
        with open(path, encoding="utf-8") as handle:
            for raw in handle:
                text = raw.split("#", 1)[0].strip()
                parts = text.split(None, 1)
                if len(parts) == 2 and re.fullmatch(r"[a-z0-9_]+|[a-fA-F0-9]{8}", parts[0]):
                    names[parts[0].lower()] = parts[1].strip()
    except FileNotFoundError:
        pass
    return names


def apply_calibration(reading, calibration):
    """Return the reading with total_m3 on the dial scale, or None."""
    meter_id = reading["id"].lower()
    overlay = reading["total_m3"]
    reading = dict(reading, overlay_total_m3=overlay)
    if meter_id in calibration:
        dial, overlay_at_dial = calibration[meter_id]
        reading["total_m3"] = round(dial + (overlay - overlay_at_dial), 3)
        reading["calibrated"] = True
        # Some old overlays send a frozen register (bench test). Show a
        # calibrated meter only after its register increased from the reference.
        reading["counting"] = overlay - overlay_at_dial >= 0.0005
        if reading["total_m3"] < 0:
            return None
    else:
        reading["calibrated"] = False
    return reading


def load_virtual(path):
    """Read lines `<name_id> <main_id> <sub_id>...`.

    A virtual meter is the main meter minus the sub-meters, for a draw-off
    point without its own meter."""
    virtual = {}
    try:
        with open(path, encoding="utf-8") as handle:
            for raw in handle:
                parts = raw.split("#", 1)[0].split()
                if len(parts) >= 3 and re.fullmatch(r"[a-z0-9_]+", parts[0]) and all(
                        re.fullmatch(r"[a-fA-F0-9]{8}", x) for x in parts[1:]):
                    virtual[parts[0]] = [x.lower() for x in parts[1:]]
    except FileNotFoundError:
        pass
    return virtual


def virtual_value(inputs, totals):
    """Main minus sub-meters on the dial scale, or None until all are known.

    state_class total in HA: the value may drop a little when a sub-meter
    telegram arrives after the main one; HA counts that as a correction."""
    if any(x not in totals for x in inputs):
        return None
    return round(totals[inputs[0]] - sum(totals[x] for x in inputs[1:]), 3)


def discovery_config(meter_id, state_topic, name, state_class, model):
    entity_id = f"apator_{meter_id}_total_m3"
    return entity_id, {
        # name None: the entity takes the device name, so HA does not
        # build sensor.apator_x_apator_x (observed).
        "name": None,
        "default_entity_id": f"sensor.apator_{meter_id.lstrip('0')}",
        "unique_id": entity_id,
        "state_topic": state_topic,
        "value_template": "{{ value_json.total_m3 }}",
        "json_attributes_topic": state_topic,
        "device_class": "water",
        "state_class": state_class,
        "unit_of_measurement": "m³",
        "device": {
            "identifiers": [f"apator_{meter_id}"],
            "name": name,
            "manufacturer": "Apator",
            "model": model,
        },
    }


def main():
    discovery_prefix = os.environ.get("MQTT_DISCOVERY_PREFIX", "homeassistant")
    calibration_file = os.environ.get(
        "CALIBRATION_FILE",
        os.path.join(os.environ.get("XDG_CONFIG_HOME", "/etc/apator-gateway"), "calibration"))
    calibration = load_calibration(calibration_file)
    names = load_names(os.environ.get(
        "NAMES_FILE", os.path.join(os.path.dirname(calibration_file), "names")))
    virtual = load_virtual(os.environ.get(
        "VIRTUAL_FILE", os.path.join(os.path.dirname(calibration_file), "virtual")))
    max_age = float(os.environ.get("VIRTUAL_MAX_AGE", "3600"))
    totals = {}
    seen = {}
    highest = {}
    waiting = set()
    for line in sys.stdin:
        try:
            reading = json.loads(line)
        except ValueError:
            print(line.rstrip(), file=sys.stderr)
            continue

        if not isinstance(reading, dict) or reading.get("driver", reading.get("meter")) != "apator162":
            continue
        meter_id = reading.get("id")
        volume = reading.get("total_m3")
        if not isinstance(meter_id, str) or not re.fullmatch(r"[a-fA-F0-9]{8}", meter_id):
            continue
        if type(volume) not in (int, float) or not math.isfinite(volume) or volume < 0:
            continue

        reading = apply_calibration(reading, calibration)
        if reading is None:
            print(f"{meter_id}: odczyt poniżej kalibracji, pominięto", file=sys.stderr)
            # A rejected reading must not leave an old value for a virtual meter.
            totals.pop(meter_id.lower(), None)
            seen.pop(meter_id.lower(), None)
            continue
        previous = highest.get(meter_id.lower())
        if previous is not None and reading["total_m3"] < previous - 0.0005:
            # A meter never runs back. HA would count a drop as a new cycle.
            print(f"{meter_id}: odczyt {reading['total_m3']} mniejszy niż {previous}, pominięto",
                  file=sys.stderr)
            totals.pop(meter_id.lower(), None)
            seen.pop(meter_id.lower(), None)
            continue
        frozen = reading["calibrated"] and not reading["counting"]
        if not frozen:
            highest[meter_id.lower()] = max(previous or 0.0, reading["total_m3"])
        now = time.monotonic()
        if frozen:
            # A frozen overlay must not feed a virtual meter, also after it counted once.
            totals.pop(meter_id.lower(), None)
            seen.pop(meter_id.lower(), None)
        else:
            totals[meter_id.lower()] = reading["total_m3"]
            seen[meter_id.lower()] = now
        for vid, inputs in virtual.items():
            if meter_id.lower() not in inputs:
                continue
            value = virtual_value(inputs, totals)
            if value is None:
                continue
            oldest = max(now - seen[x] for x in inputs)
            if oldest > max_age:
                # Telegrams of all inputs must be recent, or the difference is wrong.
                continue
            topic = f"watermeters/{vid}/state"
            entity, config = discovery_config(vid, topic, names.get(vid, vid), "total",
                                              "licznik wirtualny (główny − podliczniki)")
            payload = {"id": vid, "total_m3": value, "inputs": inputs,
                       "timestamp": reading.get("timestamp"),
                       "max_input_age_s": round(oldest)}
            try:
                publish(topic, json.dumps(payload, ensure_ascii=False))
                publish(f"{discovery_prefix}/sensor/apator_wmbus/{entity}/config",
                        json.dumps(config, ensure_ascii=False))
            except (OSError, subprocess.SubprocessError) as error:
                print(f"MQTT {vid}: {error}", file=sys.stderr)
        if frozen:
            if meter_id not in waiting:
                waiting.add(meter_id)
                print(f"{meter_id}: licznik nakładki stoi na punkcie kalibracji, "
                      "czekam na przyrost", file=sys.stderr)
            continue
        line = json.dumps(reading, ensure_ascii=False)
        meter_id = meter_id.lower()
        state_topic = f"watermeters/{meter_id}/state"
        name = names.get(meter_id) or (reading.get("name") or f"Apator {meter_id}").replace("_", " ")
        entity_id, discovery = discovery_config(meter_id, state_topic, name,
                                                "total_increasing", "AT-WMBUS-16-2")
        try:
            publish(state_topic, line)
            # node_id apator_wmbus lets the broker ACL limit this account
            # to homeassistant/sensor/apator_wmbus/#.
            publish(f"{discovery_prefix}/sensor/apator_wmbus/{entity_id}/config",
                    json.dumps(discovery, ensure_ascii=False))
        except (OSError, subprocess.SubprocessError) as error:
            print(f"MQTT {meter_id}: {error}", file=sys.stderr)


if __name__ == "__main__":
    main()
