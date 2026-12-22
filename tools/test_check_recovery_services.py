#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
import pathlib
import tempfile
import unittest
import unittest.mock

import check_recovery_services as crs

CIL = '''(genfscon sysfs "/" (u object_r sysfs ((s0) (s0))))
(genfscon sysfs "/module/x" (u object_r sysfs_x ((s0) (s0))))
(genfscon proc "/" (u object_r proc ((s0) (s0))))
'''


class FakePolicy:
    def __init__(self, denied=()):
        self.denied = denied

    def allows(self, source, target, class_, permission):
        if "missing_domain" in (source, target):
            raise ValueError("unknown type missing_domain")
        return (source, target, class_, permission) not in self.denied


class CheckRecoveryServicesTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = pathlib.Path(folder.name)
        for name in ("sh", "init", "work"):
            self.write(f"system/bin/{name}", "")
        (self.root / "system/bin/ueventd").symlink_to("init")
        self.write("plat_file_contexts", "/dev(/.*)? u:object_r:device:s0\n/dev/x.* u:object_r:x_device:s0\n"
                   "/sys/module/y/.* u:object_r:sysfs_y:s0\n")
        self.write("plat_property_contexts", "sys. u:object_r:sys_prop:s0\nsys.one u:object_r:one_prop:s0 exact bool\n")
        self.enterContext(unittest.mock.patch.dict(crs.ACCESS, {"work": [("/sys/module/x/a", "file", "write")]}))

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def problems(self, rc, denied=()):
        self.write("system/etc/init/a.rc", rc)
        return crs.check(self.root, crs.Labels(self.root, CIL), FakePolicy(denied))[2]

    def test_good_services(self):
        self.assertEqual([], self.problems("service u /system/bin/ueventd\n    seclabel u:r:ueventd:s0\n"
                                           "service w /system/bin/sh /system/bin/work\n    seclabel u:r:w:s0\n"))

    def test_init_may_not_enter(self):
        rc = "service w /system/bin/work\n    seclabel u:r:w:s0\n"
        self.assertIn("init may not enter", self.problems(rc, [("init", "w", "process", "transition")])[0])
        self.assertIn("not an entry point", self.problems(rc, [("w", "rootfs", "file", "entrypoint")])[0])

    def test_unknown_domain(self):
        self.assertIn("unknown type", self.problems("service w /system/bin/work\n    seclabel u:r:missing_domain:s0\n")[0])

    def test_no_seclabel(self):
        self.assertIn("no seclabel", self.problems("service w /system/bin/work\non boot\n    seclabel u:r:w:s0\n")[0])

    def test_missing_files(self):
        self.assertIn("not in the image", self.problems("service w /system/bin/none\n    seclabel u:r:w:s0\n")[0])
        self.assertIn("not in the image", self.problems("service w /system/bin/sh /none/work\n    seclabel u:r:w:s0\n")[0])

    def test_script_access(self):
        rc = "service w /system/bin/sh /system/bin/work\n    seclabel u:r:w:s0\n"
        self.assertIn("/sys/module/x/a", self.problems(rc, [("w", "sysfs_x", "file", "write")])[0])

    def test_script_without_list(self):
        self.write("system/bin/other", "")
        self.assertIn("no list", self.problems("service w /system/bin/sh /system/bin/other\n    seclabel u:r:w:s0\n")[0])

    def test_no_services(self):
        self.assertEqual(["no services found"], self.problems(""))

    def test_labels(self):
        labels = crs.Labels(self.root, CIL)
        for target, expected in (("/sys/module/y/a", {"sysfs", "sysfs_y"}), ("/dev/xy", {"x_device"}), ("/dev/a", {"device"}),
                                 ("prop:sys.one", {"one_prop"}), ("prop:sys.one.a", {"sys_prop"}), ("/proc/a", {"proc"})):
            self.assertEqual(expected, labels.of(target), target)


if __name__ == "__main__":
    unittest.main()
