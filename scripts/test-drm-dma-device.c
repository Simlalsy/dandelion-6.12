// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define PAGE_SHIFT 12
#define PAGE_SIZE (1UL << PAGE_SHIFT)
#define SIZE (2 * PAGE_SIZE)
#define round_up(x, y) (((x) + (y) - 1) & ~((y) - 1))
#define DIV_ROUND_UP(x, y) (((x) + (y) - 1) / (y))
#define IS_ERR(p) ((uintptr_t)(p) >= (uintptr_t)-4095)
#define PTR_ERR(p) ((intptr_t)(p))
#define ERR_PTR(e) ((void *)(intptr_t)(e))
#define ERR_CAST(p) ((void *)(p))
#define PTR_ERR_OR_ZERO(p) (IS_ERR(p) ? PTR_ERR(p) : 0)
#define kzalloc(n, gfp) calloc(1, (n))
#define kmalloc(n, gfp) malloc(n)
#define kfree free
#define drm_dbg(...) ((void)0)
#define drm_dbg_prime(...) ((void)0)
#define drm_fs_inode_free(x) ((void)0)
#define mutex_destroy(x) ((void)0)

typedef uint64_t dma_addr_t;
struct device { int refs; dma_addr_t bus; };
struct drm_device { struct device *dev, *dma_dev; struct drm_driver *driver; void *dev_private; };
struct mtk_drm_private { struct device *dma_dev; };
struct page { int id; };
struct scatterlist { dma_addr_t addr; unsigned len; };
struct sg_table { struct scatterlist *sgl; int nents; size_t limit; };
struct dma_buf { size_t size; void *ops, *priv, *resv; int refs; struct sg_table table; };
struct dma_buf_attachment { struct device *dev; struct dma_buf *dmabuf; bool mapped; };
struct drm_gem_object {
    struct drm_device *dev;
    struct dma_buf_attachment *import_attach;
    void *resv, *funcs;
    size_t size, vma_node;
    int refs;
};
struct drm_gem_dma_object {
    struct drm_gem_object base;
    void *vaddr;
    dma_addr_t dma_addr;
    struct sg_table *sgt;
    bool map_noncoherent;
};
struct drm_driver {
    struct drm_gem_object *(*gem_create_object)(struct drm_device *, size_t);
    struct drm_gem_object *(*gem_prime_import_sg_table)(struct drm_device *, struct dma_buf_attachment *, struct sg_table *);
};
struct drm_file { struct drm_gem_object *obj; };
struct drm_mode_create_dumb { uint32_t width, height, bpp, pitch, handle; size_t size; };
struct vm_area_struct { size_t vm_pgoff, vm_start, vm_end, vm_flags, vm_page_prot; };
struct iosys_map { void *ptr; };
struct drm_format_info { unsigned num_planes; };
struct drm_framebuffer { struct drm_format_info *format; struct drm_gem_dma_object *obj; unsigned pitches[1]; };
struct drm_plane_state { struct drm_framebuffer *fb; };
struct drm_rect { int y1, y2; };
struct drm_atomic_helper_damage_iter { bool more; };
static int drm_gem_dma_default_funcs, drm_gem_prime_dmabuf_ops;
static struct device parent = {1, 0x10000}, ovl = {1, 0x20000}, *expect;
static struct dma_buf_attachment active;
static unsigned events;
enum { ALLOC = 1, MAP = 2, SYNC = 4, EXPORT = 8, FREE = 16, ATTACH = 32, UNMAP = 64, DETACH = 128 };

