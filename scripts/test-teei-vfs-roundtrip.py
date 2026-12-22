#!/usr/bin/env python3
"""Check TEEI VFS byte transport and ACK ordering with offline ARM ABI fixtures."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct
import subprocess
import tempfile


HASHES = {
    'ACK': ('74e14bf1ea0eadee2b7438dd7a2eb2fef89cfb8b4a7679f6ba951b12511841c3',
            '593836542c90416c52a6edc30e82532e66b9bc4518531d8ed16fe464a9975df3'),
    'Blossom': ('8a5a7e95bf89ebef17ea382be713004e17a369328dde40952becdb4dc3a8926e',
                '28ee612cf9c7b8386ba6ca0774cc5dbb80a65db63d75773f423fc02da00a534a'),
}
COMMON = {
    'tz_vfs/TEEI.h': '6883d308d9c844469684751e5c9461ccabf1094f48fb4d48c0a1e47e0eeb15e3',
    'tz_vfs/teei_id.h': 'e1069e7634c1c3c462350277de77fe07bab78f32e8653afcfbbd9edb8268e4a6',
    'tz_driver/include/notify_queue.h': '9c7ef01f9b08326dd59a22e2af29644b8ad0c0ccbd8bb3a598f49914b0140fd1',
    'tz_driver/include/utdriver_macro.h': 'a8b1a3e3419924055540f6dc9f75aab0595c2738f1edc9af30f38f0eb6b99562',
    'tz_driver/notify_queue.c': '3d95247fe5ffac6a6203cdf7f6a38f3360dd81c18d09d38787611239569839e0',
}


def reviewed(tree, vfs_hash, bdrv_hash):
    root = tree.absolute() / 'drivers/tee/teei/300'
    sources = {}
    for name, digest in {**COMMON, 'tz_vfs/vfsFun.c': vfs_hash,
                         'tz_driver/backward_driver.c': bdrv_hash}.items():
        path = root / name
        if not path.is_file() or path.resolve() != path:
            raise SystemExit(f'No regular source: {name}')
        data = path.read_bytes()
        if sha256(data).hexdigest() != digest:
            raise SystemExit(f'Unreviewed source: {name}')
        sources[name] = data.decode('utf-8')
    return sources


def functions(text, *signatures):
    code = []
    for signature in signatures:
        start = text.index('\n' + signature + '(') + 1
        code.append(text[start:text.index('\n}', start) + 2] + '\n')
    return ''.join(code)


def prepare(work, src):
    vfs = src['tz_vfs/vfsFun.c']
    nq = src['tz_driver/include/notify_queue.h']
    constants = src['tz_driver/include/utdriver_macro.h']
    defs = [line for line in (vfs + '\n' + constants).splitlines()
            if line.startswith('#define ') and line.split()[1] in
            ('VFS_SIZE', 'VFS_SYS_NO', 'SMC_CALL_TYPE', 'TEEI_BDRV_CALL', 'NQ_BLOCK_SIZE')]
    if [int(line.split()[2].strip('()'), 0) for line in defs if line.split()[1] == 'VFS_SIZE'] != [524288] * 2:
        raise SystemExit('Inconsistent VFS sizes')
    (work / 'TEEI.h').write_text(src['tz_vfs/TEEI.h'])
    (work / 'queue.inc').write_text('\n'.join(defs[1:]) + '\n' +
                                    nq[nq.index('struct NQ_head {'):nq.index('int add_nq_entry(')])
    code = functions(src['tz_vfs/teei_id.h'], 'static inline void Flush_Dcache_By_Area')
    if 'static atomic_t vfs_notifications' in vfs:
        code += vfs[vfs.index('static atomic_t vfs_notifications'):vfs.index('void teei_vfs_checkpoint(')]
    code += functions(vfs, 'int wait_for_vfs_done', 'int notify_vfs_handle',
                      'static ssize_t tz_vfs_read', 'static ssize_t tz_vfs_write')
    code += functions(src['tz_driver/notify_queue.c'], 'int add_bdrv_nq_entry')
    code += functions(src['tz_driver/backward_driver.c'], 'int vfs_thread_function',
                      'static int vfs_handle', 'static int handle_load_img_call')
    (work / 'vfs.inc').write_text(code)


def exercise(label, sources):
    with tempfile.TemporaryDirectory(prefix='teei-vfs-roundtrip-') as tmp:
        work = Path(tmp)
        prepare(work, sources)
        env = {'PATH': '/usr/bin:/bin', 'TMPDIR': tmp, 'ASAN_OPTIONS': 'detect_leaks=1:halt_on_error=1',
               'UBSAN_OPTIONS': 'halt_on_error=1'}
        test = Path(__file__).resolve().with_suffix('.c')

        def run(*cmd, data=None):
            return subprocess.run(cmd, input=data, check=True, timeout=30, env=env, cwd=work,
                                  stdout=subprocess.PIPE).stdout

        fixtures = {}

        run('/usr/bin/gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
            '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie',
            '-fno-omit-frame-pointer', '-I', work, *(['-DHAS_VFS_TRACE'] if label == 'ACK' else []),
            test, '-o', 'host')
        for target, width in [('armv7a-linux-gnueabihf', 4), ('aarch64-linux-gnu', 8)]:
            run('/usr/bin/clang', '--target=' + target, '-std=gnu11', '-ffreestanding', '-nostdinc',
                '-Wall', '-Wextra', '-Werror', '-DABI_FIXTURE', '-I', work, '-c', test, '-o', 'abi.o')
            run('/usr/bin/llvm-objcopy', '--dump-section', '.fixture=wire', 'abi.o', 'copy.o')
            wire = (work / 'wire').read_bytes()
            fmt = '<IIII4xI' if width == 4 else '<IIQI4xQ'
            expected = struct.pack(fmt, 1, 16 + width, 17, 9, 23 if width == 4 else (1 << 32) + 23)
            if wire != expected:
                raise SystemExit(f'{target}: unexpected directory fixture layout')
            fixtures[width] = wire

        results = {}
        for sender, request in fixtures.items():
            for peer, reply in fixtures.items():
                data = request + reply[-peer:]
                row = json.loads(run('./host', str(sender), str(peer), data=data))
                results[f'{sender * 8}_to_{peer * 8}'] = row
        return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ack', type=Path, help='ACK tree with the reviewed VFS checkpoints')
    parser.add_argument('blossom', type=Path, help='reviewed Blossom 4.19 reference tree')
    parser.add_argument('--save-results', action='store_true', help='create out/t104-vfs-tests.json once')
    args = parser.parse_args()
    checked = {label: reviewed(path, *HASHES[label])
               for label, path in [('ACK', args.ack), ('Blossom', args.blossom)]}
    results = {label: exercise(label, sources) for label, sources in checked.items()}
    if results['ACK'] != results['Blossom']:
        raise SystemExit('ACK and Blossom produced different host observations')
    rows = [row for tree in results.values() for row in tree.values()]
    totals = {key: sum(row[key] for row in rows) for key in rows[0]}
    report = {'scope': 'synthetic host ASan/UBSan; ARM fixtures cross-compiled only',
              'directions': 'request ABI bits to service ABI bits',
              'cases': totals['boot_ack'] + totals['service_ack'] + totals['read_efault_only'],
              'totals': totals, 'trees': results}
    text = json.dumps(report, sort_keys=True, indent=2)
    if args.save_results:
        with (Path(__file__).resolve().parents[1] / 'out/t104-vfs-tests.json').open('x') as f:
            f.write(text + '\n')
    print(text)
