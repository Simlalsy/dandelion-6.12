#define _GNU_SOURCE
#include <hardware/gralloc.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/magic.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

#include "display.h"

enum { FD, MAGIC, WIDTH, HEIGHT, STRIDE, FORMAT, USAGE, WORDS };
enum { DAND_LINEAR_V1 = 0x44394131, MAX_BYTES = 64 * 1024 * 1024 };
_Static_assert(sizeof(native_handle_t) == 12 && sizeof(int) == 4, "native handle ABI");

struct mapping {
    buffer_handle_t key;
    struct mapping *next;
    int data[WORDS];
    unsigned locks;
    int access;
    size_t length;
    void *address;
    bool owned;
};

static pthread_mutex_t guard = PTHREAD_MUTEX_INITIALIZER;
static struct mapping *buffers;

static int layout(int w, int h, int format, int usage, int *stride, size_t *length)
{
    if (w <= 0 || h <= 0 || (usage & GRALLOC_USAGE_PROTECTED)) return -EINVAL;
    if (format == HAL_PIXEL_FORMAT_BLOB) {
        if (h != 1 || w > MAX_BYTES) return -EINVAL;
        *stride = w;
        *length = (w + 4095u) & ~4095u;
        return 0;
    }
    if (w > 8192 || h > 8192) return -EINVAL;
    unsigned bytes;
    switch (format) {
        case HAL_PIXEL_FORMAT_RGBA_8888:
        case HAL_PIXEL_FORMAT_RGBX_8888:
        case HAL_PIXEL_FORMAT_BGRA_8888:
        case HAL_PIXEL_FORMAT_RGBA_1010102: bytes = 4; break;
        case HAL_PIXEL_FORMAT_RGB_565: bytes = 2; break;
        case HAL_PIXEL_FORMAT_RGB_888: bytes = 3; break;
        case HAL_PIXEL_FORMAT_RGBA_FP16: bytes = 8; break;
        default: return -EINVAL;
    }
    *stride = (w + 63) & ~63;
    *length = ((size_t)*stride * h * bytes + 4095u) & ~(size_t)4095;
    return *length <= MAX_BYTES ? 0 : -EINVAL;
}

static int inspect(buffer_handle_t h, size_t *length)
{
    if (!h || h->version != sizeof(*h) || h->numFds != 1 || h->numInts != WORDS - 1) return -EINVAL;
    const int *p = h->data;
    int stride;
    if (p[MAGIC] != DAND_LINEAR_V1 || p[FD] < 0 ||
        layout(p[WIDTH], p[HEIGHT], p[FORMAT], p[USAGE], &stride, length) || stride != p[STRIDE]) return -EINVAL;
    struct stat st;
    struct statfs fs;
    if (fstat(p[FD], &st) || fstatfs(p[FD], &fs)) return -errno;
    if (fs.f_type != DMA_BUF_MAGIC || st.st_size != (off_t)*length) return -EINVAL;
    return 0;
}

static struct mapping **lookup(buffer_handle_t h)
{
    struct mapping **pos = &buffers;
    while (*pos && (*pos)->key != h) pos = &(*pos)->next;
    return pos;
}

static int imported(const struct mapping *m, buffer_handle_t h)
{
    return m && h->version == sizeof(*h) && h->numFds == 1 && h->numInts == WORDS - 1 &&
           !memcmp(m->data, h->data, sizeof(m->data));
}

static int attach(buffer_handle_t h, bool owned)
{
    size_t size;
    int rc = inspect(h, &size);
    if (rc) return rc;
    struct mapping *m = calloc(1, sizeof(*m));
    if (!m) return -ENOMEM;
    m->length = size;
    m->key = h;
    m->owned = owned;
    memcpy(m->data, h->data, sizeof(m->data));
    pthread_mutex_lock(&guard);
    if (*lookup(h)) {
        free(m);
        rc = -EEXIST;
    } else {
        m->next = buffers;
        buffers = m;
    }
    pthread_mutex_unlock(&guard);
    return rc;
}

