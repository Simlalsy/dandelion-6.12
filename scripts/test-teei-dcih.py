#!/usr/bin/env python3
"""Exercise the DCIH command and buffer lifecycle from a trusted local TEEI tree."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kernel', type=Path, help='trusted ACK kernel source tree')
    args = parser.parse_args()
    vendor = args.kernel.resolve() / 'drivers/tee/teei/300'
    dcih = vendor / 'tz_dcih'
    source = (dcih / 'tz_dcih.c').read_text()
    start = source.index('static LIST_HEAD(dcih_register_list);')
    end = source.index('\nint tz_wait_for_notification(', start)
    test = Path(__file__).with_suffix('.c').resolve()
    with tempfile.TemporaryDirectory(prefix='teei-dcih-') as tmp:
        work = Path(tmp)
        (work / 'linux').mkdir()
        (work / 'linux/completion.h').touch()
        (work / 'dcih.inc').write_text(source[start:end])
        exe = work / 'test'
        subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-fno-omit-frame-pointer', '-fno-pie', '-no-pie', '-I', work,
                        '-I', vendor / 'common/include', '-I', vendor / 'tz_driver/include',
                        '-I', dcih, test, '-o', exe], check=True, timeout=30)
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
        raise SystemExit(subprocess.run([exe], env=env, timeout=10).returncode)


if __name__ == '__main__':
    main()
