#!/usr/bin/env python3
"""Boot T161's two original executables in a diskless ARM64 QEMU guest; verify RAM after poweroff."""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import signal
import struct
import subprocess as sp
import sys
import tempfile
import time

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
SCRIPTS = HERE.parent
LK = runpy.run_path(str(SCRIPTS / 'qemu-lkfb.py'))
qmp, nodes = LK['T39']['qmp'], LK['SFB']['nodes']
BASE, RESERVE, FRAME = LK['BASE'], LK['RESERVE'], LK['FRAME']
SEED = b'\x5a' * FRAME + b'\xa5' * (RESERVE - FRAME)
WIDTH, HEIGHT, PITCH, ROW = 720, 1600, 2944, 2880


def sha(data):
    return hashlib.sha256(data).hexdigest()


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def prepare(tmp, image, board, rd, tagged):
    cmd = LK['prepare'](tmp, image, board, rd, '6089' if tagged else 'no-tag')
    check((tmp / 'ramdisk.gz').read_bytes() == rd, 'staged ramdisk differs from original')
    incoming, live = ((tmp / name).read_bytes() for name in ('virt.dtb', 'live.dtb'))
    dt, virt = nodes(incoming), nodes(live)
    tag = struct.pack('<QIII', BASE, 1, 6089, RESERVE) + b'nt36525b_vdo_hdp_boe_xinli_drv\0\0'
    fb = ('', 'reserved-memory', 'mblock-14-framebuffer')
    check(dt['',]['compatible'] == b'mediatek,MT6765\0' and
          dt['', 'chosen'].get('atag,videolfb') == (tag if tagged else None) and
          dt[fb] == {'reg': struct.pack('>QQ', BASE, RESERVE), 'no-map': b'',
                     'compatible': b'mediatek,framebuffer\0'}, 'incoming LK fixture')
    check(virt['',]['compatible'] == b'linux,dummy-virt\0xiaomi,dandelion\0' and
          't96-virt-only' in virt['',] and 'atag,videolfb' not in virt['', 'chosen'] and fb not in virt and
          not any(b'simple-framebuffer' in p.get('compatible', b'') for tree in (virt, dt) for p in tree.values()),
          'live DT or unsolicited framebuffer')
    off = image.index(board)
    patched = (tmp / 'Image').read_bytes()
    check(patched == image[:off] + live.ljust(len(board), b'\0') + image[off + len(board):] and
          len(patched) == len(image), 'temporary Image changed outside embedded board slot')
    if not tagged:
        (tmp / 'seed.bin').write_bytes(SEED)
        cmd += ['-device', f'loader,file=seed.bin,addr={BASE:#x},force-raw=on']
    check(not set(cmd).intersection({'-netdev', '-net', '-drive', '-blockdev', '-hda', '-fsdev', '-virtfs'})
          and all(cmd[i + 1].startswith('loader,file=') for i, v in enumerate(cmd) if v == '-device'),
          'not an isolated RAM-only guest')
    return cmd, dict(incoming_dtb_sha256=sha(incoming), incoming_atag_fps_x100=6089 if tagged else None,
                     live_dtb_bytes=len(live), live_dtb_sha256=sha(live), temporary_image_sha256=sha(patched),
                     outside_board_slot_identical=True)


def elf(path, bits):
    data = path.read_bytes()
    cls, machine, ph_size = (2, 183, 56) if bits == 64 else (1, 40, 32)
    check(data[:7] == b'\x7fELF' + bytes([cls, 1, 1]), f'{path}: ELF class/data')
    kind, arch = struct.unpack_from('<HH', data, 16)
    check(kind in (2, 3) and arch == machine, f'{path}: wrong ARM executable')
    offset = struct.unpack_from('<Q', data, 32)[0] if bits == 64 else struct.unpack_from('<I', data, 28)[0]
    size, count = struct.unpack_from('<HH', data, 54 if bits == 64 else 42)
    check(size == ph_size and offset + count * size <= len(data), f'{path}: program header bounds')
    types = [struct.unpack_from('<I', data, offset + i * size)[0] for i in range(count)]
    check(1 in types and 3 not in types, f'{path}: missing PT_LOAD or requires PT_INTERP')
    return data


def ramdisk(tmp, programs, uapi):
    target = tmp / 'init'
    LK['T57']['compile_elf'](target, uapi, HERE / 'init.c', includes=(SCRIPTS,))
    init = target.read_bytes()
    entry = runpy.run_path(str(SCRIPTS / 'pack-miniuser-boot.py'))['newc_entry']
    cpio = b''.join(entry(i, name, 0o040755, 2) for i, name in enumerate(('dev', 'sys', 'proc'), 1))
    cpio += entry(4, 'init', 0o100755, 1, init)
    for i, (name, binary) in enumerate(programs.items(), 5):
        cpio += entry(i, name, 0o100755, 1, binary)
    cpio += entry(0, 'TRAILER!!!', 0, 1)
    return gzip.compress(cpio, mtime=0), init


