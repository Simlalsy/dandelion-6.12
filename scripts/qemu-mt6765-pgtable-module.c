// SPDX-License-Identifier: GPL-2.0
#include <linux/dma-mapping.h>
#include <linux/io-pgtable.h>
#include <linux/iommu.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/sizes.h>

static int check_page(struct device *dev, bool high)
{
    struct page *page = alloc_page((high ? GFP_KERNEL : GFP_DMA32) | __GFP_ZERO);
    phys_addr_t phys;
    dma_addr_t dma;
    int ret = -ERANGE;

    if (!page)
        return -ENOMEM;
    phys = page_to_phys(page);
    if ((phys > DMA_BIT_MASK(32)) != high)
        goto out;
    dma = dma_map_page(dev, page, 0, PAGE_SIZE, DMA_TO_DEVICE);
    if (dma_mapping_error(dev, dma))
        goto out;
    if (dma <= DMA_BIT_MASK(32) - (PAGE_SIZE - 1)) {
        pr_info("T94: %s page %s within 32-bit mask\n", high ? "high" : "low",
                dma == phys ? "direct" : "translated");
        ret = 0;
    }
    dma_unmap_page(dev, dma, PAGE_SIZE, DMA_TO_DEVICE);
out:
    __free_page(page);
    return ret;
}

static int check_walk(struct io_pgtable_ops *ops, size_t size)
{
    const unsigned long iova = SZ_1M;
    struct page *pages = alloc_pages(GFP_KERNEL | __GFP_ZERO, get_order(size));
    phys_addr_t phys;
    size_t mapped = 0;
    int ret = -ERANGE;

    if (!pages)
        return -ENOMEM;
    phys = page_to_phys(pages);
    if (phys <= DMA_BIT_MASK(32) || phys > DMA_BIT_MASK(34) - (size - 1))
        goto out;
    ret = ops->map_pages(ops, iova, phys, size, 1, IOMMU_READ, GFP_KERNEL, &mapped);
    if (ret)
        goto out;
    if (mapped != size || ops->iova_to_phys(ops, iova) != phys ||
        ops->iova_to_phys(ops, iova + size - 1) != phys + size - 1)
        ret = -EIO;
    if (ops->unmap_pages(ops, iova, size, 1, NULL) != size ||
        ops->iova_to_phys(ops, iova) || ops->iova_to_phys(ops, iova + size - 1))
        ret = -EIO;
out:
    __free_pages(pages, get_order(size));
    return ret;
}

static int __init t94_init(void)
{
    struct platform_device *pdev;
    struct io_pgtable_ops *ops;
    struct io_pgtable_cfg cfg = {
        .quirks = IO_PGTABLE_QUIRK_ARM_NS | IO_PGTABLE_QUIRK_NO_PERMS |
                  IO_PGTABLE_QUIRK_ARM_MTK_EXT,
        .pgsize_bitmap = SZ_4K | SZ_64K | SZ_1M | SZ_16M,
        .ias = 32,
        .oas = 34,
    };
    int ret;

    if (!of_machine_is_compatible("linux,dummy-virt") ||
        !of_property_read_bool(of_root, "t94-pgtable-fixture"))
        return -ENODEV;
    pdev = platform_device_register_simple("t94-virtual-m4u", PLATFORM_DEVID_NONE, NULL, 0);
    if (IS_ERR(pdev))
        return PTR_ERR(pdev);
    cfg.iommu_dev = &pdev->dev;
    ret = dma_coerce_mask_and_coherent(cfg.iommu_dev, DMA_BIT_MASK(32));
    if (!ret)
        ret = check_page(cfg.iommu_dev, false);
    if (!ret)
        ret = check_page(cfg.iommu_dev, true);
    if (!ret) {
        ops = alloc_io_pgtable_ops(ARM_V7S, &cfg, NULL);
        if (ops) {
            ret = check_walk(ops, SZ_4K);
            if (!ret)
                ret = check_walk(ops, SZ_64K);
            free_io_pgtable_ops(ops);
            if (!ret)
                pr_info("T94: ARM_V7S 4K and 64K high page round trips; freed\n");
        } else {
            pr_info("T94: ARM_V7S refused\n");
        }
    }
    platform_device_unregister(pdev);
    return ret;
}

static void __exit t94_exit(void) {}
module_init(t94_init);
module_exit(t94_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Diskless QEMU ARM_V7S allocation control");
