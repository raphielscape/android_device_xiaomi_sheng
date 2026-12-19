#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compile and run the pen refresh-rate floor and journal checks on the host."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def main():
    os.environ.update(LANG='C.UTF-8', LC_ALL='C.UTF-8')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--jdk-bin', type=Path, help='directory with javac and java; default is PATH')
    args = parser.parse_args()
    path = str(args.jdk_bin) if args.jdk_bin else None
    javac, java = shutil.which('javac', path=path), shutil.which('java', path=path)
    if not javac or not java:
        parser.error('java and javac are required')
    stylus = Path(__file__).resolve().parents[1] / 'interfaces/input/stylus'
    sources = [stylus / 'src/org/lineageos/sheng/stylus/PenRefreshFloor.java',
               stylus / 'tests/PenRefreshFloorTest.java']
    with tempfile.TemporaryDirectory(prefix='pen-refresh-floor-') as work:
        build = subprocess.run([javac, '-encoding', 'UTF-8', '-Xlint:all', '-Werror', '-d', work,
                                *map(str, sources)], capture_output=True, text=True, timeout=120)
        if build.returncode:
            sys.stderr.write(build.stdout + build.stderr)
            raise SystemExit(build.returncode)
        result = subprocess.run([java, '-cp', work, 'org.lineageos.sheng.stylus.PenRefreshFloorTest'],
                                capture_output=True, text=True, timeout=120)
        sys.stdout.write(result.stdout)
        sys.stderr.write(result.stderr)
        raise SystemExit(result.returncode)


if __name__ == '__main__':
    main()