def reference():
    result = bytearray(ROW * HEIGHT)
    for y in range(HEIGHT):
        for x in range(WIDTH):
            struct.pack_into('4B', result, y * ROW + 4 * x, (x + 3*y + 17) & 255,
                             (5*x + y + 23) & 255, (x ^ y ^ 0xa7) & 255, 255)
    return bytes(result)


def snapshot(tmp, cmd, rd, serial, info):
    def expired(*_):
        raise TimeoutError('QMP or guest poweroff deadline')

    def capture(name, address, size):
        qmp(vm, 'pmemsave', val=address, size=size, filename=name)
        data = (tmp / name).read_bytes()
        check(len(data) == size, f'short QMP read: {name}')
        return data

    with os.fdopen(os.memfd_create('t161-serial'), 'r+b') as uart:
        cmd[cmd.index('file:serial.log')] = f'file:/proc/self/fd/{uart.fileno()}'
        with sp.Popen([*cmd, '-no-shutdown', '-qmp', 'stdio', '-S'], cwd=tmp, text=True,
                      pass_fds=(uart.fileno(),), stdin=sp.PIPE, stdout=sp.PIPE) as vm:
            signal.signal(signal.SIGALRM, expired)
            signal.alarm(60)
            try:
                info['qemu'] = json.loads(vm.stdout.readline())['QMP']['version']
                qmp(vm, 'qmp_capabilities')
                info['block_devices'] = qmp(vm, 'query-block')
                check(not info['block_devices'], 'unexpected block device')
                loaded = capture('rd.bin', LK['RAMDISK'], len(rd))
                check(loaded == rd, 'QMP initrd differs from newc gzip')
                before = capture('before.bin', BASE, RESERVE)
                check(before == SEED, 'QMP pre-boot sentinel mismatch')
                info.update(qmp_loaded_ramdisk_sha256=sha(loaded), qmp_before_sha256=sha(before))
                qmp(vm, 'cont')
                while qmp(vm, 'query-status')['status'] != 'shutdown':
                    check(b'Kernel panic' not in os.pread(uart.fileno(), 1 << 20, 0), 'kernel panic')
                    time.sleep(0.08)
                after = capture('after.bin', BASE, RESERVE)
                info['qmp_after_shutdown_sha256'] = sha(after)
                qmp(vm, 'quit')
                check(vm.wait(timeout=5) == 0, 'QEMU exit status')
                return after
            finally:
                signal.alarm(0)
                if vm.poll() is None:
                    vm.kill()
                    vm.wait(timeout=5)
                uart.seek(0)
                log = uart.read()
                serial.write_bytes(log)
                info.update(serial_log=serial.name, serial_sha256=sha(log),
                            events=[line for line in log.decode(errors='replace').splitlines()
                                    if any(t in line for t in ('T161Q:', 'DAND-FB:', 'reboot:', 'LKFB:', 'simplefb registered!'))])


def verify_log(serial, name):
    log = serial.read_text(errors='replace')
    for token in (*LK['T57']['FATAL'], LK['T57']['FALLBACK'], 'T161Q: FAIL', 'DAND-FB: FAIL'):
        check(token not in log, f'{serial.name}: {token}')
    tagged = name == 'pixels'
    order = ['Linux version 6.12.97-', '#145 SMP', 'T47FDT: keep ']
    for token in ('LKFB: validated one-frame device supplied', 'format=a8r8g8b8, mode=720x1600x32, linelength=2944',
                  'fb0: simplefb registered!'):
        check(log.count(token) == int(tagged), f'wrong registration: {token}')
        if tagged:
            order.append(token)
    check(re.findall(r'DAND-FB: PASS (\S+)', log) == [name], 'missing or extra PASS')
    order += ['Run /init as init process', 'T161Q: PID1 t96-virt-only devtmpfs proc sysfs null=1:3 socket ready',
              'T161Q: fb0=29:0 exec /test64 pixels' if tagged else 'T161Q: fb0 absent exec /test64 missing',
              f'DAND-FB: PASS {name}', 'reboot: Power down']
    pos = 0
    for token in order:
        check(token in log[pos:], f'missing or out of order: {token}')
        pos = log.index(token, pos) + len(token)


