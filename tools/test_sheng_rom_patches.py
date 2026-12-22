#!/usr/bin/env python3
"""Check that the Sheng patches of the helluvaOS repos, the ROM patch series, the source baselines
and the local manifest agree.

Host check of the files only. It does not apply a patch to a checkout.
"""
import hashlib
import json
import xml.etree.ElementTree as ET
from pathlib import Path

root = Path(__file__).resolve().parents[1]
series = json.loads((root / 'patches/series.json').read_text())
baselines = json.loads((root / 'SOURCE_BASELINES.json').read_text())
manifest = ET.parse(root / 'patches/local_manifests/sheng-qcom-caf.xml').getroot()
pinned = {p.get('path'): p.get('revision') for p in manifest.iter('project')}

# repo rejects the local manifest when a base-rev is not the revision that the ROM manifest pins
rom = {p.get('path', p.get('name')): p.get('revision')
       for p in ET.parse(root / 'patches/rom-manifest.xml').getroot().iter('project')}
removed = {r.get('path'): r.get('base-rev') for r in manifest.iter('remove-project')}
assert removed.keys() == pinned.keys(), 'each replaced project needs one remove-project entry'
for path, base in removed.items():
    assert base == rom.get(path), '%s: base-rev %s, but the ROM manifest pins %s' % (path, base, rom.get(path))

# baseline key -> patch name
checked = {key: Path(baselines[key]['patch']).name for key in ('pal', 'display')}
for key, name in checked.items():
    entry = [item for item in series if item['patch'] == name]
    assert len(entry) == 1, name
    baseline = baselines[key]
    patch = (root / 'patches' / name).read_bytes()
    assert entry[0]['project'] == baseline['path'], name
    assert baseline['patch_sha256'] == hashlib.sha256(patch).hexdigest(), name + ': patch_sha256 is out of date'
    assert baseline['revision'] == entry[0]['base_commit'], name + ': baseline and series name different commits'
    assert pinned[baseline['path']] == baseline['revision'], name + ': local manifest pins another commit'
# the notes of single display libraries name the same patch and commit
for key in ('display_dal', 'display_core', 'display_sde_drm'):
    assert baselines[key]['revision'] == baselines['display']['revision'], key
    assert baselines[key].get('patch', baselines['display']['patch']) == baselines['display']['patch'], key


def added_file(patch_lines, name):
    """Return the text of a file that the patch creates."""
    start = patch_lines.index('diff --git a/%s b/%s' % (name, name))
    lines, body = [], False
    for line in patch_lines[start + 1:]:
        if line.startswith('diff --git '):
            break
        if line.startswith('@@'):
            body = True
        elif body and line.startswith('+'):
            lines.append(line[1:])
    return '\n'.join(lines) + '\n'


# The PAL module sees only its own namespace, so the patch carries the rotation table. The
# device tree keeps a copy for the host tests of the table; the two copies must stay equal.
pal_lines = (root / 'patches/06-audio-pal-sheng.patch').read_text().splitlines()
rotation = (root / 'interfaces/audio/rotation/ShengSpeakerRotation.h').read_text()
assert added_file(pal_lines, 'inc/ShengSpeakerRotation.h') == rotation, 'rotation header differs from the patch'
print('PASS: patches, series, baselines and local manifest agree')
