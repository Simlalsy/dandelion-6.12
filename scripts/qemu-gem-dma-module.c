// SPDX-License-Identifier: GPL-2.0
#include <linux/dma-buf.h>
#include <linux/dma-mapping.h>
#include <linux/dma-resv.h>
#include <linux/fs.h>
#include <linux/iosys-map.h>
#include <linux/mm.h>
#include <linux/vmalloc.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem_dma_helper.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_prime.h>

static struct platform_device *bus[2], *overlay;
static struct drm_device *card[2];
static unsigned int idle_refs;

static struct drm_gem_object *check_import(struct drm_device *drm,
                                          struct dma_buf_attachment *attach,
                                          struct sg_table *sgt)
{
    struct device *target = drm == card[0] ? &bus[0]->dev : &overlay->dev;
    struct drm_gem_object *obj;
    struct scatterlist *sg;
    unsigned int i;

    if (attach->dev != target || drm_dev_dma_dev(drm) != target)
        return ERR_PTR(-EXDEV);
    if (dma_get_mask(target) != DMA_BIT_MASK(32) || target->coherent_dma_mask != DMA_BIT_MASK(32))
        return ERR_PTR(-ERANGE);
    for_each_sgtable_dma_sg(sgt, sg, i) {
        if (!sg_dma_len(sg) || sg_dma_address(sg) > DMA_BIT_MASK(32) - (sg_dma_len(sg) - 1))
            return ERR_PTR(-ERANGE);
    }
    if (of_property_read_bool(of_root, "t87-check-high-pages") &&
        attach->dmabuf->ops->map_dma_buf == drm_gem_map_dma_buf) {
        struct drm_device *peer = drm == card[0] ? card[1] : card[0];
        struct drm_gem_object *src = attach->dmabuf->priv;
        struct sg_page_iter iter;
        unsigned int pages = 0;
        phys_addr_t base;

        if (attach->dmabuf->owner != THIS_MODULE || !src || src->dev != peer ||
            drm_gem_is_imported(src) || src->size != SZ_64K ||
            !to_drm_gem_dma_obj(src)->vaddr || to_drm_gem_dma_obj(src)->map_noncoherent)
            return ERR_PTR(-EXDEV);
        if (sgt->orig_nents != 1 || sgt->nents != 1 || sgt->sgl->offset ||
            sgt->sgl->length != src->size || sg_dma_len(sgt->sgl) != src->size)
            return ERR_PTR(-ERANGE);
        /* A low DMA address alone could be the importer's bounce buffer. */
        base = sg_phys(sgt->sgl);
        for_each_sgtable_page(sgt, &iter, 0) {
            phys_addr_t phys = page_to_phys(sg_page_iter_page(&iter));

            if (phys > DMA_BIT_MASK(32) - (PAGE_SIZE - 1) || phys != base + pages * PAGE_SIZE)
                return ERR_PTR(-ERANGE);
            pages++;
        }
        if (pages != src->size / PAGE_SIZE || base != to_drm_gem_dma_obj(src)->dma_addr)
            return ERR_PTR(-ERANGE);
        pr_info("T87: GEM DMA source=%s contiguous low pages=%u peer DMA=%s\n",
                peer == card[0] ? "parent" : "overlay", pages,
                sg_dma_address(sgt->sgl) == base ? "identity" : "translated");
    }
    obj = drm_gem_dma_prime_import_sg_table(drm, attach, sgt);
    if (!IS_ERR(obj))
        pr_info("T87: import device=%s bytes=%zu\n", drm == card[0] ? "parent" : "overlay",
                attach->dmabuf->size);
    return obj;
}

static struct drm_gem_object *observe_import(struct drm_device *drm, struct dma_buf *buf)
{
    struct iosys_map map = {};
    struct drm_gem_object *obj;
    size_t offset;
    unsigned int high = 0;
    long refs;
    bool detached;
    int ret;

