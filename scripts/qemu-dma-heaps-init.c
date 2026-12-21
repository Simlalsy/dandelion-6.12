// SPDX-License-Identifier: GPL-2.0
#define PROBE "T82"
#include "qemu-binder.h"
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/stat.h>
#include <linux/sync_file.h>

#define require(ok, what) do { if (!(ok)) { say("failed " what); fail(); } } while (0)
#define PIXELS (320 * 241)
#define BYTES (PIXELS * 4)
#define ROUNDED ((BYTES + 4095) & ~4095)

void *memset(void *ptr, int c, __SIZE_TYPE__ len)
{
    unsigned char *out = ptr;
    while (len--) *out++ = c;
    return ptr;
}

struct pair { int image, fence; };
static const char *const heaps[] = {"/dev/dma_heap/system", "/dev/dma_heap/system-uncached"};

static void check_fence(int fd)
{
    struct sync_file_info info = {0};
    require(!ioctl(fd, SYNC_IOC_FILE_INFO, &info) && info.status == 1 && info.num_fences == 1, "sync file");
    struct sync_fence_info detail;
    info.sync_fence_info = (unsigned long)&detail;
    require(!ioctl(fd, SYNC_IOC_FILE_INFO, &info) && detail.status == 1, "fence status");
}

static int export_fence(int fd)
{
    struct dma_buf_export_sync_file out = {.flags = DMA_BUF_SYNC_RW};
    require(!ioctl(fd, DMA_BUF_IOCTL_EXPORT_SYNC_FILE, &out), "export");
    check_fence(out.fd);
    return out.fd;
}

static void sync_cpu(int fd, __u64 flags)
{
    struct dma_buf_sync sync = {.flags = flags};
    require(!ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync), "CPU sync");
}

static void transfer(int fd, __u32 cmd, struct pair data, unsigned seq)
{
    struct binder_fd_object objects[2] = {
        {.hdr.type = BINDER_TYPE_FD, .fd = data.image}, {.hdr.type = BINDER_TYPE_FD, .fd = data.fence}};
    binder_size_t offsets[] = {0, sizeof(*objects)};
    struct __attribute__((packed)) {
        __u32 command;
        struct binder_transaction_data tx;
    } packet = {.command = cmd, .tx = {.code = seq, .flags = TF_ACCEPT_FDS,
        .data_size = sizeof(objects), .offsets_size = sizeof(offsets),
        .data.ptr = {.buffer = (unsigned long)objects, .offsets = (unsigned long)offsets}}};
    send_command(fd, &packet, sizeof(packet));
}

static struct pair receive_pair(int fd, __u32 cmd, unsigned seq)
{
    struct binder_transaction_data tx;
    receive_transaction(fd, cmd, &tx);
    require(tx.data.ptr.buffer <= __UINTPTR_MAX__ && tx.data.ptr.offsets <= __UINTPTR_MAX__, "pointer width");
    const struct binder_fd_object *objects = (void *)(unsigned long)tx.data.ptr.buffer;
    const binder_size_t *offsets = (void *)(unsigned long)tx.data.ptr.offsets;
    require(tx.code == seq && tx.offsets_size == 2 * sizeof(*offsets) && tx.data_size == 2 * sizeof(*objects)
            && offsets && !offsets[0] && offsets[1] == sizeof(*objects), "object offsets");
    for (int i = 0; i < 2; i++) {
        require(objects[i].hdr.type == BINDER_TYPE_FD &&
                call(fcntl, objects[i].fd, F_GETFD, 0, 0, 0) == FD_CLOEXEC, "FD handoff");
    }
    struct pair result = {objects[0].fd, objects[1].fd};
    release_transaction(fd, tx.data.ptr.buffer);
    check_fence(result.fence);
    struct dma_buf_import_sync_file in = {.flags = DMA_BUF_SYNC_WRITE, .fd = result.fence};
    require(!ioctl(result.image, DMA_BUF_IOCTL_IMPORT_SYNC_FILE, &in), "import");
    return result;
}

static __u32 pixel(unsigned i, unsigned seq)
{
    return 0xff000000 | ((i * 0x010307 + seq * 0x007111) & 0xffffff);
}

static __u32 *map_buffer(int fd)
{
    require(call(lseek, fd, 0, 2, 0, 0) == ROUNDED && !call(lseek, fd, 0, 0, 0, 0), "allocation length");
    long addr = map_fd(fd, ROUNDED, PROT_READ | PROT_WRITE, MAP_SHARED, 0);
    require(!map_failed(addr), "map");
    return (__u32 *)addr;
}

static __u64 inode(int fd)
{
    struct statx st;
    require(!call(statx, fd, "", AT_EMPTY_PATH, STATX_INO, &st) && (st.stx_mask & STATX_INO), "statx");
    return st.stx_ino;
}

