// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t dma_addr_t, phys_addr_t;
typedef uint32_t arm_v7s_iopte, gfp_t;
enum dma_data_direction { DMA_TO_DEVICE = 1 };
enum scenario { DIRECT, FORCED, POOL_FULL, NO_PAGES, OUT_OF_RANGE };
struct io_tlb_mem { bool force_bounce; };
struct device { struct io_tlb_mem *dma_io_tlb_mem; };
struct page { phys_addr_t phys; };
struct io_pgtable_cfg {
    unsigned quirks, ias, oas, pgsize_bitmap;
    bool coherent_walk;
    struct device *iommu_dev;
};
struct arm_v7s_io_pgtable {
    struct { struct io_pgtable_cfg cfg; } iop;
    void *l2_tables;
};

static struct io_tlb_mem pool;
static struct device device = { &pool };
static struct arm_v7s_io_pgtable tables;
static struct {
    enum scenario mode;
    int level, allocs, frees, maps, unmaps, bounces, rejects, errors, range_errors;
    size_t size;
    void *table;
    dma_addr_t active;
    phys_addr_t phys;
} state;

#define BOUNCE_ADDR UINT64_C(0x20000000)
#define DMA_MAPPING_ERROR UINT64_MAX
#define DMA_ATTR_SKIP_CPU_SYNC 1
#define unlikely(x) (x)
#define page_to_phys(page) ((page)->phys)
#define phys_to_dma(dev, addr) (addr)
#define phys_to_dma_unencrypted(dev, addr) (addr)
#define dma_to_phys(dev, addr) (addr)
#define is_pci_p2pdma_page(page) false
#define dma_capable(dev, addr, size, bus) ((addr) <= UINT32_MAX - (size) + 1)
#define dma_kmalloc_needs_bounce(dev, size, dir) false
#define is_swiotlb_active(dev) true
#define dev_is_dma_coherent(dev) false
#define dev_WARN_ONCE(...) assert(false)
#define __swiotlb_tbl_unmap_single(...) assert(false)
#define trace_swiotlb_bounced(dev, addr, size) ((void)0)
#define arch_sync_dma_for_device(addr, size, dir) assert((size) == state.size && (dir) == DMA_TO_DEVICE)
#define arch_sync_dma_flush() ((void)0)
#define dma_direct_sync_single_for_cpu(dev, addr, size, dir, flush) assert(flush)

static phys_addr_t swiotlb_tbl_map_single(struct device *dev, phys_addr_t addr, size_t size,
                                         unsigned align, enum dma_data_direction dir, unsigned long attrs)
{
    assert(dev == &device && addr == state.phys && size == state.size);
    assert(!align && !attrs && dir == DMA_TO_DEVICE && pool.force_bounce);
    state.bounces++;
    return state.mode == POOL_FULL ? DMA_MAPPING_ERROR : BOUNCE_ADDR;
}

static void swiotlb_tbl_unmap_single(struct device *dev, phys_addr_t addr, size_t size,
                                    enum dma_data_direction dir, unsigned long attrs)
{
    assert(dev == &device && state.table && addr == state.active && addr != DMA_MAPPING_ERROR);
    assert(addr == (pool.force_bounce ? BOUNCE_ADDR : state.phys));
    assert(size == state.size && dir == DMA_TO_DEVICE && attrs == DMA_ATTR_SKIP_CPU_SYNC);
    state.active = 0;
    state.unmaps++;
}

#include <dma.inc>

static dma_addr_t dma_map_single(struct device *dev, void *ptr, size_t size, enum dma_data_direction dir)
{
    assert(dev == &device && ptr == state.table && size == state.size && dir == DMA_TO_DEVICE);
    assert(!state.maps && !state.active);
    state.maps++;
    struct page page = {state.phys};
    dma_addr_t dma = dma_direct_map_page(dev, &page, 0, size, dir, 0, true);
    if (dma != DMA_MAPPING_ERROR)
        state.active = dma;
    return dma;
}

static void *allocate(int level)
{
    assert(level == state.level && !state.table && !state.allocs);
    if (state.mode == NO_PAGES)
        return NULL;
    state.table = calloc(1, state.size);
    assert(state.table);
    state.allocs++;
    return state.table;
}

static void release(void *ptr, int level)
{
    assert(level == state.level && ptr && ptr == state.table && !state.active);
    free(ptr);
    state.table = NULL;
    state.frees++;
}

static void record_error(struct device *dev, const char *fmt, ...)
{
    assert(dev == &device);
    if (!strcmp(fmt, "Cannot accommodate DMA translation for IOMMU page tables\n"))
        state.rejects++;
    else if (!strcmp(fmt, "Page table does not fit in PTE: %pa"))
        state.range_errors++;
    else if (!strcmp(fmt, "Failed to alloc io pgtable\n"))
        state.errors++;
    else
        assert(false);
}

