#define _GNU_SOURCE
#include "display.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static int kmsg;
static gralloc_module_t *const module = &HAL_MODULE_INFO_SYM;
static const int usage = GRALLOC_USAGE_HW_RENDER | GRALLOC_USAGE_HW_COMPOSER | GRALLOC_USAGE_HW_FB;
static const int formats[] = {HAL_PIXEL_FORMAT_BGRA_8888, HAL_PIXEL_FORMAT_RGBX_8888, HAL_PIXEL_FORMAT_RGBA_8888};

static void fail(int line, const char *expr, int value)
{
    dprintf(kmsg, "<3>DAND-FB: FAIL abi=%zu line=%d rc=%d errno=%d %s\n", sizeof(void *) * 8, line, value, errno, expr);
    if (getpid() == 1) reboot(RB_POWER_OFF);
    _exit(1);
}

#define check(expr) do { if (!(expr)) fail(__LINE__, #expr, -1); } while (0)
#define ok(expr) do { int result = (expr); if (result) fail(__LINE__, #expr, result); } while (0)

static void send_handle(int sock, buffer_handle_t h)
{
    uint32_t fds, ints;
    ok(module->getTransportSize(module, h, &fds, &ints));
    check(fds == 1 && ints == 6);
    struct iovec vec = { .iov_base = (void *)(h->data + 1), .iov_len = 6 * sizeof(int) };
    union { struct cmsghdr align; char data[CMSG_SPACE(sizeof(int))]; } ctl = {0};
    struct msghdr msg = { .msg_iov = &vec, .msg_iovlen = 1, .msg_control = ctl.data, .msg_controllen = sizeof(ctl.data) };
    struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(c), h->data, sizeof(int));
    check(sendmsg(sock, &msg, MSG_NOSIGNAL) == (ssize_t)vec.iov_len);
}

static native_handle_t *receive_handle(int sock)
{
    native_handle_t *h = malloc(sizeof(*h) + 7 * sizeof(int));
    check(h);
    *h = (native_handle_t){ .version = sizeof(*h), .numFds = 1, .numInts = 6 };
    struct iovec vec = { .iov_base = h->data + 1, .iov_len = 6 * sizeof(int) };
    union { struct cmsghdr align; char data[CMSG_SPACE(sizeof(int))]; } ctl = {0};
    struct msghdr msg = { .msg_iov = &vec, .msg_iovlen = 1, .msg_control = ctl.data, .msg_controllen = sizeof(ctl.data) };
    check(recvmsg(sock, &msg, MSG_CMSG_CLOEXEC) == (ssize_t)vec.iov_len);
    check(!(msg.msg_flags & (MSG_TRUNC | MSG_CTRUNC)));
    struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
    check(c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len == CMSG_LEN(sizeof(int)));
    memcpy(h->data, CMSG_DATA(c), sizeof(int));
    check(fcntl(h->data[0], F_GETFD) == FD_CLOEXEC);
    return h;
}

static void drop_import(native_handle_t *h)
{
    ok(module->unregisterBuffer(module, h));
    check(module->unregisterBuffer(module, h) == -EINVAL);
    ok(close(h->data[0]));
    free(h);
}

