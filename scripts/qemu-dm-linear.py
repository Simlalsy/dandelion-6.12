#!/usr/bin/env python3
"""Compile the storage PID 1 against a synthetic LP layout and test canonical dm-linear mounts."""
import argparse
import gzip
import hashlib
from pathlib import Path
import re
import runpy
import subprocess as sp
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from t57_fixture import synthetic_head
from t57_layout import BACKUP, NAMES, emit_header, parse_layout
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '1',
           '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot']
FLAGS = ('T58_CAPTURE_EXIT', 'T59_ANDROID_FOUNDATIONS', 'T61_CANONICAL_ROOT', 'T61_ROOT_DISCOVERY',
         'T61_EXPLODED_APEX', 'T61_BYNAME_NODES', 'T61_BYNAME_USERDATA',
         'T61_EXEC_DIAGNOSTICS', 'T61_INIT_CHILD_PROBE', 'T61_INIT_BIG_DEV_TMPFS', 'T61_INIT_DEV_DIRS',
         'T61_INIT_MNT_TMPFS', 'T61_OUTER_DM_LINEAR')
ROLES = ((11, 'nvcfg'), (12, 'nvdata'), (13, 'md_udc'), (15, 'protect1'),
         (16, 'protect2'), (18, 'persist'), (40, 'cache'), (41, 'userdata'))
INVALID_ROLES = ('missing-role', 'changed-label', 'swapped-roles', 'wrong-tag')


def populate(name, root, reader, case):
    tag = 'wrong' if case == 'wrong-content' and name == 'product' else name
    (root / 'fixture').write_text(tag + '\n')
    if name != 'system':
        return
    for entry in (*NAMES[1:], 'dev', 'sys', 'proc', 'mnt', 'apex'):
        if (case == 'symlink' and entry == 'system_ext') or case == 'symlink-' + entry:
            (root / entry).symlink_to('sys' if entry == 'mnt' else 'mnt')
        elif (case != 'partial' or entry != 'system_ext') and case != 'missing-' + entry:
            (root / entry).mkdir()
    if case == 'missing-runtime':
        (root / 'system/bin/init').write_bytes(reader)
        return
    runtime = root / 'system/apex/com.android.runtime'
    runtime.mkdir(parents=True)
    (runtime / 'fixture').write_text('system\n')
    (runtime / 'bin').mkdir()
    for target in (root / 'system/bin/init', runtime / 'bin/toybox'):
        target.write_bytes(reader)
        target.chmod(0o755)
    if case == 'init-noexec':
        (root / 'system/bin/init').chmod(0o644)
    if case != 'toybox-missing':
        (root / 'system/bin/toybox').symlink_to('/apex/com.android.runtime/bin/toybox')
    if case == 'toybox-noexec':
        (runtime / 'bin/toybox').chmod(0o644)
    if case in ('toybox-nonzero', 'toybox-timeout'):
        (root / 'toybox-case').write_text(case + '\n')


def events(log):
    # Some kernels replay printk records during the early console hand-off.
    last = ''
    for line in log.splitlines():
        if line != last and (m := re.search(r'\] (T(?:57|61[A-Z]?|72|76): .*)$', line)):
            yield m[1]
        last = line


def check(log, case):
    rows = list(events(log))
    dm = [line for line in rows if line.startswith('T72: DM op=')]
    readers = [line for line in rows if line.startswith('T72: reader')]
    if case in ('metadata', 'ext4', 'device'):
        if dm or readers or any('DM_SUMMARY' in row or 'T61E: EXEC' in row for row in rows):
            raise ValueError('DM or child executed after storage rejection')
        return
    commands = [(step, name) for name in NAMES for step in ('create', 'load', 'resume', 'table')]
    if case == 'conflict':
        expected = [f'T72: DM op={step} name={name} ret=0' for step, name in commands[:8]]
        expected.append('T72: DM op=create name=product ret=-16')
        expected.extend(f'T72: DM op=remove name={name} ret=0' for name in ('vendor', 'system'))
        if (dm != expected or readers or 'T72: existing untouched; owned removed' not in rows or
                'T61Y: DM_SUMMARY created=2 loaded=2 resumed=2 active_ro=2 expected=5' not in rows or
                T57['FALLBACK'] not in log or any(fault in log for fault in T57['FATAL'])):
            raise ValueError('name collision was not cleanly rolled back')
        return
    commands.extend(('remove', name) for name in reversed(NAMES))
    expected = [f'T72: DM op={step} name={name} ret=0' for step, name in commands]
    if dm != expected or 'T61Y: DM_SUMMARY created=5 loaded=5 resumed=5 active_ro=5 expected=5' not in rows:
        raise ValueError('incomplete DM activation, table verification or removal')
    count = 3 if case in ('partial', 'symlink') else 5
    mounts = [m[1] for line in rows if (m := re.match(r'T57: STAGE t61_mount name=(\w+) dm=dm-\d+ ok=1 ', line))]
    unmounts = [m[1] for line in rows if (m := re.match(r'T57: STAGE t61_umount name=(\w+) ret=0 ', line))
                and m[1] in NAMES]
    if mounts != list(NAMES[:count]) or unmounts != mounts[::-1]:
        raise ValueError('canonical mount/cleanup sequence')
    if case in ('partial', 'symlink'):
        if readers or 'T72: SKIP reason=dm-mounts mounted=3' not in rows or any('EXEC name=' in row for row in rows):
            raise ValueError('child ran on incomplete roots')
        return
    if case in INVALID_ROLES:
        positions = {'missing-role': 8, 'changed-label': 8, 'swapped-roles': 2}
        if (readers != ['T72: reader chroot five_ro=1 runtime=1 names=1'] or
                'T76: SKIP reason=unverified-byname' not in rows or
                any(x.startswith(('T61E: CLONE', 'T61E: EXEC', 'T76: BYNAME links=', 'T76: BYNAME verified='))
                    for x in rows) or case in positions and f'T76: BYNAME mismatch slot={positions[case]}' not in rows):
            raise ValueError('unverified partitions did not block init')
        return
    if not {'T76: BYNAME verified=8', 'T76: BYNAME links=8', 'T72: aliases verified=8'} <= set(rows):
        raise ValueError('missing by-name validation, setup or private reader evidence')
    expected_readers = (['T72: reader mismatch'] * 2 if case == 'wrong-content' else
                        [f'T72: reader {role} five_ro=1 runtime=1 names=1' for role in ('chroot', 'pid1')])
    result = f'exited=1 code={int(case == "wrong-content")} signal=0'
    if readers != expected_readers or any(not any(row.startswith(role) and result in row for row in rows)
                                          for role in ('T61: WAIT ', 'T61E: WAIT ')):
        raise ValueError('missing verified readers or wrong exit')


