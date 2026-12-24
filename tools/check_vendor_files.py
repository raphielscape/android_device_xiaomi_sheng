#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check that each file of proprietary-files.txt is in the image, or that we know why not.

If a source module has the name of a vendor module, Soong can install the source module and gives no
message. The file in the image is then different from the vendor file. This happened with
androidx.camera.extensions.impl: the image had the sample of frameworks/ex.

Run it at the top of the source tree: check_vendor_files.py [PRODUCT_DIR]
"""
import collections
import json
import os
import sys
import zipfile
from pathlib import Path

DEVICE = Path(__file__).resolve().parents[1]
PRODUCT = 'out/target/product/sheng'
VENDOR = Path('vendor/xiaomi/sheng')
BLOBS = VENDOR / 'proprietary'

# The directory of the source module that may replace a vendor file, and the reason.
REPLACED_BY = {
    'device/xiaomi/sheng': 'our module: compatibility fixes and the audio tuning',
    'hardware/qcom-caf/sm8550/audio': 'the audio HAL comes from source',
    'hardware/qcom-caf/sm8550/display': 'the display HAL comes from source',
    'vendor/qcom/opensource/libvmmem': 'the display HAL links to it',
    'external/json-c': 'our source of libjson',
    'frameworks/av/camera/ndk': 'the vendor file needs the HIDL camera service, which Android 17 does not have',
}

# A changed or missing file without a source module, and the reason.
KNOWN = {
    'odm/etc/dolby/dax-default.xml': 'aosp_sheng.mk installs configs/audio/dax-default.xml',
    'odm/firmware/n81a_nova_thp_config.ini': 'aosp_sheng.mk installs configs/touch/n81a_nova_thp_config.ini',
    'odm/lib/libXMFaceFocus.so': 'a 64-bit file in the 32-bit folder, the same file is in odm/lib64',
    'odm/lib/libmiaio_aio_inst_seg.so': 'a 64-bit file in the 32-bit folder, the same file is in odm/lib64',
    'odm/lib/libmialgo_ai_vision.so': 'a 64-bit file in the 32-bit folder, the same file is in odm/lib64',
}


def is_arm32_library(path):
    """The image has no 32-bit ARM libraries. The 32-bit programs of the DSP are not for ARM."""
    with path.open('rb') as file:
        header = file.read(20)
    return path.suffix == '.so' and header[:5] == b'\x7fELF\x01' and header[18:20] == b'\x28\x00'


def listed_files(text):
    """Return the installed paths of proprietary-files.txt."""
    for line in text.splitlines():
        entry, *options = line.split('#', 1)[0].strip().split('|', 1)[0].split(';')
        if entry and 'EXTRACT_ONLY' not in options:
            yield entry.lstrip('-').split(':')[-1]


def contents(path):
    """The build signs an APK again and can change the order of its files."""
    if path.suffix not in ('.apk', '.jar'):
        return path.read_bytes()
    with zipfile.ZipFile(path) as package:
        return sorted((i.filename, i.CRC) for i in package.infolist() if not i.filename.startswith('META-INF/'))


def owners(module_info):
    """Return {installed path: directories of the modules}."""
    result = collections.defaultdict(set)
    for module in json.loads(module_info.read_text()).values():
        for path in module.get('installed', ()):
            result[path.split(PRODUCT + '/')[-1]].update(module.get('path', ()))
    return result


def reason(path, directories, vendor_modules):
    if path in KNOWN:
        return KNOWN[path]
    for directory in directories:
        # The vendor module can have a source that the device tree fixes. A module with the vendor
        # file itself as the source must install this file.
        if directory == str(VENDOR) and f'"proprietary/{path}"' not in vendor_modules:
            return 'postprocess_vendor.py selects a fixed file'
        for source, why in REPLACED_BY.items():
            if directory == source or directory.startswith(source + '/'):
                return why
    return None


def main():
    product = Path(sys.argv[1] if len(sys.argv) > 1 else PRODUCT)
    vendor_modules = (VENDOR / 'Android.bp').read_text()
    installed_by = owners(Path(PRODUCT, 'module-info.json'))
    count, expected, problems = 0, collections.Counter(), []
    for path in listed_files((DEVICE / 'proprietary-files.txt').read_text()):
        blob, image = BLOBS / path, product / path
        count += 1
        if not blob.is_file():
            problems.append(f'{path}: not in {VENDOR}')
            continue
        if is_arm32_library(blob):
            if os.path.lexists(image):
                problems.append(f'{path}: a 32-bit library in a 64-bit image')
            else:
                expected['a 32-bit library, the image has 64 bits only'] += 1
            continue
        if image.is_file() and contents(blob) == contents(image):
            continue
        why = reason(path, installed_by[path], vendor_modules) if os.path.lexists(image) or path in KNOWN else None
        if why:
            expected[why] += 1
        elif not os.path.lexists(image):
            problems.append(f'{path}: not in the image')
        else:
            problems.append(f"{path}: replaced by {', '.join(sorted(installed_by[path])) or 'an unknown module'}")
    print('\n'.join(problems))
    for why, number in expected.most_common():
        print(f'expected: {number} {why}')
    print(f'{count} vendor files, {sum(expected.values())} replaced as expected, {len(problems)} problems')
    sys.exit(bool(problems))


if __name__ == '__main__':
    main()
