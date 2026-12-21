#!/usr/bin/env python3
"""Check vendor Soter open metadata and open/invoke diagnostics with host-only stubs."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def function(source, declaration):
    start = source.index(declaration)
    return source[start:source.index('\n}', start) + 2] + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kernel', type=Path, help='trusted ACK kernel tree with T75 applied')
    args = parser.parse_args()
    vendor = args.kernel.resolve() / 'drivers/tee/teei/300'
    soter = vendor / 'tee/soter'
    source = (soter / 'call.c').read_text()
    if 'static void soter_load_note(' not in source:
        parser.error('T75 soter_load_note is missing from tee/soter/call.c')
    pieces = [function(source, declaration) for declaration in (
        'static void soter_load_note(', 'int soter_open_session(', 'int soter_invoke_func(')]
    test = Path(__file__).with_suffix('.c').resolve()
    with tempfile.TemporaryDirectory(prefix='teei-soter-load-') as tmp:
        work = Path(tmp)
        (work / 'linux').mkdir()
        (work / 'linux/bitops.h').touch()
        (work / 'soter-pack.inc').write_text(function(source, 'int isee_to_msg_param('))
        (work / 'soter-load.inc').write_text(''.join(pieces))
        exe = work / 'test'
        subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-fno-omit-frame-pointer', '-fno-pie', '-no-pie', '-I', work,
                        '-I', vendor / 'common/include', '-I', soter, test, '-o', exe],
                       check=True, timeout=30)
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
        raise SystemExit(subprocess.run([exe], env=env, timeout=10).returncode)


if __name__ == '__main__':
    main()
