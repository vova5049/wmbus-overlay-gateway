import importlib.util
import os
import tempfile
import unittest

spec = importlib.util.spec_from_file_location(
    "publish_mqtt",
    os.path.join(os.path.dirname(__file__), "..", "..", "deploy", "rpi", "publish_mqtt.py"))
publish_mqtt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(publish_mqtt)


class CalibrationTest(unittest.TestCase):
    def setUp(self):
        handle = tempfile.NamedTemporaryFile("w", delete=False)
        handle.write("# id dial overlay\n12345678 14.506 163.3\nzly wiersz\n")
        handle.close()
        self.path = handle.name

    def tearDown(self):
        os.unlink(self.path)

    def test_load(self):
        self.assertEqual(publish_mqtt.load_calibration(self.path), {"12345678": (14.506, 163.3)})

    def test_missing_file(self):
        self.assertEqual(publish_mqtt.load_calibration(self.path + ".none"), {})

    def test_offset(self):
        cal = publish_mqtt.load_calibration(self.path)
        out = publish_mqtt.apply_calibration({"id": "12345678", "total_m3": 163.325}, cal)
        self.assertEqual(out["total_m3"], 14.531)
        self.assertEqual(out["overlay_total_m3"], 163.325)
        self.assertTrue(out["calibrated"])

    def test_counting_flag(self):
        cal = publish_mqtt.load_calibration(self.path)
        frozen = publish_mqtt.apply_calibration({"id": "12345678", "total_m3": 163.3}, cal)
        self.assertFalse(frozen["counting"])
        moved = publish_mqtt.apply_calibration({"id": "12345678", "total_m3": 163.301}, cal)
        self.assertTrue(moved["counting"])

    def test_decrease_is_not_counting(self):
        cal = publish_mqtt.load_calibration(self.path)
        lower = publish_mqtt.apply_calibration({"id": "12345678", "total_m3": 163.2}, cal)
        self.assertFalse(lower["counting"])

    def test_uncalibrated_passthrough(self):
        out = publish_mqtt.apply_calibration({"id": "12345679", "total_m3": 24.483}, {})
        self.assertEqual(out["total_m3"], 24.483)
        self.assertFalse(out["calibrated"])

    def test_below_reference_rejected(self):
        cal = {"12345678": (0.001, 163.3)}
        self.assertIsNone(publish_mqtt.apply_calibration({"id": "12345678", "total_m3": 160.0}, cal))


class NamesTest(unittest.TestCase):
    def test_load_names(self):
        handle = tempfile.NamedTemporaryFile("w", delete=False, encoding="utf-8")
        handle.write("# komentarz\n12345600 Woda – cały dom  # główny\nzly\n")
        handle.close()
        try:
            self.assertEqual(publish_mqtt.load_names(handle.name), {"12345600": "Woda – cały dom"})
        finally:
            os.unlink(handle.name)


class VirtualTest(unittest.TestCase):
    def test_value(self):
        inputs = ["12345600", "12345601", "12345602"]
        self.assertIsNone(publish_mqtt.virtual_value(inputs, {"12345600": 549.6}))
        totals = {"12345600": 549.6, "12345601": 137.8, "12345602": 89.3}
        self.assertEqual(publish_mqtt.virtual_value(inputs, totals), 322.5)

    def test_load(self):
        handle = tempfile.NamedTemporaryFile("w", delete=False)
        handle.write("# x\nhot_water 12345600 12345601\nZLE 12345600 1\n")
        handle.close()
        try:
            self.assertEqual(publish_mqtt.load_virtual(handle.name),
                             {"hot_water": ["12345600", "12345601"]})
        finally:
            os.unlink(handle.name)


if __name__ == "__main__":
    unittest.main()


class MainLoopTest(unittest.TestCase):
    """main() with a fake MQTT publisher: frozen and stale inputs of a virtual meter."""

    def run_main(self, lines, cal="", virtual="", clock=None, max_age="3600"):
        import io
        import json
        import sys
        from unittest import mock
        d = tempfile.mkdtemp()
        for name, body in (("calibration", cal), ("virtual", virtual), ("names", "")):
            with open(os.path.join(d, name), "w") as f:
                f.write(body)
        sent = []
        env = {"CALIBRATION_FILE": os.path.join(d, "calibration"), "VIRTUAL_MAX_AGE": max_age}
        stdin = io.StringIO("".join(json.dumps(x) + "\n" for x in lines))
        ticks = iter(clock or [0.0] * 100)
        with mock.patch.dict(os.environ, env), mock.patch.object(sys, "stdin", stdin), \
                mock.patch.object(publish_mqtt, "publish", lambda t, p: sent.append((t, json.loads(p)))), \
                mock.patch.object(publish_mqtt.time, "monotonic", lambda: next(ticks)):
            publish_mqtt.main()
        return [p for t, p in sent if t.endswith("/state")]

    def reading(self, meter_id, total):
        return {"driver": "apator162", "id": meter_id, "total_m3": total, "timestamp": "t"}

    def test_frozen_input_blocks_virtual(self):
        states = self.run_main([self.reading("12345600", 10.0), self.reading("12345601", 163.3)],
                               cal="12345601 1.0 163.3\n", virtual="hot 12345600 12345601\n")
        self.assertEqual([p["id"] for p in states], ["12345600"])

    def test_input_back_at_reference_blocks_virtual(self):
        states = self.run_main([self.reading("12345601", 163.4), self.reading("12345600", 10.0),
                                self.reading("12345601", 163.3), self.reading("12345600", 10.5)],
                               cal="12345601 1.0 163.3\n", virtual="hot 12345600 12345601\n")
        hot = [p["total_m3"] for p in states if p["id"] == "hot"]
        self.assertEqual(hot, [8.9])

    def test_rejected_input_blocks_virtual(self):
        states = self.run_main([self.reading("12345601", 163.4), self.reading("12345600", 10.0),
                                self.reading("12345601", 100.0), self.reading("12345600", 10.5)],
                               cal="12345601 1.0 163.3\n", virtual="hot 12345600 12345601\n")
        hot = [p["total_m3"] for p in states if p["id"] == "hot"]
        self.assertEqual(hot, [8.9])

    def test_drop_is_not_published(self):
        states = self.run_main([self.reading("12345601", 115.0), self.reading("12345601", 100.2),
                                self.reading("12345601", 115.1)], cal="12345601 20.0 100.0\n")
        self.assertEqual([p["total_m3"] for p in states], [35.0, 35.1])

    def test_stale_input_blocks_virtual(self):
        states = self.run_main([self.reading("12345601", 2.0), self.reading("12345600", 10.0)],
                               virtual="hot 12345600 12345601\n", clock=[0.0, 5000.0], max_age="3600")
        self.assertNotIn("hot", [p["id"] for p in states])

    def test_fresh_inputs_publish_virtual(self):
        states = self.run_main([self.reading("12345601", 2.0), self.reading("12345600", 10.0)],
                               virtual="hot 12345600 12345601\n", clock=[0.0, 10.0])
        hot = [p for p in states if p["id"] == "hot"]
        self.assertEqual(hot[0]["total_m3"], 8.0)
        self.assertEqual(hot[0]["max_input_age_s"], 10)
