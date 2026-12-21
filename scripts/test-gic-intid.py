#!/usr/bin/env python3
import json
from pathlib import Path
import runpy
import struct
import subprocess
import sys
import unittest


SCRIPT = Path(__file__).with_name('gic-intid.py')
resolve = runpy.run_path(str(SCRIPT))['resolve']
OUT = SCRIPT.resolve().parents[1] / 'out'
TARGETS = {154, 281, 282}


def fixture(extra):
    source = '''/dts-v1/;
    / {
        interrupt-parent = <&sys>;
        serial-number = "PRIVATE";
        gic: gic { compatible = "arm,gic-v3"; interrupt-controller; #interrupt-cells = <3>; };
        sys: sysirq { compatible = "mediatek,mt6765-sysirq", "mediatek,mt6577-sysirq";
            interrupt-controller; #interrupt-cells = <3>; interrupt-parent = <&gic>; };
    ''' + extra + '};'
    return subprocess.run(['dtc', '-I', 'dts', '-O', 'dtb'], input=source.encode(),
                          capture_output=True, check=True).stdout


class GicTest(unittest.TestCase):
    def test_parent_and_override(self):
        blob = fixture('''
            soc { bus { spi@11010000 { status = "disabled"; interrupts = <0 122 8>; }; }; };
            utos { interrupt-parent = <&gic>; interrupts = <0 249 1 0 250 1>; };
            mailbox { interrupts = <0 154 8>; };
        ''')
        spi, first, second = resolve(blob, TARGETS)
        self.assertEqual((spi['node'], spi['status'], spi['flags'], spi['trigger']),
                         ('/soc/bus/spi@11010000', 'disabled', 8, 'level-low'))
        self.assertEqual(spi['controllers'], ['mtk-sysirq', 'gic-v3'])
        self.assertEqual(first['controllers'], ['gic-v3'])
        self.assertEqual((first['index'], second['index']), (0, 1))
        self.assertEqual(resolve(blob, {186})[0]['node'], '/mailbox')

    def test_foreign_domains_and_layouts(self):
        blob = fixture('''
            eint: pins { compatible = "mediatek,eint"; interrupt-controller;
                #interrupt-cells = <3>; interrupt-parent = <&gic>;
                child { interrupts = <0 122 8>; };
            };
            foreign { interrupt-parent = <&eint>; interrupts = <0 122 8>; };
            other: sysirq2 { compatible = "mediatek,mt6577-sysirq";
                interrupt-controller; #interrupt-cells = <3>; interrupt-parent = <&eint>; };
            badparent { interrupt-parent = <&other>; interrupts = <0 122 8>; };
            four: gic4 { compatible = "arm,gic-v3"; interrupt-controller; #interrupt-cells = <4>; };
            wrongcells { interrupt-parent = <&four>; interrupts = <0 122 8 0 0 1 4 0 0 2 4 0>; };
            mixed { interrupts-extended = <&eint 0 122 8>; interrupts = <0 122 8>; };
            nexus { interrupt-map; nested { interrupts = <0 122 8>; }; };
            otherirq { interrupts = <1 122 8 2 249 1 0 250 99>; };
            truncated { interrupts = <0 122 8 0>; };
        ''')
        self.assertEqual(resolve(blob, TARGETS), [])

    def test_malformed_and_private_fields(self):
        blob = fixture('PRIVATE { status = "PRIVATE"; interrupts = <0 122 8>; };')
        self.assertNotIn('PRIVATE', json.dumps(resolve(blob, TARGETS)))
        for bad in (b'', blob[:-4], bytes(4) + blob[4:], blob + blob):
            with self.assertRaises((ValueError, struct.error)):
                resolve(bad, TARGETS)
        for arg in ('PRIVATE', '29', '1020'):
            result = subprocess.run([sys.executable, '-I', '-B', str(SCRIPT), 'PRIVATE', arg],
                                    capture_output=True)
            self.assertEqual(result.returncode, 2)
            self.assertNotIn(b'PRIVATE', result.stdout + result.stderr)

    @unittest.skipUnless((OUT / 'stock.dtb').is_file() and (OUT / 't63-teei-dandelion.dtb').is_file(),
                         'private board DTBs unavailable')
    def test_archived_boards(self):
        for file, prefix, status in [('stock.dtb', '', 'absent'),
                                     ('t63-teei-dandelion.dtb', '/soc', 'disabled')]:
            with self.subTest(file=file):
                matches = resolve((OUT / file).read_bytes(), TARGETS)
                self.assertEqual(sorted((m['intid'], m['spi'], m['node'], m['index'],
                                         m['flags'], m['status']) for m in matches), [
                    (154, 122, prefix + '/spi@11010000', 0, 8, status),
                    (281, 249, '/utos', 0, 1, 'absent'),
                    (282, 250, '/utos', 1, 1, 'absent')])
                for m in matches:
                    self.assertEqual(m['controllers'], ['mtk-sysirq', 'gic-v3'])


if __name__ == '__main__':
    unittest.main()