static struct device *get_device(struct device *d)
{
    if (d) { assert(d->refs > 0); d->refs++; }
    return d;
}
static void put_device(struct device *d) { if (d) { assert(d->refs > 0); d->refs--; } }
static void record(struct device *d, unsigned event)
{
    assert(d == expect && d->refs > 0 && !(events & event));
    events |= event;
}
#define to_drm_gem_dma_obj(obj) ((struct drm_gem_dma_object *)(obj))
#define drm_gem_object_get(obj) ((obj)->refs++)
#define drm_gem_object_release(obj) assert(!(obj)->refs)
#define drm_gem_create_mmap_offset(obj) ((obj)->vma_node = 7, 0)
#define drm_gem_private_object_init drm_gem_object_init
static int drm_gem_object_init(struct drm_device *d, struct drm_gem_object *o, size_t size)
{
    o->dev = d; o->size = size; o->refs = 1;
    return 0;
}
static int drm_gem_handle_create(struct drm_file *f, struct drm_gem_object *o, uint32_t *handle)
{
    f->obj = o; *handle = 1; drm_gem_object_get(o);
    return 0;
}
void drm_gem_dma_free(struct drm_gem_dma_object *obj);
static void drm_gem_object_put(struct drm_gem_object *o)
{
    assert(o->refs > 0);
    if (!--o->refs) drm_gem_dma_free(to_drm_gem_dma_obj(o));
}
static struct drm_gem_object *noncoherent(struct drm_device *d, size_t size)
{
    struct drm_gem_dma_object *obj = calloc(1, sizeof(*obj));
    assert(obj);
    obj->map_noncoherent = true;
    return &obj->base;
}
#define dma_alloc_wc(d, n, a, flags) allocate(d, n, a)
#define dma_alloc_noncoherent(d, n, a, dir, flags) allocate(d, n, a)
#define dma_free_wc(d, n, ptr, a) release(d, n, ptr, a)
#define dma_free_noncoherent(d, n, ptr, a, dir) release(d, n, ptr, a)
static void *allocate(struct device *d, size_t n, dma_addr_t *addr)
{
    record(d, ALLOC); assert(n == SIZE); *addr = d->bus;
    return calloc(1, n);
}
static void release(struct device *d, size_t n, void *ptr, dma_addr_t addr)
{
    record(d, FREE); assert(n == SIZE && addr == d->bus); free(ptr);
}
#define drm_vma_node_start(n) (*(n))
#define VM_DONTEXPAND 1
#define VM_PFNMAP 2
#define vm_flags_mod(v, add, del) ((v)->vm_flags = ((v)->vm_flags | (add)) & ~(del))
#define vm_get_page_prot(flags) (flags)
#define drm_gem_vm_close(vma) abort()
#define dma_mmap_wc(d, vma, ptr, a, n) (assert((a) == (d)->bus && (n) == SIZE), record(d, MAP), 0)
#define dma_mmap_pages(d, vma, n, page) (assert((n) == SIZE), record(d, MAP), 0)
#define drm_fb_dma_get_gem_obj(fb, i) ((fb)->obj)
#define drm_fb_dma_get_gem_addr(fb, state, i) ((fb)->obj->dma_addr)
#define drm_atomic_helper_damage_iter_init(it, old, state) ((it)->more = true)
#define drm_atomic_for_each_plane_damage(it, rect) \
    for (*(rect) = (struct drm_rect){1, 3}; (it)->more; (it)->more = false)
#define dma_sync_single_for_device(d, a, n, dir) \
    (assert((a) == (d)->bus + 256 && (n) == 512), record(d, SYNC))
#define dma_get_sgtable(d, sg, ptr, a, n) (assert((a) == (d)->bus && (n) == SIZE), record(d, EXPORT), 0)
#define dma_max_mapping_size(d) ((d)->bus)
#define sg_alloc_table_from_pages_segment(sg, pages, count, off, n, max, flags) ((sg)->limit = (max), 0)
#define sg_dma_address(sg) ((sg)->addr)
#define sg_dma_len(sg) ((sg)->len)
#define for_each_sgtable_dma_sg(t, sg, i) for ((i) = 0, (sg) = (t)->sgl; (i) < (t)->nents; (i)++, (sg)++)
#define IOSYS_MAP_INIT_VADDR(p) {p}
#define dma_buf_vunmap_unlocked(buf, map) assert(!(map)->ptr)
#define get_dma_buf(buf) ((buf)->refs++)
#define dma_buf_put(buf) ((buf)->refs--)
#define DMA_BIDIRECTIONAL 0
static struct dma_buf_attachment *dma_buf_attach(struct dma_buf *buf, struct device *d)
{
    record(d, ATTACH); assert(!active.dmabuf);
    active = (struct dma_buf_attachment){d, buf, false};
    return &active;
}
static struct sg_table *dma_buf_map_attachment_unlocked(struct dma_buf_attachment *a, int dir)
{
    record(a->dev, MAP); assert(!a->mapped && a->dmabuf->refs == 2);
    a->mapped = true;
    return &a->dmabuf->table;
}
static void dma_buf_unmap_attachment_unlocked(struct dma_buf_attachment *a, struct sg_table *sg, int dir)
{
    record(a->dev, UNMAP); assert(a->mapped && sg == &a->dmabuf->table);
    a->mapped = false;
}
static void dma_buf_detach(struct dma_buf *buf, struct dma_buf_attachment *a)
{
    record(a->dev, DETACH); assert(!a->mapped && a->dmabuf == buf);
    a->dmabuf = NULL;
}

