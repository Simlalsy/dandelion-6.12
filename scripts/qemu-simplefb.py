#!/usr/bin/env python3
"""Run the unmodified T94 simplefb sources on synthetic, diskless QEMU RAM only."""
import gzip
import hashlib
from pathlib import Path
import runpy
import shutil
import struct
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
nodes = runpy.run_path(str(HERE / 'gic-intid.py'))['nodes']
TREE = Path('/root/src/ack-6.12-t94-display-control')
DTB = HERE.parent / 'out/t94-display-dma-control.dtb'
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '2',
           '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot', '-nodefaults']
RAMDISK = 0x51b00000
BASE = 0x5e000000
RESERVE = 0xfb0000
FRAME = 2944 * 1600
HELPERS = ('fb_io_fops', 'cfbfillrect', 'cfbcopyarea', 'cfbimgblt')


def modules(tmp):
    fb = TREE / 'drivers/video/fbdev'
    for filename in ('fb_draw.h', *(name + '.c' for name in HELPERS)):
        shutil.copyfile(fb / 'core' / filename, tmp / filename)
    kbuild = 'obj-m += ' + ' '.join(name + '.o' for name in HELPERS) + '\n'
    driver = T57['compile_guest_module'](tmp, TREE, fb / 'simplefb.c', 'simplefb', kbuild=kbuild)
    files = [(name + '.ko', (tmp / (name + '.ko')).read_bytes()) for name in HELPERS]
    return files + [('simplefb.ko', driver)]


def fixture(tmp, image, rd, length):
    cmd = T57['prepare_image'](tmp, MACHINE, image, rd, RAMDISK, T57['T39']['LK'] + ' fbcon=map:1', DTB)
    path = tmp / 'virt.dtb'
    reserve = f'/reserved-memory/test-fb@{BASE:x}'
    fb = f'/chosen/framebuffer@{BASE:x}'

    def put(node, key, *data, fmt='x'):
        sp.run(['fdtput', '-p', '-t', fmt, path, node, key,
                *(f'{v:x}' if isinstance(v, int) else v for v in data)], check=True, timeout=5)

    put('/', 'qemu-simplefb-fixture')
    put(reserve, 'reg', 0, BASE, 0, RESERVE)
    put(reserve, 'no-map')
    put('/chosen', '#address-cells', 2)
    put('/chosen', '#size-cells', 2)
    put('/chosen', 'ranges')
    put(fb, 'reg', 0, BASE, 0, length)
    put(fb, 'compatible', 'simple-framebuffer', fmt='s')
    put(fb, 'format', 'a8r8g8b8', fmt='s')
    for key, value in [('width', 720), ('height', 1600), ('stride', 2944)]:
        put(fb, key, value)
    tree = nodes(path.read_bytes())
    ram, size = struct.unpack('>QQ', tree[('', 'memory@40000000')]['reg'])
    if (ram, size) != (0x40000000, 512 << 20) or tree[('',)]['compatible'] != b'linux,dummy-virt\0':
        raise ValueError('unexpected QEMU machine or memory')
    if tree[tuple(reserve.split('/'))] != {'reg': struct.pack('>QQ', BASE, RESERVE), 'no-map': b''}:
        raise ValueError('missing exclusive framebuffer reservation')
    if length not in (FRAME, RESERVE) or tree[tuple(fb.split('/'))]['reg'] != struct.pack('>QQ', BASE, length):
        raise ValueError('unexpected framebuffer aperture')
    # Include the T39 entry stub, its EL2 scratch, the staging Image and the kernel relocation.
    spans = [(0x40080000, max((len(image) + 15) & ~15, struct.unpack_from('<Q', image, 16)[0])),
             (0x49000000, (len(image) + 15) & ~15), (0x47880000, path.stat().st_size), (RAMDISK, len(rd))]
    for key, props in tree.items():
        if len(key) == 3 and key[1] == 'reserved-memory':
            spans.append(struct.unpack('>QQ', props['reg']))
    if (0x44000000, 0x20000) not in spans or (tmp / 'entry.bin').stat().st_size > 0x10000:
        raise ValueError('entry or scratch outside reserved span')
    end = ram
    for start, length in sorted(spans):
        if length <= 0 or start < end or start + length > ram + size:
            raise ValueError('overlapping or invalid guest ranges')
        end = start + length
    return cmd


def run(tmp, image, rd, length):
    cmd = fixture(tmp, image, rd, length)
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, timeout=45, check=True)
    log = serial.read_text(errors='replace')
    actual = [line.partition('SFB: ')[2] for line in log.splitlines() if 'SFB: ' in line]
    expected = ['fb0 a8r8g8b8 720x1600 stride=2944', 'mmap and pread rows=1600 visible=720 padding=64',
                'frame boundary enforced' if length == FRAME else 'extra page mappable within larger reg',
                'resource boundary enforced', 'closed and unregistered']
    required = [T57['FALLBACK'], 'format=a8r8g8b8, mode=720x1600x32, linelength=2944',
                'fb0: simplefb registered!', 'reboot: Power down']
    missing = [token for token in required if token not in log]
    faults = [token for token in (*T57['FATAL'], 'cannot reserve video memory', 'Unknown symbol',
                                 'Unable to acquire aperture', 'Unable to register simplefb') if token in log]
    if missing or faults or actual != expected:
        raise ValueError(f'{length=}: {missing=} {faults=} {actual=}')
    print(f'PASS CPU only; reserve={RESERVE:#x} reg={length} bytes; ' + '; '.join(actual), flush=True)


def main():
    config = (TREE / '.config').read_text().splitlines()
    needed = {'CONFIG_ARM64_4K_PAGES=y', 'CONFIG_MODULES=y', 'CONFIG_MODULE_UNLOAD=y',
              'CONFIG_FB=y', 'CONFIG_FB_DEVICE=y', '# CONFIG_FB_SIMPLE is not set',
              '# CONFIG_DRM_SIMPLEDRM is not set', 'CONFIG_OF_RESERVED_MEM=y'}
    blob = (TREE / 'arch/arm64/boot/Image.gz').read_bytes()
    if not needed.issubset(config) or hashlib.sha256(blob).hexdigest() != '79adc74624ab6bfc712bb158e00bb13ee337c5e8dbaef3d5c57b778872bce1a3':
        raise ValueError('expected the trusted T94 build')
    image = gzip.decompress(blob)
    with tempfile.TemporaryDirectory(prefix='qemu-simplefb-') as name:
        tmp = Path(name)
        rd = T57['build_probe'](tmp, TREE / 'usr/include', HERE / 'qemu-simplefb-init.c',
                                ('dev', 'sys'), files=modules(tmp))
        for length in (FRAME, RESERVE):
            run(tmp, image, rd, length)


if __name__ == '__main__':
    main()
