"""Read a platform source file for the host tests of the Sheng changes in our forks.

The display and audio sources come from the helluvaOS repos. Set SHENG_ROM_TREE to a helluvaOS
tree. Without it, a test exits with status 77 (skipped).
"""
import os
import sys
from pathlib import Path


def rom_source(relative):
    root = os.environ.get('SHENG_ROM_TREE')
    if not root:
        print('SKIP: set SHENG_ROM_TREE to a helluvaOS tree')
        sys.exit(77)
    return (Path(root) / relative).read_text()
