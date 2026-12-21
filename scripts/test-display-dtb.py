#!/usr/bin/env python3
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).with_name('check-display-dtb.py')
check = runpy.run_path(str(SCRIPT))['check']
BASE = SCRIPT.resolve().parents[1] / 'out' / 't63-teei-dandelion.dtb'
CONTROL = BASE.with_name('t94-display-dma-control.dtb')
XINLI = BASE.with_name('t95-xinli-disabled.dtb')
BIAS = '''
    regulator@3e {
        compatible = "ti,tps65132"; reg = <0x3e>; status = "disabled";
        outp { regulator-name = "PRIVATE"; enable-gpios = <&pio 168 0>; };
        outn { enable-gpios = <&pio 173 0>; };
    };'''
DTS = '''/dts-v1/;
/ {
    interrupt-parent = <&sys>; serial-number = "PRIVATE";
    aliases { i2c6 = &bus; };
    soc {
        #address-cells = <2>; #size-cells = <2>; compatible = "simple-bus"; ranges;
        gic: interrupt-controller@0c000000 { compatible = "arm,gic-v3";
            #interrupt-cells = <3>; interrupt-controller; };
        sys: interrupt-controller@10200a80 { compatible = "mediatek,mt6577-sysirq";
            #interrupt-cells = <3>; interrupt-controller; interrupt-parent = <&gic>; };
        pio: pin-controller@10005000 { compatible = "mediatek,mt6765-pinctrl";
            gpio-controller; #gpio-cells = <2>; gpio-ranges = <&pio 0 0 179>; };
        infra: clock-controller@10001000 { compatible = "mediatek,mt6765-infracfg"; #clock-cells = <1>; };
        pll: clock-controller@1000c000 { compatible = "mediatek,mt6765-apmixedsys"; #clock-cells = <1>; };
        mm: clock-controller@14000000 { compatible = "mediatek,mt6765-mmsys";
            #clock-cells = <1>; #reset-cells = <1>; };
        clock-controller@10006000 { spm: power-controller {
            compatible = "mediatek,mt6765-power-controller"; #power-domain-cells = <1>; }; };
        bus: i2c@1100d000 {
            #address-cells = <1>; #size-cells = <0>; status = "disabled";
            compatible = "mediatek,mt6765-i2c"; mediatek,secure-id = <6>;
            reg = <0 0x1100d000 0 0x1000 0 0x11000600 0 0x80>; interrupts = <0 131 8>;
            clocks = <&infra 4 &infra 28>; clock-names = "main", "dma"; clock-div = <5>;
            BIAS_NODE
        };
        phy: dsi-phy@11c80000 {
            compatible = "mediatek,mt6765-mipi-tx"; status = "disabled";
            reg = <0 0x11c80000 0 0x1000>; clocks = <&pll 21>; power-domains = <&spm 3>;
            #clock-cells = <0>; #phy-cells = <0>; clock-output-names = "dsi_mppll";
        };
        dsi@14014000 {
            compatible = "mediatek,mt6765-dsi"; status = "disabled";
            reg = <0 0x14014000 0 0x1000>; interrupts = <0 225 8>;
            clocks = <&mm 17 &mm 28 &phy>; clock-names = "engine", "digital", "hs";
            power-domains = <&spm 3>; resets = <&mm 17>; phys = <&phy>; phy-names = "dphy";
            #address-cells = <1>; #size-cells = <0>;
        };
    };
};'''


def build(source):
    return subprocess.run(['dtc', '-I', 'dts', '-O', 'dtb', '-H', 'both'],
                          input=source.encode(), capture_output=True, check=True).stdout


