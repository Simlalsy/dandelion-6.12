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
sys.path.insert(0, str(Path(__file__).resolve().parent))
from t57_layout import BACKUP, NAMES, SUPER_BYTES, parse_layout

T39 = runpy.run_path(str(Path(__file__).with_name('qemu-t39.py')))
DTB = Path(__file__).resolve().parents[1] / 'out/dandelion-t56-override.dtb'
MIB = 1024 * 1024
DISK = ['-drive', 'file=vd.raw,format=raw,if=none,id=vd,readonly=on',
        '-device', 'virtio-blk-device,drive=vd']
FALLBACK = 'T47FDT: embedded board FDT failed validation; keeping bootloader FDT'
FATAL = ('Kernel panic', 'Internal error:', 'BUG:', 'WARNING:', 'Oops:')
PANIC = 'Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000'
AUDIT_SYSTEM_PROP = b'ro.product.system.name=dandelion\nro.build.version.sdk=30\nro.build.version.release=11\n'
AUDIT_INTERP = b'/system/bin/bootstrap/linker\0'
AUDIT_SYSTEM_MARKERS = [
    f'T57: AUDIT sysinit bytes=8192 type=3 machine=183 phnum=4 load=1 interp_kind=1 interp_bytes={len(AUDIT_INTERP)} dyn=1 tls=1 phdr_ok=1',
    'T57: AUDIT sysinit_dyn entries=4 needed=3 runpath=1 complete=1',
    f'T57: AUDIT sysinit_props bytes={len(AUDIT_SYSTEM_PROP)} sdk=30 release=11',
    'T57: AUDIT sysinit_policy cil=1 file_ctx=1 property_ctx=1 service_ctx=1',
    'T57: AUDIT sysinit_entry bootstrap_linker=1 linker64=1 libc=1 libbase=1',
    'T57: AUDIT sysinit_libs libselinux=1 libfs_mgr=1 libcxx=1',
]
AUDIT_VENDOR_MARKERS = [
    'T57: AUDIT vendor_policy cil=1 file_ctx=1 property_ctx=1',
    'T57: AUDIT vendor_entry init_hw=1 build_prop=1',
]


def prepare_boot(tmp, machine, boot, dtb_path=DTB):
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
    return prepare_image(tmp, machine, image, ramdisk, raddr, cmdline, dtb_path)


def prepare_image(tmp, machine, image, ramdisk, raddr, cmdline, dtb_path):
    if image[56:60] != b'ARM\x64' or len(image) >= 0x3f80000:
        raise ValueError('unexpected AArch64 Image')
    dtb = dtb_path.read_bytes()
    if (len(dtb) < 40 or dtb[:4] != b'\xd0\x0d\xfe\xed'
            or int.from_bytes(dtb[4:8], 'big') != len(dtb) or image.count(dtb) != 1):
        raise ValueError(f'expected exactly one embedded {dtb_path.name}')
    # Invalidate only the temporary Image's embedded FDT to retain the QEMU virt tree.
    (tmp / 'Image').write_bytes(image.replace(dtb, b'\0' + dtb[1:], 1))
    (tmp / 'ramdisk.gz').write_bytes(ramdisk)
    T39['prepare'](tmp, machine, cmdline, len(image), ramdisk, raddr)
    return machine + ['-machine', T39['MACHINE'], '-serial', 'file:serial.log', '-monitor', 'none',
        '-device', 'loader,file=entry.bin,addr=0x44000000,cpu-num=0,force-raw=on',
        '-device', 'loader,file=Image,addr=0x49000000,force-raw=on',
        '-device', 'loader,file=virt.dtb,addr=0x47880000,force-raw=on',
        '-device', f'loader,file=ramdisk.gz,addr={raddr:#x},force-raw=on']


