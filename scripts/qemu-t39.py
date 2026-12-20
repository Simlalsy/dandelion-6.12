#!/usr/bin/env python3
"""Run the archived EL2 alignment case and the dandelion diagnostic Image in QEMU."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import runpy
import struct
import subprocess as sp
import tempfile
import time

MACHINE = 'virt,virtualization=on,gic-version=3'
LK = 'ramoops.mem_address=0x47c90000 ramoops.mem_size=0xe0000 ramoops.pmsg_size=0x10000 ramoops.console_size=0x40000'
ARGS = 'console=ttyAMA0 earlycon=pl011,0x09000000 ignore_loglevel loglevel=8 rdinit=/nonexistent panic=0'
DECODER = runpy.run_path(str(Path(__file__).with_name('decode-bringup-ladder.py')))

# A private EL2 vector records syndrome and registers before Linux installs its own vectors.
STUB = '''
.text
.global _start
_start:
    adr x15, vectors
    msr vbar_el2, x15
    mrs x16, sctlr_el2
    orr x16, x16, #2
    msr sctlr_el2, x16
    isb
    mrs x15, CurrentEL
    mrs x16, sctlr_el2
    mov x17, #0x44010000
    stp x15, x16, [x17]
    mov x5, #0x49000000
    mov x6, #0x40080000
    ldr x7, =IMAGE_SIZE
0:  ldp x13, x14, [x5], #16
    stp x13, x14, [x6], #16
    subs x7, x7, #16
    b.ne 0b
    dsb sy
    ic iallu
    dsb sy
    isb
    mov x0, #0x47880000
    mov x1, xzr
    mov x2, xzr
    mov x3, xzr
    mov x4, #0x40080000
    br x4
.balign 2048
vectors:
.rept 16
    b fault
    .balign 128
.endr
fault:
    mov x17, #0x44010000
    mrs x13, esr_el2
    mrs x14, far_el2
    mrs x15, elr_el2
    stp x13, x14, [x17,#16]
    stp x15, x0,  [x17,#32]
    stp x9, x10,  [x17,#48]
    stp x11, x12, [x17,#64]
    dsb sy
1:  wfe
    b 1b
'''


def prepare(tmp, machine, bootargs, image_size, ramdisk=None, ramdisk_addr=0):
    stub = STUB.replace('IMAGE_SIZE', str((image_size + 15) & ~15))
    sp.run(['aarch64-linux-gnu-as', '-o', 'entry.o', '-'], input=stub.encode(), cwd=tmp, check=True)
    sp.run(['aarch64-linux-gnu-objcopy', '-O', 'binary', 'entry.o', 'entry.bin'], cwd=tmp, check=True)
    sp.run(machine + ['-machine', MACHINE + ',dumpdtb=virt.dtb'], cwd=tmp, check=True, timeout=10)
    def put(*args, fmt='x'):
        sp.run(['fdtput', '-p', '-t', fmt, 'virt.dtb', *args], cwd=tmp, check=True)
    put('/reserved-memory', '#address-cells', '2')
    put('/reserved-memory', '#size-cells', '2')
    put('/reserved-memory', 'ranges')
    for name, addr, size in [('pstore', '47c90000', 'e0000'), ('stub', '44000000', '20000')]:
        node = '/reserved-memory/' + name + '@' + addr
        put(node, 'reg', '0', addr, '0', size)
        put(node, 'no-map')
    host_args = ARGS if ramdisk is None else ARGS.replace(' rdinit=/nonexistent', '')
    put('/chosen', 'bootargs', ' '.join([host_args, bootargs]), fmt='s')
    if ramdisk is not None:
        end = ramdisk_addr + len(ramdisk)
        put('/chosen', 'linux,initrd-start', '0', f'{ramdisk_addr:x}')
        put('/chosen', 'linux,initrd-end', '0', f'{end:x}')


def qmp(proc, name, **args):
    proc.stdin.write(json.dumps({'execute': name, 'arguments': args}) + '\n')
    proc.stdin.flush()
    while True:
        line = proc.stdout.readline()
        if not line:
            raise RuntimeError('QEMU exited before QMP response')
        response = json.loads(line)
        if 'error' in response:
            raise RuntimeError(response['error'])
        if 'return' in response:
            return response['return']


def run(tmp, machine, image, negative, ramdisk=None, ramdisk_addr=0):
    (tmp / 'Image').write_bytes(image)
    serial = tmp / 'serial.log'
    cmd = machine + ['-machine', MACHINE, '-qmp', 'stdio', '-serial', 'file:serial.log', '-S',
        '-device', 'loader,file=entry.bin,addr=0x44000000,cpu-num=0,force-raw=on',
        '-device', 'loader,file=Image,addr=0x49000000,force-raw=on',
        '-device', 'loader,file=virt.dtb,addr=0x47880000,force-raw=on']
    if ramdisk is not None:
        (tmp / 'ramdisk.cpio.gz').write_bytes(ramdisk)
        cmd += ['-device', f'loader,file=ramdisk.cpio.gz,addr={ramdisk_addr:#x},force-raw=on']
    with sp.Popen(cmd, cwd=tmp, text=True, stdin=sp.PIPE, stdout=sp.PIPE) as proc:
        try:
            if not proc.stdout.readline():
                raise RuntimeError('QEMU did not start')
            qmp(proc, 'qmp_capabilities')
            qmp(proc, 'cont')
            deadline = time.monotonic() + (2 if negative else 16)
            while time.monotonic() < deadline:
                if b'Kernel panic' in serial.read_bytes():
                    break
                time.sleep(0.05)
            qmp(proc, 'stop')
            for addr, size, filename in [(0x44010000, 80, 'el2.bin'), (0x47d60000, 65536, 'pmsg.bin')]:
                qmp(proc, 'pmemsave', val=addr, size=size, filename=filename)
            registers = qmp(proc, 'human-monitor-command', **{'command-line': 'info registers'})
        finally:
            if proc.poll() is None:
                qmp(proc, 'quit')
    return (tmp / 'el2.bin').read_bytes(), (tmp / 'pmsg.bin').read_bytes(), serial.read_bytes(), registers


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path, help='Image.gz or Android v2 boot.img')
    parser.add_argument('output', type=Path, help='new output directory')
    parser.add_argument('--negative', action='store_true', help='expect the T35/T36 alignment abort')
    parser.add_argument('--memory', choices=['512M', '6G'], default='512M')
    parser.add_argument('--userspace-selftest', action='store_true',
                        help='load the boot image ramdisk and expect T45USER EL0 markers before PID 1 exit panic')
    parser.add_argument('--diag-selftest', action='store_true',
                        help='load the T49 diagnostic initramfs and expect T49DIAG completion before PID 1 exit panic')
    args = parser.parse_args()
    blob = args.image.read_bytes()
    bootargs = LK + ' ' + 'ramoops.mem_size=0xd0000 ramoops.pmsg_size=0'
    ramdisk = None
    ramdisk_addr = 0
    if blob[:8] == b'ANDROID!':
        size, addr = struct.unpack_from('<II', blob, 8)
        page, version = struct.unpack_from('<II', blob, 36)
        if (addr, page, version) != (0x40080000, 2048, 2):
            parser.error('unexpected boot header')
        main_cmd = blob[64:576].split(b'\0')[0].decode('ascii')
        extra_cmd = blob[608:1632].split(b'\0')[0].decode('ascii')
        # Android boot v2 cmdline is main_cmdline immediately followed by extra_cmdline (no inserted space).
        bootargs = main_cmd + extra_cmd
        if 'ramoops.pmsg_size=0' not in bootargs:
            parser.error('boot cmdline does not isolate pmsg')
        if args.userspace_selftest or args.diag_selftest:
            rsize, ramdisk_addr = struct.unpack_from('<II', blob, 16)
            rstart = page + (size + page - 1) // page * page
            ramdisk = blob[rstart:rstart + rsize]
            if ramdisk[:2] != b'\x1f\x8b':
                parser.error('selftest ramdisk is not gzip')
        blob = blob[page:page+size]
    image = gzip.decompress(blob)
    if image[56:60] != b'ARM\x64' or len(image) >= 0x3f80000:
        parser.error('unexpected AArch64 Image')
    machine = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '1',
               '-m', args.memory, '-display', 'none', '-nic', 'none', '-no-reboot']
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        prepare(tmp, machine, bootargs, len(image), ramdisk, ramdisk_addr)
        el2, pmsg, serial, regs = run(tmp, machine, image, args.negative, ramdisk, ramdisk_addr)
    args.output.mkdir(exist_ok=False)
    for name, data in [('el2.bin', el2), ('pmsg.bin', pmsg), ('serial.log', serial), ('regs.txt', regs.encode())]:
        (args.output / name).write_bytes(data)
    level, control, esr, far, elr, fdt, x9, x10, x11, x12 = struct.unpack('<10Q', el2)
    t39, setup, rungs, count = DECODER['decode'](pmsg)
    trace = DECODER['decode_trace'](pmsg)
    trace_desc = [DECODER['describe'](tag) for tag in trace] if trace is not None else []
    result = [f'Image.gz sha256={hashlib.sha256(blob).hexdigest()}',
              f'{MACHINE} cortex-a53 {args.memory} CurrentEL={level:#x} SCTLR_EL2={control:#x}',
              f'ESR_EL2={esr:#x} FAR_EL2={far:#x} ELR_EL2={elr:#x} x0={fdt:#x}',
              f'x9={x9:#x} x10={x10:#x} x11={x11:#x} x12={x12:#x}',
              f'pmsg={pmsg[:20].hex()} setup={setup} rungs={rungs} watermark={count}',
              f'trace_entries={len(trace) if trace is not None else "absent"} '
              f'last_tag={trace[-1]:#x} last_desc={trace_desc[-1] if trace_desc else "<none>"}',
              *[s for s in serial.decode(errors='replace').splitlines() if any(token in s for token in
                 ['WARNING:', 'Kernel panic', 'ramoops: using', 'Internal error', 'Firmware Bug', 'BUG:',
                  'T45USER:'])]]
    print('\n'.join(result))
    assert level == 8 and control & 3 == 2, 'expected EL2, alignment checks on and MMU off'
    if args.negative:
        assert esr >> 26 == 0x25 and esr & 63 == 0x21 and esr & 64
        assert (elr, far, fdt) == (0x416e60c8, 0x47d6000c, 0x47880000)
        assert (x9, x10, x11, x12) == (0x47d60000, 64, far, 8)
        assert pmsg[:12] == struct.pack('<4sII', b'DBGC', 0, 64)
    else:
        expected_watermark = 4096 if trace is not None else 8128
        assert not esr and t39 and len(setup) == len(rungs) == 8 and count == expected_watermark
        if trace is not None:
            assert len(trace) > 1500, f'trace too short: {len(trace)}'
            assert all(trace), 'zero tag inside published trace'
            # With rdinit=/nonexistent the test VM panics inside prepare_namespace(), so the
            # last observable milestone is console_on_rootfs_done (no init is ever run).
            assert 0xE1B451C5 in trace and 0xE1F00D00 in trace, 'missing initramfs/console milestones'
            assert trace.count(0xE1E1F00D) == 1, 'missing console_on_rootfs_done milestone'
            if args.userspace_selftest or args.diag_selftest:
                assert trace[-1] == 0xE1E1A11A, f'expected about_to_run_init as last tag, got {trace[-1]:#x} ({trace_desc[-1]})'
                assert 0xE1E1F1E1 in trace and 0xE1A511C1 in trace, 'missing post-initramfs kernel_init milestones'
            else:
                assert trace[-1] == 0xE1E1F00D, f'last trace tag {trace[-1]:#x} ({trace_desc[-1]})'
        assert b'0xd0000@0x47c90000' in serial
        if args.userspace_selftest or args.diag_selftest:
            import re
            assert ramdisk is not None, 'selftest requires the custom initramfs'
            if args.diag_selftest:
                assert b'T49DIAG: 0001 ENTER-EL0 pid=1 uid=0' in serial, 'missing T49 EL0 marker'
                done = re.search(rb'T49DIAG: 9999 DONE records=(\d+) storage_mounted=no exiting-pid1', serial)
                assert done and int(done.group(1)) > 50, 'T49 diagnostic did not complete'
            else:
                assert re.search(rb'T45USER:0001 ENTER-EL0 pid=1 uid=0 log_fd=[3-9] mknod_ret=0 mount_ret=0', serial), 'missing EL0 pid1 marker'
                ret = re.search(rb'T45USER:0002 KMSG-WRITE ret=(\d+) syscall-svc0-userspace-ok', serial)
                assert ret and int(ret.group(1)) > 0, 'user-space kmsg write did not report positive return'
                assert b'T45USER:0003 SELFTEST-OK no-storage-touched exiting-pid1' in serial, 'missing selftest completion marker'
            assert b'Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000' in serial, 'PID1 exit did not produce expected panic'
        else:
            assert b'Kernel panic - not syncing: VFS: Unable to mount root fs' in serial
        assert all(s not in serial for s in [b'WARNING:', b'Internal error:', b'BUG:'])
    (args.output / 'result.txt').write_text('\n'.join(result + ['PASS', '']))
    print('PASS')


if __name__ == '__main__':
    main()
