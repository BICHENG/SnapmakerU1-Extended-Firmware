"""Exercise the shipped phone script with Node's built-in browser API stubs."""
from pathlib import Path
import shutil
import subprocess
import unittest


class PhoneRecoveryTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("node"), "Node is required for phone recovery checks")
    def test_phone_recovery(self):
        result = subprocess.run(
            ["node", "--test", str(Path(__file__).with_suffix(".cjs"))],
            capture_output=True, text=True, timeout=20)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