def compile_elf(elf, headers, source, defines=(), *, compat_headers=None, includes=()):
    arch = (['--target=armv7a-linux-gnueabihf', '-marm', '-fomit-frame-pointer', '-nostdinc',
             '-isystem', headers, '-isystem', compat_headers] if compat_headers else
            ['--target=aarch64-linux-gnu', '-I', headers])
    sp.run(['clang', *arch, '-std=gnu11', '-Wall', '-Wextra', '-Werror',
            '-Os', '-ffreestanding', '-fno-stack-protector', '-fno-pic', '-fno-pie',
            '-nostdlib', '-static', '-fuse-ld=lld', '-Wl,-e,_start', '-Wl,--build-id=none',
            '-Wl,-z,max-page-size=4096', '-I', elf.parent, *[f'-I{i}' for i in includes],
            *['-D' + d for d in defines], source, '-o', elf], check=True, timeout=30)
    blob = elf.read_bytes()
    bits, machine = (1, 40) if compat_headers else (2, 183)
    if blob[:6] != b'\x7fELF' + bytes([bits, 1]) or blob[16:20] != bytes([2, 0, machine, 0]):
        raise ValueError(f'unexpected probe executable: {source.name}')


def compile_guest_module(tmp, tree, source, name, *, kbuild=''):
    shutil.copyfile(source, tmp / f'{name}.c')
    (tmp / 'Makefile').write_text(f'obj-m := {name}.o\n' + kbuild)
    sp.run(['make', '-s', '-C', tree, f'M={tmp}', 'ARCH=arm64', 'LLVM=1', 'W=1', 'modules'],
           check=True, timeout=90)
    ko = (tmp / f'{name}.ko').read_bytes()
    if ko[:6] != b'\x7fELF\x02\x01' or ko[16:20] != b'\x01\x00\xb7\x00':
        raise ValueError('expected an arm64 relocatable module')
    return ko


def build_probe(tmp, headers, source, directories, files=(), defines=(), *, exec_copy=None):
    elf = tmp / 'probe-init'
    compile_elf(elf, headers, source, defines)
    newc = runpy.run_path(str(Path(__file__).with_name('pack-miniuser-boot.py')))['newc_entry']
    cpio = b''.join(newc(i, name, 0o040755, 2) for i, name in enumerate(directories, 1))
    cpio += newc(len(directories) + 1, 'init', 0o100755, 1, elf.read_bytes())
    if exec_copy:
        cpio += newc(len(directories) + 2, exec_copy, 0o100755, 1, elf.read_bytes())
    for i, (name, blob) in enumerate(files, len(directories) + 2 + bool(exec_copy)):
        cpio += newc(i, name, 0o100400, 1, blob)
    return gzip.compress(cpio + newc(0, 'TRAILER!!!', 0, 1), mtime=0)


def make_disk(tmp, head, layout, live_audit=False, populate=None, extra_partitions=()):
    disk = tmp / 'vd.raw'
    with disk.open('xb') as f:
        f.truncate(SUPER_BYTES + (2 + len(extra_partitions)) * MIB)
    last = (MIB + SUPER_BYTES) // 512 - 1
    gpt = ['sgdisk', f'--new=1:2048:{last}', '--change-name=1:super']
    for number, label in extra_partitions:
        gpt.extend([f'--new={number}:{last + 1}:{last + 2048}', f'--change-name={number}:{label}'])
        last += 2048
    sp.run([*gpt, disk], stdout=sp.DEVNULL, check=True)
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
                if live_audit:
                    fixture = bytearray(8192)
                    fixture[:16] = b'\x7fELF\x02\x01\x01' + bytes(9)
                    struct.pack_into('<HHIQQQIHHHHHH', fixture, 16, 3, 183, 1, 0x1000, 64, 0, 0, 64, 56, 4, 0, 0, 0)
                    phdr = '<IIQQQQQQ'
                    struct.pack_into(phdr, fixture, 64, 1, 4, 0, 0, 0, 0x500, 0x500, 0x1000)
                    struct.pack_into(phdr, fixture, 120, 3, 4, 0x300, 0x300, 0x300, len(AUDIT_INTERP), len(AUDIT_INTERP), 1)
                    struct.pack_into(phdr, fixture, 176, 2, 6, 0x400, 0x400, 0x400, 80, 80, 8)
                    struct.pack_into(phdr, fixture, 232, 7, 4, 0x600, 0x600, 0x600, 16, 16, 8)
                    fixture[0x300:0x300 + len(AUDIT_INTERP)] = AUDIT_INTERP
                    for i, (tag, value) in enumerate([(1, 1), (1, 2), (1, 3), (29, 4), (0, 0)]):
                        struct.pack_into('<qQ', fixture, 0x400 + i * 16, tag, value)
                    (props / 'bin/init').write_bytes(fixture)
                    (props / 'etc/selinux').mkdir(parents=True)
                    for leaf in ('plat_sepolicy.cil', 'plat_file_contexts', 'plat_property_contexts', 'plat_service_contexts'):
                        (props / 'etc/selinux' / leaf).write_text('synthetic policy fixture\n')
                    (props / 'bin/bootstrap').mkdir()
                    (props / 'bin/bootstrap/linker').write_bytes(b'fixture\n')
                    (props / 'bin/linker64').write_bytes(b'fixture\n')
                    (props / 'lib64').mkdir()
                    for leaf in ('libc.so', 'libbase.so', 'libselinux.so', 'libfs_mgr.so', 'libc++.so'):
                        (props / 'lib64' / leaf).write_bytes(b'fixture\n')
            if live_audit and name == 'vendor':
                (root / 'etc/selinux').mkdir(parents=True)
                for leaf in ('vendor_sepolicy.cil', 'vendor_file_contexts', 'vendor_property_contexts'):
                    (root / 'etc/selinux' / leaf).write_text('synthetic vendor policy fixture\n')
                (root / 'etc/init/hw').mkdir(parents=True)
                (root / 'etc/init/hw/init.mt6765.rc').write_text('synthetic vendor init fixture\n')
            if live_audit and name == 'system':
                (props / 'build.prop').write_bytes(AUDIT_SYSTEM_PROP)
            else:
                (props / 'build.prop').write_text(f'ro.product.{name}.name=dandelion\n')
            if populate:
                populate(name, root)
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


