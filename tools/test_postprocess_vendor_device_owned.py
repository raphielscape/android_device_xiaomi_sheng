#!/usr/bin/env python3
"""Check vendor declaration fixups for device-built and ARM64-only blobs."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from postprocess_vendor import disable_arm32_variants, remove_device_owned_modules  # noqa: E402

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


CIT = '''cc_prebuilt_library_shared {
    name: "libssccalapi@2.0",
    target: {
        android_arm: {
            srcs: ["proprietary/odm/lib/libssccalapi@2.0.so"],
        },
        android_arm64: {
            srcs: ["proprietary/odm/lib64/libssccalapi@2.0.so"],
        },
    },
    compile_multilib: "both",
}

cc_prebuilt_library_shared {
    name: "libother",
    target: {
        android_arm: {
            srcs: ["proprietary/vendor/lib/libother.so"],
        },
    },
}
'''


class DisableArm32VariantsTest(unittest.TestCase):
    def test_disables_only_the_arm32_variant_of_listed_modules(self):
        out = disable_arm32_variants(CIT)
        cit, other = out.split('cc_prebuilt_library_shared {\n    name: "libother"')
        self.assertIn('android_arm: {\n            enabled: false,\n            srcs: '
                      '["proprietary/odm/lib/libssccalapi@2.0.so"]', cit)
        self.assertIn('android_arm64: {\n            srcs: ["proprietary/odm/lib64/'
                      'libssccalapi@2.0.so"]', cit)
        self.assertNotIn('enabled', other)

    def test_idempotent(self):
        once = disable_arm32_variants(CIT)
        self.assertEqual(disable_arm32_variants(once), once)
        self.assertEqual(once.count('enabled: false'), 1)


if __name__ == '__main__':
    unittest.main()
