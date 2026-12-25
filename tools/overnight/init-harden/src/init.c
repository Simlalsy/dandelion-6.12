// SPDX-License-Identifier: GPL-2.0
/* T164: mount the physical userdata ext4 filesystem, then launch Redroid's real init. */
#include "qemu-probe.h"
#include <linux/errno.h>
#include <linux/stat.h>
#include <linux/time.h>
#include <linux/utsname.h>
#include "acm.h"
#include "t168_vnc.h"

typedef unsigned long size_t;
#define T164_SIGCHLD 17L
#define T164_SIGKILL 9L
#define T164_CLONE_NEWNS 0x00020000L
#define T164_CLONE_NEWPID 0x20000000L
#define T164_WNOHANG 1
#define T164_SEEK_END 2
#define T164_RECOVERY_ACK_BUDGET_MS 50L
#ifdef T164_QEMU_FIXTURE
#define T164_TIMER_BUDGET_MS 30000L
#define T164_QEMU_TRACE(text) message(text, "", 0)
#else
#define T164_TIMER_BUDGET_MS 120000L
#define T164_QEMU_TRACE(text) ((void)0)
#endif
#ifdef T164_LAB_WATCHDOG
#define T164_LAB_WATCHDOG_MS 900000L
#define T164_SOFT_WATCHDOG_REPORT_MS T164_LAB_WATCHDOG_MS
#else
#define T164_SOFT_WATCHDOG_REPORT_MS 0L
#endif
#define T164_STACK_BYTES 16384
#define T164_INIT_PATH "/system/bin/init"
#ifdef T164_QEMU_FIXTURE
#define T164_USERDATA "/dev/vda"
#else
#define T164_USERDATA "/dev/t164-userdata"
#endif
#define T164_UEVENT "/sys/class/block/mmcblk0p41/uevent"

static int kmsg = -1;
static int klog_fd = -1;
static unsigned long klog_written;
static unsigned android_lines;
static int acm_ready;
static long acm_begin_rc;
static int timer_armed;
#ifdef T164_LAB_WATCHDOG
static long watchdog_pid = -1;
#endif
static char line[640];
static unsigned used;
static unsigned char child_stack[T164_STACK_BYTES] __attribute__((aligned(16)));
#define T164_COPY_CHUNK 1048576UL
#define T164_IMAGE_BYTES 3444244480UL
static unsigned char copy_buf[T164_COPY_CHUNK] __attribute__((aligned(4096)));
static const char T164_RAM_IMG[] = "/ramfs-t164/userdata.img";
static const char T164_LOOP_NODE[] = "/dev/t164-loop0";

static void put(const char *s)
{
    while (*s && used < sizeof(line) - 1) line[used++] = *s++;
}

static void number(long v)
{
    if (v < 0) { put("-"); v = -v; }
    if (v >= 10) number(v / 10);
    if (used < sizeof(line) - 1) line[used++] = '0' + v % 10;
}

static void flush_line(void)
{
    if (!used) return;
    if (used < sizeof(line)) line[used] = 0;
    if (kmsg >= 0) call(write, kmsg, line, used, 0, 0);
    if (acm_ready) {
        line[used++] = '\n';
        (void)t164_acm_emit(line, used);
    }
    used = 0;
}

static void record(const char *key, long value)
{
    put(key);
    number(value);
    flush_line();
}

static void message(const char *text, const char *key, long value)
{
    put("<5>T164: ");
    put(text);
    record(key, value);
}

static void note(const char *text)
{
    put("<5>T164: ");
    put(text);
    flush_line();
}

