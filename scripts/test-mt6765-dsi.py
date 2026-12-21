#!/usr/bin/env python3
"""Exercise ACK 6.12 DSI encoder setup and the MT6765 display path on the host."""
import argparse
from pathlib import Path
import subprocess as sp
import tempfile


def span(text, first, stop):
    start = text.index(first)
    return text[start:text.index(stop, start)]


def block(text, first):
    return span(text, first, '\n}') + '\n};'


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('kernel', type=Path, help='trusted ACK 6.12 display source tree')
    root = cli.parse_args().kernel
    drm = root / 'drivers/gpu/drm'
    soc = root / 'drivers/soc/mediatek'
    dsi = (drm / 'mediatek/mtk_dsi.c').read_text()
    driver = (drm / 'mediatek/mtk_drm_drv.c').read_text()
    bridge = (drm / 'display/drm_bridge_connector.c').read_text()
    if 'drm_connector_attach_encoder(' in block(bridge, 'struct drm_connector *drm_bridge_connector_init('):
        raise ValueError('this mock requires the ACK 6.12 bridge without implicit attachment')
    if '.main_path = mt8183_mtk_ddp_main,' not in block(driver, 'static const struct mtk_mmsys_driver_data mt6765_'):
        raise ValueError('unexpected MT6765 main path')
    core = [block((drm / 'drm_connector.c').read_text(), 'int drm_connector_attach_encoder('),
            block((drm / 'drm_crtc_helper.c').read_text(), 'struct drm_encoder *\ndrm_connector_get_single_encoder(')]
    mutex = (soc / 'mtk-mutex.c').read_text()
    mm = (soc / 'mtk-mmsys.c').read_text()
    header = (soc / 'mtk-mmsys.h').read_text()
    tables = [block((root / 'include/linux/soc/mediatek/mtk-mmsys.h').read_text(), 'enum mtk_ddp_comp_id {'),
              block(driver, 'static const unsigned int mt8183_mtk_ddp_main['),
              block(header, 'struct mtk_mmsys_routes {'), block(header, 'struct mtk_mmsys_driver_data {'),
              (soc / 'mt6765-mmsys.h').read_text(),
              span((soc / 'mt8183-mmsys.h').read_text(), '#define MT8183_MMSYS_SW0_RST_B', '\n'),
              span((soc / 'mt8188-mmsys.h').read_text(), '#define MT8188_VDO1_MIXER_VSYNC_LEN', '\n'),
              block(mm, 'static const struct mtk_mmsys_driver_data mt6765_'),
              span(mutex, '#define MT8183_MUTEX0_MOD0', '#define INT_MUTEX'),
              span(mutex, '#define MT8183_MUTEX_SOF_DSI0', '#define MT8188_MUTEX_SOF_DSI0'),
              span(mutex, '#define MT8183_MUTEX_EOF_DSI0', '#define MT8188_MUTEX_EOF_DSI0'),
              span(mutex, 'struct mtk_mutex {', 'struct mtk_mutex_ctx {'),
              block(mutex, 'static const u8 mt6765_mutex_mod['), block(mutex, 'static const u16 mt8183_mutex_sof['),
              block(mutex, 'static const struct mtk_mutex_data mt6765_mutex_driver_data')]
    routes = [block(mm, 'void mtk_mmsys_ddp_connect('), block(mm, 'void mtk_mmsys_ddp_disconnect('),
              block(mutex, 'static void mtk_mutex_update_mod('), block(mutex, 'void mtk_mutex_add_comp('),
              block(mutex, 'void mtk_mutex_remove_comp(')]
    with tempfile.TemporaryDirectory(prefix='mt6765-dsi-') as tmp:
        wd = Path(tmp)
        (wd / 'drm.inc').write_text('\n'.join(core))
        (wd / 'dsi.inc').write_text(block(dsi, 'static int mtk_dsi_encoder_init('))
        (wd / 'tables.inc').write_text('\n'.join(tables))
        (wd / 'routes.inc').write_text('\n'.join(routes))
        exe = wd / 'test'
        sp.run(['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                '-Wno-sign-compare', '-fno-omit-frame-pointer', '-no-pie',
                '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                '-I', wd, Path(__file__).resolve().with_suffix('.c'), '-o', exe],
               cwd=wd, check=True, timeout=30)
        raise SystemExit(sp.run([exe], cwd=wd, timeout=10).returncode)


if __name__ == '__main__':
    main()