static int detach(buffer_handle_t h, bool owned)
{
    pthread_mutex_lock(&guard);
    struct mapping **pos = lookup(h);
    struct mapping *m = *pos;
    int rc = 0;
    if (!imported(m, h) || m->owned != owned) rc = -EINVAL;
    else if (m->locks) rc = -EBUSY;
    else {
        *pos = m->next;
        if (m->address) munmap(m->address, m->length);
        if (owned) {
            close(m->data[FD]);
            free((void *)h);
        }
        free(m);
    }
    pthread_mutex_unlock(&guard);
    return rc;
}

static int allocate(alloc_device_t *dev, int w, int h, int format, int usage,
                    buffer_handle_t *out, int *stride)
{
    if (!dev || !out || !stride) return -EINVAL;
    *out = NULL;
    size_t size;
    int rc = layout(w, h, format, usage, stride, &size);
    if (rc) return rc;
    int heap = open("/dev/dma_heap/system", O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (heap < 0) return -errno;
    struct dma_heap_allocation_data req = { .len = size, .fd_flags = O_RDWR | O_CLOEXEC };
    rc = ioctl(heap, DMA_HEAP_IOCTL_ALLOC, &req) < 0 ? -errno : 0;
    close(heap);
    if (rc) return rc;
    int words[WORDS] = { (int)req.fd, DAND_LINEAR_V1, w, h, *stride, format, usage };
    native_handle_t *handle = malloc(sizeof(*handle) + sizeof(words));
    if (!handle) {
        close(req.fd);
        return -ENOMEM;
    }
    *handle = (native_handle_t){ .version = sizeof(*handle), .numFds = 1, .numInts = WORDS - 1 };
    memcpy(handle->data, words, sizeof(words));
    rc = attach(handle, true);
    if (rc) {
        close(req.fd);
        free(handle);
        return rc;
    }
    *out = handle;
    return 0;
}

static int release(alloc_device_t *dev, buffer_handle_t h)
{
    return dev ? detach(h, true) : -EINVAL;
}

static int register_handle(const gralloc_module_t *module, buffer_handle_t h)
{
    return module ? attach(h, false) : -EINVAL;
}

static int unregister_handle(const gralloc_module_t *module, buffer_handle_t h)
{
    return module ? detach(h, false) : -EINVAL;
}

static int sync_buffer(int fd, unsigned flags)
{
    struct dma_buf_sync sync = { .flags = flags };
    int rc;
    do rc = ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync); while (rc < 0 && errno == EINTR);
    return rc < 0 ? -errno : 0;
}

static int lock_buffer(const gralloc_module_t *module, buffer_handle_t h, int usage,
                       int left, int top, int width, int height, void **address)
{
    if (!module || !address) return -EINVAL;
    *address = NULL;
    int mode = (usage & GRALLOC_USAGE_SW_READ_MASK ? DMA_BUF_SYNC_READ : 0) |
               (usage & GRALLOC_USAGE_SW_WRITE_MASK ? DMA_BUF_SYNC_WRITE : 0);
    if (!mode || (usage & GRALLOC_USAGE_PROTECTED) || left < 0 || top < 0 || width <= 0 || height <= 0)
        return -EINVAL;
    pthread_mutex_lock(&guard);
    struct mapping *m = *lookup(h);
    int rc = -EINVAL;
    if (!imported(m,h) || left > m->data[WIDTH] - width || top > m->data[HEIGHT] - height) goto done;
    if (m->locks && ((mode | m->access) & DMA_BUF_SYNC_WRITE)) {
        rc = -EBUSY;
        goto done;
    }
    if (!m->address) {
        void *ptr = mmap(NULL, m->length, PROT_READ | PROT_WRITE, MAP_SHARED, m->data[FD], 0);
        if (ptr == MAP_FAILED) {
            rc = -errno;
            goto done;
        }
        m->address = ptr;
    }
    if (!m->locks) {
        rc = sync_buffer(m->data[FD], DMA_BUF_SYNC_START | mode);
        if (rc) goto done;
    }
    m->locks++;
    m->access = mode;
    *address = m->address;
    rc = 0;
done:
    pthread_mutex_unlock(&guard);
    return rc;
}

