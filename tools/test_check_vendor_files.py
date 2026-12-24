#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Host test of check_vendor_files.py with a small tree."""
import contextlib
import io
import json
import os
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_vendor_files as check


class VendorFilesTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.addCleanup(os.chdir, os.getcwd())
        os.chdir(folder.name)
        self.device = Path(folder.name, 'device')
        self.put('device/proprietary-files.txt', '# Test\n-vendor/a.so;OPTION|1234\nvendor/old.so:vendor/new.so\n'
                 'vendor/fixed.so\nvendor/tool;EXTRACT_ONLY\n')
        for name in ('a', 'new', 'fixed'):
            self.put(f'{check.BLOBS}/vendor/{name}.so', name)
            self.put(f'{check.PRODUCT}/vendor/{name}.so', name)
        self.put(f'{check.VENDOR}/Android.bp', 'srcs: ["proprietary/vendor/a.so"] srcs: [":fixed_so"]')
        self.modules({})

    def put(self, name, text):
        Path(name).parent.mkdir(parents=True, exist_ok=True)
        Path(name).write_text(text)

    def modules(self, owners):
        self.put(f'{check.PRODUCT}/module-info.json', json.dumps({
            path: {'installed': [f'{check.PRODUCT}/{path}'], 'path': [owner]} for path, owner in owners.items()}))

    def problems(self):
        out = io.StringIO()
        with mock.patch.object(check, 'DEVICE', self.device), mock.patch.object(sys, 'argv', ['check']), \
                contextlib.redirect_stdout(out), self.assertRaises(SystemExit) as end:
            check.main()
        lines = [line for line in out.getvalue().splitlines() if line and not line.startswith('expected')][:-1]
        self.assertEqual(bool(lines), end.exception.code)
        return lines

    def test_same_files(self):
        self.assertEqual(self.problems(), [])

    def test_unknown_source_module(self):
        self.put(f'{check.PRODUCT}/vendor/a.so', 'sample')
        self.modules({'vendor/a.so': 'frameworks/ex/sample'})
        self.assertEqual(self.problems(), ['vendor/a.so: replaced by frameworks/ex/sample'])

    def test_expected_source_module(self):
        self.put(f'{check.PRODUCT}/vendor/a.so', 'source')
        self.modules({'vendor/a.so': 'external/json-c'})
        self.assertEqual(self.problems(), [])
        self.modules({'vendor/a.so': 'external/json-c-other'})
        self.assertEqual(len(self.problems()), 1)

    def test_vendor_module_may_change_only_a_fixed_file(self):
        for name in ('a', 'fixed'):
            self.put(f'{check.PRODUCT}/vendor/{name}.so', 'changed')
        self.modules({f'vendor/{name}.so': str(check.VENDOR) for name in ('a', 'fixed')})
        self.assertEqual(self.problems(), [f'vendor/a.so: replaced by {check.VENDOR}'])

    def test_missing_files(self):
        Path(check.PRODUCT, 'vendor/a.so').unlink()
        Path(check.BLOBS, 'vendor/new.so').unlink()
        self.assertEqual(self.problems(), ['vendor/a.so: not in the image',
                                           f'vendor/new.so: not in {check.VENDOR}'])

    def test_arm32_library_must_not_be_in_the_image(self):
        header = '\x7fELF\x01' + '\0' * 13 + '\x28\0'
        self.put(f'{check.BLOBS}/vendor/a.so', header)
        self.put(f'{check.PRODUCT}/vendor/a.so', header)
        self.assertEqual(self.problems(), ['vendor/a.so: a 32-bit library in a 64-bit image'])
        Path(check.PRODUCT, 'vendor/a.so').unlink()
        self.assertEqual(self.problems(), [])

    def test_dsp_library_must_be_in_the_image(self):
        self.put(f'{check.BLOBS}/vendor/a.so', '\x7fELF\x01' + '\0' * 13 + '\x7f\0')
        Path(check.PRODUCT, 'vendor/a.so').unlink()
        self.assertEqual(self.problems(), ['vendor/a.so: not in the image'])

    def test_a_new_signature_is_no_difference(self):
        for name, signature in (('a.apk', '1'), ('b.apk', '2')):
            with zipfile.ZipFile(name, 'w') as package:
                package.writestr('classes.dex', 'code')
                package.writestr('META-INF/CERT.RSA', signature)
        self.assertEqual(check.contents(Path('a.apk')), check.contents(Path('b.apk')))


if __name__ == '__main__':
    unittest.main()