def check_log(log, reject, capture_exit=False, foundations=False, live_audit=False):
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
            expected.append(f'T57: FILE {name} build.prop=1')
            if live_audit and name == 'system':
                expected += AUDIT_SYSTEM_MARKERS
            if live_audit and name == 'vendor':
                expected += AUDIT_VENDOR_MARKERS
            expected.append(f'T57: UMOUNT {name} ret=0')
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


def run_case(tmp, cmd, reject=None, capture_exit=False, foundations=False, live_audit=False):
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
        check_log(log, reject, capture_exit, foundations, live_audit)
    except ValueError as exc:
        lines = log.splitlines()
        relevant = [s for s in lines if 'T57:' in s or any(f in s for f in FATAL)]
        tail = '\n'.join(s[:200] for s in (relevant or lines)[-10:])
        raise ValueError(f'{label}: {exc}\n{tail}') from exc
    if capture_exit:
        suffix = ' FOUNDATIONS' if foundations else ''
        suffix += ' LIVE_AUDIT' if live_audit else ''
        print(f'PASS capture-exit {label}: mounted={0 if reject else 5} init={int(not reject)} HOLD EXIT PANIC{suffix}', flush=True)
    else:
        print(f'PASS {label}: mounted={0 if reject else 5} init={int(not reject)} HOLD ALIVE', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('boot', type=Path)
    parser.add_argument('head', type=Path)
    parser.add_argument('--embedded-dtb', type=Path, default=DTB,
                        help='exact board DTB in the kernel (default: T56)')
    parser.add_argument('--capture-exit', action='store_true', help='require DONE/HOLD then the expected PID 1 exit panic')
    parser.add_argument('--android-foundations', action='store_true',
                        help='require T59 binderfs, permissive SELinux and Device Mapper control checks')
    parser.add_argument('--live-android-audit', action='store_true',
                        help='require T60 read-only ELF, policy and library checks on synthetic system/vendor')
    args = parser.parse_args()
    if args.android_foundations and not args.capture_exit:
        parser.error('--android-foundations requires --capture-exit')
    if args.live_android_audit and not args.android_foundations:
        parser.error('--live-android-audit requires --capture-exit --android-foundations')
    boot, head = args.boot.read_bytes(), args.head.read_bytes()
    layout = parse_layout(head)
    machine = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '1',
               '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot']
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        cmd = prepare_boot(tmp, machine, boot, args.embedded_dtb)
        disk = make_disk(tmp, head, layout, args.live_android_audit)
        options = dict(capture_exit=args.capture_exit, foundations=args.android_foundations,
                       live_audit=args.live_android_audit)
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
