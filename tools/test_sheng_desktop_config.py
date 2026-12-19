#!/usr/bin/env python3
"""Check the framework settings that desktop mode needs (docs/DESKTOP_MODE.md).

AOSP rule (source.android.com/docs/core/display/multi-window): `config_isDesktopModeSupported` is the
master switch, and `config_canInternalDisplayHostDesktops` lets the built-in display host desktops.
`persist.wm.debug.desktop_mode_enforce_device_restrictions=false` hides a missing key, so the keys must
be set in the overlay itself.
"""
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parents[1]
OVERLAY = ROOT / "overlay/FrameworkResOverlaySheng/res/values/tablet-mode.xml"
SYSTEM_PROP = ROOT / "properties/system.prop"

REQUIRED = {
    "config_isDesktopModeSupported": "true",
    "config_canInternalDisplayHostDesktops": "true",
    "config_enterDesktopByDefaultOnFreeformDisplay": "true",
    "config_isDesktopModeDevOptionSupported": "false",
    "config_maxDesktopWindowingActiveTasks": "6",
}


def main() -> int:
    errors = []
    values = {e.get("name"): (e.text or "").strip() for e in ET.parse(OVERLAY).getroot()}
    for name, want in REQUIRED.items():
        if values.get(name) != want:
            errors.append(f"{OVERLAY.name}: {name} is {values.get(name)!r}, expected {want!r}")

    prop = SYSTEM_PROP.read_text()
    m = re.search(r"((?:^#.*\n)+)persist\.wm\.debug\.desktop_mode_enforce_device_restrictions=(\w+)", prop, re.M)
    if m and "launcher" not in m.group(1).lower():
        errors.append("system.prop: the enforce-restrictions override has no comment that names the launcher")

    for e in errors:
        print("FAIL:", e)
    if not errors:
        print(f"PASS: {len(REQUIRED)} desktop overlay keys are set; override comment present")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
