#!/usr/bin/env python3
"""Host tests for the file-reference check in check_sheng_docs.py."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_sheng_docs as docs  # noqa: E402

TRACKED = {"tools/prepare_sheng_rom.py", "tools/build_hardware.sh", "interfaces/kernel/6.18/BoardConfig.mk"}
TOP = {"tools", "interfaces"}
NAMES = {Path(p).name for p in TRACKED}


def refs(text):
    return [ref for _, ref in docs.dangling_refs(text, TRACKED, TOP, NAMES)]


class DanglingRefs(unittest.TestCase):
    def test_existing_paths_pass(self):
        self.assertEqual(refs("Run `tools/prepare_sheng_rom.py` and tools/build_hardware.sh.\n"
                              "See interfaces/kernel/6.18/BoardConfig.mk and interfaces/kernel/6.18/.\n"), [])

    def test_missing_repo_path_fails(self):
        self.assertEqual(refs("Run `tools/package_sheng_r37.py --check`.\n"), ["tools/package_sheng_r37.py"])
        self.assertEqual(refs("| Location | `interfaces/location`: positioning. |\n"), ["interfaces/location"])

    def test_missing_script_name_fails(self):
        self.assertEqual(refs("`build_sheng_input_validator.py` built it.\n"), ["build_sheng_input_validator.py"])
        self.assertEqual(refs("`scripts/package_sheng_dolby_followup.py` packs it.\n"),
                         ["scripts/package_sheng_dolby_followup.py"])

    def test_tracked_script_name_passes(self):
        self.assertEqual(refs("`prepare_sheng_rom.py` checks inputs.\n"), [])

    def test_outside_paths_are_ignored(self):
        # ROM-tree paths, workspace reports, globs, URLs and other repos are not this tree's files.
        self.assertEqual(refs("See `art/artd/artd.cc`, `build/make/tools/releasetools/ota.py`, "
                              "`reports/device/r13-runtime/art-*`, tools/linux-x86/bin/make, "
                              "https://example.com/tools/x.py and `tools/foo-*.py`.\n"), [])

    def test_prose_slashes_and_other_repos_are_ignored(self):
        # "A/B" in prose means "A or B"; AOSP tools and paths of other repositories are not this tree's files.
        self.assertEqual(refs("During tools/Android startup the interfaces/resources change.\n"), [])
        self.assertEqual(refs("The check_elf_file.py tool passed. Check that `tools/extract-utils` is present.\n"), [])

    def test_code_fences_are_ignored(self):
        self.assertEqual(refs("```sh\npython3 tools/gone.py\n```\n"), [])


if __name__ == "__main__":
    unittest.main()
