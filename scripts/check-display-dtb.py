#!/usr/bin/env python3
"""Check dormant MT6765 display layouts and strictly bounded board deltas."""
import hashlib
from pathlib import Path
import runpy
import struct
import sys


nodes = runpy.run_path(str(Path(__file__).with_name('gic-intid.py')))['nodes']
SOC = ('', 'soc')
BUS = SOC + ('i2c@1100d000',)
PHY = SOC + ('dsi-phy@11c80000',)
DSI = SOC + ('dsi@14014000',)
BIAS = BUS + ('regulator@3e',)
OUTPUTS = {'outp': 168, 'outn': 173}
DISABLED = b'disabled\0'
T94_SHA256 = '16bfccd15e926b6c5410a258ba6142f1056b7d7c565f34313f07acbbd3b28601'
PIO = SOC + ('pin-controller@10005000',)
SPI3 = SOC + ('spi@11013000',)
PINS = PIO + ('spi3-pins-default',)
PANEL = DSI + ('panel@0',)
PORTS = DSI + ('ports',)
DSI_OUT = PORTS + ('port@1', 'endpoint@0')
PANEL_IN = PANEL + ('port', 'endpoint')
REF_ARGS = {'clocks': '#clock-cells', 'mboxes': '#mbox-cells', 'phys': '#phy-cells',
            'iommus': '#iommu-cells', 'mediatek,gce-client-reg': 3, 'remote-endpoint': 0,
            'pinctrl-0': 0, 'pinctrl-1': 0, 'vmmc-supply': 0, 'vqmmc-supply': 0, 'mediatek,smi': 0}


def cells(*values):
    return struct.pack('>' + 'I' * len(values), *values)


def require(condition):
    if not condition:
        raise ValueError


def check(blob, bias=False):
    tree = nodes(blob)
    handles = {}
    children = set()
    for path, props in tree.items():
        handle = props.pop('phandle', props.get('linux,phandle'))
        if handle is not None:
            require(props.pop('linux,phandle', handle) == handle)
            number, = struct.unpack('>I', handle)
            require(0 < number < 0xffffffff)
            handles[path] = number
        if len(path) > 3 and path[:3] in (BUS, PHY, DSI):
            children.add(path)
        compat = props.get('compatible', b'').lower()
        require('panel' not in path[-1].lower() and b'panel' not in compat and b'nokia,roo' not in compat)
        require('backlight' not in path[-1].lower() and b'backlight' not in compat)
        require(path == BIAS or b'tps65132' not in compat)
        require(path == DSI or b'mediatek,mt6765-dsi\0' not in compat)
        require(path == PHY or b'mediatek,mt6765-mipi-tx\0' not in compat)
    require(len(set(handles.values())) == len(handles))

    def provider(name, compatible, fields):
        path = SOC + tuple(name.split('/'))
        props = tree[path]
        require(compatible in props['compatible'].split(b'\0'))
        require(props.get('status', b'okay\0') in (b'okay\0', b'ok\0'))
        require(all(props[key] == value for key, value in fields.items()))
        return handles[path]

    gic = provider('interrupt-controller@0c000000', b'arm,gic-v3',
                   {'#interrupt-cells': cells(3), 'interrupt-controller': b''})
    sysirq = provider('interrupt-controller@10200a80', b'mediatek,mt6577-sysirq',
                      {'#interrupt-cells': cells(3), 'interrupt-controller': b'', 'interrupt-parent': cells(gic)})
    require(tree[('',)]['interrupt-parent'] == cells(sysirq))
    require(tree[SOC] == {'#address-cells': cells(2), '#size-cells': cells(2),
                          'compatible': b'simple-bus\0', 'ranges': b''})
    require(tree[('', 'aliases')]['i2c6'] == b'/soc/i2c@1100d000\0')
    infra = provider('clock-controller@10001000', b'mediatek,mt6765-infracfg', {'#clock-cells': cells(1)})
    pll = provider('clock-controller@1000c000', b'mediatek,mt6765-apmixedsys', {'#clock-cells': cells(1)})
    mm = provider('clock-controller@14000000', b'mediatek,mt6765-mmsys',
                  {'#clock-cells': cells(1), '#reset-cells': cells(1)})
    spm = provider('clock-controller@10006000/power-controller', b'mediatek,mt6765-power-controller',
                   {'#power-domain-cells': cells(1)})
    pio = provider('pin-controller@10005000', b'mediatek,mt6765-pinctrl',
                   {'gpio-controller': b'', '#gpio-cells': cells(2)})
    require(tree[SOC + ('pin-controller@10005000',)]['gpio-ranges'] == cells(pio, 0, 0, 179))
    bus_cells = {'#address-cells': cells(1), '#size-cells': cells(0)}
    require(tree[BUS] == {
        **bus_cells, 'compatible': b'mediatek,mt6765-i2c\0', 'status': DISABLED,
        'reg': cells(0, 0x1100d000, 0, 0x1000, 0, 0x11000600, 0, 0x80),
        'interrupts': cells(0, 131, 8), 'clocks': cells(infra, 4, infra, 28),
        'clock-names': b'main\0dma\0', 'clock-div': cells(5), 'mediatek,secure-id': cells(6)})
    require(tree[PHY] == {
        'compatible': b'mediatek,mt6765-mipi-tx\0', 'status': DISABLED,
        'reg': cells(0, 0x11c80000, 0, 0x1000), 'clocks': cells(pll, 21),
        'power-domains': cells(spm, 3), '#clock-cells': cells(0), '#phy-cells': cells(0),
        'clock-output-names': b'dsi_mppll\0'})
    require(tree[DSI] == {
        **bus_cells, 'compatible': b'mediatek,mt6765-dsi\0', 'status': DISABLED,
        'reg': cells(0, 0x14014000, 0, 0x1000), 'interrupts': cells(0, 225, 8),
        'clocks': cells(mm, 17, mm, 28, handles[PHY]), 'clock-names': b'engine\0digital\0hs\0',
        'power-domains': cells(spm, 3), 'resets': cells(mm, 17),
        'phys': cells(handles[PHY]), 'phy-names': b'dphy\0'})
    if not bias:
        require(not children)
        return
    require(children == {BIAS} | {BIAS + (name,) for name in OUTPUTS})
    require(tree[BIAS] == {'compatible': b'ti,tps65132\0', 'reg': cells(0x3e), 'status': DISABLED})
    for name, pin in OUTPUTS.items():
        props = tree[BIAS + (name,)]
        props.pop('regulator-name', None)
        require(props == {'enable-gpios': cells(pio, pin, 0)})


