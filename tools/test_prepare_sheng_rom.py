#!/usr/bin/env python3
"""Check how prepare_sheng_rom.py finds the state of each ROM patch with git apply."""
import importlib.util
from pathlib import Path
import subprocess
import tempfile

spec = importlib.util.spec_from_file_location('prepare_rom',
    Path(__file__).with_name('prepare_sheng_rom.py'))
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def git(cwd, *args):
    return subprocess.run(['git', *args], cwd=cwd, check=True, capture_output=True,
                          text=True).stdout


def make_patch(repo, change):
    """Return the diff that change() makes in repo, then undo it."""
    change()
    git(repo, 'add', '-A')
    diff = git(repo, 'diff', '--cached')
    git(repo, 'reset', '-q', '--hard')
    git(repo, 'clean', '-qfd')
    return diff


def expect_exit(function):
    try:
        function()
    except SystemExit:
        return
    raise AssertionError('expected SystemExit')


with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    rom, package = root / 'rom', root / 'package'
    project = rom / 'frameworks/base'
    (package / 'patches').mkdir(parents=True)
    project.mkdir(parents=True)
    git(project, 'init', '-q')
    git(project, 'config', 'user.email', 'test@example.invalid')
    git(project, 'config', 'user.name', 'test')
    source = project / 'A.java'
    source.write_text(''.join(f'line {n}\n' for n in range(1, 40)))
    git(project, 'add', '-A')
    git(project, 'commit', '-qm', 'base')

    def main_change():
        source.write_text(source.read_text().replace('line 10\n', 'line 10 patched\n'))
        (project / 'New.json').write_text('{}\n')

    def old_change():
        source.write_text(source.read_text().replace('line 10\n', 'line 10 old\n'))

    (package / 'patches/main.patch').write_text(make_patch(project, main_change))
    old_patch = make_patch(project, old_change)
    # The upgrade patch takes the earlier prepared state to the current one.
    old_change()
    git(project, 'add', '-A')
    source.write_text(source.read_text().replace('line 10 old\n', 'line 10 patched\n'))
    (project / 'New.json').write_text('{}\n')
    git(project, 'add', '-N', 'New.json')
    (package / 'patches/upgrade.patch').write_text(git(project, 'diff'))
    git(project, 'reset', '-q', '--hard')
    git(project, 'clean', '-qfd')

    # A device patch that a later tool applies on top. Its paths start at the ROM root.
    # It has CRLF line ends, as interfaces/display/desktop/home-transition.patch does; the
    # desktop tool removes them before it applies the patch.
    main_change()
    (package / 'stack.patch').write_bytes(
        b'--- a/frameworks/base/A.java\r\n+++ b/frameworks/base/A.java\r\n'
        b'@@ -9,3 +9,4 @@\r\n line 9\r\n line 10 patched\r\n+stacked line\r\n line 11\r\n')
    stack_lf = (package / 'stack.patch').read_bytes().replace(b'\r\n', b'\n')
    git(project, 'reset', '-q', '--hard')
    git(project, 'clean', '-qfd')

    item = {'project': 'frameworks/base', 'patch': 'main.patch',
            'upgrade_from': [{'patch': 'upgrade.patch'}],
            'stacked_under': ['stack.patch']}
    state = lambda: module.patch_state(rom, package, item)

    # Clean base: apply the main patch.
    assert state() == ('apply', package / 'patches/main.patch'), state()

    # Applied, with the new file present.
    git(project, 'apply', str(package / 'patches/main.patch'))
    assert state() == ('applied', None), state()

    # The new file is missing: neither applied nor clean. Stop.
    (project / 'New.json').unlink()
    expect_exit(state)
    git(project, 'reset', '-q', '--hard')
    git(project, 'clean', '-qfd')

    # The tracked file was reset but the new file stayed: stop with a message, not a traceback.
    (project / 'New.json').write_text('{}\n')
    expect_exit(state)
    git(project, 'clean', '-qfd')

    # An earlier version of the patch: apply the upgrade patch.
    subprocess.run(['git', 'apply'], input=old_patch, text=True, cwd=project, check=True)
    assert state() == ('apply', package / 'patches/upgrade.patch'), state()
    git(project, 'reset', '-q', '--hard')

    # Applied, then a stacked device patch on top: still applied.
    git(project, 'apply', str(package / 'patches/main.patch'))
    subprocess.run(['git', 'apply', '-p3'], input=stack_lf, cwd=project, check=True)
    assert state() == ('applied', None), state()
    # The check must not change the ROM files.
    assert 'stacked line' in source.read_text()
    git(project, 'reset', '-q', '--hard')
    git(project, 'clean', '-qfd')

    # Without stacked_under, the same state is not recognised.
    git(project, 'apply', str(package / 'patches/main.patch'))
    subprocess.run(['git', 'apply', '-p3'], input=stack_lf, cwd=project, check=True)
    plain = {k: v for k, v in item.items() if k != 'stacked_under'}
    expect_exit(lambda: module.patch_state(rom, package, plain))
    git(project, 'reset', '-q', '--hard')
    git(project, 'clean', '-qfd')

    # A different source: stop.
    source.write_text(source.read_text().replace('line 10\n', 'line 10 other\n'))
    expect_exit(state)

print('prepare_sheng_rom patch state: PASS')
