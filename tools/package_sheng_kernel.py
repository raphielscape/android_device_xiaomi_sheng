#!/usr/bin/env python3
"""Make the prebuilt kernel package that the platform build uses.

The platform does not build the kernel. Build the kernel first, then run this tool on the product
output of that build. It writes the package of device/xiaomi/sheng-kernels/<version>:

  Image, kernel.config, kernel.release   the kernel and its identity
  dtb/, dtbo.img                         the board device trees
  modules/*.ko                           one copy of each module
  vendor_dlkm.modules.load, ...          the load list of each partition
  kernel-headers/                        the cleaned UAPI headers
  Android.bp                             the header module

A module that is in more than one partition must have the same code in each of them. Only the
appended signatures may differ, because the platform build can sign a module again.
"""
import argparse
import hashlib
import shutil
import subprocess
from pathlib import Path

PARTITIONS = {
    'vendor_dlkm': 'vendor_dlkm/lib/modules',
    'system_dlkm': 'system_dlkm/lib/modules',
    'vendor_ramdisk': 'vendor_ramdisk/lib/modules',
}
ANDROID_BP = '''// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
// Written by tools/package_sheng_kernel.py of the sheng device tree.
cc_library_headers {
    name: "generated_kernel_headers",
    // The audio HALs include <linux/msm_audio.h>, which is in the audio directory.
    export_include_dirs: [
        "kernel-headers",
        "kernel-headers/audio",
    ],
    vendor_available: true,
    recovery_available: true,
}

cc_defaults {
    name: "generated_kernel_header_defaults",
    header_libs: ["generated_kernel_headers"],
    export_header_lib_headers: ["generated_kernel_headers"],
    vendor_available: true,
    recovery_available: true,
}
'''


SIGNATURE_MAGIC = b'~Module signature appended~\n'
SIGNATURE_INFO = 12  # struct module_signature; the last 4 bytes are the big-endian length


def unsigned(data):
    """Return (module without its appended signatures, number of signatures)."""
    count = 0
    while data.endswith(SIGNATURE_MAGIC):
        end = len(data) - len(SIGNATURE_MAGIC)
        length = int.from_bytes(data[end - 4:end], 'big')
        data = data[:end - SIGNATURE_INFO - length]
        count += 1
    return data, count


def load_list(path):
    """Return the module file names of a modules.load file, in order."""
    names = []
    for line in path.read_text().splitlines():
        line = line.strip()
        if line and not line.startswith('#'):
            name = Path(line).name
            names.append(name if name.endswith('.ko') else name + '.ko')
    return names


def collect(product):
    """Return ({module name: path}, {partition: [module names]}) and reject different copies."""
    modules, members, seen = {}, {}, {}
    for partition, directory in PARTITIONS.items():
        files = sorted((product / directory).rglob('*.ko'))
        assert files, 'no modules in ' + directory
        members[partition] = [f.name for f in files]
        for file in files:
            code, signatures = unsigned(file.read_bytes())
            digest = hashlib.sha256(code).hexdigest()
            if file.name not in seen:
                modules[file.name], seen[file.name] = file, (digest, signatures)
                continue
            assert seen[file.name][0] == digest, f'{file} and {modules[file.name]} differ'
            if signatures < seen[file.name][1]:
                modules[file.name], seen[file.name] = file, (digest, signatures)
    return modules, members


def package(product, headers, dtb, dtbo, out):
    kernel_obj = product / 'obj/KERNEL_OBJ'
    release = (kernel_obj / 'include/config/kernel.release').read_text().strip()
    image = product / 'kernel'
    assert ('Linux version ' + release).encode() in image.read_bytes(), 'Image has another release'
    modules, members = collect(product)
    for name, path in modules.items():
        info = subprocess.run(['modinfo', '-F', 'vermagic', path], check=True, capture_output=True,
                              text=True).stdout
        assert info.split()[0] == release, f'{name}: vermagic {info.strip()}, kernel {release}'

    assert not out.exists(), f'{out} exists'
    (out / 'modules').mkdir(parents=True)
    (out / 'dtb').mkdir()
    shutil.copyfile(image, out / 'Image')
    shutil.copyfile(kernel_obj / '.config', out / 'kernel.config')
    (out / 'kernel.release').write_text(release + '\n')
    shutil.copyfile(dtb, out / 'dtb' / dtb.name)
    shutil.copyfile(dtbo, out / 'dtbo.img')
    for name, path in modules.items():
        shutil.copyfile(path, out / 'modules' / name)
    lists = {
        'vendor_dlkm.modules.load': 'vendor_dlkm/lib/modules/modules.load',
        'system_dlkm.modules.load': 'system_dlkm/lib/modules/modules.load',
        'vendor_ramdisk.modules.load': 'vendor_ramdisk/lib/modules/modules.load',
        'vendor_ramdisk.modules.load.recovery': 'vendor_ramdisk/lib/modules/modules.load.recovery',
    }
    for target, source in lists.items():
        names = load_list(product / source)
        partition = target.split('.')[0]
        missing = set(names) - set(members[partition])
        assert not missing, f'{target} loads modules that are not in {partition}: {sorted(missing)}'
        (out / target).write_text('\n'.join(names) + '\n')
    for partition, names in members.items():
        (out / f'{partition}.modules').write_text('\n'.join(names) + '\n')
    shutil.copytree(headers, out / 'kernel-headers',
                    ignore=shutil.ignore_patterns('.*', 'Makefile', '*.cmd'))
    (out / 'Android.bp').write_text(ANDROID_BP)
    return release, len(modules)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--product-out', type=Path, required=True)
    parser.add_argument('--headers', type=Path, required=True, help='cleaned usr/include directory')
    parser.add_argument('--dtb', type=Path, required=True)
    parser.add_argument('--dtbo', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    a = parser.parse_args()
    release, count = package(a.product_out, a.headers, a.dtb, a.dtbo, a.out)
    print(f'{a.out}: {release}, {count} modules')