def check_dma_control(baseline, candidate):
    check(baseline)
    check(candidate)
    original = nodes(baseline)
    control = nodes(candidate)
    m4u = original[SOC + ('m4u@10205000',)]
    require(m4u['compatible'] == b'mediatek,mt6765-m4u\0' and m4u['#iommu-cells'] == cells(1))
    require(m4u.get('status', b'okay\0') == b'okay\0')
    ports = ('ovl@1400b000', 'ovl@1400c000', 'rdma@1400d000', 'wdma@1400e000')
    for port, (node, kind) in enumerate(zip(ports, ('ovl', 'ovl-2l', 'rdma', 'wdma'))):
        props = original[SOC + (node,)]
        require(props['compatible'].split(b'\0')[0] == b'mediatek,mt6765-disp-' + kind.encode())
        require(props['reg'] == cells(0, int(node.split('@')[1], 16), 0, 0x1000))
        require(props['iommus'] == m4u['phandle'] + cells(port) and 'status' not in props)
        props['status'] = DISABLED
    require(control == original)
    # The node parser does not include the FDT memory reservation map.
    for blob in (baseline, candidate):
        start, _, reserve = struct.unpack_from('>III', blob, 8)
        require(40 <= reserve <= start - 16 and blob[reserve:start] == bytes(start - reserve))