#include <driver.inc>

static void local(struct drm_device *drm, bool nc)
{
    struct drm_mode_create_dumb args = {.width = 64, .height = 31, .bpp = 32};
    struct drm_file file = {};
    struct vm_area_struct vma = {.vm_pgoff = 7, .vm_end = SIZE, .vm_flags = VM_PFNMAP};
    struct drm_format_info format = {1};
    events = 0;
    drm->driver->gem_create_object = nc ? noncoherent : NULL;
    assert(!drm_gem_dma_dumb_create(&file, drm, &args));
    assert(args.handle && args.pitch == 256 && file.obj->refs == 1);
    struct drm_gem_dma_object *obj = to_drm_gem_dma_obj(file.obj);
    assert(obj->map_noncoherent == nc && obj->dma_addr == expect->bus);
    assert(!drm_gem_dma_mmap(obj, &vma) && !vma.vm_pgoff);
    struct drm_framebuffer fb = {&format, obj, {args.pitch}};
    struct drm_plane_state state = {&fb};
    drm_fb_dma_sync_non_coherent(drm, NULL, &state);
    struct sg_table *sg = drm_gem_dma_get_sg_table(obj);
    assert(!IS_ERR(sg)); free(sg);
    struct page page = {};
    struct page *pages[] = {&page};
    sg = drm_prime_pages_to_sg(drm, pages, 1);
    assert(!IS_ERR(sg) && sg->limit == expect->bus); free(sg);
    drm_gem_object_put(file.obj);
    assert(events == (ALLOC | MAP | EXPORT | FREE | (nc ? SYNC : 0)));
    drm->driver->gem_create_object = NULL;
}

typedef struct drm_gem_object *(*import_fn)(struct drm_device *, struct dma_buf *);
static void external(struct drm_device *drm, import_fn import, bool contiguous)
{
    struct scatterlist sg[] = {{0x40000, PAGE_SIZE}, {contiguous ? 0x41000 : 0x42000, PAGE_SIZE}};
    struct dma_buf buf = {.size = SIZE, .refs = 1, .resv = sg, .table = {.sgl = sg, .nents = 2}};
    events = 0;
    assert(drm_prime_get_contiguous_size(&buf.table) == (contiguous ? SIZE : PAGE_SIZE));
    struct drm_gem_object *obj = import(drm, &buf);
    if (contiguous) {
        assert(!IS_ERR(obj) && obj->import_attach == &active && obj->resv == buf.resv);
        assert(to_drm_gem_dma_obj(obj)->dma_addr == sg[0].addr && buf.refs == 2);
        drm_gem_object_put(obj);
    } else {
        assert(PTR_ERR(obj) == -EINVAL);
    }
    assert(!active.dmabuf && buf.refs == 1 && events == (ATTACH | MAP | UNMAP | DETACH));
}

static void exercise(struct drm_device *drm, struct device *d)
{
    expect = d;
    local(drm, false); local(drm, true);
    external(drm, drm_gem_prime_import, true);
    external(drm, drm_gem_prime_import, false);
}

int main(void)
{
    struct drm_driver driver = {.gem_prime_import_sg_table = drm_gem_dma_prime_import_sg_table};
    struct mtk_drm_private priv = {&ovl};
    struct drm_device drm = {.dev = get_device(&parent), .driver = &driver, .dev_private = &priv};
    exercise(&drm, &parent);
#if !BASELINE
    drm_dev_set_dma_dev(&drm, &ovl);
    assert(ovl.refs == 2 && parent.refs == 2 && drm.dev == &parent);
    exercise(&drm, &ovl);
    drm_dev_set_dma_dev(&drm, NULL);
    assert(ovl.refs == 1 && drm_dev_dma_dev(&drm) == &parent);
    exercise(&drm, &parent);
    drm_dev_set_dma_dev(&drm, &ovl);
    assert(ovl.refs == 2 && drm_dev_dma_dev(&drm) == &ovl);
#endif
#ifdef MTK_IMPORT
    expect = &ovl;
    external(&drm, MTK_IMPORT, true);
    external(&drm, MTK_IMPORT, false);
#endif
    drm_dev_init_release(&drm, NULL);
    assert(!drm.dev && !drm.dma_dev && parent.refs == 1 && ovl.refs == 1);
    puts(BASELINE ? "BASELINE: GEM parent, MTK PRIME OVL (split reproduced)" :
                    "PASS: parent/OVL refs, WC/noncoherent dumb, mmap, sync, SG export, PRIME contiguous/gap");
    return 0;
}