static long now_ms(void)
{
    struct __kernel_timespec ts;
    if (call(clock_gettime, CLOCK_BOOTTIME, &ts, 0, 0, 0)) return -1;
    return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void wait_ms(long value)
{
    struct __kernel_timespec ts = {value / 1000, (value % 1000) * 1000000};
    call(nanosleep, &ts, 0, 0, 0, 0);
}

void t164_stage(int stage)
{
    put("<5>T164: ACM_STAGE=");
    record("", stage);
}

static void dump_failure_kmsg(void);
static long arm_return(long budget_ms);

#ifdef T164_LAB_WATCHDOG
static void watchdog_cancel(void)
{
    long child = watchdog_pid;
    if (child <= 0) return;
    watchdog_pid = -1;
    (void)call(kill, child, T164_SIGKILL, 0, 0, 0);
    int status = 0;
    long reaped;
    do {
        reaped = call(wait4, child, &status, 0, 0, 0);
    } while (reaped == -EINTR);
}
#else
static void watchdog_cancel(void) {}
#endif

static void stage_value(const char *stage, long code)
{
    put("<5>T164: HALT stage="); put(stage); record(" code=", code);
    dump_failure_kmsg();
    if (!timer_armed) {
        long fail_armed = arm_return(8000);
        message("FAIL_TIMER_ARM", " rc=", fail_armed);
        timer_armed = !fail_armed;
    }
    for (;;) wait_ms(60000);
}

static void halt_value(const char *stage, long code)
{
    watchdog_cancel();
    put("<5>T164: HALT stage="); put(stage); record(" code=", code);
    dump_failure_kmsg();
    for (;;) wait_ms(60000);
}

static long arm_return(long budget_ms)
{
    char text[24];
    long n = 0, rev[24], v = budget_ms;
    do { rev[n++] = '0' + v % 10; v /= 10; } while (v);
    for (long i = 0; i < n; i++) text[i] = (char)rev[n - 1 - i];
    text[n++] = '\n';
    long fd = call(openat, AT_FDCWD, "/dev/t133_return", O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0, 0);
    if (fd < 0) return fd;
    long written = call(write, fd, text, n, 0, 0);
    close(fd);
    return written == n ? 0 : written < 0 ? written : -EIO;
}

static long request_recovery(void)
{
    return call(reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_RESTART2, "recovery", 0);
}

static void recover_or_halt(const char *stage)
{
    long rr = -1;
    watchdog_cancel();
    for (int tries = 0; tries < 8; tries++) {
        rr = request_recovery();
        if (rr == 0) {
            note("RECOVERY_REBOOT_ACCEPTED");
            for (;;) wait_ms(60000);
        }
        used = 0; put("<5>T164: RECOVERY_REBOOT_RETURNED attempt="); number(tries + 1);
        record(" rc=", rr);
        wait_ms(1000);
    }
    message("RECOVERY_REBOOT_FAILED", " rc=", rr);
    halt_value(stage, rr);
}

static int open_read(const char *path)
{
    return (int)call(openat, AT_FDCWD, path, O_RDONLY | O_CLOEXEC, 0, 0);
}

#ifndef T164_QEMU_FIXTURE
static int read_contains(const char *path, const char *token)
{
    char data[512];
    int fd = open_read(path);
    if (fd < 0) return 0;
    long n = call(read, fd, data, sizeof(data) - 1, 0, 0);
    close(fd);
    if (n <= 0 || n >= (long)sizeof(data)) return 0;
    data[n] = 0;
    for (long i = 0; i + 1 <= n; i++) {
        long j = 0;
        while (token[j] && i + j < n && data[i + j] == token[j]) j++;
        if (!token[j]) return 1;
    }
    return 0;
}
#endif

static int directory_nonempty(const char *path)
{
    struct {
        unsigned long ino, off;
        unsigned short reclen;
        unsigned char type;
        char name[];
    } data[16] __attribute__((aligned(8)));
    int fd = open_read(path);
    if (fd < 0) return 0;
    long n = call(getdents64, fd, data, sizeof(data), 0, 0);
    close(fd);
    if (n <= 0) return 0;
    for (long pos = 0; pos < n;) {
        const void *raw = (const char *)data + pos;
        const unsigned short reclen = *(const unsigned short *)((const char *)raw + 16);
        const char *name = (const char *)raw + 19;
        if (reclen < 20 || pos + reclen > n) return 0;
        if (name[0] && !(name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2])))) return 1;
        pos += reclen;
    }
    return 0;
}

#ifndef T164_QEMU_FIXTURE
static long parse_uint(const char **input, long *value)
{
    const char *s = *input;
    long v = 0, digits = 0;
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s++ - '0');
        if (++digits > 7) return -EINVAL;
    }
    *input = s;
    *value = v;
    return digits ? 0 : -EINVAL;
}

