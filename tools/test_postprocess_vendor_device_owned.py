#!/usr/bin/env python3
"""Check removal of vendor declarations for device-built blobs."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from postprocess_vendor import remove_device_owned_modules  # noqa: E402

BEFORE = '''soong_namespace {
}

cc_prebuilt_library_shared {
    name: "libfoo",
    srcs: ["proprietary/vendor/lib64/libfoo.so"],
}

cc_prebuilt_library_shared {
    name: "libqti-perfd-client",
    target: {
        android_arm64: {
            srcs: ["proprietary/vendor/lib64/libqti-perfd-client.so"],
        },
    },
}

cc_prebuilt_library_shared {
    name: "libqti-perfd-client-foo",
    srcs: ["proprietary/vendor/lib64/libqti-perfd-client-foo.so"],
}

cc_prebuilt_binary {
    name: "android.hardware.gatekeeper@1.0-service-qti",
    srcs: ["proprietary/vendor/bin/hw/android.hardware.gatekeeper@1.0-service-qti"],
}
'''

AFTER = '''soong_namespace {
}

cc_prebuilt_library_shared {
    name: "libfoo",
    srcs: ["proprietary/vendor/lib64/libfoo.so"],
}

cc_prebuilt_library_shared {
    name: "libqti-perfd-client-foo",
    srcs: ["proprietary/vendor/lib64/libqti-perfd-client-foo.so"],
}

'''


class RemoveDeviceOwnedModulesTest(unittest.TestCase):
    def test_removes_only_exact_names(self):
        self.assertEqual(remove_device_owned_modules(BEFORE), AFTER)

    def test_absent_modules_are_a_no_op(self):
        self.assertEqual(remove_device_owned_modules(AFTER), AFTER)

    def test_idempotent(self):
        once = remove_device_owned_modules(BEFORE)
        self.assertEqual(remove_device_owned_modules(once), once)

    def test_duplicate_declaration_is_an_error(self):
        block = ('cc_prebuilt_binary {\n    name: "android.hardware.gatekeeper@1.0-service-qti",\n'
                 '}\n')
        with self.assertRaises(ValueError):
            remove_device_owned_modules('x {\n}\n\n' + block + '\n' + block)


if __name__ == '__main__':
    unittest.main()
