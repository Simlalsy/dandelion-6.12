#!/usr/bin/env python3
"""Exercise ACK MT6765 DSI packets and mode programming with host-only registers."""
import argparse
from pathlib import Path
import subprocess as sp
import tempfile


def span(source, first, stop):
    start = source.index(first)
    return source[start:source.index(stop, start)]


def block(source, first):
    start = source.index(first)
    end = source.index('\n}', start)
    return source[start:source.index('\n', end + 1)]


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('kernel', type=Path, help='trusted ACK 6.12 display source tree')
    root = cli.parse_args().kernel
    include = root / 'include'
    drm = root / 'drivers/gpu/drm'
    host = (drm / 'mediatek/mtk_dsi.c').read_text()
    core = (drm / 'drm_mipi_dsi.c').read_text()
    api = (include / 'drm/drm_mipi_dsi.h').read_text()
    modes = (include / 'drm/drm_modes.h').read_text()
    types = [(include / 'video/mipi_display.h').read_text(),
             span(api, '#define MIPI_DSI_MSG_REQ_ACK', 'int mipi_dsi_create_packet('),
             span(api, '#define MIPI_DSI_MODE_VIDEO', '#define DSI_DEV_NAME_SIZE'),
             block(api, 'static inline int mipi_dsi_pixel_format_to_bpp('),
             block(modes, 'enum drm_mode_status {'),
             'struct drm_display_mode {\n' + span(modes, '\tint clock;', '\tu32 flags;') + '\tu32 flags;\n};',
             span((include / 'uapi/drm/drm_mode.h').read_text(), '#define DRM_MODE_FLAG_PHSYNC', '#define DRM_MODE_FLAG_CLKDIV2'),
             block((include / 'video/display_timing.h').read_text(), 'enum display_flags {'),
             block((include / 'video/videomode.h').read_text(), 'struct videomode {'),
             span(host, '#define DSI_START', 'struct mtk_phy_timing {'),
             block(host, 'struct mtk_dsi_driver_data {'),
             block(host, 'static const struct mtk_dsi_driver_data mt6765_dsi_driver_data')]
    code = [block(core, 'bool mipi_dsi_packet_format_is_short('),
            block(core, 'bool mipi_dsi_packet_format_is_long('),
            block(core, 'int mipi_dsi_create_packet('),
            block((drm / 'drm_modes.c').read_text(), 'void drm_display_mode_to_videomode('),
            block(host, 'static void mtk_dsi_mask('), block(host, 'static void mtk_dsi_set_mode('),
            block(host, 'static void mtk_dsi_rxtx_control('), block(host, 'static void mtk_dsi_ps_control('),
            span(host, 'static void mt6765_dsi_config_vdo_timing(', 'static void mtk_dsi_start('),
            block(host, 'static enum drm_mode_status\nmt6765_dsi_mode_valid('),
            span(host, 'static int mt6765_dsi_validate_msg(', 'static ssize_t mt6765_dsi_transfer(')]
    with tempfile.TemporaryDirectory(prefix='mt6765-packets-') as tmp:
        wd = Path(tmp)
        (wd / 'types.inc').write_text('\n'.join(types))
        (wd / 'driver.inc').write_text('\n'.join(code))
        (wd / 'dcs.inc').write_text(block(core, 'ssize_t mipi_dsi_dcs_write_buffer('))
        exe = wd / 'test'
        sp.run(['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                '-fno-omit-frame-pointer', '-no-pie', '-fsanitize=address,undefined',
                '-fno-sanitize-recover=all', '-I', wd, Path(__file__).resolve().with_suffix('.c'),
                '-o', exe], cwd=wd, check=True, timeout=30)
        sp.run([exe], cwd=wd, check=True, timeout=10)


if __name__ == '__main__':
    main()
