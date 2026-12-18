#!/usr/bin/env python3
"""Check that the PAL patch, the ROM patch series and the source baselines agree.

Host check of the files only. It does not apply the patch to a PAL checkout.
"""
import hashlib
import json
from pathlib import Path

root = Path(__file__).resolve().parents[1]
patch_name = '06-audio-pal-sheng.patch'
patch = (root / 'patches' / patch_name).read_bytes()
patch_lines = patch.decode().splitlines()


def added_file(name):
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
rotation = (root / 'interfaces/audio/rotation/ShengSpeakerRotation.h').read_text()
assert added_file('inc/ShengSpeakerRotation.h') == rotation, 'rotation header differs from the patch'

series = json.loads((root / 'patches/series.json').read_text())
entry = [item for item in series if item['patch'] == patch_name]
assert len(entry) == 1 and entry[0]['project'] == 'hardware/qcom-caf/sm8550/audio/pal'

baseline = json.loads((root / 'SOURCE_BASELINES.json').read_text())['pal']
assert baseline['patch_sha256'] == hashlib.sha256(patch).hexdigest(), 'patch_sha256 is out of date'
assert baseline['revision'] == entry[0]['base_commit'], 'baseline and series name different commits'

manifest = (root / 'patches/local_manifests/sheng-audio.xml').read_text()
assert 'revision="%s"' % baseline['revision'] in manifest, 'local manifest pins another PAL commit'
print('PASS: PAL patch, series, baseline and local manifest agree')
