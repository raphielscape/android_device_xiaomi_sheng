#!/usr/bin/env python3
"""Check that the GKI release fragment matches the kernel's KMI identity."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[4]
FRAGMENT = ROOT / 'device/xiaomi/sheng/interfaces/kernel/6.18/gki-release.config'
CONSTANTS = ROOT / 'kernel/xiaomi/sheng/build.config.constants'


def constants():
    values = {}
    for line in CONSTANTS.read_text().splitlines():
        match = re.match(r'^([A-Z_]+)=(.*)$', line.strip())
        if match:
            values[match.group(1)] = match.group(2).strip('"\'')
    return values


class GkiReleaseTest(unittest.TestCase):
    def test_localversion_matches_branch_and_kmi_generation(self):
        values = constants()
        android_release = re.fullmatch(r'(android\d+)-\d+\.\d+', values['BRANCH']).group(1)
        localversion = re.search(r'^CONFIG_LOCALVERSION="([^"]*)"$', FRAGMENT.read_text(), re.M)
        self.assertIsNotNone(localversion, 'gki-release.config must set CONFIG_LOCALVERSION')
        # libkver parses <w>.<x>.<y>-android<N>-<generation> and allows a suffix.
        self.assertRegex(localversion.group(1),
                         rf'^-{android_release}-{values["KMI_GENERATION"]}(-|$)')


if __name__ == '__main__':
    unittest.main()
