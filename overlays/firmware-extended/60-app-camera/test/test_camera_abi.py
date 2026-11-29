"""Reject incompatible camera stacks before a firmware image is produced."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / 'scripts/03-check-camera-abi.sh'
SYMBOLS = 'v4l2_open v4l2_close v4l2_ioctl v4l2_mmap v4l2_munmap'.split()


@unittest.skipUnless(os.name == 'posix', 'Linux build script')
class CameraAbiTests(unittest.TestCase):
    def check(self, needed='libv4l2.so.0', imports=SYMBOLS, exports=SYMBOLS):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / 'imports').write_text(''.join(' U %s\n' % s for s in imports))
            (root / 'exports').write_text(''.join('000010 T %s\n' % s for s in exports))
            (root / 'needed').write_text(' (NEEDED) Shared library: [%s]\n' % needed)
            commands = {'nm': 'case "$2" in --undefined-only) cat "$FIXTURE/imports";; *) cat "$FIXTURE/exports";; esac',
                        'readelf': 'cat "$FIXTURE/needed"'}
            for name, body in commands.items():
                tool = root / ('fixture-' + name)
                tool.write_text('#!/bin/sh\n' + body + '\n')
                tool.chmod(0o755)
            return subprocess.run(['bash', str(SCRIPT), str(root)], capture_output=True, text=True,
                                  env=dict(os.environ, FIXTURE=str(root), CROSS_COMPILE=str(root / 'fixture-')))

    def test_v4l2_stack_with_all_hooks(self):
        result = self.check()
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_rockit_rejected_even_if_usb_still_imports_v4l2(self):
        result = self.check(needed='librockit.so')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Rockit', result.stderr)

    def test_missing_stock_entry_rejected(self):
        result = self.check(imports=SYMBOLS[:-1])
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('v4l2_munmap', result.stderr)

    def test_incomplete_adapter_rejected(self):
        result = self.check(exports=SYMBOLS[1:])
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('v4l2_open', result.stderr)

    def test_versioned_imports_accepted(self):
        result = self.check(imports=[symbol + '@LIBV4L2_0' for symbol in SYMBOLS])
        self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == '__main__':
    unittest.main()
