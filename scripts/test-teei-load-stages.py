#!/usr/bin/env python3
"""Build the T68 loader from a trusted local kernel tree against a host-only TEEC stub."""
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
    parser.add_argument('kernel', type=Path, help='trusted ACK tree with the T68 patch')
    parser.add_argument('--emit-batch', action='store_true', help='print only a synthetic mixed batch')
    args = parser.parse_args()
    vendor = args.kernel.resolve() / 'drivers/tee/teei/300'
    driver = vendor / 'tz_driver'
    sysfs = (driver / 'sysfs.c').read_text()
    main_c = (driver / 'teei_client_main.c').read_text()
    header = (driver / 'include/teei_client_main.h').read_text()
    pieces = [f'static const bool traced = {int("TEEI load begin slot=" in sysfs)};\n',
              f'static const bool checkpoints = {int("teei_vfs_checkpoint(" in main_c)};\n']
    pieces += [line + '\n' for source in (header, sysfs) for line in source.splitlines()
              if line.startswith(('#define TEEI_DRV ', '#define TEEI_TA ', '#define DRIVER_LOADER_HOSTNAME '))]
    pieces += [function(sysfs, decl) for decl in (
        'static size_t hex_str_to_value(', 'static void str_to_uuid(', 'static bool is_uuid_equal(',
        'struct ut_drv_entry *find_ut_drv_entry_by_uuid(', 'static u32 get_driver_id(',
        'static int load_ut_drv(', 'int tz_load_request(', 'int tz_load_drv(', 'static int unload_ut_drv(')]
    pieces.append(function(main_c, 'static long teei_config_ioctl('))
    with tempfile.TemporaryDirectory(prefix='teei-loader-') as tmp:
        work = Path(tmp)
        (work / 'loader.inc').write_text(''.join(pieces))
        test = Path(__file__).with_suffix('.c').resolve()
        exe = work / 'test'
        subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                        '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-fno-omit-frame-pointer', '-fno-pie', '-no-pie', '-I', work,
                        '-I', vendor / 'common/include', '-I', driver / 'include', test, '-o', exe],
                       check=True, timeout=30)
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
        subprocess.run([exe] + (['emit'] if args.emit_batch else []), check=True, timeout=10, env=env)


if __name__ == '__main__':
    main()
