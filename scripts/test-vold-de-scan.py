#!/usr/bin/env python3
"""Run the reviewed Android 13 vold version guard and DE scan against in-memory stubs."""
import argparse
from hashlib import sha256
from pathlib import Path
import subprocess
import tempfile


def reviewed(path, names, spans, digest):
    if path.name not in names or path.is_symlink() or not path.is_file():
        raise SystemExit(f'Expected a regular source file: {names}')
    lines = path.read_text(encoding='utf-8').splitlines()
    fragment = ''
    for prefix, count in spans:
        starts = [i for i, line in enumerate(lines) if line.startswith(prefix)]
        if len(starts) != 1:
            raise SystemExit(f'Unexpected source layout in {path.name}')
        start = starts[0]
        fragment += '\n'.join(lines[start:start + count]) + '\n'
    if sha256(fragment.encode()).hexdigest() != digest:
        raise SystemExit(f'Unreviewed source fragment in {path.name}; refusing to compile')
    return fragment


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('storage', type=Path, help='local KeyStorage.cpp or ks13.cpp')
    parser.add_argument('fscrypt', type=Path, help='local FsCrypt.cpp or fscrypt13.cpp')
    args = parser.parse_args()
    version = reviewed(args.storage, ('KeyStorage.cpp', 'ks13.cpp'), [
        ('static const char* kCurrentVersion =', 1), ('static const char* kFn_version =', 1),
        ('bool retrieveKey(', 7)],
        'e1a76b854504e3360f175de8266381028ae58ddd37a1e170d53f0d27df42ffac')
    scan = reviewed(args.fscrypt, ('FsCrypt.cpp', 'fscrypt13.cpp'), [('static bool is_numeric(', 48)],
                    'c5baf3bf13a5b86278738fdf2da90f6010d17b2ae4473015cdeadc2083dea624')
    harness = Path(__file__).with_suffix('.cpp').resolve()
    env = {'PATH': '/usr/bin:/bin', 'LC_ALL': 'C'}
    with tempfile.TemporaryDirectory(prefix='vold-de-') as tmp:
        work = Path(tmp)
        (work / 'version.inc').write_text(version, encoding='utf-8')
        (work / 'scan.inc').write_text(scan, encoding='utf-8')
        subprocess.run(['/usr/bin/g++', '-std=c++17', '-O1', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie',
                        '-I.', harness, '-o', 'test'], cwd=work, env=env, check=True, timeout=30)
        subprocess.run(['./test'], cwd=work, env=env, check=True, timeout=10)


if __name__ == '__main__':
    main()
