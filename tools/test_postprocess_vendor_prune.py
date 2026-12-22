#!/usr/bin/env python3
"""Check that vendor declarations follow proprietary-files.txt."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from postprocess_vendor import listed_blobs, prune_unlisted_blobs  # noqa: E402

BP = '''soong_namespace {
}

cc_prebuilt_library_shared {
    name: "libkept",
    srcs: ["proprietary/vendor/lib64/libkept.so"],
}

cc_prebuilt_library_shared {
    name: "libgone",
    target: {
        android_arm: {
            srcs: ["proprietary/vendor/lib/libgone.so"],
        },
        android_arm64: {
            srcs: ["proprietary/vendor/lib64/libgone.so"],
        },
    },
    compile_multilib: "both",
}

cc_prebuilt_library_shared {
    name: "libarm64only",
    target: {
        android_arm: {
            srcs: ["proprietary/odm/lib/libarm64only.so"],
        },
        android_arm64: {
            srcs: ["proprietary/odm/lib64/libarm64only.so"],
        },
    },
    compile_multilib: "both",
}

cc_prebuilt_binary {
    name: "device-built-replacement",
    srcs: [":sheng_source_module"],
}
'''

MK = '''PRODUCT_COPY_FILES += \\
    vendor/xiaomi/sheng/proprietary/vendor/etc/kept.xml:$(TARGET_COPY_OUT_VENDOR)/etc/kept.xml \\
    vendor/xiaomi/sheng/proprietary/vendor/etc/init/gone.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/gone.rc

PRODUCT_PACKAGES += \\
    libarm64only \\
    libkept \\
    libgone
'''

LISTED = {
    'vendor/lib64/libkept.so',
    'odm/lib64/libarm64only.so',
    'vendor/etc/kept.xml',
}


class PruneUnlistedBlobsTest(unittest.TestCase):
    def setUp(self):
        self.bp, self.mk = prune_unlisted_blobs(BP, MK, LISTED)

    def test_removes_modules_without_listed_sources(self):
        self.assertNotIn('libgone', self.bp)
        self.assertIn('name: "libkept"', self.bp)
        self.assertIn('}\n\ncc_prebuilt_library_shared {\n    name: "libarm64only"', self.bp)

    def test_disables_only_unlisted_architectures(self):
        module = self.bp[self.bp.index('name: "libarm64only"'):]
        self.assertIn('android_arm: {\n            enabled: false,\n            srcs: '
                      '["proprietary/odm/lib/libarm64only.so"]', module)
        self.assertIn('android_arm64: {\n            srcs: ["proprietary/odm/lib64/'
                      'libarm64only.so"]', module)
        self.assertEqual(self.bp.count('enabled: false'), 1)

    def test_keeps_modules_without_proprietary_sources(self):
        self.assertIn('name: "device-built-replacement"', self.bp)
        self.assertIn('soong_namespace {', self.bp)

    def test_prunes_makefile_and_keeps_line_continuations_valid(self):
        self.assertEqual(self.mk, '''PRODUCT_COPY_FILES += \\
    vendor/xiaomi/sheng/proprietary/vendor/etc/kept.xml:$(TARGET_COPY_OUT_VENDOR)/etc/kept.xml

PRODUCT_PACKAGES += \\
    libarm64only \\
    libkept
''')

    def test_idempotent(self):
        self.assertEqual(prune_unlisted_blobs(self.bp, self.mk, LISTED), (self.bp, self.mk))

    def test_current_extraction_is_unchanged(self):
        everything = LISTED | {'vendor/lib/libgone.so', 'vendor/lib64/libgone.so',
                               'odm/lib/libarm64only.so', 'vendor/etc/init/gone.rc'}
        self.assertEqual(prune_unlisted_blobs(BP, MK, everything), (BP, MK))


class InputOnlyBlobsTest(unittest.TestCase):
    def test_vendor_makefile_does_not_install_the_inputs(self):
        blob = 'odm/etc/audio/misound_res_spk.bin'
        line = f'    vendor/xiaomi/sheng/proprietary/{blob}:$(TARGET_COPY_OUT_ODM)/etc/audio/misound_res_spk.bin'
        mk = 'PRODUCT_COPY_FILES += \\\n' + line + '\n'
        self.assertNotIn(blob, prune_unlisted_blobs(BP, mk, LISTED | {blob})[1])


class ListedBlobsTest(unittest.TestCase):
    def test_parses_destinations_flags_and_comments(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'proprietary-files.txt'
            path.write_text('# comment\n\n'
                            'odm/etc/NOTICE.xml.gz:odm/etc/NOTICE.stock.xml.gz\n'
                            'odm/lib/sqlite3.so;MODULE=sqlite3-sheng\n'
                            '-vendor/lib64/libpinned.so|0123abcd\n')
            self.assertEqual(listed_blobs(path), {
                'odm/etc/NOTICE.xml.gz', 'odm/etc/NOTICE.stock.xml.gz',
                'odm/lib/sqlite3.so', 'vendor/lib64/libpinned.so'})


if __name__ == '__main__':
    unittest.main()
