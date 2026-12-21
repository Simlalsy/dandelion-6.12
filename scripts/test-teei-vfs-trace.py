#!/usr/bin/env python3
"""Check TEEI VFS checkpoints and return values against a synthetic host-only daemon."""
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
    parser.add_argument('kernel', type=Path, help='trusted ACK kernel tree with T92 VFS tracing')
    args = parser.parse_args()
    vfs = args.kernel.resolve() / 'drivers/tee/teei/300/tz_vfs'
    source = (vfs / 'vfsFun.c').read_text()
    if 'void teei_vfs_checkpoint(' not in source:
        parser.error('the supplied tree does not contain teei_vfs_checkpoint')
    start = source.index('static atomic_t vfs_notifications')
    end = source.index('int wait_for_vfs_done(', start)
    pieces = [line + '\n' for line in source.splitlines() if line.startswith('#define VFS_SIZE')]
    pieces.append(source[start:end])
    pieces += [function(source, decl) for decl in (
        'int wait_for_vfs_done(', 'int notify_vfs_handle(',
        'static ssize_t tz_vfs_read(', 'static ssize_t tz_vfs_write(')]
    test = Path(__file__).with_suffix('.c').resolve()
    with tempfile.TemporaryDirectory(prefix='teei-vfs-trace-') as tmp:
        work = Path(tmp)
        (work / 'vfs-trace.inc').write_text(''.join(pieces))
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
        for mode, flags in [('completion', []), ('semaphore', ['-DVFS_RDWR_SEM'])]:
            exe = work / mode
            subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                            '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-fno-omit-frame-pointer', '-fno-pie', '-no-pie', '-I', work, '-I', vfs,
                            *flags, test, '-o', exe], check=True, timeout=30)
            result = subprocess.run([exe], capture_output=True, timeout=10, env=env)
            if result.returncode:
                raise SystemExit(f'{mode} failed ({result.returncode}): {result.stderr.decode(errors="replace")}')
            if result.stdout or result.stderr:
                raise SystemExit(f'unexpected output outside the {mode} log stubs')
            print(f'PASS TEEI VFS ({mode}): round trips, invalid inputs, copy faults, waits, count-only logs')


if __name__ == '__main__':
    main()
