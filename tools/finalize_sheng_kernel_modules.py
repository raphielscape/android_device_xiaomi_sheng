#!/usr/bin/env python3
"""Finish the installed module tree after the inline kernel module stages.

vendor/lineage kernel.mk installs the in-tree modules, then each stage in
TARGET_KERNEL_EXT_MODULES. This last entry:
  * removes the in-tree copy of each module that module-collection.json
    replaces with its Qualcomm SoC provider (kernel.mk rejects duplicates);
  * plans the boot and recovery closure from the device load lists and writes
    sheng-module-plan.json, which the module finder scripts read.
"""
import argparse
import json
import subprocess
from collections import Counter
from pathlib import Path

from plan_sheng_kernel_modules import ModuleGraph, module_name

DEVICE = Path(__file__).resolve().parents[1]
LOADS = DEVICE / 'configs/modules/source-kernel'
COLLECTION = DEVICE / 'interfaces/kernel/6.18/module-collection.json'
# Same as SYSTEM_KERNEL_MODULES in BoardConfig.mk.
SYSTEM_DLKM = ['zsmalloc', 'zram']


def read_load(name):
    return [line.strip() for line in (LOADS / name).read_text().splitlines()
            if line.strip() and not line.lstrip().startswith('#')]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kernel-out', type=Path, required=True)
    parser.add_argument('--install-root', type=Path, required=True)
    parser.add_argument('--depmod', default='depmod')
    args = parser.parse_args()
    release = (args.kernel_out / 'include/config/kernel.release').read_text().strip()
    root = args.install_root.resolve()
    modules = root / 'lib/modules' / release
    in_tree, external = modules / 'kernel', modules / 'updates'

    overrides = json.loads(COLLECTION.read_text())['reference_overrides']
    for name in sorted(overrides):
        core = list(in_tree.rglob(name + '.ko'))
        soc = list(external.glob(name + '.ko'))
        # A rerun finds the in-tree copy already removed.
        if len(core) > 1 or len(soc) != 1:
            raise SystemExit(f'{name}: expected at most one in-tree and one SoC copy, '
                             f'found {core} and {soc}')
        for path in core:
            path.unlink()

    counts = Counter(path.name for path in modules.rglob('*.ko'))
    duplicates = sorted(name for name, count in counts.items() if count > 1)
    if duplicates:
        raise SystemExit('Duplicate modules: ' + ', '.join(duplicates))

    subprocess.run([args.depmod, '-b', str(root), release], check=True)
    graph = ModuleGraph(*((modules / name).read_text() for name in
                          ('modules.dep', 'modules.builtin', 'modules.softdep')))
    roots = dict(first_stage=read_load('first_stage.load'),
                 recovery=read_load('recovery.load'),
                 vendor_dlkm=read_load('vendor.load'),
                 system_dlkm=SYSTEM_DLKM)
    plan = graph.plan(roots, {})
    # Android libmodprobe loads dependencies itself; keep each load list in its
    # given root order, as tools/prepare_source_kernel_ota.py did.
    for group, names in roots.items():
        partition = {'system_dlkm': 'system_dlkm', 'vendor_dlkm': 'vendor_dlkm'}.get(group, 'vendor_boot')
        allowed = set(plan['install'][partition])
        plan['load'][group] = [graph.paths[name] for name in map(module_name, names)
                               if graph.paths.get(name) in allowed]
    (modules / 'sheng-module-plan.json').write_text(json.dumps(plan, indent=2) + '\n')
    print(f'Finalized {sum(counts.values())} modules; '
          f'{len(plan["install"]["vendor_boot"])} in the boot closure.', flush=True)


if __name__ == '__main__':
    main()
