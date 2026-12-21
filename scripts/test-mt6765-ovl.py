#!/usr/bin/env python3
"""Run the trusted MT6765 OVL address and clipping path against in-memory registers."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile


def span(text, first, last):
    start = text.index('\n' + first) + 1
    return text[start:text.index('\n' + last, start)]


def function(text, name):
    start = text.index('\n' + name + '(') + 1
    return text[start:text.index('\n}', start) + 2]


def extract(root):
    drm = root / 'drivers/gpu/drm'
    mtk = drm / 'mediatek'
    ovl = (mtk / 'mtk_disp_ovl.c').read_text()
    plane = (mtk / 'mtk_plane.c').read_text()
    pending = (mtk / 'mtk_plane.h').read_text()
    crtc = (mtk / 'mtk_crtc.c').read_text()
    rect = (drm / 'drm_rect.c').read_text()
    rect_h = (root / 'include/drm/drm_rect.h').read_text()
    mode = (root / 'include/uapi/drm/drm_mode.h').read_text()
    blend = (root / 'include/drm/drm_blend.h').read_text()
    fourcc = (root / 'include/uapi/drm/drm_fourcc.h').read_text()
    formats = (drm / 'drm_fourcc.c').read_text()
    ids = set(re.findall(r'\bDRM_FORMAT_(?!MOD_)\w+', ovl))
    advertised = re.findall(r'\bDRM_FORMAT_\w+', span(ovl, 'static const u32 mt8173_formats[]', '};'))
    rows = [line for line in formats.splitlines() if any('.format = ' + f + ',' in line for f in advertised)]
    if len(rows) != len(advertised) or len(rows) != 11:
        raise ValueError('expected 11 single-plane MT6765 formats')
    code = [span(fourcc, '#define fourcc_code(', '#define DRM_FORMAT_BIG_ENDIAN'),
            *[line for line in fourcc.splitlines() if line.startswith('#define DRM_FORMAT_') and line.split()[1] in ids],
            span(mode, '#define DRM_MODE_ROTATE_0 ', '/* Content Protection Flags */'),
            *re.findall(r'^#define DRM_MODE_BLEND_.*$', blend, re.M),
            'static const struct drm_format_info formats[] = {', *rows, '};',
            span(rect_h, 'struct drm_rect {', '/**'),
            function(rect_h, 'static inline int drm_rect_width'),
            function(rect_h, 'static inline int drm_rect_height'),
            function(rect_h, 'static inline bool drm_rect_visible'),
            span(ovl, '#define DISP_REG_OVL_INTEN', 'static const u32 mt8195_formats[]'),
            span(ovl, 'struct mtk_disp_ovl_data {', 'static u32 mt6765_ovl_error_mask('),
            span(ovl, 'static const struct mtk_disp_ovl_data mt6765_ovl_driver_data', 'static const struct of_device_id')]
    funcs = [function(rect, name) for name in ('static u32 clip_scaled', 'bool drm_rect_clip_scaled',
             'static int drm_calc_scale', 'int drm_rect_calc_hscale', 'int drm_rect_calc_vscale',
             'void drm_rect_rotate', 'void drm_rect_rotate_inv')]
    funcs.extend([span(pending, '#define AFBC_DATA_BLOCK_WIDTH', 'static inline struct mtk_plane_state *'),
                  function(plane, 'static void mtk_plane_update_new_state'),
                  span(ovl, 'static void mtk_ovl_set_afbc', 'static void mt6765_ovl_config'),
                  span(ovl, 'unsigned int mtk_ovl_layer_nr', 'void mtk_ovl_bgclr_in_on'),
                  function(crtc, 'struct mtk_ddp_comp *mtk_ddp_comp_for_plane')])
    return '\n'.join(code), '\n'.join(funcs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kernel', type=Path, help='trusted local T86 ACK tree')
    types, funcs = extract(parser.parse_args().kernel)
    with tempfile.TemporaryDirectory(prefix='mt6765-ovl-') as tmp:
        wd = Path(tmp)
        (wd / 'types.inc').write_text(types + '\n')
        (wd / 'driver.inc').write_text(funcs + '\n')
        exe = wd / 'test'
        subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                        '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-fno-omit-frame-pointer', '-no-pie', '-I', wd,
                        Path(__file__).resolve().with_suffix('.c'), '-o', exe],
                       cwd=wd, check=True, timeout=30)
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
        subprocess.run([exe], cwd=wd, env=env, check=True, timeout=10)


if __name__ == '__main__':
    main()
