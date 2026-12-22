#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check the values between the stylus service and the pen page of Settings."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

DEVICE = Path(__file__).resolve().parents[1]
STYLUS = DEVICE/'interfaces/input/stylus'
CONTROLS = DEVICE/'interfaces/input/pen/common/org/lineageos/sheng/pen/controls'


def enum_source(aidl):
    """The Java backend of AIDL makes the same constants for an enum."""
    name = aidl.stem
    values = re.findall(r'^\s*(\w+) = (\d+),', aidl.read_text(), re.M)
    if not values:
        raise SystemExit(f'No values in {aidl}')
    fields = ''.join(f'int {key} = {value};' for key, value in values)
    return f'package com.helluva.accessory; public @interface {name} {{{fields}}}'


def main():
    root = Path(os.environ.get('SHENG_ROM_ROOT', '/root/sheng-pixelos/android'))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--interface', type=Path, default=root/'frameworks/libs/helluvaAccessory',
                        help='checkout of helluvaAccessory')
    args = parser.parse_args()
    jdk = root/'prebuilts/jdk/jdk21/linux-x86/bin'
    aidl = args.interface/'aidl/com/helluva/accessory'
    sources = [CONTROLS/f'{name}.java' for name in ('PenControls', 'PenAppOverrides')]
    sources += [STYLUS/f'src/org/lineageos/sheng/stylus/{name}.java'
                for name in ('PenCapabilities', 'PenInformation', 'PenModel', 'PenFeatureCommands')]
    sources.append(STYLUS/'tests/PenCapabilitiesTest.java')
    with tempfile.TemporaryDirectory(prefix='sheng-pen-settings-') as directory:
        work = Path(directory)
        for name in ('PenAction', 'PenGesture'):
            source = work/f'{name}.java'
            source.write_text(enum_source(aidl/f'{name}.aidl'))
            sources.append(source)
        subprocess.run([jdk/'javac', '-encoding', 'UTF-8', '-d', work/'classes', *sources], check=True)
        subprocess.run([jdk/'java', '-cp', work/'classes',
                        'org.lineageos.sheng.stylus.PenCapabilitiesTest'], check=True)


if __name__ == '__main__':
    main()