def run(tmp, cmd, head, reader, case):
    layout = parse_layout(head)
    args = cmd
    if case != 'device':
        extra = list(ROLES)
        if case == 'missing-role':
            extra.pop()
        elif case == 'changed-label':
            extra[-1] = (41, 'userdata_old')
        elif case == 'swapped-roles':
            extra[-2:] = [(40, 'userdata'), (41, 'cache')]
        disk = T57['make_disk'](tmp, head, layout, populate=lambda n, r: populate(n, r, reader, case),
                                extra_partitions=extra)
        if case in ('metadata', 'ext4'):
            pos = BACKUP if case == 'metadata' else layout['vendor'][0] + 1024 + 96
            with disk.open('r+b') as f:
                f.seek(T57['MIB'] + pos)
                old = f.read(1)[0]
                f.seek(T57['MIB'] + pos)
                f.write(bytes([old ^ 1 if case == 'metadata' else old | 4]))
        tag = 'unexpected' if case == 'wrong-tag' else 't76-super-fixture'
        args += [*T57['DISK'][:-1], T57['DISK'][-1] + ',serial=' + tag]
    reject = case if case in ('metadata', 'ext4', 'device') else None
    try:
        if case == 'conflict':
            sp.run(args, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=30)
        else:
            T57['run_case'](tmp, args, reject, capture_exit=True, foundations=True)
        check((tmp / 'serial.log').read_text(errors='replace'), case)
    except ValueError:
        log = (tmp / 'serial.log').read_text(errors='replace')
        print('\n'.join([row for row in events(log) if 'T72:' in row or 'T76:' in row or 'STAGE' in row or
                         'DM_SUMMARY' in row or 'WAIT ' in row or 'REJECT' in row or 'EXEC ret' in row][-32:]))
        raise
    print('PASS dm-linear:', case, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--headers', type=Path, required=True)
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    parser.add_argument('image', type=Path, help='trusted ACK Image.gz')
    args = parser.parse_args()
    blob = args.image.read_bytes()
    print('Image.gz', hashlib.sha256(blob).hexdigest(), flush=True)
    head = synthetic_head()
    with tempfile.TemporaryDirectory(prefix='dm-virt-') as directory:
        work = Path(directory)
        (work / 't57-layout.h').write_text(emit_header(head))
        headers = args.headers.resolve()
        T57['compile_elf'](work / 'reader', headers, HERE / 'qemu-dm-reader.c')
        reader = (work / 'reader').read_bytes()
        rd = T57['build_probe'](work, headers, HERE / 'user-storage-init.c', ('dev',), defines=FLAGS)
        collision = T57['build_probe'](work, headers, HERE / 'qemu-dm-conflict.c',
                                       ('dev', 'sys', 'proc', 'probe'), defines=FLAGS)
        for case in ('clean', *INVALID_ROLES, 'conflict', 'symlink', 'wrong-content', 'partial',
                     'metadata', 'ext4', 'device'):
            with tempfile.TemporaryDirectory(prefix=case + '-', dir=work) as path:
                tmp = Path(path)
                initrd = collision if case == 'conflict' else rd
                cmd = T57['prepare_image'](tmp, MACHINE, gzip.decompress(blob), initrd, 0x51b00000,
                                           T57['T39']['LK'], args.embedded_dtb)
                run(tmp, cmd, head, reader, case)


if __name__ == '__main__':
    main()