static void allocation_checks(alloc_device_t *alloc)
{
    buffer_handle_t h;
    int stride;
    check(alloc->alloc(alloc, 720, 1600, 1, GRALLOC_USAGE_PROTECTED, &h, &stride) == -EINVAL && !h);
    check(alloc->alloc(alloc, 8192, 8192, 1, usage, &h, &stride) == -EINVAL);
    check(alloc->alloc(alloc, -1, 1600, 1, usage, &h, &stride) == -EINVAL);
    check(alloc->alloc(alloc, 720, 1600, HAL_PIXEL_FORMAT_YV12, usage, &h, &stride) == -EINVAL);
    ok(alloc->alloc(alloc, 129, 2, HAL_PIXEL_FORMAT_RGB_565, GRALLOC_USAGE_SW_READ_OFTEN, &h, &stride));
    check(stride == 192);
    void *ptr = NULL, *other = NULL;
    ok(module->lock(module, h, 3, 0, 0, 129, 2, &ptr));
    ok(module->lock(module, h, 3, 0, 1, 129, 1, &other));
    check(ptr && ptr == other);
    check(alloc->free(alloc, h) == -EBUSY);
    check(module->unregisterBuffer(module, h) == -EINVAL);
    check(module->lock(module, h, 0x30, 0, 0, 129, 2, &other) == -EBUSY);
    ok(module->unlock(module,h));
    ok(module->unlock(module,h));
    check(module->unlock(module,h) == -EINVAL);
    ok(alloc->free(alloc,h));
}

#ifdef __arm__
static void produce(int sock)
{
    for (size_t i = 0; i < sizeof(formats)/sizeof(*formats); ++i) {
        native_handle_t *h = receive_handle(sock);
        int format = formats[i];
        ok(module->registerBuffer(module, h));
        ok(module->validateBufferSize(module, h, 720, 1600, format, usage, 768));
        void *ptr;
        check(module->lock(module, h, 0x30, 0, 1, 720, 1600, &ptr) == -EINVAL);
        ok(module->lock(module, h, 0x30, 0, 0, 720, 1600, &ptr));
        check(module->unregisterBuffer(module, h) == -EBUSY);
        memset(ptr, 0x51, 768 * 1600 * 4);
        for (unsigned y = 0; y < 1600; ++y) {
            for (unsigned x = 0; x < 720; ++x) {
                uint8_t *p = (uint8_t *)ptr + (y * 768 + x) * 4;
                unsigned r = format == HAL_PIXEL_FORMAT_BGRA_8888 ? 2 : 0;
                p[r] = (x ^ y ^ 0xa7) + (2 - i);
                p[1] = 5*x + y + 23;
                p[2-r] = x + 3*y + 17;
                p[3] = x + y;
            }
        }
        ok(module->unlock(module, h));
        send_handle(sock, h);
        drop_import(h);
    }
    dprintf(kmsg, "<5>DAND-FB: producer32 done formats=3 pitch=3072\n");
}
#else
static void reject_bad_imports(native_handle_t *h)
{
    int fd = h->data[0];
    h->numInts = 5;
    check(module->registerBuffer(module, h) == -EINVAL);
    h->numInts = 6;
    h->data[1] ^= 1;
    check(module->registerBuffer(module, h) == -EINVAL);
    h->data[1] ^= 1;
    h->data[3] += 128;
    check(module->registerBuffer(module, h) == -EINVAL);
    h->data[3] -= 128;
    h->data[4]--;
    check(module->registerBuffer(module, h) == -EINVAL);
    h->data[4]++;
    h->data[6] |= GRALLOC_USAGE_PROTECTED;
    check(module->registerBuffer(module, h) == -EINVAL);
    h->data[6] &= ~GRALLOC_USAGE_PROTECTED;
    h->data[0] = memfd_create("not-dmabuf", MFD_CLOEXEC);
    check(h->data[0] >= 0);
    ok(ftruncate(h->data[0], 768 * 1600 * 4));
    check(module->registerBuffer(module, h) == -EINVAL);
    ok(close(h->data[0]));
    h->data[0] = fd;
}

static void verify_output(unsigned index)
{
    int fd = open("/dev/graphics/fb0", O_RDONLY | O_CLOEXEC);
    check(fd >= 0);
    const volatile uint8_t *image = mmap(NULL, FB_TOTAL_BYTES, PROT_READ, MAP_SHARED, fd, 0);
    check(image != MAP_FAILED);
    for (unsigned y = 0; y < 1600; ++y) {
        const volatile uint8_t *row = image + y * 2944;
        for (unsigned x = 0; x < 720; ++x) {
            const volatile uint8_t *p = row + 4 * x;
            check(p[0] == (uint8_t)(x + 3*y + 17) && p[1] == (uint8_t)(5*x + y + 23) &&
                  p[2] == (uint8_t)((x ^ y ^ 0xa7) + (2 - index)) && p[3] == 255);
        }
        for (int j = 2880; j < 2944; ++j) check(row[j] == 0x5a);
    }
    ok(munmap((void *)image, FB_TOTAL_BYTES));
    ok(close(fd));
}