def verify_pixels(after, expected, info):
    rows = [after[i:i + PITCH] for i in range(0, FRAME, PITCH)]
    visible = b''.join(r[:ROW] for r in rows)
    padding = b''.join(r[ROW:] for r in rows)
    tail = after[FRAME:]
    info.update(qmp_visible_sha256=sha(visible), qmp_frame_sha256=sha(after[:FRAME]),
                qmp_padding_sha256=sha(padding), qmp_tail_sha256=sha(tail), reservation_unchanged=after == SEED,
                padding_unchanged=padding == b'\x5a' * (HEIGHT * (PITCH - ROW)), tail_unchanged=tail == SEED[FRAME:])
    check(info['padding_unchanged'] and info['tail_unchanged'], 'padding or tail modified')
    if expected is None:
        check(after == SEED, 'missing: reservation changed')
    else:
        if visible != expected:
            i = next(i for i, (a, b) in enumerate(zip(visible, expected)) if a != b)
            raise ValueError(f'BGRA mismatch x={i % ROW // 4} y={i // ROW} byte={i % 4}: {visible[i]} != {expected[i]}')
        info['verified_pixels'] = WIDTH * HEIGHT


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('kernel', 'board', 'uapi', 'programs', 'out'):
        parser.add_argument('--' + name, type=lambda path: Path(path).resolve(), required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    LK['prepare'].__globals__['BOARD'] = args.board
    check(LK['MACHINE'] == ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '2',
                            '-m', '1536M', '-display', 'none', '-nic', 'none', '-no-reboot', '-nodefaults'] and
          LK['T39']['MACHINE'] == 'virt,virtualization=on,gic-version=3', 'unexpected QEMU configuration')
    check((BASE, RESERVE, FRAME) == (0x7ec50000, 0xfb0000, HEIGHT * PITCH), 'unexpected LK fixture')
    programs = {f'test{bits}': elf(args.programs / f'test{bits}', bits) for bits in (64, 32)}
    kernel = args.kernel.read_bytes()
    check(sha(kernel) == 'a048e6027ebb941f7f890669ce4d36d1e47b526eb3309d4e8d8ec7b37b3cb943', 'T145 kernel')
    image, board = gzip.decompress(kernel), args.board.read_bytes()
    check(len(board) == 32678 and sha(board) == '87962c42eb1d8ffcab63eaa2757577f8e96345116eec92e6bb63bb02ea68dd24'
          and image.count(board) == 1, 'T145 embedded board')
    reference_bgra = reference()
    sources = [Path(__file__).resolve(), HERE / 'init.c'] + [SCRIPTS / f for f in
               ('qemu-probe.h', 'qemu-lkfb.py', 'qemu-simplefb.py', 'qemu-t57.py', 'qemu-t39.py', 'pack-miniuser-boot.py')]
    with tempfile.TemporaryDirectory(prefix='.t161-', dir=args.out) as d:
        os.environ.update(TMPDIR=d, HOME=d, XDG_CACHE_HOME=d)
        rd, init = ramdisk(Path(d), programs, args.uapi)
        report = dict(scope='T145 synthetic ARM64 QEMU virt, T161 diskless clients only; no Android UI or physical display',
                      sources_sha256={p.name: sha(p.read_bytes()) for p in sources},
                      inputs={n: dict(bytes=len(b), sha256=sha(b)) for n, b in programs.items()},
                      kernel_gz_sha256=sha(kernel), image_sha256=sha(image), board_sha256=sha(board),
                      board_offset=image.index(board), board_bytes=len(board), init_sha256=sha(init),
                      ramdisk_sha256=sha(rd), ramdisk_bytes=len(rd), base=hex(BASE), reserve_bytes=RESERVE,
                      width=WIDTH, height=HEIGHT, pitch=PITCH, row_bytes=ROW, frame_bytes=FRAME,
                      visible_bytes=len(reference_bgra), expected_visible_sha256=sha(reference_bgra),
                      padding_bytes=(PITCH - ROW) * HEIGHT, tail_bytes=RESERVE - FRAME,
                      seed='frame=0x5a tail=0xa5', seed_sha256=sha(SEED), cases={})
        for name in ('pixels', 'missing'):
            tmp = Path(d) / name
            tmp.mkdir()
            serial = args.out / f'{name}.serial.log'
            info = report['cases'][name] = dict(passed=False)
            try:
                cmd, fixture = prepare(tmp, image, board, rd, name == 'pixels')
                info.update(fixture, entry_sha256=sha((tmp / 'entry.bin').read_bytes()))
                after = snapshot(tmp, cmd, rd, serial, info)
                archive = gzip.compress(after, mtime=0)
                (args.out / f'{name}.qmp.bin.gz').write_bytes(archive)
                info['qmp_archive_sha256'] = sha(archive)
                verify_log(serial, name)
                verify_pixels(after, reference_bgra if name == 'pixels' else None, info)
                info['passed'] = True
                print(f'PASS {name}: after shutdown {sha(after)}; padding and tail intact', flush=True)
            except (OSError, RuntimeError, ValueError, sp.SubprocessError) as exc:
                info['error'] = str(exc)
                print(f'FAIL {name}: {exc}', flush=True)
    report['unchanged_inputs'] = all((args.programs / name).read_bytes() == data for name, data in programs.items())
    report['passed'] = report['unchanged_inputs'] and all(c['passed'] for c in report['cases'].values())
    (args.out / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
    if not report['passed']:
        sys.exit(1)


if __name__ == '__main__':
    main()
