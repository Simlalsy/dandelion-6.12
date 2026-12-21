// SPDX-License-Identifier: GPL-2.0
#include <linux/android/binder.h>
#include <linux/errno.h>
#include <linux/mman.h>
#include <linux/signal.h>
#include "qemu-probe.h"

#define say(s) call(write, logfd, "<5>" PROBE ": " s "\n", sizeof("<5>" PROBE ": " s "\n") - 1, 0, 0)
#define ioctl(fd, cmd, arg) call(ioctl, fd, cmd, arg, 0, 0)
#define open(path, flags) call(openat, AT_FDCWD, path, flags, 0, 0)

static int logfd;
static long child;

static __attribute__((noreturn)) void fail(void)
{
    say("check failed");
    if (!child) call(exit, 2, 0, 0, 0, 0);
    poweroff();
    __builtin_unreachable();
}

static long binder_map;
#define BINDER_BYTES (128 * 1024)

#ifndef BINDER_PATH
#define BINDER_PATH "/ipc/binder"
#endif
_Static_assert(BINDER_CURRENT_PROTOCOL_VERSION == 8 && sizeof(struct binder_write_read) == 48 &&
               sizeof(struct binder_transaction_data) == 64 && sizeof(struct binder_fd_object) == 24,
               "expected Binder protocol v8 on both ABIs");

static int connect(void)
{
    int fd = open(BINDER_PATH, O_RDWR | O_CLOEXEC);
    struct binder_version v;
    if (fd < 0 || ioctl(fd, BINDER_VERSION, &v) || v.protocol_version != 8) fail();
    binder_map = map_fd(fd, BINDER_BYTES, PROT_READ, MAP_PRIVATE, 0);
    if (map_failed(binder_map)) fail();
    return fd;
}

static void disconnect(int fd)
{
    if (call(munmap, binder_map, BINDER_BYTES, 0, 0, 0) || close(fd)) fail();
}

static void exchange(int fd, struct binder_write_read *r)
{
    long ret;
    do ret = ioctl(fd, BINDER_WRITE_READ, r); while (ret == -EINTR);
    if (ret || r->write_consumed != r->write_size || r->read_consumed > r->read_size) fail();
}

static void send_command(int fd, const void *buf, unsigned int size)
{
    struct binder_write_read r = {.write_size = size, .write_buffer = (unsigned long)buf};
    exchange(fd, &r);
}

static void receive_transaction(int fd, __u32 expected, struct binder_transaction_data *tx)
{
    for (int round = 0; round < 8; round++) {
        __u32 words[128];
        struct binder_write_read r = {.read_size = sizeof(words), .read_buffer = (unsigned long)words};
        exchange(fd, &r);
        if (r.read_consumed % 4) fail();
        for (unsigned int i = 0; i < r.read_consumed / 4; i++) {
            __u32 cmd = words[i];
            if (cmd == BR_NOOP || cmd == BR_TRANSACTION_COMPLETE || cmd == BR_SPAWN_LOOPER) continue;
            if (cmd != expected) fail();
            if (cmd == BR_DEAD_REPLY) return;
            if (r.read_consumed - 4 * (i + 1) < sizeof(*tx)) fail();
            __builtin_memcpy(tx, words + i + 1, sizeof(*tx));
            if (!tx->data.ptr.buffer) fail();
            return;
        }
    }
    fail();
}

static void release_transaction(int fd, binder_uintptr_t buffer)
{
    struct __attribute__((packed)) { __u32 cmd; binder_uintptr_t ptr; } release = {BC_FREE_BUFFER, buffer};
    send_command(fd, &release, sizeof(release));
}
