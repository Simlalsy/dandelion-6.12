#!/usr/bin/env python3
import contextlib
import io
import json
from pathlib import Path
import runpy
import struct
import unittest
from unittest.mock import patch


SCRIPT = Path(__file__).with_name('check-lk-framebuffer.py')
main = runpy.run_path(str(SCRIPT))['main']
PANEL = b'nt36525b_vdo_hdp_boe_xinli_drv\0'
GEOMETRY = ['--size', '720x1600', '--virtual-size', '736x4800', '--stride', '2944', '--bpp', '32']


def fixture(base=0x7ec50000, vram=0xfb0000, found=1):
    return {'videolfb': struct.pack('<QIII', base, found, 6089, vram) + PANEL,
            'reg': struct.pack('>QQ', base, vram), 'compatible': b'mediatek,framebuffer\0',
            'no-map': b''}


class LayoutTest(unittest.TestCase):
    def cli(self, properties, expected, *extra):
        args = [arg for key in properties for arg in ('--' + key, str(SCRIPT))]
        stdout, stderr = io.StringIO(), io.StringIO()
        with patch.object(Path, 'open', side_effect=[io.BytesIO(data) for data in properties.values()]), \
                contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = main([*args, *extra])
        self.assertEqual(code, expected)
        self.assertEqual(stderr.getvalue(), '')
        self.assertNotIn(str(SCRIPT), stdout.getvalue())
        self.assertNotIn('PRIVATE', stdout.getvalue())
        result = json.loads(stdout.getvalue())
        if code == 0:
            self.assertEqual(result['status'], 'layout_match')
            self.assertEqual(result['scanout'], 'unverified')
        else:
            self.assertEqual(result['status'], 'insufficient_input' if code == 2 else 'mismatch')
        return result

    def test_geometry_and_capacity(self):
        result = self.cli(fixture(), 0, *GEOMETRY)
        self.assertEqual(result['geometry_source'], 'provided')
        self.assertEqual(result['independent_lcmname'], 'absent')
        self.assertEqual((result['pages'], result['page_bytes'], result['required_bytes']),
                         (3, 4710400, 14131200))
        exact = self.cli(fixture(base=0x100400000, vram=14131200), 0)
        self.assertEqual(exact['base'], '0x100400000')
        self.assertEqual(exact['geometry_source'], 'fixed_profile')

    def test_combined_tag_has_priority(self):
        props = fixture()
        props['lcmname'] = b'nt35695B_fhd_dsi_cmd_auo_rt5081_drv\0'
        result = self.cli(props, 0)
        self.assertEqual(result['panel'], PANEL[:-1].decode())
        self.assertEqual(result['independent_lcmname'], 'conflict')
        props['lcmname'] = PANEL
        self.assertEqual(self.cli(props, 0)['independent_lcmname'], 'match')
        props['videolfb'] = props['videolfb'][:20] + b'PRIVATE\0'
        self.cli(props, 1)

    def test_missing_or_partial(self):
        for key in fixture():
            props = fixture()
            del props[key]
            self.cli(props, 2)
        self.cli(fixture(), 2, '--size', '720x1600')
        self.cli(fixture(), 2, '--PRIVATE')
        self.cli(fixture(), 2, '--lcmname', 'PRIVATE-not-present')

    def test_invalid_bounds(self):
        for props in [fixture(found=0), fixture(found=2), fixture(base=0),
                      fixture(base=0x7ec50001), fixture(vram=0xfb0001),
                      fixture(vram=0), fixture(vram=14131200 - 4096),
                      fixture(base=(1 << 64) - 4096), fixture(base=(1 << 48) - 4096)]:
            self.cli(props, 1)

    def test_invalid_properties(self):
        tag = fixture()['videolfb']
        reg = fixture()['reg']
        for key, value in [('videolfb', tag[:19]), ('videolfb', tag[:-1]),
                           ('videolfb', tag + b'PRIVATE'), ('videolfb', tag + bytes(300)),
                           ('videolfb', struct.pack('>QIII', 0x7ec50000, 1, 6089, 0xfb0000) + PANEL),
                           ('reg', reg[::-1]), ('reg', reg + reg), ('reg', reg[:-1]),
                           ('reg', struct.pack('>QQ', 0x7ec51000, 0xfb0000)),
                           ('reg', struct.pack('>QQ', 0x7ec50000, 0xfc0000)),
                           ('compatible', b'PRIVATE\0'), ('no-map', b'\x00'),
                           ('lcmname', b'PRIVATE\0second\0')]:
            self.cli({**fixture(), key: value}, 1)

    def test_wrong_geometry(self):
        for index, value in [(1, '736x1600'), (3, '736x3200'), (5, '2880'), (7, '24')]:
            args = GEOMETRY.copy()
            args[index] = value
            self.cli(fixture(), 1, *args)


if __name__ == '__main__':
    unittest.main()
