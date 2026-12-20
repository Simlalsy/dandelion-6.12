#!/usr/bin/env python3
"""Exercise the T57 boot image on QEMU virt with a temporary, read-only super disk."""
import argparse
import gzip
from pathlib import Path
import runpy
import shutil
import struct
import subprocess as sp
import sys
import tempfile
import time

sys.dont_write_bytecode = True
from t57_layout import BACKUP, NAMES, SUPER_BYTES, parse_layout

T39 = runpy.run_path(str(Path(__file__).with_name('qemu-t39.py')))
DTB = Path(__file__).resolve().parents[1] / 'out/dandelion-t56-override.dtb'
MIB = 1024 * 1024
DISK = ['-drive', 'file=vd.raw,format=raw,if=none,id=vd,readonly=on',
        '-device', 'virtio-blk-device,drive=vd']
FALLBACK = 'T47FDT: embedded board FDT failed validation; keeping bootloader FDT'
FATAL = ('Kernel panic', 'Internal error:', 'BUG:', 'WARNING:', 'Oops:')
PANIC = 'Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000'


def prepare_boot(tmp, machine, boot):
    size, addr, rsize, raddr, _, _, _, page, version = struct.unpack_from('<9I', boot, 8)
    if boot[:8] != b'ANDROID!' or (addr, page, version) != (0x40080000, 2048, 2):
        raise ValueError('unexpected Android v2 boot header')
    cmdline = (boot[64:576].split(b'\0')[0] + boot[608:1632].split(b'\0')[0]).decode('ascii')
    if 'ramoops.pmsg_size=0' not in cmdline.split():
        raise ValueError('boot cmdline does not isolate pmsg')
    start = page + (size + page - 1) // page * page
    ramdisk = boot[start:start + rsize]
    if len(ramdisk) != rsize or ramdisk[:2] != b'\x1f\x8b':
        raise ValueError('missing or truncated gzip ramdisk')
    image = gzip.decompress(boot[page:page + size])
    if image[56:60] != b'ARM\x64' or len(image) >= 0x3f80000:
        raise ValueError('unexpected AArch64 Image')
    dtb = DTB.read_bytes()
    if dtb[:4] != b'\xd0\x0d\xfe\xed' or image.count(dtb) != 1:
        raise ValueError(f'expected exactly one embedded {DTB.name}')
    # Invalidate only the temporary Image's embedded FDT to retain the QEMU virt tree.
    (tmp / 'Image').write_bytes(image.replace(dtb, b'\0' + dtb[1:], 1))
    (tmp / 'ramdisk.gz').write_bytes(ramdisk)
    T39['prepare'](tmp, machine, cmdline, len(image), ramdisk, raddr)
    return machine + ['-machine', T39['MACHINE'], '-serial', 'file:serial.log', '-monitor', 'none',
        '-device', 'loader,file=entry.bin,addr=0x44000000,cpu-num=0,force-raw=on',
        '-device', 'loader,file=Image,addr=0x49000000,force-raw=on',
        '-device', 'loader,file=virt.dtb,addr=0x47880000,force-raw=on',
        '-device', f'loader,file=ramdisk.gz,addr={raddr:#x},force-raw=on']


def make_disk(tmp, head, layout):
    disk = tmp / 'vd.raw'
    with disk.open('xb') as f:
        f.truncate(SUPER_BYTES + 2 * MIB)
    last = (MIB + SUPER_BYTES) // 512 - 1
    sp.run(['sgdisk', f'--new=1:2048:{last}', '--change-name=1:super', disk],
           stdout=sp.DEVNULL, check=True)
    with disk.open('r+b') as f:
        f.seek(MIB)
        f.write(head)
        for name, (offset, length) in layout.items():
            root = tmp / name
            root.mkdir()
            props = root
            if name == 'system':
                props = root / 'system'
                (props / 'bin').mkdir(parents=True)
                (props / 'etc/init/hw').mkdir(parents=True)
                (props / 'etc/init/hw/init.rc').write_text('on init\n')
                elf = struct.pack('<16sHHI28xH10x', b'\x7fELF\x02\x01\x01', 3, 183, 1, 64)
                (props / 'bin/init').write_bytes(elf)
                (props / 'bin/init').chmod(0o755)
            (props / 'build.prop').write_text(f'ro.product.{name}.name=dandelion\n')
            fs = tmp / f'{name}.ext4'
            blocks = min(16 * MIB, length) // 4096
            options = ['-N', '32', '-O', '^has_journal'] if name == 'odm' else []
            sp.run(['mkfs.ext4', '-q', '-b', '4096', *options, '-d', root, fs, str(blocks)],
                   check=True, stdout=sp.DEVNULL)
            if fs.stat().st_size != blocks * 4096:
                raise ValueError(f'{name}: unexpected fixture size')
            f.seek(MIB + offset)
            with fs.open('rb') as src:
                shutil.copyfileobj(src, f)
    return disk