static void display(alloc_device_t *alloc, framebuffer_device_t *fb)
{
    check(fb && fb->width == 720 && fb->height == 1600 && fb->stride == 736 && fb->numFramebuffers == 1);
    check(fb->format == HAL_PIXEL_FORMAT_RGBA_8888 && fb->fps > 60.0f && fb->fps < 61.0f);
    int socks[2];
    ok(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, socks));
    char socket_name[20];
    snprintf(socket_name, sizeof(socket_name), "%d", socks[1]);
    pid_t pid = fork();
    check(pid >= 0);
    if (!pid) {
        close(socks[0]);
        execl("/test32", "/test32", socket_name, (char *)NULL);
        fail(__LINE__, "exec32", errno);
    }
    ok(close(socks[1]));
    for (size_t i = 0; i < sizeof(formats)/sizeof(*formats); ++i) {
        buffer_handle_t out;
        int stride;
        ok(alloc->alloc(alloc, 720, 1600, formats[i], usage, &out, &stride));
        check(stride == 768);
        send_handle(socks[0], out);
        ok(alloc->free(alloc, out));
        native_handle_t *h = receive_handle(socks[0]);
        reject_bad_imports(h);
        check(fb->post(fb, h) == -EINVAL);
        ok(module->registerBuffer(module, h));
        check(module->registerBuffer(module, h) == -EEXIST);
        check(module->validateBufferSize(module,h,720,1600,formats[i],usage,720) == -EINVAL);
        ok(module->validateBufferSize(module,h,720,1600,formats[i],usage,768));
        void *ptr;
        ok(module->lock(module, h, 0x30, 0, 0, 720, 1600, &ptr));
        check(fb->post(fb, h) == -EBUSY);
        ok(module->unlock(module,h));
        ok(fb->post(fb,h));
        drop_import(h);
        verify_output(i);
        dprintf(kmsg, "<5>DAND-FB: consumer64 format=%d all pixels and padding OK\n", formats[i]);
    }
    ok(close(socks[0]));
    int status;
    check(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}
#endif

int main(int argc, char **argv)
{
    if (argc != 2 || access("/sys/firmware/devicetree/base/t96-virt-only", F_OK)) return 90;
#ifdef __arm__
    if (getppid() != 1 || getpid() == 1) return 91;
#else
    if (getpid() != 1 || (strcmp(argv[1], "pixels") && strcmp(argv[1], "missing"))) return 91;
#endif
    kmsg = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    check(kmsg >= 0);
    check(module->common.tag == HARDWARE_MODULE_TAG && !strcmp(module->common.id,"gralloc"));
    alloc_device_t *alloc;
    ok(gralloc_open(&module->common,&alloc));
    allocation_checks(alloc);
#ifdef __arm__
    int sock = atoi(argv[1]);
    check(sock >= 3);
    produce(sock);
    ok(close(sock));
    ok(gralloc_close(alloc));
    return 0;
#else
    framebuffer_device_t *fb = NULL;
    int rc = framebuffer_open(&module->common, &fb);
    if (!strcmp(argv[1],"pixels")) {
        ok(rc);
        display(alloc,fb);
        ok(framebuffer_close(fb));
    } else {
        check(rc == -ENOENT && !fb);
    }
    ok(gralloc_close(alloc));
    dprintf(kmsg,"<5>DAND-FB: PASS %s\n",argv[1]);
    reboot(RB_POWER_OFF);
    return 92;
#endif
}
