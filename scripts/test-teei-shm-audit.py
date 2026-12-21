#!/usr/bin/env python3
"""Audit TEEI memref bounds and private shared-memory lookup with host ASan/UBSan."""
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
    parser.add_argument('kernel', type=Path,
                        help='trusted TEEI kernel tree to audit (read-only)')
    args = parser.parse_args()
    vendor = args.kernel.resolve() / 'drivers/tee/teei/300'
    tee = vendor / 'tee'
    soter = tee / 'soter'
    try:
        core = (tee / 'tee_core.c').read_text()
        shm = (tee / 'tee_shm.c').read_text()
        call = (soter / 'call.c').read_text()
        get_msg_arg = function(call, 'static struct tee_shm *get_msg_arg(')
    except (OSError, ValueError) as exc:
        parser.error(f'cannot read audited TEEI functions from {vendor}: {exc}')
    if 'TEE_SHM_MAPPED);' not in get_msg_arg:
        parser.error('get_msg_arg no longer uses a private TEE_SHM_MAPPED-only allocation')
    pieces = [
        '/* Extracted verbatim from the supplied read-only TEEI tree. */\n',
        function(shm, 'struct tee_shm *isee_shm_get_from_id('),
        function(shm, 'void isee_shm_free('),
        function(shm, 'int isee_shm_get_pa('),
        function(shm, 'int isee_shm_get_pa_range('),
        function(shm, 'void isee_shm_put('),
        function(core, 'static int params_from_user('),
        function(call, 'int isee_to_msg_param('),
    ]
    test = Path(__file__).with_suffix('.c').resolve()
    with tempfile.TemporaryDirectory(prefix='teei-shm-audit-') as tmp:
        work = Path(tmp)
        (work / 'linux').mkdir()
        (work / 'linux/bitops.h').touch()
        (work / 'shm-audit.inc').write_text(''.join(pieces))
        exe = work / 'test'
        subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-parameter', '-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-fno-omit-frame-pointer', '-fno-pie', '-no-pie', '-I', work,
                        '-I', vendor / 'common/include', '-I', soter, test, '-o', exe],
                       check=True, timeout=30)
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',
                   UBSAN_OPTIONS='halt_on_error=1')
        raise SystemExit(subprocess.run([str(exe)], env=env, timeout=10).returncode)


if __name__ == '__main__':
    main()