static int unlock_buffer(const gralloc_module_t *module, buffer_handle_t h)
{
    if (!module) return -EINVAL;
    pthread_mutex_lock(&guard);
    struct mapping *m = *lookup(h);
    int rc = -EINVAL;
    if (imported(m,h) && m->locks) {
        rc = --m->locks ? 0 : sync_buffer(m->data[FD], DMA_BUF_SYNC_END | m->access);
    }
    pthread_mutex_unlock(&guard);
    return rc;
}

static int transport(const gralloc_module_t *module, buffer_handle_t h, uint32_t *fds, uint32_t *ints)
{
    size_t bytes;
    if (!module || !fds || !ints || inspect(h, &bytes)) return -EINVAL;
    *fds = 1;
    *ints = WORDS - 1;
    return 0;
}

static int validate(const gralloc_module_t *module, buffer_handle_t h, uint32_t w,
                    uint32_t height, int32_t format, int usage, uint32_t stride)
{
    size_t bytes;
    if (!module || inspect(h, &bytes) || (usage & GRALLOC_USAGE_PROTECTED)) return -EINVAL;
    const int *p = h->data;
    return (uint32_t)p[WIDTH] == w && (uint32_t)p[HEIGHT] == height &&
           p[FORMAT] == format && (uint32_t)p[STRIDE] == stride ? 0 : -EINVAL;
}

int dand_target(buffer_handle_t h, int *stride, int *format)
{
    size_t length;
    if (inspect(h, &length)) return -EINVAL;
    const int *p = h->data;
    if (p[WIDTH] != FB_WIDTH || p[HEIGHT] != FB_HEIGHT ||
        !(p[USAGE] & (GRALLOC_USAGE_HW_FB | GRALLOC_USAGE_HW_COMPOSER)) ||
        (p[FORMAT] != HAL_PIXEL_FORMAT_RGBA_8888 && p[FORMAT] != HAL_PIXEL_FORMAT_RGBX_8888 &&
         p[FORMAT] != HAL_PIXEL_FORMAT_BGRA_8888)) return -EINVAL;
    *stride = p[STRIDE];
    *format = p[FORMAT];
    return 0;
}

static int close_alloc(hw_device_t *device)
{
    free(device);
    return 0;
}

static int open_device(const hw_module_t *module, const char *name, hw_device_t **out)
{
    if (!module || !out || !name) return -EINVAL;
    *out = NULL;
    if (!strcmp(name, GRALLOC_HARDWARE_FB0)) return dand_open_fb(module, out);
    if (strcmp(name, GRALLOC_HARDWARE_GPU0)) return -EINVAL;
    alloc_device_t *alloc = calloc(1, sizeof(*alloc));
    if (!alloc) return -ENOMEM;
    alloc->common = (hw_device_t){ .tag = HARDWARE_DEVICE_TAG, .module = (hw_module_t *)module,
        .version = GRALLOC_DEVICE_API_VERSION_0_1, .close = close_alloc };
    alloc->alloc = allocate;
    alloc->free = release;
    *out = &alloc->common;
    return 0;
}

static hw_module_methods_t methods = { .open = open_device };
__attribute__((visibility("default"))) gralloc_module_t HAL_MODULE_INFO_SYM = {
    .common = { .tag = HARDWARE_MODULE_TAG, .module_api_version = GRALLOC_MODULE_API_VERSION_0_1,
        .hal_api_version = HARDWARE_HAL_API_VERSION, .id = GRALLOC_HARDWARE_MODULE_ID,
        .name = "Dandelion linear DMA-BUF", .author = "Dandelion", .methods = &methods },
    .registerBuffer = register_handle, .unregisterBuffer = unregister_handle,
    .lock = lock_buffer, .unlock = unlock_buffer,
    .getTransportSize = transport, .validateBufferSize = validate,
};