static long read_dev_numbers(long *major, long *minor)
{
    char data[64];
    int fd = open_read("/sys/class/block/mmcblk0p41/dev");
    if (fd < 0) return fd;
    long n = call(read, fd, data, sizeof(data) - 1, 0, 0);
    close(fd);
    if (n <= 0 || n >= (long)sizeof(data)) return -EIO;
    data[n] = 0;
    const char *p = data;
    long ret = parse_uint(&p, major);
    if (ret) return ret;
    if (*p++ != ':') return -EINVAL;
    ret = parse_uint(&p, minor);
    if (ret) return ret;
    if (*p == '\n') p++;
    if (*p != 0) return -EINVAL;
    return *major <= 4095 && *minor <= 1048575 ? 0 : -EOVERFLOW;
}

static long make_block_node(const char *path)
{
    long major = 0, minor = 0;
    long ret = read_dev_numbers(&major, &minor);
    if (ret) return ret;
    unsigned long dev = ((unsigned long)major & 4095) << 8 |
                        ((unsigned long)minor & 255) |
                        ((unsigned long)minor & ~255UL) << 12 |
                        ((unsigned long)major & ~4095UL) << 32;
    ret = call(mknodat, AT_FDCWD, path, S_IFBLK | 0600, dev, 0);
    return ret == 0 || ret == -EEXIST ? 0 : ret;
}

#endif

static long ensure_directory(const char *path)
{
    long ret = call(mkdirat, AT_FDCWD, path, 0755, 0, 0);
    return ret == 0 || ret == -EEXIST ? 0 : ret;
}

static long mount_or_log(const char *what, const char *source, const char *target, const char *type, unsigned long flags)
{
    long ret = call(mount, source, target, type, flags, 0);
    used = 0;
    put("<5>T164: MOUNT "); put(what); record(" rc=", ret);
    return ret;
}

static const char uinputd_disabled_rc[] = "# T164 bring-up: vendor.uinputd disabled, this kernel has no uinput driver\n";

static void neutralize_uinputd_rc(void)
{
    int fd = (int)call(openat, AT_FDCWD, "/newroot/vendor/etc/init/uinputd.rc", O_WRONLY | O_TRUNC | O_CLOEXEC, 0, 0);
    long wr = fd >= 0 ? call(write, fd, uinputd_disabled_rc, sizeof(uinputd_disabled_rc) - 1, 0, 0) : fd;
    long fs = fd >= 0 ? call(fsync, fd, 0, 0, 0, 0) : -1;
    if (fd >= 0) close(fd);
    used = 0; put("<5>T164: UINPUTD_RC_NEUTRALIZED write="); number(wr); record(" fsync=", fs);
}

