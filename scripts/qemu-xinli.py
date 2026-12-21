#!/usr/bin/env python3
"""Load the unmodified Xinli panel on a synthetic DSI bus. Not a test of a physical panel or scanout."""
import argparse
import gzip
import hashlib
from pathlib import Path
import runpy
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '2',
           '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot', '-nodefaults']


def fixture(tmp, case, fbdev):
    def put(path, name, *values, fmt='x'):
        sp.run(['fdtput', '-p', '-t', fmt, 'virt.dtb', path, name, *values], cwd=tmp, check=True)
    if case == 'guard':
        return ['missing fixture refused']
    if case != 'wrong-board':
        put('/', 'compatible', 'linux,dummy-virt', 'xiaomi,dandelion', fmt='s')
    put('/', 't95-panel-fixture')
    reject = fbdev or case not in ('6070', '6089')
    if reject:
        put('/', 't95-reject')
    if case != 'missing-rate':
        rates = {'6089': [6089], 'other-rate': [6000], 'duplicate-rate': [6070, 6089]}.get(case, [6070])
        put('/chosen', 'xiaomi,xinli-fps-x100', *(f'{n:x}' for n in rates))
    root = '/t95-test/'
    put(root + 'pins', 'gpio-controller')
    put(root + 'pins', '#gpio-cells', '2')
    for i, provider in enumerate(('pins', 'pins/avdd', 'pins/avee')):
        put(root + provider, 'phandle', f'{0x9510 + i:x}')
    put(root + 'dsi', '#address-cells', '1')
    put(root + 'dsi', '#size-cells', '0')
    panel = root + 'dsi/panel@0'
    put(panel, 'compatible', 'xinli,nt36525b-boe-dandelion', fmt='s')
    put(panel, 'reg', '0')
    if case == 'dormant':
        put(panel, 'status', 'disabled', fmt='s')
    put(panel, 'reset-gpios', '9510', '0', '0' if case == 'wrong-reset' else '1')
    put(panel, 'backlight-gpios', '9510', '1', '0')
    put(panel, 'avdd-supply', '9511')
    if case != 'missing-bias':
        put(panel, 'avee-supply', '9512')
    if reject:
        messages = ['probe refused before power or transfers']
    else:
        messages = ['39 prepare failures; dark, bias balanced',
                    f'{case} mode, DCS, gate, blank, sleep and resume verified']
    return (messages + ['host removed, rails off', 'panel and host unloaded']) * 2 + ['backlight unloaded']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tree', type=Path, help='trusted completed ACK arm64 build tree')
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    args = parser.parse_args()
    tree = args.tree.resolve()
    cfg = (tree / '.config').read_text().splitlines()
    if not {'CONFIG_MODULES=y', 'CONFIG_MODULE_UNLOAD=y', 'CONFIG_DRM_MIPI_DSI=y',
            'CONFIG_BACKLIGHT_CLASS_DEVICE=m', 'CONFIG_OF_GPIO=y'}.issubset(cfg):
        parser.error('incompatible build tree')
    fbdev = 'CONFIG_DRM_FBDEV_EMULATION=y' in cfg
    image = (tree / 'arch/arm64/boot/Image.gz').read_bytes()
    print('Image.gz', hashlib.sha256(image).hexdigest(), 'fbdev', fbdev, flush=True)
    with tempfile.TemporaryDirectory(prefix='xinli-virt-') as name:
        tmp = Path(name)
        modules = [('backlight.ko', (tree / 'drivers/video/backlight/backlight.ko').read_bytes())]
        for mod, path in [('xinli', HERE.parent / 'kernel/panel-xinli-nt36525b.c'),
                          ('t95test', HERE / 'qemu-xinli-module.c')]:
            work = tmp / mod
            work.mkdir()
            blob = T57['compile_guest_module'](work, tree, path, mod)
            modules.append((mod + '.ko', blob))
        rd = T57['build_probe'](tmp, tree / 'usr/include', HERE / 'qemu-xinli-init.c', ('dev', 'sys'), modules)
        cases = ['guard', '6070'] if fbdev else ['guard', '6070', '6089', 'missing-rate', 'wrong-board',
                                                'other-rate', 'duplicate-rate', 'dormant', 'wrong-reset', 'missing-bias']
        for case in cases:
            cmd = T57['prepare_image'](tmp, MACHINE, gzip.decompress(image), rd, 0x51b00000,
                                       T57['T39']['LK'], args.embedded_dtb)
            expected = fixture(tmp, case, fbdev)
            serial = tmp / 'serial.log'
            serial.write_bytes(b'')
            sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, timeout=55, check=True)
            log = serial.read_text(errors='replace')
            actual = [row.partition('T95: ')[2] for row in log.splitlines() if 'T95: ' in row]
            faults = [row for row in log.splitlines() if any(s in row for s in
                      (*T57['FATAL'], 'Unknown symbol', 'Call trace:', 'unbalanced', 'still in use', 'failed to detach'))]
            if (actual != expected or faults or T57['FALLBACK'] not in log or 'reboot: Power down' not in log):
                details = [row for row in log.splitlines() if any(s in row for s in
                           ('xinli', 't95-', 't95test', 'backlight', 'probe failed'))]
                raise ValueError(f'{case=} markers={actual} errors={faults[:4]} diagnostics={details[-8:]}')
            print('PASS', case, expected[0], 'x2' if case != 'guard' else '', flush=True)


if __name__ == '__main__':
    main()
