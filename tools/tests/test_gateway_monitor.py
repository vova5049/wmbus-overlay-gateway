import os
import shutil
import subprocess
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))


@unittest.skipUnless(shutil.which("tclsh"), "tclsh not installed")
class GatewayMonitorTest(unittest.TestCase):
    def test_snapshot_sequence_handling(self):
        r = subprocess.run(["tclsh", os.path.join(HERE, "gateway_monitor_test.tcl")],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
