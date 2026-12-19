#!/usr/bin/env python3
"""Check every mac_permissions.xml in the tree against the Android 17 QPR2 parser.

SELinuxMMAC (frameworks/base/services/core/java/com/android/server/pm/SELinuxMMAC.java) ignores a
<package> tag when the flag `ignore_mac_permissions_package` is enabled (release config cp4a: ENABLED,
READ_ONLY). A <signer> then needs a direct <seinfo> and at least one cert. A signer with neither makes
Policy.build() throw, PackageManagerService fails with "Unable to load SELinux MMAC policy", and the
system_server crash loop never ends.
"""
import pathlib
import sys
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parents[1]


def check(path: pathlib.Path) -> list[str]:
    errors = []
    for signer in ET.parse(path).getroot().iter("signer"):
        name = path.relative_to(ROOT) if path.is_relative_to(ROOT) else path
        if signer.find("package") is not None:
            errors.append(f"{name}: <package> tag in <signer>; QPR2 ignores it, use a direct <seinfo>")
        has_cert = signer.get("signature") or signer.find("cert") is not None
        if not has_cert:
            errors.append(f"{name}: <signer> has no signature or <cert>")
        if signer.find("seinfo") is None:
            errors.append(f"{name}: <signer> has no direct <seinfo>")
    return errors


def main() -> int:
    files = sorted(p for p in ROOT.rglob("mac_permissions.xml") if ".git" not in p.parts)
    if not files:
        print("FAIL: no mac_permissions.xml found")
        return 1
    errors = [e for f in files for e in check(f)]
    for e in errors:
        print("FAIL:", e)
    if not errors:
        print(f"PASS: {len(files)} mac_permissions.xml file(s) use direct seinfo per signer")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