def check_xinli(control, candidate):
    require(hashlib.sha256(control).hexdigest() == T94_SHA256)
    check(control)
    expected = nodes(control)
    actual = nodes(candidate)
    start, strings = struct.unpack_from('>II', candidate, 8)
    names_size, struct_size = struct.unpack_from('>II', candidate, 32)
    require(candidate[8:12] == control[8:12] and candidate[16:32] == control[16:32])
    require(candidate[40:start] == control[40:start])
    require(start + struct_size == strings and strings + names_size == len(candidate))

    handles = {p: v['phandle'] for p, v in actual.items() if 'phandle' in v}
    providers = {v['phandle']: p for p, v in expected.items() if 'phandle' in v}
    added = {PINS, DSI_OUT, PANEL_IN, BIAS + ('outp',), BIAS + ('outn',)}
    require(set(handles) == set(providers.values()) | added)
    require(set(handles.values()) == {cells(i) for i in range(1, len(handles) + 1)})
    original_ids = [handles[providers[h]] for h in sorted(providers)]
    require(original_ids == sorted(original_ids))
    # T94's first shifted provider is the USB PHY, after SPI3's new pinctrl reference.
    require(all(handles[p] == h for h, p in providers.items() if h < cells(41)))
    for path, props in expected.items():
        if path in handles:
            props['phandle'] = handles[path]
        for key in props.keys() & REF_ARGS.keys():
            data = bytearray(props[key])
            offset = 0
            while offset < len(data):
                provider = providers[bytes(data[offset:offset + 4])]
                data[offset:offset + 4] = handles[provider]
                count = REF_ARGS[key]
                if isinstance(count, str):
                    count, = struct.unpack('>I', expected[provider][count])
                offset += 4 * (count + 1)
            require(offset == len(data))
            props[key] = bytes(data)
    require([p for p in actual if p in expected] == list(expected))
    pio = handles[PIO]
    expected[SPI3].update({'mediatek,pad-select': cells(0), 'pinctrl-names': b'default\0',
                           'pinctrl-0': handles[PINS]})
    expected[PINS] = {'phandle': handles[PINS]}
    expected[PINS + ('pins',)] = {'pinmux': cells(0x1501, 0x1601, 0x1701, 0x1801)}
    expected[BIAS] = {'compatible': b'ti,tps65132\0', 'reg': cells(0x3e), 'status': DISABLED}
    for name, pin in OUTPUTS.items():
        path = BIAS + (name,)
        expected[path] = {'phandle': handles[path], 'enable-gpios': pio + cells(pin, 0)}
    expected[PANEL] = {
        'compatible': b'xinli,nt36525b-boe-dandelion\0', 'reg': cells(0), 'status': DISABLED,
        'reset-gpios': pio + cells(45, 1), 'backlight-gpios': pio + cells(154, 0),
        'avdd-supply': handles[BIAS + ('outp',)], 'avee-supply': handles[BIAS + ('outn',)]}
    expected[PORTS] = {'#address-cells': cells(1), '#size-cells': cells(0)}
    expected[DSI_OUT[:-1]] = {**expected[PORTS], 'reg': cells(1)}
    expected[DSI_OUT] = {'reg': cells(0), 'phandle': handles[DSI_OUT], 'remote-endpoint': handles[PANEL_IN]}
    expected[PANEL_IN[:-1]] = {}
    expected[PANEL_IN] = {'phandle': handles[PANEL_IN], 'remote-endpoint': handles[DSI_OUT]}
    require(actual == expected)


def main(args):
    if len(args) == 3 and args[0] == '--xinli':
        try:
            check_xinli(Path(args[1]).read_bytes(), Path(args[2]).read_bytes())
        except (OSError, KeyError, ValueError, struct.error):
            print('FAIL: unexpected Xinli control delta')
            return 1
        print('PASS: pinned T94 plus dormant Xinli panel, bias and SPI3 pins only')
        return 0
    if len(args) == 3 and args[0] == '--dma-control':
        try:
            check_dma_control(Path(args[1]).read_bytes(), Path(args[2]).read_bytes())
        except (OSError, KeyError, ValueError, struct.error):
            print('FAIL: unexpected display DMA control delta')
            return 1
        print('PASS: four display DMA consumers disabled; all other nodes unchanged')
        return 0
    bias = '--bias' in args
    paths = [arg for arg in args if not arg.startswith('-')]
    if len(paths) != 1 or len(args) != 1 + int(bias):
        print('usage: check-display-dtb.py [--bias] FILE.dtb | --dma-control BASE.dtb CONTROL.dtb | '
              '--xinli CONTROL.dtb XINLI.dtb', file=sys.stderr)
        return 2
    try:
        path = Path(paths[0])
        require(path.is_file())
        check(path.read_bytes(), bias)
    except (OSError, KeyError, ValueError, struct.error):
        print('FAIL: invalid input or unexpected display layout')
        return 1
    print('PASS: dormant bias layout' if bias else 'PASS: dormant display baseline')
    return 0


if __name__ == '__main__':
    raise SystemExit(main(sys.argv[1:]))