static long setup_ram_userdata(long started_ms)
{
    long ret = ensure_directory("/ramfs-t164");
    if (ret) { message("RAM_MKDIR", " rc=", ret); return ret; }
    char opts[] = "mode=0755";
    ret = call(mount, "tmpfs", "/ramfs-t164", "tmpfs", MS_NOSUID | MS_NODEV, opts);
    message("RAM_TMPFS", " rc=", ret);
    if (ret) return ret;
    int src = open_read(T164_USERDATA);
    message("RAM_SRC_BUFFERED", " fd=", src);
    int dst = (int)call(openat, AT_FDCWD, T164_RAM_IMG, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600, 0);
    used = 0; put("<5>T164: RAM_OPEN src="); number(src); record(" dst=", dst);
    if (src < 0) return src;
    if (dst < 0) return dst;
    ret = call(ftruncate, dst, T164_IMAGE_BYTES, 0, 0, 0);
    message("RAM_TRUNCATE", " rc=", ret);
    if (ret) return ret;
    unsigned long long off = 0, stored = 0;
    unsigned long chunks = 0, nonzero = 0;
    while (off < T164_IMAGE_BYTES) {
        unsigned long want = T164_IMAGE_BYTES - off > T164_COPY_CHUNK ? T164_COPY_CHUNK : (unsigned long)(T164_IMAGE_BYTES - off);
        unsigned long got = 0;
        while (got < want) {
            long n = call(read, src, copy_buf + got, want - got, 0, 0);
            if (n == -EINTR) continue;
            if (n <= 0) { message("RAM_READ_FAIL", " rc=", n ? n : -EIO); return n ? n : -EIO; }
            got += (unsigned long)n;
        }
        int nz = 0;
        for (unsigned long i = 0; i + 8 <= got; i += 8) {
            if (*(const unsigned long *)(const void *)(copy_buf + i)) { nz = 1; break; }
        }
        if (nz) {
            unsigned long put = 0;
            while (put < got) {
                long n = call(pwrite64, dst, copy_buf + put, got - put, off + put, 0);
                if (n == -EINTR) continue;
                if (n <= 0) { message("RAM_WRITE_FAIL", " rc=", n ? n : -EIO); return n ? n : -EIO; }
                put += (unsigned long)n;
            }
            stored += got;
            nonzero++;
        }
        off += got;
        chunks++;
        if ((chunks & 255) == 0) {
            used = 0; put("<5>T164: RAM_COPY mib="); number((long)(off >> 20));
            put(" kept_mib="); number((long)(stored >> 20)); record(" ms=", now_ms() - started_ms);
        }
        if (off >= 1669ULL * 1048576ULL && off < 2048ULL * 1048576ULL) off = 2048ULL * 1048576ULL;
        else if (off >= 2049ULL * 1048576ULL && off < 3200ULL * 1048576ULL) off = 3200ULL * 1048576ULL;
        else if (off >= 3201ULL * 1048576ULL) off = T164_IMAGE_BYTES;
    }
    used = 0; put("<5>T164: RAM_COPY_DONE bytes="); number((long)off);
    put(" kept_bytes="); number((long)stored); put(" chunks="); number((long)chunks); record(" nonzero=", (long)nonzero);
    ret = call(fsync, dst, 0, 0, 0, 0);
    message("RAM_FSYNC", " rc=", ret);
    ret = call(mknodat, AT_FDCWD, T164_LOOP_NODE, S_IFBLK | 0600, (unsigned long)7 << 8, 0);
    if (ret && ret != -EEXIST) { message("RAM_LOOP_NODE", " rc=", ret); return ret; }
    int loopfd = (int)call(openat, AT_FDCWD, T164_LOOP_NODE, O_RDWR | O_CLOEXEC, 0, 0);
    message("RAM_LOOP_OPEN", " fd=", loopfd);
    if (loopfd < 0) return loopfd;
    ret = call(ioctl, loopfd, 0x4c00UL, dst, 0, 0);
    message("RAM_LOOP_SETFD", " rc=", ret);
    close(loopfd);
    close(dst);
    close(src);
    if (ret) return ret;
    message("RAM_READY", " ms=", now_ms() - started_ms);
    return 0;
}

static long t164_raw_clone_ns(void (*entry)(void), void *stack_top, long flags)
{
    register long x0 asm("x0") = flags;
    register long x1 asm("x1") = (long)stack_top;
    register long x2 asm("x2") = 0;
    register long x3 asm("x3") = 0;
    register long x4 asm("x4") = 0;
    register long x8 asm("x8") = __NR_clone;
    register long x9 asm("x9") = (long)entry;
    asm volatile(
        "svc #0\n\t"
        "cbnz x0, 1f\n\t"
        "mov x29, xzr\n\t"
        "mov x30, xzr\n\t"
        "blr x9\n\t"
        "brk #0\n"
        "1:\n\t"
        : "+r"(x0)
        : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x8), "r"(x9)
        : "memory", "cc");
    return x0;
}

static const char *const init_argv[] = {
    "/init",
    "qemu=1",
    "androidboot.hardware=redroid",
    "androidboot.selinux=permissive",
    "androidboot.use_memfd=1",
    "androidboot.redroid_gpu_mode=guest",
    "androidboot.use_redroid_stream=1",
    "androidboot.use_redroid_vnc=1",
    "androidboot.redroid_width=720",
    "androidboot.redroid_height=1600",
    "androidboot.redroid_fps=15",
    "androidboot.redroid_dpi=320",
    0
};

static const char *const init_envp[] = {
    "PATH=/system/bin:/system/xbin:/vendor/bin:/product/bin",
    "ANDROID_ROOT=/system",
    "ANDROID_DATA=/data",
    "HOME=/",
    "TERM=linux",
    0
};

