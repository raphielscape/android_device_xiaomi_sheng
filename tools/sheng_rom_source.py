"""Read a source file of the patched ROM tree for the host tests of a Sheng patch.

The display and audio sources come from the helluvaOS repos, and patches/series.json adds the
Sheng changes to them in the ROM tree. Set SHENG_ROM_TREE to a ROM tree where
tools/prepare_sheng_rom.py applied the series. Without it, a test exits with status 77 (skipped).
"""
import os
import sys
from pathlib import Path


def rom_source(relative):
    root = os.environ.get('SHENG_ROM_TREE')
    if not root:
        print('SKIP: set SHENG_ROM_TREE to a ROM tree with patches/series.json applied')
        sys.exit(77)
    return (Path(root) / relative).read_text()