def check_log(log, reject, capture_exit=False, foundations=False):
    for fault in FATAL:
        if capture_exit and fault == 'Kernel panic':
            panics = [line for line in log.splitlines() if 'Kernel panic' in line]
            if not panics or any(PANIC not in line for line in panics):
                raise ValueError('unexpected kernel panic')
        elif fault in log:
            raise ValueError(fault)
    expected = [FALLBACK, 'T57: ENTER pid=1']
    if reject:
        if 'T57: MOUNT ' in log:
            raise ValueError('unexpected mount after rejection')
        expected += [f'T57: REJECT {reject}', 'T57: DONE mounted=0 init=0']
    else:
        if 'T57: REJECT' in log:
            raise ValueError('unexpected rejection')
        for name in NAMES:
            expected.append(f'T57: MOUNT {name} ro=1')
            if name == 'system':
                expected += ['T57: INIT elf64=1', 'T57: INIT rc=1']
            expected += [f'T57: FILE {name} build.prop=1', f'T57: UMOUNT {name} ret=0']
        expected.append('T57: DONE mounted=5 init=1')
    if foundations:
        expected += ['T57: FOUNDATION binderfs=1 control=1 binder=1 hwbinder=1 vndbinder=1',
                     'T57: FOUNDATION selinuxfs=1 enforce=0', 'T57: FOUNDATION dm_control=1']
    expected += ['T57: HOLD pid=1']
    if capture_exit:
        expected += ['T57: EXIT pid1 reason=diagnostic-complete after_s=2', PANIC]
    else:
        expected += ['T57: ALIVE seconds=2']
        if not reject:
            expected.append('T57: ALIVE seconds=35')
    pos = 0
    for marker in expected:
        index = log.find(marker, pos)
        if index < 0:
            raise ValueError(f'missing or out of order: {marker}')
        pos = index + len(marker)


def run_case(tmp, cmd, reject=None, capture_exit=False, foundations=False):
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    label = reject or 'clean'
    with sp.Popen(cmd, cwd=tmp, stdin=sp.DEVNULL, stdout=sp.DEVNULL) as vm:
        try:
            wait_seconds = 2 if reject or capture_exit else 35
            deadline = time.monotonic() + wait_seconds + 30
            while vm.poll() is None and time.monotonic() < deadline:
                log = serial.read_text(errors='replace')
                fault = any(f in log for f in FATAL if not (capture_exit and f == 'Kernel panic'))
                if capture_exit:
                    fault |= any('Kernel panic' in line and PANIC not in line for line in log.splitlines())
                    done = PANIC in log
                else:
                    done = f'T57: ALIVE seconds={wait_seconds}' in log
                if done or fault:
                    break
                time.sleep(0.1)
        finally:
            if vm.poll() is None:
                vm.terminate()
    log = serial.read_text(errors='replace')
    try:
        check_log(log, reject, capture_exit, foundations)
    except ValueError as exc:
        lines = log.splitlines()
        relevant = [s for s in lines if 'T57:' in s or any(f in s for f in FATAL)]
        tail = '\n'.join(s[:200] for s in (relevant or lines)[-10:])
        raise ValueError(f'{label}: {exc}\n{tail}') from exc
    if capture_exit:
        suffix = ' FOUNDATIONS' if foundations else ''
        print(f'PASS capture-exit {label}: mounted={0 if reject else 5} init={int(not reject)} HOLD EXIT PANIC{suffix}', flush=True)
    else:
        print(f'PASS {label}: mounted={0 if reject else 5} init={int(not reject)} HOLD ALIVE', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('boot', type=Path)
    parser.add_argument('head', type=Path)
    parser.add_argument('--capture-exit', action='store_true', help='require DONE/HOLD then the expected PID 1 exit panic')
    parser.add_argument('--android-foundations', action='store_true',
                        help='require T59 binderfs, permissive SELinux and Device Mapper control checks')
    args = parser.parse_args()
    if args.android_foundations and not args.capture_exit:
        parser.error('--android-foundations requires --capture-exit')
    boot, head = args.boot.read_bytes(), args.head.read_bytes()
    layout = parse_layout(head)
    machine = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '1',
               '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot']
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        cmd = prepare_boot(tmp, machine, boot)
        disk = make_disk(tmp, head, layout)
        options = dict(capture_exit=args.capture_exit, foundations=args.android_foundations)
        run_case(tmp, cmd + DISK, **options)
        with disk.open('r+b', buffering=0) as f:
            f.seek(MIB + BACKUP)
            f.write(bytes([head[BACKUP] ^ 1]))
            run_case(tmp, cmd + DISK, 'metadata', **options)
            f.seek(MIB + BACKUP)
            f.write(head[BACKUP:BACKUP + 1])
            flags = MIB + layout['system'][0] + 1024 + 96
            f.seek(flags)
            incompat = f.read(1)[0]
            f.seek(flags)
            f.write(bytes([incompat | 4]))
        run_case(tmp, cmd + DISK, 'ext4', **options)
        run_case(tmp, cmd, 'device', **options)


if __name__ == '__main__':
    try:
        main()
    except (OSError, EOFError, ValueError, struct.error, sp.SubprocessError) as error:
        sys.exit(f'FAIL T57: {error}')