static __attribute__((noreturn)) void init_child(void)
{
    acm_ready = 0;
    if (kmsg >= 0) {
        call(dup3, kmsg, 1, 0, 0, 0);
        call(dup3, kmsg, 2, 0, 0, 0);
    }
    long pid = call(getpid, 0, 0, 0, 0, 0);
    used = 0; put("<5>T164: CHILD pid="); record("", pid);
    long ret = call(chdir, "/newroot", 0, 0, 0, 0);
    used = 0; put("<5>T164: SWITCH_ROOT_CHDIR rc="); record("", ret);
    if (ret) call(exit_group, 126, 0, 0, 0, 0);
    ret = call(mount, ".", "/", 0, MS_MOVE, 0);
    used = 0; put("<5>T164: SWITCH_ROOT_MOVE rc="); record("", ret);
    if (ret) call(exit_group, 126, 0, 0, 0, 0);
    ret = call(chroot, ".", 0, 0, 0, 0);
    used = 0; put("<5>T164: SWITCH_ROOT_CHROOT rc="); record("", ret);
    if (ret) call(exit_group, 126, 0, 0, 0, 0);
    ret = call(chdir, "/", 0, 0, 0, 0);
    used = 0; put("<5>T164: SWITCH_ROOT_CHDIR2 rc="); record("", ret);
    if (ret) call(exit_group, 126, 0, 0, 0, 0);
    used = 0; put("<5>T164: EXEC "); put(T164_INIT_PATH); record(" argv0=/init", 0);
    ret = call(execve, T164_INIT_PATH, init_argv, init_envp, 0, 0);
    used = 0; put("<5>T164: EXEC_FAIL rc="); record("", ret);
    call(exit_group, 127, 0, 0, 0, 0);
    __builtin_unreachable();
}

static int text_has(const char *s, long n, const char *needle)
{
    long m = 0;
    while (needle[m]) m++;
    if (m == 0 || m > n) return 0;
    for (long i = 0; i + m <= n; i++) {
        long j = 0;
        while (j < m && s[i + j] == needle[j]) j++;
        if (j == m) return 1;
    }
    return 0;
}

