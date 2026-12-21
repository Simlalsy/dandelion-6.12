#!/usr/bin/env python3
"""Test MT6765 ARM_V7S allocation with synthetic DMA addresses, not hardware."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile


REVIEWED = '5019281953c875d102e99dc21c612f8aa888b96378586f6a0a48178bfe47d200'


def function(source, signature):
    start = source.index('\n' + signature + '(') + 1
    return source[start:source.index('\n}', start) + 2] + '\n'


def extract(root):
    config = (root / '.config').read_text().splitlines()
    for flag in ('ARM64_4K_PAGES', 'ZONE_DMA32', 'SWIOTLB', 'MTK_IOMMU',
                 'IOMMU_IO_PGTABLE_ARMV7S', 'IOMMU_DEFAULT_DMA_STRICT'):
        if f'CONFIG_{flag}=y' not in config:
            raise ValueError(f'expected CONFIG_{flag}=y')
    arm = (root / 'drivers/iommu/io-pgtable-arm-v7s.c').read_text()
    mtk = (root / 'drivers/iommu/mtk_iommu.c').read_text()
    direct = (root / 'kernel/dma/direct.h').read_text()
    sw = (root / 'kernel/dma/swiotlb.c').read_text()
    sw_h = (root / 'include/linux/swiotlb.h').read_text()
    dma = (function(sw_h, 'static inline bool is_swiotlb_force_bounce') +
           function(sw, 'dma_addr_t swiotlb_map') +
           function(direct, 'static inline dma_addr_t dma_direct_map_page') +
           function(direct, 'static inline void dma_direct_unmap_page'))
    tables = (arm[arm.index('#define ARM_V7S_ADDR_BITS'):arm.index('#define ARM_V7S_BLOCK_SIZE')] +
              function(arm, 'static dma_addr_t __arm_v7s_dma_addr') +
              function(arm, 'static void *__arm_v7s_alloc_table') +
              function(arm, 'static void __arm_v7s_free_table'))
    platform = (mtk[mtk.index('static const struct mtk_iommu_plat_data mt6765_data ='):
                    mtk.index('static const struct mtk_iommu_plat_data mt2712_data =')] +
                function(mtk, 'static int mtk_iommu_domain_finalise'))
    return {'dma.inc': dma, 'tables.inc': tables, 'mtk.inc': platform}


def run(root):
    blocks = extract(root)
    digest = hashlib.sha256('\0'.join(blocks.values()).encode()).hexdigest()
    if digest != REVIEWED:
        raise ValueError(f'unreviewed source fragments: {digest}')
    print(f'{root.name}: reviewed fragments {digest}', flush=True)
    with tempfile.TemporaryDirectory(prefix='mt6765-pgtable-') as tmp:
        work = Path(tmp)
        for name, text in blocks.items():
            (work / name).write_text(text)
        exe = work / 'test'
        env = {'PATH': '/usr/bin:/bin', 'TMPDIR': tmp,
               'ASAN_OPTIONS': 'detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS': 'halt_on_error=1'}
        subprocess.run(['/usr/bin/gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                        '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-fno-omit-frame-pointer', '-no-pie', '-I', work,
                        Path(__file__).resolve().with_suffix('.c'), '-o', exe],
                       env=env, cwd=work, timeout=30, check=True)
        subprocess.run([exe], env=env, cwd=work, timeout=10, check=True)


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('kernel', nargs='+', type=Path, help='trusted local T92 or T93 ACK tree')
    for kernel in cli.parse_args().kernel:
        run(kernel.resolve(strict=True))
