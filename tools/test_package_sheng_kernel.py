#!/usr/bin/env python3
"""Host test of the module comparison in package_sheng_kernel.py."""
import tempfile
from pathlib import Path

import package_sheng_kernel as pkg


def sign(data, signature):
    return data + signature + bytes(8) + len(signature).to_bytes(4, 'big') + pkg.SIGNATURE_MAGIC


CODE = b'\x7fELF' + bytes(range(256))
ONCE = sign(CODE, b'a' * 100)
TWICE = sign(ONCE, b'b' * 90)
assert pkg.unsigned(CODE) == (CODE, 0)
assert pkg.unsigned(ONCE) == (CODE, 1)
assert pkg.unsigned(TWICE) == (CODE, 2)


def product(root, copies):
    for partition, directory in pkg.PARTITIONS.items():
        (root / directory).mkdir(parents=True)
        (root / directory / 'zram.ko').write_bytes(copies[partition])
    return root


with tempfile.TemporaryDirectory() as tmp:
    root = product(Path(tmp) / 'a', {'vendor_dlkm': TWICE, 'system_dlkm': TWICE, 'vendor_ramdisk': ONCE})
    modules, members = pkg.collect(root)
    assert modules['zram.ko'].read_bytes() == ONCE, 'keep the copy with one signature'
    assert members == {p: ['zram.ko'] for p in pkg.PARTITIONS}
    other = sign(CODE[:-1] + b'x', b'a' * 100)
    root = product(Path(tmp) / 'b', {'vendor_dlkm': ONCE, 'system_dlkm': other, 'vendor_ramdisk': ONCE})
    try:
        pkg.collect(root)
    except AssertionError as error:
        assert 'differ' in str(error)
    else:
        raise SystemExit('different code was accepted')
    listing = Path(tmp) / 'modules.load'
    listing.write_text('# comment\nzsmalloc\nkernel/a/zram.ko\n\n')
    assert pkg.load_list(listing) == ['zsmalloc.ko', 'zram.ko']
print('PASS')