    if (!of_property_read_bool(of_root, "t87-check-high-pages") ||
        (strcmp(buf->exp_name, "system") && strcmp(buf->exp_name, "system-uncached")))
        return drm_gem_prime_import(drm, buf);
    if (drm != card[1] || buf->size != SZ_64K)
        return ERR_PTR(-EXDEV);
    ret = dma_buf_vmap_unlocked(buf, &map);
    if (ret)
        return ERR_PTR(ret);
    for (offset = 0; offset < buf->size; offset += PAGE_SIZE) {
        struct page *page = map.is_iomem ? NULL : vmalloc_to_page(map.vaddr + offset);

        if (!page) {
            dma_buf_vunmap_unlocked(buf, &map);
            return ERR_PTR(-EFAULT);
        }
        high += page_to_phys(page) > DMA_BIT_MASK(32);
    }
    dma_buf_vunmap_unlocked(buf, &map);
    pr_info("T87: %s pages above DMA32=%u\n", buf->exp_name, high);
    refs = file_count(buf->file);
    obj = drm_gem_prime_import(drm, buf);
    if (IS_ERR(obj)) {
        ret = dma_resv_lock(buf->resv, NULL);
        if (ret)
            return ERR_PTR(ret);
        detached = list_empty(&buf->attachments);
        dma_resv_unlock(buf->resv);
        if (!detached || file_count(buf->file) != refs)
            return ERR_PTR(-EUCLEAN);
        pr_info("T87: failed import detached and references restored\n");
    }
    return obj;
}

DEFINE_DRM_GEM_DMA_FOPS(fops);

static const struct drm_driver driver = {
    .driver_features = DRIVER_GEM,
    .fops = &fops,
    .dumb_create = drm_gem_dma_dumb_create,
    .gem_prime_import = observe_import,
    .gem_prime_import_sg_table = check_import,
    .name = "t87gem",
    .desc = "Diskless virt GEM DMA test",
    .major = 1,
};

static unsigned int overlay_refs(void)
{
    return kref_read(&overlay->dev.kobj.kref);
}

static int setup_override(struct drm_device *drm)
{
    if (drm_dev_dma_dev(drm) != drm->dev)
        return -EINVAL;
    drm_dev_set_dma_dev(drm, &overlay->dev);
    drm_dev_set_dma_dev(drm, &overlay->dev);
    if (drm_dev_dma_dev(drm) != &overlay->dev || overlay_refs() != idle_refs + 1)
        return -EINVAL;
    drm_dev_set_dma_dev(drm, NULL);
    if (drm_dev_dma_dev(drm) != drm->dev || overlay_refs() != idle_refs)
        return -EINVAL;
    drm_dev_set_dma_dev(drm, &overlay->dev);
    return drm->dev == &bus[1]->dev && overlay_refs() == idle_refs + 1 ? 0 : -EINVAL;
}

static struct platform_device *make_device(const char *name, int id)
{
    struct platform_device *pdev = platform_device_register_simple(name, id, NULL, 0);
    int ret;

    if (IS_ERR(pdev))
        return pdev;
    ret = dma_coerce_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(32));
    if (ret) {
        platform_device_unregister(pdev);
        return ERR_PTR(ret);
    }
    return pdev;
}

static void release_devices(void)
{
    int i;

    for (i = 1; i >= 0; --i) {
        if (!IS_ERR_OR_NULL(card[i])) {
            if (card[i]->registered)
                drm_dev_unregister(card[i]);
            drm_dev_put(card[i]);
        }
        if (!IS_ERR_OR_NULL(bus[i]))
            platform_device_unregister(bus[i]);
    }
    if (overlay_refs() == idle_refs)
        pr_info("T87: overlay reference restored\n");
    else
        pr_err("T87: overlay reference mismatch\n");
    platform_device_unregister(overlay);
}

static int __init t87_init(void)
{
    int i, ret;

    if (!of_machine_is_compatible("linux,dummy-virt") ||
        !of_property_read_bool(of_root, "t87-gem-fixture"))
        return -ENODEV;
    overlay = make_device("t87-scanout", PLATFORM_DEVID_NONE);
    if (IS_ERR(overlay))
        return PTR_ERR(overlay);
    idle_refs = overlay_refs();
    for (i = 0; i < 2; ++i) {
        bus[i] = make_device("t87-bus", i);
        if (IS_ERR(bus[i])) {
            ret = PTR_ERR(bus[i]);
            goto fail;
        }
        card[i] = drm_dev_alloc(&driver, &bus[i]->dev);
        if (IS_ERR(card[i])) {
            ret = PTR_ERR(card[i]);
            goto fail;
        }
        if (i == 1) {
            ret = setup_override(card[i]);
            if (ret)
                goto fail;
        }
        ret = drm_dev_register(card[i], 0);
        if (ret)
            goto fail;
    }
    pr_info("T87: parent and overlay registered\n");
    return 0;
fail:
    release_devices();
    return ret;
}

module_init(t87_init);
module_exit(release_devices);
MODULE_IMPORT_NS(DMA_BUF);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("GEM DMA checks for an explicitly marked QEMU virt guest");