static void dump_failure_kmsg(void)
{
    if (!acm_ready) return;
    int fd = (int)call(openat, AT_FDCWD, "/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC, 0, 0);
    if (fd < 0) return;
    for (int i = 0; i < 256; i++) {
        char data[1200];
        long n = call(read, fd, data, sizeof(data), 0, 0);
        if (n <= 0) break;
        long start = 0;
        while (start < n && data[start] != ';') start++;
        if (start >= n) continue;
        start++;
        long len = n - start;
        if (len > 0 && (text_has(data + start, len, "EXT4") || text_has(data + start, len, "ext4") ||
                        text_has(data + start, len, "mmc") || text_has(data + start, len, "t164-userdata") ||
                        text_has(data + start, len, "blockdev") || text_has(data + start, len, "read-only") ||
                        text_has(data + start, len, "Read-only") || text_has(data + start, len, "ROFS")))
            (void)t164_acm_emit(data + start, len);
    }
    close(fd);
}

static int relay_wanted(const char *s, long n)
{
    static const char *const keys[] = {
        "EXT4-fs", "SurfaceFlinger", "surfaceflinger", "Zygote", "zygote",
        "hwcomposer", "redroid", "vncserver", "gralloc", "ANGLE", "angle",
        "vulkan", "pastel", "binder", "servicemanager", "apexd", "apex",
        "keymaster", "keymint", "gatekeeper", "vold", "logd", "lmkd",
        "init:", "linker", "crash_dump", "debuggerd", "tombstone",
        "FATAL", "Fatal", "avc:", "denied", "bootanim", "system_server",
        "SystemServer", "ActivityManager", "PackageManager", "OpenGLRenderer",
        "libEGL", "EGL", "RenderThread", "BufferAllocator", "dmabuf",
        "dma-buf", "ashmem", "memfd", "HIDL", "vintf", "AudioFlinger",
        "audioserver", "mediaserver", "cameraserver", "installd", "netd",
        "Rebooting", "Kernel panic", "segfault", "SIGABRT", "SIGSEGV",
        "unhandled", "adbd", "service_manager", "system/bin", "/vendor/bin",
        0
    };
    if (text_has(s, n, "T164:") || text_has(s, n, "T133:")) return 1;
    if (android_lines >= 192) return 0;
    for (int i = 0; keys[i]; i++) if (text_has(s, n, keys[i])) return 1;
    return 0;
}

static void relay_kmsg(int fd)
{
    if (fd < 0) return;
    for (int i = 0; i < 12; i++) {
        char data[1200];
        long n = call(read, fd, data, sizeof(data), 0, 0);
        if (n <= 0) return;
        long start = 0;
        while (start < n && data[start] != ';') start++;
        if (start >= n) continue;
        start++;
        long len = n - start;
        if (klog_fd >= 0 && klog_written < 16777216UL) {
            unsigned long room = 16777216UL - klog_written;
            long keep = len < (long)room ? len : (long)room;
            long wr = call(write, klog_fd, data + start, keep, 0, 0);
            if (wr > 0) klog_written += (unsigned long)wr;
        }
        if (!acm_ready) continue;
        if (len > 700) len = 700;
        if (len > 0 && relay_wanted(data + start, len)) {
            if (!(text_has(data + start, len, "T164:") || text_has(data + start, len, "T133:")))
                android_lines++;
            (void)t164_acm_emit(data + start, len);
        }
    }
}

__attribute__((noreturn, used)) void _start(void)
{
    if (call(getpid, 0, 0, 0, 0, 0) != 1) {
        call(exit_group, 126, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    long start = now_ms();
    long dev = call(mount, "devtmpfs", "/dev", "devtmpfs", MS_NOSUID | MS_NOEXEC, 0);
    kmsg = (int)call(openat, AT_FDCWD, "/dev/kmsg", O_WRONLY | O_CLOEXEC, 0, 0);
    used = 0; put("<5>T164: LOADER "); record("pid=1 devtmpfs_rc=", dev);
    if (start < 0) stage_value("clock", start);
#ifdef T164_LAB_WATCHDOG
    message("BUILD_VARIANT", " lab_watchdog_ms=", T164_LAB_WATCHDOG_MS);
    long watchdog = call(clone, T164_SIGCHLD, 0, 0, 0, 0);
    if (watchdog == 0) {
        wait_ms(T164_LAB_WATCHDOG_MS);
        for (int tries = 0; tries < 8; tries++) {
            long wr = request_recovery();
            if (wr == 0) break;
            wait_ms(1000);
        }
        call(exit_group, 0, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    if (watchdog > 0) {
        watchdog_pid = watchdog;
        message("SOFT_WATCHDOG_FORK", " pid=", watchdog);
        message("SOFT_WATCHDOG_BUDGET", " ms=", T164_LAB_WATCHDOG_MS);
    } else {
        message("SOFT_WATCHDOG_FORK_FAILED", " rc=", watchdog);
    }
#else
    message("BUILD_VARIANT", " production_watchdog_ms=", 0);
    message("SOFT_WATCHDOG_DISABLED", " build=production", 0);
#endif
    struct new_utsname u;
    long ur = call(uname, &u, 0, 0, 0, 0);
    used = 0; put("<5>T164: UNAME rc="); number(ur);
    if (!ur) { put(" release="); put(u.release); put(" version="); put(u.version); put(" machine="); put(u.machine); }
    flush_line();

    long ret = ensure_directory("/sys");
    if (ret) stage_value("mkdir-sys", ret);
    ret = mount_or_log("sysfs", "sysfs", "/sys", "sysfs", MS_NOSUID | MS_NODEV | MS_NOEXEC);
    if (ret) stage_value("mount-sys", ret);
    for (int i = 0; i < 100 && !directory_nonempty("/sys/class/udc"); i++) wait_ms(20);
    int arc = t164_acm_begin(start);
    acm_begin_rc = arc;
    if (arc == 0) {
        acm_ready = 1;
        t164_acm_self_arm(now_ms());
    }
    message("ACM_BEGIN", " rc=", arc);

    ret = ensure_directory("/proc");
    if (ret) stage_value("mkdir-proc", ret);
    ret = mount_or_log("proc", "proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC);
    if (ret) stage_value("mount-proc", ret);

#ifndef T164_QEMU_FIXTURE
    int found = 0;
    for (int i = 0; i < 400; i++) {
        if (read_contains(T164_UEVENT, "DEVTYPE=partition\n") &&
            read_contains(T164_UEVENT, "PARTNAME=userdata\n") &&
            read_contains(T164_UEVENT, "PARTN=41\n")) { found = 1; break; }
        wait_ms(25);
    }
    message("USERDATA_ID", " match=", found);
    if (!found) stage_value("userdata-identity", -ENODEV);
#endif
    T164_QEMU_TRACE("USERDATA_PROBE_BEGIN");
#ifdef T164_QEMU_FIXTURE
    int block = open_read(T164_USERDATA);
    T164_QEMU_TRACE("USERDATA_PROBE_OPENED");
    if (block >= 0) { close(block); T164_QEMU_TRACE("USERDATA_PROBE_CLOSED"); }
    message("USERDATA_OPEN", " fd=", block);
    if (block < 0) { message("USERDATA_OPEN_RC", " rc=", block); stage_value("userdata-open", block); }
#else
    long node = make_block_node(T164_USERDATA);
    used = 0; put("<5>T164: USERDATA_NODE path="); put(T164_USERDATA); record(" mknod_rc=", node);
    if (node) stage_value("userdata-node", node);
    struct statx bst;
    long sr = call(statx, AT_FDCWD, T164_USERDATA, 0, STATX_TYPE | STATX_MODE, &bst);
    used = 0; put("<5>T164: USERDATA_STAT rc="); number(sr);
    if (!sr) {
        put(" type="); number(bst.stx_mode & 0170000);
        put(" mode="); number(bst.stx_mode & 07777);
        put(" major="); number(bst.stx_rdev_major);
        put(" minor="); number(bst.stx_rdev_minor);
    }
    flush_line();
    if (sr || (bst.stx_mode & 0170000) != S_IFBLK) stage_value("userdata-stat", sr ? sr : -ENODEV);
#endif
    T164_QEMU_TRACE("USERDATA_PROBE_CLOSED");

    int rofd = open_read("/sys/class/block/mmcblk0p41/ro");
    char rotext[8] = "?";
    long ron = -1;
    if (rofd >= 0) {
        ron = call(read, rofd, rotext, sizeof(rotext), 0, 0);
        close(rofd);
    }
    used = 0; put("<5>T164: BLOCK_RO rc="); number(ron);
    if (ron > 0) { put(" value="); for (long ri = 0; ri < ron && ri < 6; ri++) if (rotext[ri] != '\n') line[used++] = rotext[ri]; }
    flush_line();

    int rwfd = (int)call(openat, AT_FDCWD, T164_USERDATA, O_RDONLY | O_CLOEXEC, 0, 0);
    int zero = 0;
    long blkret = rwfd >= 0 ? call(ioctl, rwfd, 0x125d, &zero, 0, 0) : rwfd;
    if (rwfd >= 0) close(rwfd);
    message("BLKROSET", " rc=", blkret);
    rofd = open_read("/sys/class/block/mmcblk0p41/ro");
    char roafter[8] = "?";
    long ron2 = -1;
    if (rofd >= 0) {
        ron2 = call(read, rofd, roafter, sizeof(roafter), 0, 0);
        close(rofd);
    }
    used = 0; put("<5>T164: BLOCK_RO_AFTER rc="); number(ron2);
    if (ron2 > 0) { put(" value="); for (long ri = 0; ri < ron2 && ri < 6; ri++) if (roafter[ri] != '\n') line[used++] = roafter[ri]; }
    flush_line();
    if (blkret) stage_value("block-setrw", blkret);
    int fro = (int)call(openat, AT_FDCWD, "/sys/class/block/mmcblk0/force_ro", O_WRONLY | O_CLOEXEC, 0, 0);
    long fwrote = fro >= 0 ? call(write, fro, "0\n", 2, 0, 0) : fro;
    if (fro >= 0) close(fro);
    message("FORCE_RO_WRITE", " rc=", fwrote);
    rofd = open_read("/sys/class/block/mmcblk0/ro");
    char rowhole[8] = "?";
    long rwholen = -1;
    if (rofd >= 0) {
        rwholen = call(read, rofd, rowhole, sizeof(rowhole), 0, 0);
        close(rofd);
    }
    used = 0; put("<5>T164: WHOLE_RO rc="); number(rwholen);
    if (rwholen > 0) { put(" value="); for (long ri = 0; ri < rwholen && ri < 6; ri++) if (rowhole[ri] != '\n') line[used++] = rowhole[ri]; }
    flush_line();

    ret = ensure_directory("/newroot");
    if (ret) stage_value("mkdir-newroot", ret);
    ret = mount_or_log("ext4", T164_USERDATA, "/newroot", "ext4", 0);
    if (ret) {
        message("EXT4_DIRECT_FAIL", " rc=", ret);
        ret = setup_ram_userdata(start);
        if (ret) stage_value("ram-userdata", ret);
        ret = mount_or_log("ext4-ram", T164_LOOP_NODE, "/newroot", "ext4", 0);
        if (ret) stage_value("mount-ext4-ram", ret);
    }
    neutralize_uinputd_rc();
    klog_fd = (int)call(openat, AT_FDCWD, "/newroot/t164-kmsg.log", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644, 0);
    message("KMSG_FILE", " fd=", klog_fd);
    timer_armed = 0;
    message("ANDROID_TIMER_SKIPPED", " soft_watchdog_ms=", T164_SOFT_WATCHDOG_REPORT_MS);

    ret = ensure_directory("/newroot/dev");
    if (ret) stage_value("mkdir-new-dev", ret);
    ret = mount_or_log("new-dev", "devtmpfs", "/newroot/dev", "devtmpfs", MS_NOSUID | MS_NOEXEC);
    if (ret) stage_value("mount-new-dev", ret);
    ret = ensure_directory("/newroot/proc");
    if (ret) stage_value("mkdir-new-proc", ret);
    ret = mount_or_log("new-proc", "proc", "/newroot/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC);
    if (ret) stage_value("mount-new-proc", ret);
    ret = ensure_directory("/newroot/sys");
    if (ret) stage_value("mkdir-new-sys", ret);
    ret = mount_or_log("new-sys", "sysfs", "/newroot/sys", "sysfs", MS_NOSUID | MS_NODEV | MS_NOEXEC);
    if (ret) stage_value("mount-new-sys", ret);

    int elf = open_read(T164_INIT_PATH);
    if (elf < 0) elf = open_read("/newroot" T164_INIT_PATH);
    char magic[4];
    long got = elf >= 0 ? call(read, elf, magic, 4, 0, 0) : elf;
    if (elf >= 0) close(elf);
    int ok = got == 4 && magic[0] == 0x7f && magic[1] == 'E' && magic[2] == 'L' && magic[3] == 'F';
    message("ROOTFS_INIT_ELF", " ok=", ok);
    if (!ok) stage_value("rootfs-init", got < 0 ? got : -ENOEXEC);

    unsigned long top = (unsigned long)(child_stack + sizeof(child_stack));
    top &= ~15UL;
    long pid = t164_raw_clone_ns(init_child, (void *)top, T164_SIGCHLD | T164_CLONE_NEWNS | T164_CLONE_NEWPID);
    message("INIT_CLONE", " pid=", pid);
    if (pid == 0) { init_child(); __builtin_unreachable(); }
    if (pid < 0) stage_value("clone-init", pid);

    int logfd = (int)call(openat, AT_FDCWD, "/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC, 0, 0);
    if (logfd >= 0) (void)call(lseek, logfd, 0, T164_SEEK_END, 0, 0);
    message("SUPERVISING", " kmsg_read_fd=", logfd);
    int status = 0;
    for (;;) {
        long wr = call(wait4, pid, &status, T164_WNOHANG, 0, 0);
        if (wr == pid) {
            used = 0; put("<5>T164: INIT_EXIT status="); number(status);
            put(" code="); number((status >> 8) & 255);
            put(" signal="); record("", status & 127);
            note("RECOVERY_REBOOT reason=android_init_exit");
            recover_or_halt("recovery-reboot");
        }
        if (wr < 0 && wr != -EINTR) {
            stage_value("wait4", wr);
        }
        long stamp = now_ms();
        /* T168 raw VNC bridge: non-blocking, independent of ttyGS0 log emission. */
        t168_vnc_poll(stamp);
        int event = t164_acm_poll(stamp);
        if (event > 0 && (event & T164_EV_STOP)) {
            note("HOST_RECOVERY command=RECOVER");
            int ack = t164_acm_drain_recovery_ack(T164_RECOVERY_ACK_BUDGET_MS);
            used = 0; put("<5>T164: HOST_RECOVERY_ACK rc="); record("", ack);
            recover_or_halt("host-recovery");
        } else if (event == T164_EV_FATAL) {
            int err = t164_acm_link_error();
            used = 0; put("<5>T164: ACM_FATAL begin_rc="); number(acm_begin_rc);
            record(" link_rc=", err);
            halt_value("acm-fatal", err);
        }
        relay_kmsg(logfd);
        wait_ms(5);
    }
}
