#!/usr/bin/env python3
"""Switch between two synthetic DTs and check a single LK framebuffer in QEMU RAM."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import runpy
import signal
import struct
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
SFB = runpy.run_path(str(HERE / 'qemu-simplefb.py'))
T57 = SFB['T57']
T39 = T57['T39']
BOARD = HERE.parent / 'out/t95-xinli-disabled.dtb'
BASE, RESERVE, FRAME = 0x7ec50000, SFB['RESERVE'], SFB['FRAME']
RAMDISK = SFB['RAMDISK']
MACHINE = ['1536M' if x == '512M' else x for x in SFB['MACHINE']]
POSITIVE = ('6070', '6089')
CONSUMERS = ('mediatek,mt6765-disp-ovl', 'mediatek,mt6765-disp-ovl-2l', 'mediatek,mt6765-disp-rdma',
             'mediatek,mt6765-disp-wdma', 'mediatek,mt6765-dsi', 'xinli,nt36525b-boe-dandelion')
CASES = (*POSITIVE, 'no-tag', 'truncated', 'name', 'not-found', 'other-rate', 'tag-base', 'tag-size',
         'other-soc', 'wrong-reg', 'short-reg', 'wrong-type', 'no-nomap', 'nonempty-nomap',
         'disabled', 'reusable', 'duplicate', 'overlap', 'no-reserve', 'out-of-ram', 'wrong-board',
         'incoming-fb', 'live-fb', 'video-off', *CONSUMERS)


def put(path, node, key, *values, fmt='x'):
    sp.run(['fdtput', '-p', '-t', fmt, path, node, key,
            *(f'{x:x}' if isinstance(x, int) else x for x in values)], check=True, timeout=5)


def unsolicited(path):
    root = '/chosen/framebuffer@7ec50000'
    put(path, '/chosen', '#address-cells', 2)
    put(path, '/chosen', '#size-cells', 2)
    put(path, '/chosen', 'ranges')
    put(path, root, 'compatible', 'simple-framebuffer', fmt='s')
    put(path, root, 'reg', 0, BASE, 0, RESERVE)
    put(path, root, 'format', 'a8r8g8b8', fmt='s')
    for name, value in (('width', 720), ('height', 1600), ('stride', 2944)):
        put(path, root, name, value)


def prepare(tmp, image, board, rd, case):
    machine = ['512M' if x == '1536M' and case == 'out-of-ram' else x for x in MACHINE]
    args = T39['LK']
    if case == 'video-off':
        args += ' video=simplefb:off'
    elif case == 'drm-off':
        args += ' video=simpledrm:off'
    cmd = T57['prepare_image'](tmp, machine, image, rd, RAMDISK, args, BOARD)
    lk = tmp / 'virt.dtb'
    live = tmp / 'live.dtb'
    live.write_bytes(lk.read_bytes())
    # Seed consumption belongs to the incoming early scan, not the replacement OF tree.
    for key in ('rng-seed', 'kaslr-seed'):
        if key in SFB['nodes'](live.read_bytes())['', 'chosen']:
            sp.run(['fdtput', '-d', live, '/chosen', key], check=True, timeout=5)
    rate = 6089 if case == '6089' else 6070
    put(live, '/', 't96-virt-only')
    if case != 'wrong-board':
        put(live, '/', 'compatible', 'linux,dummy-virt', 'xiaomi,dandelion', fmt='s')
    if case in POSITIVE:
        put(live, '/', 't96-expect-fb')
        put(live, '/', 't96-rate', rate)
    if case in CONSUMERS:
        put(live, '/t96-competitor', 'compatible', case, fmt='s')
    if case == 'live-fb':
        unsolicited(live)
    if case == 'incoming-fb':
        unsolicited(lk)
    if case != 'other-soc':
        put(lk, '/', 'compatible', 'mediatek,MT6765', fmt='s')
    tag = struct.pack('<QIII', BASE + 4096 * (case == 'tag-base'), int(case != 'not-found'),
                      6000 if case == 'other-rate' else rate, RESERVE - 4096 * (case == 'tag-size'))
    tag += b'nt36525b_vdo_hdp_boe_xinli_drv\0\0'
    if case == 'truncated':
        tag = tag[:-1]
    if case == 'name':
        tag = tag[:20] + b'x' + tag[21:]
    if case != 'no-tag':
        put(lk, '/chosen', 'atag,videolfb', *tag, fmt='bx')
    fb = '/reserved-memory/mblock-14-framebuffer'
    if case != 'no-reserve':
        put(lk, fb, 'reg', 0, BASE + 4096 * (case == 'wrong-reg'), 0, RESERVE - 4096 * (case == 'short-reg'))
        put(lk, fb, 'compatible', 'test,other' if case == 'wrong-type' else 'mediatek,framebuffer', fmt='s')
        if case != 'no-nomap':
            put(lk, fb, 'no-map', *([1] if case == 'nonempty-nomap' else []))
        if case == 'disabled':
            put(lk, fb, 'status', 'disabled', fmt='s')
        if case == 'reusable':
            put(lk, fb, 'reusable')
    if case in ('duplicate', 'overlap'):
        extra = '/reserved-memory/other'
        put(lk, extra, 'no-map')
        put(lk, extra, 'reg', 0, BASE, 0, RESERVE if case == 'duplicate' else 4096)
        if case == 'duplicate':
            put(lk, extra, 'compatible', 'mediatek,framebuffer', fmt='s')
    embedded = live.read_bytes()
    nodes = SFB['nodes'](embedded)
    incoming = SFB['nodes'](lk.read_bytes())
    if len(embedded) > len(board) or 't96-virt-only' not in nodes[('',)] or 't96-virt-only' in incoming[('',)]:
        raise ValueError('invalid synthetic DT pair')
    # Only the embedded data array is replaced; the kernel code and the switch are untouched.
    (tmp / 'Image').write_bytes(image.replace(board, embedded.ljust(len(board), b'\0'), 1))
    if case in POSITIVE:
        reg = struct.pack('>QQ', BASE, RESERVE)
        if (incoming[tuple(fb.split('/'))] != {'reg': reg, 'compatible': b'mediatek,framebuffer\0', 'no-map': b''}
                or incoming['', 'memory@40000000']['reg'] != struct.pack('>QQ', 0x40000000, 1536 << 20)):
            raise ValueError('invalid guest-only reservation')
        spans = [(0x40080000, max(len(image), struct.unpack_from('<Q', image, 16)[0])),
                 (0x49000000, (len(image) + 15) & ~15), (0x47880000, lk.stat().st_size), (RAMDISK, len(rd))]
        spans.extend(struct.unpack('>QQ', p['reg']) for n, p in incoming.items()
                     if len(n) == 3 and n[1] == 'reserved-memory')
        end = 0x40000000
        for addr, size in sorted(spans):
            if addr < end or size <= 0 or addr + size > 0xa0000000:
                raise ValueError('overlapping synthetic RAM ranges')
            end = addr + size
        (tmp / 'seed.bin').write_bytes(b'\x5a' * FRAME + b'\xa5' * (RESERVE - FRAME))
        cmd += ['-device', f'loader,file=seed.bin,addr={BASE:#x},force-raw=on']
    return cmd


def snapshot(tmp, cmd):
    def expired(*_):
        raise TimeoutError('QMP shutdown deadline')
    qmp = T39['qmp']
    target = tmp / 'scan.bin'
    handler = signal.signal(signal.SIGALRM, expired)
    with sp.Popen([*cmd, '-no-shutdown', '-qmp', 'stdio', '-S'], cwd=tmp, stdin=sp.PIPE,
                  stdout=sp.PIPE, text=True) as vm:
        try:
            signal.alarm(45)
            if 'QMP' not in json.loads(vm.stdout.readline()):
                raise ValueError('QMP not ready')
            qmp(vm, 'qmp_capabilities')
            qmp(vm, 'cont')
            while json.loads(vm.stdout.readline()).get('event') != 'STOP':
                pass
            if qmp(vm, 'query-status')['status'] != 'shutdown':
                raise ValueError('guest did not shut down cleanly')
            qmp(vm, 'pmemsave', val=BASE, size=RESERVE, filename=target.name)
            qmp(vm, 'quit')
            if vm.wait(timeout=8):
                raise ValueError('QEMU failed')
        finally:
            signal.alarm(0)
            signal.signal(signal.SIGALRM, handler)
            if vm.poll() is None:
                vm.kill()
    captured = target.read_bytes()
    if len(captured) != RESERVE or captured[FRAME:] != b'\xa5' * (RESERVE - FRAME):
        raise ValueError('changed bytes past first frame')
    for y in range(1600):
        bars = [struct.pack('<I', 0xff000000 | (i * 0x1b0701) | (y & 255)) * 90 for i in range(1, 9)]
        if captured[y * 2944:(y + 1) * 2944] != b''.join(bars) + b'\x5a' * 64:
            raise ValueError(f'visible pixels or row padding differ at {y=}')
    return hashlib.sha256(captured).hexdigest()


def run(tmp, image, board, rd, case):
    cmd = prepare(tmp, image, board, rd, case)
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    digest = ''
    if case in POSITIVE:
        digest = snapshot(tmp, cmd)
    else:
        sp.run(cmd, stdin=sp.DEVNULL, cwd=tmp, timeout=45, check=True)
    log = serial.read_text(errors='replace')
    events = [s.partition('LKTEST: ')[2] for s in log.splitlines() if 'LKTEST: ' in s]
    want = ['embedded virt tree active']
    if case in POSITIVE:
        want.extend(['devtmpfs 0600 and sysfs 29:0 match single frame', 'inherited bytes preserved',
                     'bars written and next page denied', 'fresh dev empty with sysfs still registered',
                     'coldboot add graphics fb0 29:0 delivered',
                     'double height clamped; pan rejected; frame intact'])
    else:
        want.append('no framebuffer registered')
    faults = [token for token in (*T57['FATAL'], T57['FALLBACK'], 'cannot reserve video memory',
                                   'Unable to acquire aperture', 'Unable to register simplefb') if token in log]
    registered = log.count('fb0: simplefb registered!')
    supplied = log.count('LKFB: validated one-frame device supplied')
    rebuilt = 'LKDEV: private graphics/fb0 0600 ioctl and final bar verified'
    order = ['T47FDT: keep ', 'LKFB: validated one-frame device supplied', 'fb0: simplefb registered!',
             'Run /init as init process', 'LKTEST: embedded virt tree active']
    if case in POSITIVE:
        order += ['LKTEST: coldboot add graphics fb0 29:0 delivered', 'LKTEST: ' + want[-1], rebuilt]
    order.append('reboot: Power down')
    positions = [log.find(t) for t in order if case in POSITIVE or t not in order[1:3]]
    if (faults or events != want or registered != int(case in POSITIVE) or
            log.count('LKDEV: ') != int(case in POSITIVE) or
            supplied != int(case in (*POSITIVE, 'video-off')) or
            min(positions) < 0 or positions != sorted(positions)):
        raise ValueError(f'{case=} {events=} {registered=} {supplied=} {positions=} {faults=}')
    print('PASS', case, 'switched', 'private graphics/fb0 0600; frame+tail=' + digest if digest else 'no fb0',
          flush=True)
    return log


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tree', type=Path, required=True, help='trusted built T96 ARM64 tree with exported UAPI')
    parser.add_argument('cases', nargs='*', help='default: both rates and all rejection cases')
    args = parser.parse_args()
    if not set(args.cases).issubset(CASES):
        parser.error('unknown case')
    tree = args.tree.resolve()
    cfg = (tree / '.config').read_text().splitlines()
    if not {'CONFIG_FB_SIMPLE=y', 'CONFIG_FB_DEVICE=y', 'CONFIG_APERTURE_HELPERS=y',
            '# CONFIG_FRAMEBUFFER_CONSOLE is not set', '# CONFIG_DRM_FBDEV_EMULATION is not set',
            '# CONFIG_DRM_SIMPLEDRM is not set'}.issubset(cfg):
        parser.error('unexpected framebuffer configuration')
    board = BOARD.read_bytes()
    if hashlib.sha256(board).hexdigest() != 'a816ff4ea6ba1432ba42c1a207ffd8f0940d9564cd324f6a12faf5f93566a08b':
        parser.error('unexpected embedded board')
    kernel = (tree / 'arch/arm64/boot/Image.gz').read_bytes()
    image = gzip.decompress(kernel)
    print('Image.gz', hashlib.sha256(kernel).hexdigest(), flush=True)
    with tempfile.TemporaryDirectory(prefix='lkfb-virt-') as d:
        tmp = Path(d)
        rd = T57['build_probe'](tmp, tree / 'usr/include', HERE / 'qemu-lkfb-init.c', ('dev', 'sys'))
        for case in args.cases or CASES:
            run(tmp, image, board, rd, case)


if __name__ == '__main__':
    main()
