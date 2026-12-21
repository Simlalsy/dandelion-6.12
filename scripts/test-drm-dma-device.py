#!/usr/bin/env python3
"""Exercise trusted ACK DRM DMA helpers on the host, without a GPU or kernel build."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile


def function(text, name):
    pattern = rf'^[a-zA-Z_][\w *\t]*\s*\b{name}\([^;{{}}]*\)\s*\n{{.*?^}}'
    blocks = re.findall(pattern, text, re.M | re.S)
    if len(blocks) != 1:
        raise ValueError(f'expected exactly one definition of {name}')
    return blocks[0]


def extract(root, baseline):
    drm = root / 'drivers/gpu/drm'
    header = (root / 'include/drm/drm_device.h').read_text()
    core = (drm / 'drm_drv.c').read_text()
    mtk = (drm / 'mediatek/mtk_drm_drv.c').read_text()
    prime = (drm / 'drm_prime.c').read_text()
    gem = (drm / 'drm_gem_dma_helper.c').read_text()
    fb = (drm / 'drm_fb_dma_helper.c').read_text()
    blocks = []
    if baseline:
        if 'drm_dev_dma_dev(' in header:
            raise ValueError('expected a pre-DMA-device baseline')
    else:
        if not re.search(r'struct device\s*\*dma_dev\s*;', header):
            raise ValueError('missing drm_device DMA field')
        kms = function(mtk, 'mtk_drm_kms_init')
        if not re.search(r'^\s*drm_dev_set_dma_dev\(drm,\s*dma_dev\);', kms, re.M):
            raise ValueError('missing MediaTek DMA device selection')
        blocks += [function(header, 'drm_dev_dma_dev'), function(core, 'drm_dev_set_dma_dev')]
    blocks.append(function(core, 'drm_dev_init_release'))
    blocks.extend(function(prime, name) for name in (
        'drm_prime_pages_to_sg', 'drm_prime_get_contiguous_size', 'drm_prime_gem_destroy',
        'drm_gem_prime_import_dev', 'drm_gem_prime_import'))
    blocks.extend(function(gem, name) for name in (
        '__drm_gem_dma_create', 'drm_gem_dma_create', 'drm_gem_dma_create_with_handle',
        'drm_gem_dma_dumb_create', 'drm_gem_dma_free', 'drm_gem_dma_get_sg_table',
        'drm_gem_dma_prime_import_sg_table', 'drm_gem_dma_mmap'))
    blocks.append(function(fb, 'drm_fb_dma_sync_non_coherent'))
    if re.search(r'\.gem_prime_import\s*=\s*mtk_gem_prime_import\b', mtk):
        blocks += [function(mtk, 'mtk_gem_prime_import'), '#define MTK_IMPORT mtk_gem_prime_import']
    elif baseline or re.search(r'\.gem_prime_import\s*=', mtk):
        raise ValueError('unexpected MediaTek PRIME import callback')
    return '\n'.join(blocks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', action='store_true', help='expect the T83 parent/OVL split')
    parser.add_argument('kernel', type=Path, help='trusted local ACK tree')
    args = parser.parse_args()
    code = extract(args.kernel, args.baseline)
    with tempfile.TemporaryDirectory(prefix='drm-dma-') as tmp:
        work = Path(tmp)
        (work / 'driver.inc').write_text(code + '\n')
        exe = work / 'test'
        subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                        '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-fno-omit-frame-pointer', '-no-pie', f'-DBASELINE={int(args.baseline)}',
                        '-I', work, Path(__file__).resolve().with_suffix('.c'), '-o', exe],
                       cwd=work, check=True, timeout=30)
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
        subprocess.run([exe], cwd=work, env=env, check=True, timeout=10)


if __name__ == '__main__':
    main()