static void service(int ready)
{
    int fd = connect();
    struct flat_binder_object mgr = {.hdr.type = BINDER_TYPE_BINDER, .flags = FLAT_BINDER_FLAG_ACCEPTS_FDS};
    require(!ioctl(fd, BINDER_SET_CONTEXT_MGR_EXT, &mgr), "context manager");
    __u32 enter = BC_ENTER_LOOPER;
    send_command(fd, &enter, sizeof(enter));
    require(call(write, ready, "R", 1, 0, 0) == 1, "ready");
    close(ready);
    for (unsigned seq = 0; seq < 2; seq++) {
        struct pair input = receive_pair(fd, BR_TRANSACTION, seq);
        __u32 *image = map_buffer(input.image);
        sync_cpu(input.image, DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW);
        for (unsigned i = 0; i < PIXELS; i++) {
            require(image[i] == pixel(i, seq), "request pixels");
            image[i] ^= 0x00ffffff;
        }
        sync_cpu(input.image, DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW);
        require(!call(munmap, image, ROUNDED, 0, 0, 0), "receiver unmap");
        struct sync_merge_data merge = {.name = "t82", .fd2 = export_fence(input.image)};
        require(!ioctl(input.fence, SYNC_IOC_MERGE, &merge), "merge");
        close(merge.fd2);
        close(input.fence);
        transfer(fd, BC_REPLY, (struct pair){input.image, merge.fence}, seq);
        close(input.image);
        close(merge.fence);
    }
    disconnect(fd);
    call(exit, 0, 0, 0, 0, 0);
    __builtin_unreachable();
}

static void roundtrip(int binder, unsigned seq)
{
    int heap = open(heaps[seq], O_RDONLY | O_CLOEXEC);
    require(heap >= 0, "heap device");
    struct dma_heap_allocation_data alloc = {.len = BYTES, .fd_flags = O_RDWR | O_CLOEXEC};
    require(!ioctl(heap, DMA_HEAP_IOCTL_ALLOC, &alloc), "allocate");
    close(heap);
    int fd = alloc.fd;
    require(call(fcntl, fd, F_GETFD, 0, 0, 0) == FD_CLOEXEC, "allocation flags");
    __u32 *image = map_buffer(fd);
    sync_cpu(fd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW);
    for (unsigned i = 0; i < ROUNDED / 4; i++) {
        require(!image[i], "zero fill");
        if (i < PIXELS) image[i] = pixel(i, seq);
    }
    sync_cpu(fd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW);
    int acquire = export_fence(fd);
    transfer(binder, BC_TRANSACTION, (struct pair){fd, acquire}, seq);
    close(acquire);
    struct pair reply = receive_pair(binder, BR_REPLY, seq);
    require(reply.image != fd && inode(fd) == inode(reply.image), "returned buffer identity");
    close(reply.fence);
    close(reply.image);
    sync_cpu(fd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    for (unsigned i = 0; i < ROUNDED / 4; i++)
        require(image[i] == (i < PIXELS ? (pixel(i, seq) ^ 0x00ffffff) : 0), "reply or tail");
    sync_cpu(fd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
    require(!call(munmap, image, ROUNDED, 0, 0, 0), "producer unmap");
    close(fd);
}

void _start(void)
{
#ifdef CROSS_ABI
    if (call(getpid, 0, 0, 0, 0, 0) != 1) {
        logfd = open("/dev/kmsg", O_WRONLY);
        if (sizeof(void *) == 4) say("ARMv7 server v8");
        else say("AArch64 server v8");
        service(100);
    }
#endif
    child = -1;
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = open("/dev/kmsg", O_WRONLY);
#ifdef CROSS_ABI
    if (sizeof(void *) == 4) say("ARMv7 client v8");
    else say("AArch64 client v8");
#endif
    int heap = open(heaps[0], O_RDONLY | O_CLOEXEC);
    if (heap == -ENOENT && open(heaps[1], O_RDONLY | O_CLOEXEC) == -ENOENT) {
        say("both heaps absent");
        poweroff();
    }
    require(heap >= 0, "system heap");
    close(heap);
    int pipe[2], status;
    char ready;
    require(!call(mount, "binder", "/ipc", "binder", MS_NOSUID | MS_NOEXEC, 0) &&
            !call(pipe2, pipe, O_CLOEXEC, 0, 0, 0), "binder setup");
    child = call(clone, SIGCHLD, 0, 0, 0, 0);
    require(child >= 0, "clone");
    if (!child) {
        close(pipe[0]);
#ifdef CROSS_ABI
        const char *argv[] = {"/peer", 0};
        require(call(dup3, pipe[1], 100, 0, 0, 0) == 100, "peer fd");
        call(execve, argv[0], argv, 0, 0, 0);
        fail();
#else
        service(pipe[1]);
#endif
    }
    close(pipe[1]);
    require(call(read, pipe[0], &ready, 1, 0, 0) == 1 && ready == 'R', "startup");
    close(pipe[0]);
    int binder = connect();
    roundtrip(binder, 0);
    say("system pixels=77120 tail=zero Binder=roundtrip sync=signaled");
    roundtrip(binder, 1);
    say("system-uncached pixels=77120 tail=zero Binder=roundtrip sync=signaled");
    require(call(wait4, child, &status, 0, 0, 0) == child && !status, "child exit");
    disconnect(binder);
    require(!call(umount2, "/ipc", 0, 0, 0, 0), "binder unmount");
    say("child reaped and binder unmounted");
    poweroff();
}
