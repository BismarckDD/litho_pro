"""Contract checks and optional real-engine validation; no simulated solver."""
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from worker import solve, validate


class ContractTest(unittest.TestCase):
    def test_invalid_requests(self):
        for patch in ({"protocol": 2}, {"order": 99}, {"opening_nm": 400},
                      {"wavelength_nm": float("nan")}, {"na": 1.1},
                      {"samples_y": True}, {"pattern": "contact"}, {"unknown": 1}):
            with self.subTest(patch=patch), self.assertRaises(ValueError):
                validate({"protocol": 1} | patch)

    def test_cli_error_is_json(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "request.json"
            path.write_text('{"protocol":2}', encoding="utf-8")
            proc = subprocess.run([sys.executable, str(Path(__file__).with_name("worker.py")),
                                   "--request", str(path)], capture_output=True, text=True, timeout=20)
            self.assertNotEqual(proc.returncode, 0)
            reply = json.loads(proc.stdout)
            self.assertFalse(reply["ok"])
            self.assertIn("protocol", reply["error"])


@unittest.skipUnless(os.environ.get("LITHOPRO_TEST_ENGINE"), "Set LITHOPRO_TEST_ENGINE to run real RCWA")
class EngineTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, os.environ["LITHOPRO_TEST_ENGINE"])

    def test_openframe(self):
        result = solve({"protocol": 1, "pattern": "openframe"})
        self.assertLess(abs(result["minimum"]-1), 1e-10)
        self.assertLess(abs(result["maximum"]-1), 1e-10)
        self.assertLess(result["contrast"], 1e-10)

    def test_pattern_and_convergence(self):
        import numpy as np
        low = solve({"protocol": 1, "order": 5})
        high = solve({"protocol": 1, "order": 9})
        higher = solve({"protocol": 1, "order": 13})
        a, b, c = [np.array(r["intensity"]) for r in (low, high, higher)]
        self.assertGreater(high["contrast"], .1)
        self.assertTrue(np.isfinite(b).all())
        self.assertLess(np.max(abs(b-c)), .05)
        self.assertLess(np.max(abs(b-c)), np.max(abs(a-b)))
        np.testing.assert_allclose(b, b[:, ::-1], atol=1e-9)
        np.testing.assert_allclose(b, np.broadcast_to(b[0], b.shape), atol=1e-10)
        self.assertAlmostEqual(high["x_nm"][0]+high["x_nm"][-1], 0.)


if __name__ == "__main__":
    unittest.main()