#define GFP_KERNEL 1
#define ARM_V7S_TABLE_GFP_DMA 2
#define __GFP_ZERO 4
#define IO_PGTABLE_QUIRK_ARM_NS 1
#define IO_PGTABLE_QUIRK_NO_PERMS 2
#define IO_PGTABLE_QUIRK_ARM_MTK_EXT 8
#define IO_PGTABLE_QUIRK_ARM_MTK_TTBR_EXT 16
#define __get_free_pages(flags, order) (assert((flags) == 6 && (order) == 2), allocate(1))
#define get_order(size) ((size) == 16384 ? 2 : 0)
#define kmem_cache_zalloc(cache, flags) (assert((flags) == GFP_KERNEL), allocate(2))
#define free_pages(addr, order) (assert((order) == 2), release((void *)(addr), 1))
#define kmem_cache_free(cache, addr) release(addr, 2)
#define virt_to_phys(ptr) (assert((ptr) && (ptr) == state.table), state.phys)
#define dma_mapping_error(dev, dma) ((dma) == DMA_MAPPING_ERROR)
#define dma_unmap_single(dev, dma, size, dir) dma_direct_unmap_page(dev, dma, size, dir, 0, true)
#define kmemleak_ignore(ptr) assert((ptr) == state.table)
#define dev_err record_error
#include <tables.inc>

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define MTK_IOMMU_HAS_FLAG(p, flag) ((p)->flags & (flag))
enum { RESET_AXI = 1 << 3, WR_THROT_EN = 1 << 7, MTK_IOMMU_TYPE_MM = 0,
       IOVA_34_EN = 1 << 9, PGTABLE_PA_35_EN = 1 << 17, HAS_4GB_MODE = 1,
       M4U_MT6765 = 1, REG_MMU_INV_SEL_GEN1 = 0, ARM_V7S = 1 };
struct mtk_iommu_iova_region { uint64_t iova_base, size; };
struct mtk_iommu_plat_data {
    unsigned m4u_plat, flags, inv_sel_reg, banks_num, banks_enable[1], iova_region_nr, larbid_remap[4][1];
    const struct mtk_iommu_iova_region *iova_region;
};
static const struct mtk_iommu_iova_region single_domain[] = {{0, (1ULL << 32) - (8 << 20)}};
static const struct { unsigned pgsize_bitmap; } mtk_iommu_ops = {4096 | 65536 | (1 << 20) | (16 << 20)};
struct mtk_iommu_domain {
    void *iop;
    struct io_pgtable_cfg cfg;
    struct {
        unsigned pgsize_bitmap;
        struct { uint64_t aperture_start, aperture_end; bool force_aperture; } geometry;
    } domain;
};
struct mtk_iommu_data {
    struct device *dev;
    const struct mtk_iommu_plat_data *plat_data;
    struct mtk_iommu_domain *share_dom;
    bool enable_4GB;
};

static void *alloc_io_pgtable_ops(unsigned format, struct io_pgtable_cfg *cfg, struct mtk_iommu_data *data)
{
    assert(format == ARM_V7S && cfg->iommu_dev == data->dev && !cfg->coherent_walk);
    assert(cfg->ias == 32 && cfg->oas == 34 && !(cfg->quirks & IO_PGTABLE_QUIRK_ARM_MTK_TTBR_EXT));
    tables.iop.cfg = *cfg;
    return __arm_v7s_alloc_table(1, GFP_KERNEL, &tables);
}

#include <mtk.inc>

static void check(int level, enum scenario mode)
{
    state = (typeof(state)){.mode = mode, .level = level, .size = level == 1 ? 16384 : 1024,
                            .phys = mode == OUT_OF_RANGE ? (1ULL << 32) : 0x10000000};
    pool.force_bounce = mode == FORCED || mode == POOL_FULL;
    void *table;
    if (level == 1) {
        struct mtk_iommu_data data = {.dev = &device, .plat_data = &mt6765_data};
        struct mtk_iommu_domain dom = {0};
        int ret = mtk_iommu_domain_finalise(&dom, &data, 0);
        assert(ret == (mode == DIRECT ? 0 : -ENOMEM));
        assert(data.share_dom == (mode == DIRECT ? &dom : NULL));
        table = dom.iop;
    } else {
        /* L2 is independent: a rejected L1 never reaches it on a real walk. */
        table = __arm_v7s_alloc_table(2, GFP_KERNEL, &tables);
    }
    assert((table != NULL) == (mode == DIRECT));
    if (table) {
        assert(table == state.table && state.active == state.phys && !state.unmaps);
        __arm_v7s_free_table(table, level, &tables);
    }
    assert(state.allocs == (mode != NO_PAGES) && state.frees == state.allocs && !state.table);
    assert(state.maps == (mode == DIRECT || mode == FORCED || mode == POOL_FULL));
    assert(state.bounces == pool.force_bounce && !state.active);
    assert(state.unmaps == (mode == DIRECT || mode == FORCED));
    assert(state.rejects == (mode == FORCED) && state.range_errors == (mode == OUT_OF_RANGE));
    assert(state.errors == (level == 1 && mode != DIRECT));
}

int main(void)
{
    for (int level = 1; level <= 2; level++) {
        for (enum scenario mode = DIRECT; mode <= OUT_OF_RANGE; mode++)
            check(level, mode);
        printf("PASS synthetic L%d (%zu bytes): direct accepted, forced translation rejected, "
               "pool full, allocation failure, out-of-range; map/unmap/free balanced\n", level, state.size);
    }
    puts("PASS MT6765 L1: direct=0 forced=-ENOMEM; no hardware exercised");
    return 0;
}