class DisplayTest(unittest.TestCase):
    def cli(self, data, rc, *args):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'PRIVATE.dtb'
            path.write_bytes(data)
            result = subprocess.run([sys.executable, '-I', '-B', str(SCRIPT), *args, str(path)],
                                    capture_output=True)
        self.assertEqual(result.returncode, rc)
        self.assertNotIn(b'PRIVATE', result.stdout + result.stderr)
        if rc == 0:
            self.assertTrue(result.stdout.startswith(b'PASS:'))

    def test_modes_and_redaction(self):
        plain = build(DTS.replace('BIAS_NODE', ''))
        candidate = build(DTS.replace('BIAS_NODE', BIAS))
        self.cli(plain, 0)
        self.cli(plain, 1, '--bias')
        self.cli(candidate, 0, '--bias')
        self.cli(candidate, 1)
        self.cli(candidate, 2, '--PRIVATE')
        self.cli(b'PRIVATE', 1)
        self.cli(candidate[:-1], 1, '--bias')

    @unittest.skipUnless(BASE.is_file(), 'local baseline unavailable')
    def test_archived_baseline(self):
        self.cli(BASE.read_bytes(), 0)
        self.cli(BASE.read_bytes(), 1, '--bias')

    def test_dma_control(self):
        verify = runpy.run_path(str(SCRIPT))['check_dma_control']
        clients = [('ovl', 'ovl'), ('ovl', 'ovl-2l'), ('rdma', 'rdma'), ('wdma', 'wdma')]
        bus = 'm4u: m4u@10205000 { compatible = "mediatek,mt6765-m4u"; #iommu-cells = <1>; };'
        for port, (node, kind) in enumerate(clients):
            address = 0x1400b000 + port * 0x1000
            bus += (f'{node}@{address:x} {{ compatible = "mediatek,mt6765-disp-{kind}"; '
                    f'reg = <0 0x{address:x} 0 0x1000>; iommus = <&m4u {port}>; }};')
        source = DTS.replace('BIAS_NODE', '').replace('bus: i2c@', bus + ' bus: i2c@')
        disabled = 'status = "disabled"; iommus'
        control = source.replace('iommus', disabled)
        original = build(source)
        candidate = build(control)
        verify(original, candidate)
        for bad in (source, control.replace(disabled, 'iommus', 1),
                    control.replace('PRIVATE', 'changed'), control.replace('&m4u 2', '&m4u 3'),
                    control.replace('#iommu-cells', 'status = "disabled"; #iommu-cells'),
                    control.replace('/dts-v1/;', '/dts-v1/; /memreserve/ 0x48000000 0x1000;')):
            with self.assertRaises(ValueError):
                verify(original, build(bad))
        for old, new in (('&m4u 1', '&m4u 0'), ('mt6765-disp-rdma', 'mt6765-disp-ovl'),
                         ('0x1400c000', '0x1400d000'), ('mt6765-m4u', 'other-iommu')):
            with self.assertRaises(ValueError):
                verify(build(source.replace(old, new)), build(control.replace(old, new)))

    @unittest.skipUnless(CONTROL.is_file() and XINLI.is_file(), 'local T94/T95 pair unavailable')
    def test_xinli_modes(self):
        candidate = XINLI.read_bytes()
        self.cli(candidate, 0, '--xinli', str(CONTROL))
        self.cli(candidate, 1, '--xinli', str(BASE))
        self.cli(candidate, 1, '--dma-control', str(BASE))
        self.cli(candidate, 1, '--bias')
        self.cli(candidate, 1)
        self.cli(CONTROL.read_bytes(), 1, '--xinli', str(CONTROL))
        self.cli(candidate[:-1], 1, '--xinli', str(CONTROL))
        self.cli(candidate, 2, '--xinli')

    @unittest.skipUnless(CONTROL.is_file() and XINLI.is_file(), 'local T94/T95 pair unavailable')
    def test_xinli_delta(self):
        dt = runpy.run_path(str(SCRIPT))
        verify = dt['check_xinli']
        control, candidate = CONTROL.read_bytes(), XINLI.read_bytes()
        verify(control, candidate)
        tree = dt['nodes'](candidate)
        def handle(key):
            return str(int.from_bytes(tree[dt[key]]['phandle'], 'big'))

        bus = '/soc/i2c@1100d000'
        bias = bus + '/regulator@3e'
        spi = '/soc/spi@11013000'
        dsi = '/soc/dsi@14014000'
        panel = dsi + '/panel@0'
        pins = '/soc/pin-controller@10005000/spi3-pins-default/pins'
        port = dsi + '/ports/port@1'
        ep = port + '/endpoint@0'
        peer = panel + '/port/endpoint'
        pio = handle('PIO')
        disabled = [bus, bias, spi, dsi, panel, '/soc/dsi-phy@11c80000', '/soc/ovl@1400b000',
                    '/soc/ovl@1400c000', '/soc/rdma@1400d000', '/soc/wdma@1400e000']
        cases = [('s', path, 'status', 'okay') for path in disabled] + [
            ('i', bias, 'reg', '63'), ('s', bias, 'compatible', 'PRIVATE'),
            ('i', bias + '/outp', 'enable-gpios', pio, '173', '0'),
            ('i', bias + '/outn', 'enable-gpios', pio, '173', '1'),
            ('i', bias + '/outp', 'regulator-min-microvolt', '5000000'),
            ('i', bias + '/outn', 'regulator-always-on'), ('i', bias + '/outp', 'regulator-boot-on'),
            ('s', panel, 'compatible', 'PRIVATE'), ('i', panel, 'reg', '1'),
            ('i', panel, 'reset-gpios', pio, '45', '0'), ('i', panel, 'backlight-gpios', pio, '154', '1'),
            ('i', panel, 'avdd-supply', pio), ('i', panel, 'avee-supply', pio),
            ('i', panel, 'pwms', '1'), ('i', panel, 'extra-gpios', pio, '178', '0'),
            ('i', port, 'reg', '0'), ('i', ep, 'reg', '1'),
            ('i', ep, 'remote-endpoint', handle('DSI_OUT')), ('i', peer, 'remote-endpoint', pio),
            ('i', ep, 'phandle', pio), ('-d', peer, 'remote-endpoint'),
            ('i', spi, 'mediatek,pad-select', '1'), ('i', spi, 'pinctrl-0', pio),
            ('s', spi, 'pinctrl-names', 'sleep'), ('-c', spi + '/touchscreen@0'),
            ('x', pins, 'pinmux', '1501', '1601', '1701', '1802'), ('i', pins, 'drive-strength', '2'),
            ('i', spi, 'reset-gpios', pio, '174', '0'), ('-d', spi, 'status'),
            ('s', '/chosen', 'bootargs', 'PRIVATE'), ('i', '/memory@40000000', 'reg', '0', '0', '0', '0'),
            ('-d', '/reserved-memory/ramoops@47c90000', 'no-map'),
            ('i', '/reserved-memory/soter-shared-mem', 'alignment', '0', '4096'),
            ('i', '/soc/mmc@11230000', 'vmmc-supply', pio), ('i', '/soc/usb@11200000', 'phys', '42', '4'),
            ('i', '/soc/usb@11200000', 'phys', '41', '3'), ('i', '/soc/mmc@11230000', 'pinctrl-0', '43'),
            ('i', '/soc/video-codec@17020000', 'iommus', '51', '32', '51', '33', '51', '34', '51', '35',
             '51', '36', '51', '39', '51', '40', '51', '42', '51', '43'),
            ('i', '/soc/ovl@1400b000', 'iommus', '51', '1'), ('i', '/soc/m4u@10205000', '#iommu-cells', '2'),
            ('i', '/soc/clock-controller@14000000', 'mboxes', '48', '0', '7', '48', '1', '8')]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'PRIVATE.dtb'
            path.write_bytes(candidate)
            subprocess.run(['fdtput', '-t', 's', path, panel, 'status', 'disabled'], check=True)
            verify(control, path.read_bytes())
            for kind, node, *fields in cases:
                with self.subTest(node=node, prop=fields[:1]):
                    path.write_bytes(candidate)
                    options = [kind] if kind.startswith('-') else ['-t', kind]
                    subprocess.run(['fdtput', *options, path, node, *fields], check=True, capture_output=True)
                    with self.assertRaises((KeyError, ValueError)):
                        verify(control, path.read_bytes())
        for offset in (28, 40, 48):
            bad = bytearray(candidate)
            bad[offset] ^= 1
            with self.assertRaises(ValueError):
                verify(control, bytes(bad))

    def test_bad_layouts(self):
        source = DTS.replace('BIAS_NODE', BIAS)
        for old, new in [
            ('i2c6 = &bus', 'i2c6 = &pio'), ('secure-id = <6>', 'secure-id = <4>'),
            ('0x11000600', '0x11000610'), ('0 131 8', '0 131 1'), ('clock-div = <5>', 'clock-div = <4>'),
            ('&infra 4', '&pll 4'), ('#size-cells = <0>; status = "disabled"', '#size-cells = <0>; status = "okay"'),
            ('ti,tps65132', 'PRIVATE'), ('reg = <0x3e>', 'reg = <0x3f>'),
            ('0x3e>; status = "disabled"', '0x3e>; status = "okay"'),
            ('&pio 173 0', '&pio 173 1'), ('&pio 168 0', '&pio 154 0'), ('&pio 173 0', '&mm 173 0'),
            ('outn {', 'outn { regulator-always-on;'), ('outp {', 'outp { regulator-boot-on;'),
            ('outp {', 'outp { regulator-min-microvolt = <5000000>;'),
            ('outp {', 'extra {}; outp {'), ('regulator@3e {', 'extra {}; regulator@3e {'),
            ('mt6765-dsi"; status = "disabled"', 'mt6765-dsi"; status = "okay"'),
            ('mt6765-mipi-tx"; status = "disabled"', 'mt6765-mipi-tx"; status = "okay"'),
            ('phys = <&phy>', 'phys = <&pio>'), ('&mm 28 &phy', '&mm 28 &pll'),
            ('&spm 3', '&spm 2'), ('resets = <&mm 17>', 'resets = <&mm 16>'),
            ('dsi@14014000 {', 'panel@0 {}; dsi@14014000 {'),
            ('#size-cells = <0>;\n        };', '#size-cells = <0>; panel@0 {};\n        };')]:
            with self.subTest(case=old):
                self.assertIn(old, source)
                blob = build(source.replace(old, new, 1))
                with self.assertRaises((ValueError, KeyError)):
                    check(blob, bias=True)


if __name__ == '__main__':
    unittest.main()
