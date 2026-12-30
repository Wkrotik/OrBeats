"""Exercise a local native catalog through Manager, then bundle only the checked inputs.
Run with the test venv after building plugin, Manager host + pkg, and sibling mods.
This never connects to a console or writes to an actual game installation.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import tempfile
import zipfile

from test_app import APP, Console


def build(repo, output):
    os.environ.pop('ORBEATS_ONLINE', None)
    version = (APP.parent / 'VERSION').read_text().strip()
    pkg = APP / 'build' / f'OrBeats-{version}.pkg'
    index = repo / 'index.json'
    rows = json.loads(index.read_bytes())['mods']
    ids = {m['id'] for m in rows}
    assert ids and len(ids) == len(rows)
    files = {pkg.name: pkg, 'repo/index.json': index, 'repo/LICENSE': repo / 'LICENSE'}
    with tempfile.TemporaryDirectory() as tmp:
        console = Console(Path(tmp))
        (console.root / 'data/repo').symlink_to(repo.resolve(), target_is_directory=True)
        console.ini.parent.mkdir(parents=True)
        console.ini.write_bytes(b'[default]\n/a.prx\n[CUSA12878]\n/b.prx\n')
        console.setup('plugin')
        assert console.plugin.read_bytes() == (APP.parent / 'plugin/orbeats.prx').read_bytes()
        offered = console.run('find-mods').splitlines()
        assert {line.split(' | ')[0] for line in offered if line.endswith(' | 1')} == ids, offered
        for m in rows:
            key = m['id']
            folder = console.own / 'mods'
            if not (folder / (key + '.prx')).exists():  # Another mod that needs it may have brought it.
                console.run('add-mod', key)
            for field, ext in [('file', '.prx'), ('picture', '.png')]:
                source = repo / m[field]
                assert source.resolve().is_relative_to(repo.resolve())
                assert (folder / (key + ext)).read_bytes() == source.read_bytes(), key
                files['repo/' + m[field]] = source
            assert json.loads((folder / (key + '.json')).read_bytes())['version'] == m['version']
            for notice in (repo / 'mods' / key).glob('LICENSE*'):
                files['repo/' + notice.relative_to(repo).as_posix()] = notice
        checks = console.run('check-mods').splitlines()
        assert sorted(checks) == sorted(f'{key} | OK' for key in ids), checks
        lines = console.ini.read_text().splitlines()
        for key in ids:
            assert lines.count(f'/data/orbeats/mods/{key}.prx') == 1
        assert '/a.prx' in lines and '/b.prx' in lines
    for notice in (repo / 'map-mods').glob('LICENSE*'):
        files['repo/map-mods/' + notice.name] = notice
    with zipfile.ZipFile(output, 'x', compression=zipfile.ZIP_DEFLATED) as z:
        sums = []
        for name, source in sorted(files.items()):
            data = source.read_bytes()
            z.writestr(name, data)
            sums.append(f'{hashlib.sha256(data).hexdigest()}  {name}\n')
        z.writestr('SHA256SUMS', ''.join(sums))
    with zipfile.ZipFile(output) as z:
        for name, source in files.items():
            assert z.read(name) == source.read_bytes()
    print(f'Manager {version}: {len(ids)} mods installed and checked in temporary storage; {len(files)} archive files verified')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('repo', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    build(args.repo, args.output)
