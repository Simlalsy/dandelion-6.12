// SPDX-License-Identifier: GPL-2.0
#include <asm/unistd.h>
#include <linux/elf.h>
#include <linux/fcntl.h>
#include <linux/fs.h>
#include <linux/loop.h>
#include <linux/mount.h>
#include <linux/openat2.h>
#include <linux/stat.h>
#include <linux/time_types.h>
#ifdef T61_CANONICAL_ROOT
#include <linux/errno.h>
#endif
#ifdef T61_OUTER_DM_LINEAR
#include <linux/dm-ioctl.h>
#endif

typedef unsigned long size_t;
struct extent { const char *name; __u64 offset, length; };
#include <t57-layout.h>

#define call(n, a, b, c, d, e, f) syscall6(__NR_##n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f))
#define ioctl(fd, op, arg) call(ioctl, fd, op, arg, 0, 0, 0)
#define close(fd) call(close, fd, 0, 0, 0, 0, 0)
#define LOOP "/dev/loop0"
#define ROOT "/probe"

static long syscall6(long nr, long a, long b, long c, long d, long e, long f)
{
    register long x0 asm("x0") = a;
    register long x1 asm("x1") = b;
    register long x2 asm("x2") = c;
    register long x3 asm("x3") = d;
    register long x4 asm("x4") = e;
    register long x5 asm("x5") = f;
    register long x8 asm("x8") = nr;
    asm volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory", "cc");
    return x0;
}

static int kmsg, mounted, init_ok;
static char message[200];
static size_t used;

static void put(const char *s)
{
    while (*s && used < sizeof(message) - 1) message[used++] = *s++;
}

static void number(long value)
{
    if (value < 0) { put("-"); value = -value; }
    if (value >= 10) number(value / 10);
    if (used < sizeof(message) - 1) message[used++] = '0' + value % 10;
}

static void send(void)
{
    message[used++] = '\n';
    call(write, kmsg, message, used, 0, 0, 0);
    used = 0;
}

static void log_value(const char *label, long value)
{
    put("<5>T57: "); put(label); number(value); send();
}

static int reject(const char *reason, long code)
{
    put("<5>T57: REJECT "); put(reason); put(" ret="); number(code); send();
    return 0;
}

static void delay(long sec, long nsec)
{
    struct __kernel_timespec ts = {sec, nsec};
    call(nanosleep, &ts, 0, 0, 0, 0, 0);
}

static int open_ro(const char *path)
{
    return call(openat, AT_FDCWD, path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC, 0, 0, 0);
}

static int equal(const unsigned char *a, const unsigned char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static int sysfs_token(const char *path, const char *token, size_t length, int separator)
{
    unsigned char buf[1024];
    int fd = open_ro(path);
    if (fd < 0) return 0;
    long n = call(read, fd, buf, sizeof(buf), 0, 0, 0);
    close(fd);
    for (long i = 0; i + (long)length < n; i++) {
        if ((!i || buf[i-1] == separator) && buf[i+length] == separator &&
            equal(buf+i, (const unsigned char *)token, length)) return 1;
    }
    return 0;
}

static int open_super(void)
{
    const char *compat = "/sys/firmware/devicetree/base/compatible";
    const char *uevent, *node;
    if (sysfs_token(compat, "xiaomi,dandelion", sizeof("xiaomi,dandelion") - 1, 0)) {
        uevent = "/sys/class/block/mmcblk0p38/uevent";
        node = "/dev/mmcblk0p38";
    } else if (sysfs_token(compat, "linux,dummy-virt", sizeof("linux,dummy-virt") - 1, 0)) {
        uevent = "/sys/class/block/vda1/uevent";
        node = "/dev/vda1";
    } else {
        return -1;
    }
    for (int i = 0; i < 20; i++) {
        if (sysfs_token(uevent, "PARTNAME=super", sizeof("PARTNAME=super") - 1, '\n')) {
            int fd = open_ro(node);
            if (fd >= 0) return fd;
        }
        delay(0, 250000000);
    }
    return -1;
}

static int matches(int fd, long offset, const unsigned char *expected, size_t size)
{
    unsigned char data[sizeof(metadata)];
    return call(pread64, fd, data, size, offset, 0, 0) == (long)size && equal(data, expected, size);
}

static unsigned int le32(const unsigned char *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24;
}

static int clean_ext4(int fd, const struct extent *part)
{
    unsigned char sb[1024];
    if (call(pread64, fd, sb, sizeof(sb), part->offset + 1024, 0, 0) != sizeof(sb)) return 0;
    __u64 blocks = le32(sb+4) | ((__u64)le32(sb+0x150) << 32);
    /* EXT4_VALID_FS, no journal recovery or outstanding orphan cleanup. */
    return le32(sb+56) == 0x0001ef53 && le32(sb+24) == 2 && blocks && blocks <= part->length / 4096 &&
           !(le32(sb+96) & 4) && !(le32(sb+100) & 0x10000) && !le32(sb+232);
}

static int read_marker(int root, const char *path, void *buffer, size_t count)
{
    const struct open_how how = {
        .flags = O_RDONLY | O_CLOEXEC | O_NONBLOCK,
        .resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_XDEV,
    };
    int fd = call(openat2, root, path, &how, sizeof(how), 0, 0);
    if (fd < 0) return 0;
    struct statx st;
    int ok = !call(statx, fd, "", AT_EMPTY_PATH, STATX_TYPE, &st, 0) &&
             (st.stx_mode & S_IFMT) == S_IFREG &&
             call(read, fd, buffer, count, 0, 0, 0) == (long)count;
    close(fd);
    return ok;
}

#ifdef T60_LIVE_ANDROID_AUDIT
static __u64 le64(const unsigned char *p)
{
    return (__u64)le32(p) | ((__u64)le32(p + 4) << 32);
}

static int open_regular(int root, const char *path, __u64 *size)
{
    const struct open_how how = {
        .flags = O_RDONLY | O_CLOEXEC | O_NONBLOCK,
        .resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_XDEV,
    };
    int fd = call(openat2, root, path, &how, sizeof(how), 0, 0);
    if (fd < 0) return fd;
    struct statx st;
    if (call(statx, fd, "", AT_EMPTY_PATH, STATX_TYPE | STATX_SIZE, &st, 0) ||
        (st.stx_mode & S_IFMT) != S_IFREG) {
        close(fd);
        return -1;
    }
    if (size) *size = st.stx_size;
    return fd;
}

static int readable_regular(int root, const char *path)
{
    int fd = open_regular(root, path, 0);
    if (fd < 0) return 0;
    close(fd);
    return 1;
}

static int contains(const unsigned char *data, long size, const char *needle)
{
    long length = 0;
    while (needle[length]) length++;
    for (long i = 0; i + length <= size; i++) {
        if (equal(data + i, (const unsigned char *)needle, length)) return 1;
    }
    return 0;
}

static long property_uint(const unsigned char *data, long size, const char *key)
{
    long length = 0;
    while (key[length]) length++;
    for (long i = 0; i + length < size; i++) {
        if (i && data[i - 1] != '\n') continue;
        if (!equal(data + i, (const unsigned char *)key, length) || data[i + length] != '=') continue;
        long value = 0, digits = 0;
        for (long j = i + length + 1; j < size && data[j] != '\n' && data[j] != '\r'; j++) {
            if (data[j] < '0' || data[j] > '9') return -1;
            value = value * 10 + data[j] - '0';
            digits++;
        }
        return digits ? value : -1;
    }
    return -1;
}

static void audit_system(int root)
{
    __u64 bytes = 0;
    int fd = open_regular(root, "system/bin/init", &bytes);
    if (fd < 0) {
        put("<5>T57: AUDIT sysinit_read=0"); send();
        return;
    }
    static unsigned char elf[4096], dynamic[2048];
    long got = call(pread64, fd, elf, sizeof(elf), 0, 0, 0);
    if (got < 64 || !equal(elf, (const unsigned char *)"\177ELF\2\1\1", 7)) {
        close(fd);
        log_value("AUDIT sysinit_read=0 bytes=", (long)bytes);
        return;
    }
    unsigned long type = le32(elf + 16) & 0xffff;
    unsigned long machine = le32(elf + 18) & 0xffff;
    unsigned long phentsize = le32(elf + 54) & 0xffff;
    unsigned long phnum = le32(elf + 56) & 0xffff;
    __u64 phoff = le64(elf + 32), dyn_offset = 0, dyn_size = 0;
    long load = 0, interp_bytes = 0, dynamic_count = 0, tls = 0, phdr_ok = 1;
    int interp_kind = 0;
    for (unsigned long i = 0; i < phnum; i++) {
        __u64 offset = phoff + (__u64)i * phentsize;
        if (phentsize != 56 || offset > (__u64)got || offset + 56 > (__u64)got) {
            phdr_ok = 0;
            break;
        }
        const unsigned char *ph = elf + offset;
        unsigned long kind = le32(ph);
        if (kind == 1) load++;
        else if (kind == 2) { dynamic_count = 1; dyn_offset = le64(ph + 8); dyn_size = le64(ph + 32); }
        else if (kind == 7) tls++;
        else if (kind == 3) {
            __u64 offset_interp = le64(ph + 8);
            interp_bytes = (long)le64(ph + 32);
            if (interp_bytes > 0 && interp_bytes <= 128 &&
                offset_interp + (__u64)interp_bytes <= (__u64)got) {
                const unsigned char *path = elf + offset_interp;
                if (contains(path, interp_bytes, "bootstrap/link")) interp_kind = 1;
                else if (contains(path, interp_bytes, "/apex/")) interp_kind = 2;
                else if (contains(path, interp_bytes, "/system/bin/link")) interp_kind = 3;
                else interp_kind = 4;
            }
        }
    }
    put("<5>T57: AUDIT sysinit bytes="); number((long)bytes);
    put(" type="); number((long)type);
    put(" machine="); number((long)machine);
    put(" phnum="); number((long)phnum);
    put(" load="); number(load);
    put(" interp_kind="); number(interp_kind);
    put(" interp_bytes="); number(interp_bytes);
    put(" dyn="); number(dynamic_count);
    put(" tls="); number(tls);
    put(" phdr_ok="); number(phdr_ok); send();

    if (dynamic_count && dyn_size >= 16) {
        long want = dyn_size < sizeof(dynamic) ? (long)dyn_size : (long)sizeof(dynamic);
        long table = call(pread64, fd, dynamic, want, dyn_offset, 0, 0);
        long entries = 0, needed = 0, runpath = 0, complete = 0;
        for (long offset = 0; offset >= 0 && offset + 16 <= table; offset += 16) {
            __u64 tag = le64(dynamic + offset);
            if (!tag) { complete = 1; break; }
            entries++;
            if (tag == 1) needed++;
            else if (tag == 15 || tag == 29) runpath = 1;
        }
        put("<5>T57: AUDIT sysinit_dyn entries="); number(entries);
        put(" needed="); number(needed);
        put(" runpath="); number(runpath);
        put(" complete="); number(complete); send();
    }
    close(fd);

    __u64 prop_bytes = 0;
    fd = open_regular(root, "system/build.prop", &prop_bytes);
    long sdk = -1, release = -1;
    if (fd >= 0) {
        got = call(pread64, fd, dynamic, sizeof(dynamic), 0, 0, 0);
        if (got > 0) {
            sdk = property_uint(dynamic, got, "ro.build.version.sdk");
            release = property_uint(dynamic, got, "ro.build.version.release");
        }
        close(fd);
    }
    put("<5>T57: AUDIT sysinit_props bytes="); number((long)prop_bytes);
    put(" sdk="); number(sdk);
    put(" release="); number(release); send();

    put("<5>T57: AUDIT sysinit_policy cil="); number(readable_regular(root, "system/etc/selinux/plat_sepolicy.cil"));
    put(" file_ctx="); number(readable_regular(root, "system/etc/selinux/plat_file_contexts"));
    put(" property_ctx="); number(readable_regular(root, "system/etc/selinux/plat_property_contexts"));
    put(" service_ctx="); number(readable_regular(root, "system/etc/selinux/plat_service_contexts")); send();

    put("<5>T57: AUDIT sysinit_entry bootstrap_linker="); number(readable_regular(root, "system/bin/bootstrap/linker"));
    put(" linker64="); number(readable_regular(root, "system/bin/linker64"));
    put(" libc="); number(readable_regular(root, "system/lib64/libc.so"));
    put(" libbase="); number(readable_regular(root, "system/lib64/libbase.so")); send();

    put("<5>T57: AUDIT sysinit_libs libselinux="); number(readable_regular(root, "system/lib64/libselinux.so"));
    put(" libfs_mgr="); number(readable_regular(root, "system/lib64/libfs_mgr.so"));
    put(" libcxx="); number(readable_regular(root, "system/lib64/libc++.so")); send();
}

static void audit_vendor(int root)
{
    put("<5>T57: AUDIT vendor_policy cil="); number(readable_regular(root, "etc/selinux/vendor_sepolicy.cil"));
    put(" file_ctx="); number(readable_regular(root, "etc/selinux/vendor_file_contexts"));
    put(" property_ctx="); number(readable_regular(root, "etc/selinux/vendor_property_contexts")); send();
    put("<5>T57: AUDIT vendor_entry init_hw="); number(readable_regular(root, "etc/init/hw/init.mt6765.rc"));
    put(" build_prop="); number(readable_regular(root, "build.prop")); send();
}
#endif

static void inspect_root(const struct extent *part)
{
    int root = open_ro(ROOT);
    if (root < 0) { reject("root", root); return; }
    unsigned char byte;
    int system = part == &partitions[0];
    if (system) {
        Elf64_Ehdr elf;
        init_ok = read_marker(root, "system/bin/init", &elf, sizeof(elf)) &&
                  equal(elf.e_ident, (const unsigned char *)"\177ELF\2\1\1", 7) &&
                  elf.e_machine == EM_AARCH64 && (elf.e_type == ET_DYN || elf.e_type == ET_EXEC);
        log_value("INIT elf64=", init_ok);
        log_value("INIT rc=", read_marker(root, "system/etc/init/hw/init.rc", &byte, 1));
    }
    put("<5>T57: FILE "); put(part->name); put(" build.prop=");
    number(read_marker(root, system ? "system/build.prop" : "build.prop", &byte, 1)); send();
#ifdef T60_LIVE_ANDROID_AUDIT
    if (system) audit_system(root);
    else if (part == &partitions[1]) audit_vendor(root);
#endif
    close(root);
}

static int probe_extent(int super, const struct extent *part)
{
    static struct loop_config config;
    config.fd = super;
    config.info.lo_offset = part->offset;
    config.info.lo_sizelimit = part->length;
    config.info.lo_flags = LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR;
    int loop = open_ro(LOOP);
    if (loop < 0) return reject("loop-open", loop);
    long ret = ioctl(loop, LOOP_CONFIGURE, &config);
    if (ret) { close(loop); return reject("loop-configure", ret); }
    int ro = 0;
    __u64 bytes = 0;
    struct loop_info64 status;
    if (ioctl(loop, BLKROGET, &ro) || ro != 1 || ioctl(loop, BLKGETSIZE64, &bytes) ||
        bytes != part->length || ioctl(loop, LOOP_GET_STATUS64, &status) ||
        status.lo_offset != part->offset || status.lo_sizelimit != part->length ||
        (status.lo_flags & config.info.lo_flags) != config.info.lo_flags) {
        close(loop);
        return reject("loop-verify", -1);
    }
    long flags = MS_RDONLY | MS_NODEV | MS_NOEXEC | MS_NOSUID | MS_NOSYMFOLLOW | MS_NOATIME;
    ret = call(mount, LOOP, ROOT, "ext4", flags, "noload", 0);
    if (ret) { close(loop); return reject("mount", ret); }
    mounted++;
    put("<5>T57: MOUNT "); put(part->name); put(" ro=1 bytes="); number(bytes); send();
    inspect_root(part);
    ret = call(umount2, ROOT, 0, 0, 0, 0, 0);
    put("<5>T57: UMOUNT "); put(part->name); put(" ret="); number(ret); send();
    close(loop);
    return !ret;
}

static int probe(int fd)
{
    __u64 capacity = 0;
    if (ioctl(fd, BLKGETSIZE64, &capacity) || capacity != SUPER_BYTES)
        return reject("device", -1);
    if (!matches(fd, 4096, geometry, sizeof(geometry)) || !matches(fd, 8192, geometry, sizeof(geometry)) ||
        !matches(fd, LP_PRIMARY, metadata, sizeof(metadata)) || !matches(fd, LP_BACKUP, metadata, sizeof(metadata)))
        return reject("metadata", -1);
    const size_t count = sizeof(partitions) / sizeof(partitions[0]);
    for (size_t i = 0; i < count; i++) {
        if (!clean_ext4(fd, &partitions[i])) return reject("ext4", i);
    }
    log_value("LAYOUT confirmed=", count);
    for (size_t i = 0; i < count; i++) if (!probe_extent(fd, &partitions[i])) return 0;
    return 1;
}

#ifdef T59_ANDROID_FOUNDATIONS
static int node_exists(const char *path)
{
    struct statx st;
    return !call(statx, AT_FDCWD, path, 0, STATX_TYPE, &st, 0);
}

static void probe_foundations(void)
{
    long ret = call(mkdirat, AT_FDCWD, "/binderfs", 0700, 0, 0, 0);
    if (!ret) ret = call(mount, "binder", "/binderfs", "binder", MS_NOSUID | MS_NODEV | MS_NOEXEC, 0, 0);
    if (ret) {
        put("<5>T57: FOUNDATION binderfs=0 ret="); number(ret); send();
    } else {
        put("<5>T57: FOUNDATION binderfs=1 control="); number(node_exists("/binderfs/binder-control"));
        put(" binder="); number(node_exists("/binderfs/binder"));
        put(" hwbinder="); number(node_exists("/binderfs/hwbinder"));
        put(" vndbinder="); number(node_exists("/binderfs/vndbinder")); send();
        ret = call(umount2, "/binderfs", 0, 0, 0, 0, 0);
        if (ret) { put("<5>T57: FOUNDATION binderfs_unmount ret="); number(ret); send(); }
    }

    ret = call(mkdirat, AT_FDCWD, "/selinuxfs", 0700, 0, 0, 0);
    if (!ret) ret = call(mount, "selinuxfs", "/selinuxfs", "selinuxfs", 0, 0, 0);
    if (ret) {
        put("<5>T57: FOUNDATION selinuxfs=0 ret="); number(ret); send();
    } else {
        unsigned char value = 0;
        int fd = open_ro("/selinuxfs/enforce");
        long got = fd < 0 ? fd : call(read, fd, &value, 1, 0, 0, 0);
        if (fd >= 0) close(fd);
        put("<5>T57: FOUNDATION selinuxfs=1 enforce=");
        if (got == 1 && (value == '0' || value == '1')) number(value - '0');
        else number(-1);
        send();
        ret = call(umount2, "/selinuxfs", 0, 0, 0, 0, 0);
        if (ret) { put("<5>T57: FOUNDATION selinuxfs_unmount ret="); number(ret); send(); }
    }
    put("<5>T57: FOUNDATION dm_control="); number(node_exists("/dev/mapper/control")); send();
}
#endif

#if defined(T62_REAL_INIT_HANDOFF) && (!defined(T61_CANONICAL_ROOT) || \
    !defined(T61_INIT_CHILD_PROBE) || !defined(T61_EXEC_DIAGNOSTICS) || \
    !defined(T61_INIT_SELINUX_SETUP) || !defined(T61_INIT_SELINUXFS) || !defined(T61_INIT_MNT_TMPFS) || \
    !defined(T61_INIT_DEV_DIRS) || !defined(T61_INIT_DEVPTY) || !defined(T61_VENDOR_MNT_DIRS) || \
    !defined(T61_OUTER_DM_LINEAR) || !defined(T61_BYNAME_NODES) || !defined(T61_BYNAME_USERDATA))
#error "PID 1 handoff requires verified DM roots, verified partitions, mount setup and SELinux setup"
#endif

#ifdef T61_CANONICAL_ROOT
#define T61_SIGCHLD 17L
#define T61_CHILD_STACK_SIZE 16384
#define T61_LOCAL_HEADER 0x04034b50UL

#define ROOT_COUNT (sizeof(partitions) / sizeof(partitions[0]))
#ifndef T61_OUTER_DM_LINEAR
static const char *const t61_paths[] = {
    "/dev/loop0", "/dev/loop1", "/dev/loop2", "/dev/loop3", "/dev/loop4",
};
#endif
static const char *const t61_targets[] = {
    "/newroot", "/newroot/vendor", "/newroot/product", "/newroot/system_ext", "/newroot/odm",
};
_Static_assert(ROOT_COUNT == sizeof(t61_targets) / sizeof(*t61_targets), "layout/target mismatch");
static int t61_root_fds[] = {-1, -1, -1, -1, -1};
static int t61_root_mounted[] = {0, 0, 0, 0, 0};
static int t61_mounts;
static int t61_apex_tmpfs, t61_apex_mounted;
static int t61_apex_loop = -1, t61_apex_backing = -1;
static unsigned char t61_child_stack[T61_CHILD_STACK_SIZE] __attribute__((aligned(16)));
static char *const t61_argv[] = {(char *)"toybox", (char *)"true", 0};
static char *const t61_envp[] = {
    (char *)"PATH=/system/bin:/system/bin/bootstrap",
    (char *)"LD_LIBRARY_PATH=/apex/com.android.runtime/lib64/bionic:/system/lib64",
    0,
};
#ifdef T61_INIT_CHILD_PROBE
#define T61_CLONE_NEWNS 0x00020000L
#define T61_CLONE_NEWPID 0x20000000L
#define T61_SIGKILL 9L
#define T61_WNOHANG 1
#define T61_MNT_DETACH 2
#if defined(T61_INIT_SELINUX_SETUP) && defined(T61_DIAG_WINDOW_23S)
#define T61_INIT_WAIT_ROUNDS 230
#elif defined(T61_INIT_SELINUX_SETUP)
#define T61_INIT_WAIT_ROUNDS 150
#else
#define T61_INIT_WAIT_ROUNDS 100
#endif
static int t61_init_newpid_flag;
#ifdef T61_INIT_SELINUX_SETUP
static char *const t61_init_argv[] = {(char *)"init", (char *)"selinux_setup", 0};
#else
static char *const t61_init_argv[] = {(char *)"init", (char *)"second_stage", 0};
#endif
static char *const t61_init_envp[] = {
    (char *)"ANDROID_ROOT=/system",
    (char *)"ANDROID_DATA=/data",
    (char *)"PATH=/system/bin:/system/bin/bootstrap",
    (char *)"LD_LIBRARY_PATH=/apex/com.android.runtime/lib64/bionic:/system/lib64",
    0,
};
#endif

static void t61_log_mount(int ok, const struct extent *part, const char *device,
                          int mounts, const char *stage, long err, __u64 bytes)
{
    put("<5>T57: STAGE t61_mount name=");
    put(part->name);
#ifdef T61_OUTER_DM_LINEAR
    put(" dm=");
#else
    put(" loop=");
#endif
    put(device + 5);
    put(" ok=");
    number(ok);
    put(" err=");
    number(err);
    put(" mounts=");
    number(mounts);
    if (ok) {
        put(" bytes=");
        number((long)bytes);
    } else {
        put(" stage=");
        put(stage);
    }
    send();
}

static void t61_log_apex_fail(const char *stage, long err)
{
    put("<5>T57: STAGE t61_apex mounted=0 stage=");
    put(stage);
    put(" err=");
    number(err);
    put(" mounts=");
    number(t61_mounts);
    send();
}

static long t61_configure_loop(int backing, int loop, __u64 offset, __u64 bytes)
{
    static struct loop_config config;
    config.fd = backing;
    config.block_size = 0;
    config.info.lo_offset = offset;
    config.info.lo_sizelimit = bytes;
    config.info.lo_flags = LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR;
    return ioctl(loop, LOOP_CONFIGURE, &config);
}

static long t61_verify_loop(int loop, __u64 offset, __u64 bytes)
{
    int ro = -1;
    __u64 size = 0;
    struct loop_info64 status;
    long ret = ioctl(loop, BLKROGET, &ro);
    if (ret) return ret;
    if (ro != 1) return -EIO;
    ret = ioctl(loop, BLKGETSIZE64, &size);
    if (ret) return ret;
    if (size != bytes) return -EIO;
    ret = ioctl(loop, LOOP_GET_STATUS64, &status);
    if (ret) return ret;
    if (status.lo_offset != offset || status.lo_sizelimit != bytes ||
        (status.lo_flags & (LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR)) !=
            (LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR)) return -EIO;
    return 0;
}

#ifdef T61_OUTER_DM_LINEAR
struct dm_linear_table {
    struct dm_ioctl io;
    struct dm_target_spec spec;
    char params[64];
};
_Static_assert(sizeof(struct dm_ioctl) == 312 && sizeof(struct dm_target_spec) == 40, "DM ioctl ABI");
static __u64 dm_devices[ROOT_COUNT];
static char t61_paths[ROOT_COUNT][24];

static char *dm_decimal(char *p, __u64 n)
{
    if (n >= 10) p = dm_decimal(p, n / 10);
    *p++ = '0' + n % 10;
    return p;
}

static void dm_header(void *buffer, size_t bytes, __u64 dev)
{
    unsigned char *p = buffer;
    struct dm_ioctl *io = buffer;
    for (size_t i = 0; i < bytes; i++) p[i] = 0;
    io->version[0] = DM_VERSION_MAJOR;
    io->data_size = bytes;
    io->data_start = sizeof(*io);
    io->dev = dev;
}

static long dm_command(int fd, long cmd, struct dm_ioctl *io, const char *step, size_t index)
{
    long ret = ioctl(fd, cmd, io);
    put("<5>T72: DM op="); put(step); put(" name="); put(partitions[index].name);
    put(" ret="); number(ret); send();
    return ret;
}

static int dm_control(void)
{
    int fd = call(openat, AT_FDCWD, "/dev/mapper/control", O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0, 0, 0);
    if (fd == -ENOENT)
        fd = call(openat, AT_FDCWD, "/dev/device-mapper", O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0, 0, 0);
    return fd;
}

static void dm_release(void)
{
    int fd = dm_control();
    if (fd < 0) { log_value("DM cleanup control=", fd); return; }
    for (int i = ROOT_COUNT - 1; i >= 0; i--) {
        if (!dm_devices[i]) continue;
        struct dm_ioctl io;
        dm_header(&io, sizeof(io), dm_devices[i]);
        if (!dm_command(fd, DM_DEV_REMOVE, &io, "remove", i)) dm_devices[i] = 0;
    }
    close(fd);
}

static int dm_verify_node(size_t index, int fd)
{
    struct statx st;
    __u64 bytes = 0;
    int ro = 0;
    __u64 dev = dm_devices[index];
    return !call(statx, fd, "", AT_EMPTY_PATH, STATX_TYPE, &st, 0) &&
           (st.stx_mode & S_IFMT) == S_IFBLK && st.stx_rdev_major == ((dev >> 8) & 0xfff) &&
           st.stx_rdev_minor == ((dev & 255) | ((dev >> 12) & 0xfff00)) &&
           !ioctl(fd, BLKROGET, &ro) && ro == 1 && !ioctl(fd, BLKGETSIZE64, &bytes) &&
           bytes == partitions[index].length;
}

static int dm_setup(int super)
{
    struct statx st;
    if (call(statx, super, "", AT_EMPTY_PATH, STATX_TYPE, &st, 0) ||
        (st.stx_mode & S_IFMT) != S_IFBLK || !st.stx_rdev_major) return reject("dm-source", -1);
    int fd = dm_control();
    if (fd < 0) return reject("dm-control", fd);
    put("<5>T72: DM_SOURCE source=verified_fd"); send();
    int created = 0, loaded = 0, resumed = 0, verified = 0;
    static const char linear[] = "linear";
    for (size_t i = 0; i < ROOT_COUNT; i++) {
        const struct extent *part = &partitions[i];
        struct dm_ioctl io;
        dm_header(&io, sizeof(io), 0);
        for (size_t n = 0; part->name[n]; n++) io.name[n] = part->name[n];
        if (dm_command(fd, DM_DEV_CREATE, &io, "create", i) || !io.dev) break;
        __u64 dev = dm_devices[i] = io.dev;
        created++;
        struct dm_linear_table table;
        dm_header(&table, sizeof(table), dev);
        table.io.flags = DM_READONLY_FLAG;
        table.io.target_count = 1;
        table.spec.length = part->length / 512;
        for (size_t j = 0; j < sizeof(linear); j++) table.spec.target_type[j] = linear[j];
        char params[64];
        char *end = dm_decimal(params, st.stx_rdev_major);
        *end++ = ':';
        end = dm_decimal(end, st.stx_rdev_minor);
        *end++ = ' ';
        end = dm_decimal(end, part->offset / 512);
        *end++ = 0;
        size_t len = end - params;
        for (size_t j = 0; j < len; j++) table.params[j] = params[j];
        if (dm_command(fd, DM_TABLE_LOAD, &table.io, "load", i)) break;
        loaded++;
        dm_header(&io, sizeof(io), dev);
        if (dm_command(fd, DM_DEV_SUSPEND, &io, "resume", i)) break;
        resumed++;
        dm_header(&table, sizeof(table), dev);
        table.io.flags = DM_STATUS_TABLE_FLAG;
        if (dm_command(fd, DM_TABLE_STATUS, &table.io, "table", i)) break;
        const __u32 required = DM_READONLY_FLAG | DM_ACTIVE_PRESENT_FLAG;
        const __u32 rejected = DM_SUSPEND_FLAG | DM_INTERNAL_SUSPEND_FLAG |
                               DM_INACTIVE_PRESENT_FLAG | DM_BUFFER_FULL_FLAG;
        if (table.io.dev != dev || (table.io.flags & (required | rejected)) != required ||
            table.io.target_count != 1 || table.io.data_start != sizeof(io) ||
            table.io.data_size < sizeof(io) + sizeof(table.spec) + len ||
            table.spec.sector_start || table.spec.length != part->length / 512 ||
            !equal((void *)table.spec.target_type, (void *)linear, sizeof(linear)) ||
            !equal((void *)table.params, (void *)params, len)) break;
        char *path = t61_paths[i];
        static const char prefix[] = "/dev/dm-";
        for (size_t j = 0; j < sizeof(prefix) - 1; j++) *path++ = prefix[j];
        *dm_decimal(path, (dev & 255) | ((dev >> 12) & 0xfff00)) = 0;
        verified++;
    }
    close(fd);
    put("<5>T61Y: DM_SUMMARY created="); number(created); put(" loaded="); number(loaded);
    put(" resumed="); number(resumed); put(" active_ro="); number(verified);
    put(" expected="); number(ROOT_COUNT); send();
    return verified == (int)ROOT_COUNT;
}
#endif

static void t61_mount_one(int super, size_t index)
{
#ifdef T61_OUTER_DM_LINEAR
    (void)super;
#endif
    const struct extent *part = &partitions[index];
    const char *device = t61_paths[index];
    const char *target = t61_targets[index];
    int fd = open_ro(device);
    if (fd < 0) {
        t61_log_mount(0, part, device, t61_mounts, "open", fd, 0);
        return;
    }
#ifdef T61_OUTER_DM_LINEAR
    long ret = dm_verify_node(index, fd) ? 0 : -EIO;
#else
    long ret = t61_configure_loop(super, fd, part->offset, part->length);
    if (!ret) ret = t61_verify_loop(fd, part->offset, part->length);
#endif
    if (ret) {
        t61_log_mount(0, part, device, t61_mounts, "verify", ret, 0);
        close(fd);
        return;
    }
    ret = call(mkdirat, AT_FDCWD, target, 0755, 0, 0, 0);
    if (ret && ret != -EEXIST) {
        t61_log_mount(0, part, device, t61_mounts, "mkdir", ret, 0);
        close(fd);
        return;
    }
#ifdef T61_OUTER_DM_LINEAR
    struct statx target_st;
    ret = call(statx, AT_FDCWD, target, AT_SYMLINK_NOFOLLOW, STATX_TYPE, &target_st, 0);
    if (ret || (target_st.stx_mode & S_IFMT) != S_IFDIR) {
        t61_log_mount(0, part, device, t61_mounts, "target", ret ? ret : -ENOTDIR, 0);
        close(fd);
        return;
    }
#endif
#ifdef T61_READONLY_SUID_ROOTS
    long flags = MS_RDONLY | MS_NODEV | MS_NOATIME;
#elif defined(T61_INIT_ALLOW_SUID)
    long flags = MS_RDONLY | MS_NODEV | MS_NOATIME;
    if (index != 0) flags |= MS_NOSUID;
#elif defined(T62_REAL_INIT_HANDOFF)
    long flags = MS_RDONLY | MS_NODEV | MS_NOATIME;
#else
    long flags = MS_RDONLY | MS_NODEV | MS_NOSUID | MS_NOATIME;
#endif
    ret = call(mount, device, target, "ext4", flags, "noload", 0);
    if (ret) {
        t61_log_mount(0, part, device, t61_mounts, "mount", ret, 0);
        close(fd);
        return;
    }
    t61_root_fds[index] = fd;
    t61_root_mounted[index] = 1;
    t61_mounts++;
    t61_log_mount(1, part, device, t61_mounts, "ok", 0, part->length);
}

static void t61_mount_root(int super)
{
    for (size_t i = 0; i < ROOT_COUNT; i++) {
        t61_mount_one(super, i);
#ifdef T61_OUTER_DM_LINEAR
        if (!t61_root_mounted[i]) break;
#endif
    }
}

static int t61_open_regular(int root, const char *path, __u64 *size)
{
    const struct open_how how = {
        .flags = O_RDONLY | O_CLOEXEC | O_NONBLOCK,
        .resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_XDEV,
    };
    int fd = call(openat2, root, path, &how, sizeof(how), 0, 0);
    if (fd < 0) return fd;
    struct statx st;
    long ret = call(statx, fd, "", AT_EMPTY_PATH, STATX_TYPE | STATX_SIZE, &st, 0);
    if (ret || (st.stx_mode & S_IFMT) != S_IFREG) {
        close(fd);
        return ret ? ret : -EINVAL;
    }
    *size = st.stx_size;
    return fd;
}

#ifdef T61_DIAG_STATUS
static unsigned char t61_diag_rcbuf[4096];

static void t61_diag_preview_rc(void)
{
    int root = open_ro("/newroot/vendor");
    if (root < 0) {
        put("<5>T61M: RCERR stage=root_open ret=");
        number(root);
        send();
        return;
    }
    __u64 size = 0;
    int fd = t61_open_regular(root, "etc/init/hw/init.mt6765.rc", &size);
    if (fd < 0) {
        close(root);
        put("<5>T61M: RCERR stage=open ret=");
        number(fd);
        send();
        return;
    }
    long got = 0;
    while (got < (long)sizeof(t61_diag_rcbuf)) {
        long n = call(read, fd, t61_diag_rcbuf + got,
                      (long)sizeof(t61_diag_rcbuf) - got, 0, 0, 0);
        if (n == -EINTR) continue;
        if (n <= 0) break;
        got += n;
    }
    close(fd);
    close(root);
    put("<5>T61M: RCBEGIN size=");
    number((long)size);
    put(" read=");
    number(got);
    send();
    long pos = 0;
    long line = 0;
    while (pos < got) {
        long start = pos;
        while (pos < got && t61_diag_rcbuf[pos] != '\n') pos++;
        long end = pos;
        if (pos < got) pos++;
        if (end > start && t61_diag_rcbuf[end - 1] == '\r') end--;
        line++;
        put("<5>T61M: RC ");
        number(line);
        put(" ");
        for (long j = start; j < end; j++) {
            unsigned char c = t61_diag_rcbuf[j];
            if (c < 0x20 || c > 0x7e) c = '?';
            if (used < sizeof(message) - 1) message[used++] = (char)c;
        }
        send();
    }
    put("<5>T61M: RCEND lines=");
    number(line);
    send();
}
#endif

static int t61_zip_payload(int fd, __u64 file_size, __u64 *payload_offset,
                           __u64 *payload_size, const char **why)
{
    static unsigned char chunk[8192];
    static const unsigned char wanted[] = "apex_payload.img";
    if (file_size < 30) {
        *why = "zip_too_small";
        return -ENOEXEC;
    }
    __u64 pos = 0;
    while (pos < file_size) {
        __u64 left = file_size - pos;
        size_t want = left < sizeof(chunk) ? (size_t)left : sizeof(chunk);
        long got = call(pread64, fd, chunk, want, pos, 0, 0);
        if (got < 0) {
            *why = "zip_read";
            return (int)got;
        }
        if (!got) break;
        for (long i = 0; i + 4 <= got; i++) {
            if (chunk[i] != 'P' || chunk[i + 1] != 'K' || chunk[i + 2] != 3 || chunk[i + 3] != 4)
                continue;
            __u64 header = pos + (__u64)i;
            if (header > file_size - 30) continue;
            unsigned char h[30];
            long n = call(pread64, fd, h, sizeof(h), header, 0, 0);
            if (n < 0) {
                *why = "zip_read";
                return (int)n;
            }
            if (n != (long)sizeof(h) || le32(h) != T61_LOCAL_HEADER) continue;
            unsigned int flags = le32(h + 6) & 0xffff;
            unsigned int method = le32(h + 8) & 0xffff;
            __u64 compressed = le32(h + 18);
            __u64 uncompressed = le32(h + 22);
            unsigned int name_len = le32(h + 26) & 0xffff;
            unsigned int extra_len = le32(h + 28) & 0xffff;
            if (name_len != sizeof(wanted) - 1) continue;
            if (name_len > file_size - header - 30) continue;
            unsigned char name[sizeof(wanted) - 1];
            n = call(pread64, fd, name, name_len, header + 30, 0, 0);
            if (n < 0) {
                *why = "zip_read";
                return (int)n;
            }
            if (n != (long)name_len || !equal(name, wanted, name_len)) continue;
            if (flags & 1) {
                *why = "zip_encrypted";
                return -EOPNOTSUPP;
            }
            if (method != 0) {
                *why = "zip_method";
                return -EOPNOTSUPP;
            }
            __u64 data_len = 30 + (__u64)name_len + extra_len;
            if (data_len > file_size - header) {
                *why = "zip_bounds";
                return -EFBIG;
            }
            __u64 data = header + data_len;
            if (!compressed || compressed != uncompressed) {
                *why = "zip_sizes";
                return -EINVAL;
            }
            if (compressed > file_size - data) {
                *why = "zip_bounds";
                return -EFBIG;
            }
            *payload_offset = data;
            *payload_size = compressed;
            *why = "ok";
            return 0;
        }
        if (got < 4) break;
        pos += (__u64)(got - 3);
    }
    *why = "zip_no_payload";
    return -ENOENT;
}

static long t61_check_payload_ext4(int fd, __u64 offset, __u64 size)
{
    if (size < 2048) return -EINVAL;
    unsigned char sb[1024];
    long got = call(pread64, fd, sb, sizeof(sb), offset + 1024, 0, 0);
    if (got < 0) return got;
    if (got != (long)sizeof(sb)) return -EIO;
    return (le32(sb + 56) & 0xffff) == 0xef53 ? 0 : -ENOEXEC;
}

#ifdef T61_ROOT_DISCOVERY
struct t61_dirent64 {
    __u64 d_ino;
    __s64 d_off;
    unsigned short d_reclen;
    unsigned char d_type;
    char d_name[];
};

static const char *const t61_lib64_wanted[] = {
    "libc.so", "libm.so", "libdl.so", "libbase.so", "libc++.so", "bootstrap",
};
static const char *const t61_link_paths[] = {
    "/system/bin/toybox",
    "/system/bin/linker64",
    "/system/bin/linker",
    "/system/bin/bootstrap/linker64",
    "/system/lib64/libc.so",
    "/system/lib64/libm.so",
    "/system/lib64/libdl.so",
    "/system/lib64/libbase.so",
    "/system/lib64/libc++.so",
    "/system/apex",
    "/system/apex/com.android.runtime.apex",
    "/system/build.prop",
};
static const char *const t61_regular_paths[] = {
    "/system/bin/toybox",
    "/system/system/bin/toybox",
    "/system/bin/init",
    "/system/bin/linker64",
    "/system/bin/linker",
    "/system/bin/bootstrap/linker64",
    "/system/lib64/libc.so",
    "/system/lib64/libm.so",
    "/system/lib64/libdl.so",
    "/system/lib64/libbase.so",
    "/system/lib64/libc++.so",
    "/system/apex/com.android.runtime.apex",
    "/system/build.prop",
};
static __u64 t61_dirbuf[512];
static char t61_apex_fallback[160];

static int t61_named(const char *name, int len, const char *wanted)
{
    int i = 0;
    while (wanted[i]) {
        if (i >= len || name[i] != wanted[i]) return 0;
        i++;
    }
    return i == len;
}

static int t61_lib64_interesting(const char *name, int len)
{
    for (size_t i = 0; i < sizeof(t61_lib64_wanted) / sizeof(t61_lib64_wanted[0]); i++)
        if (t61_named(name, len, t61_lib64_wanted[i])) return 1;
    return 0;
}

static int t61_apex_interesting(const char *name, int len)
{
    static const char prefix[] = "com.android.runtime";
    static const char suffix[] = ".apex";
    int p = sizeof(prefix) - 1, s = sizeof(suffix) - 1;
    if (len < p + s) return 0;
    for (int i = 0; i < p; i++) if (name[i] != prefix[i]) return 0;
    for (int i = 0; i < s; i++) if (name[len - s + i] != suffix[i]) return 0;
    return 1;
}

static int t61_safe_name(const char *name, int len)
{
    if (len <= 0 || len > 127) return 0;
    if (len == 1 && name[0] == '.') return 0;
    if (len == 2 && name[0] == '.' && name[1] == '.') return 0;
    for (int i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x21 || c > 0x7e || c == '/' || c == '=') return 0;
    }
    return 1;
}

static void t61_scan_packages(const char *path, int lib64)
{
    int fd = call(openat, AT_FDCWD, path, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK,
                  0, 0, 0);
    const char *tag = lib64 ? "lib64" : "apex";
    if (fd < 0) {
        put("<5>T57: DISC ");
        put(tag);
        put(" err=");
        number(fd);
        send();
        if (lib64) put("<5>T57: DISC lib64 count=0 shown=0");
        else put("<5>T57: DISC apex match=none total=0 shown=0");
        send();
        return;
    }
    long total = 0, shown = 0, error = 0;
    int matched = 0;
    for (;;) {
        long got = call(getdents64, fd, t61_dirbuf, sizeof(t61_dirbuf), 0, 0, 0);
        if (got < 0) {
            error = got;
            break;
        }
        if (!got) break;
        long off = 0;
        while (off < got) {
            if (got - off < 20) {
                error = -EIO;
                break;
            }
            struct t61_dirent64 *entry = (struct t61_dirent64 *)((unsigned char *)t61_dirbuf + off);
            unsigned int record = entry->d_reclen;
            if (record < 20 || (long)record > got - off) {
                error = -EIO;
                break;
            }
            long available = (long)record - 19, len = 0;
            while (len < available && entry->d_name[len]) len++;
            if (len > 0 && len < available && t61_safe_name(entry->d_name, (int)len)) {
                if (lib64) {
                    if (t61_lib64_interesting(entry->d_name, (int)len)) {
                        total++;
                        if (shown < 32) {
                            put("<5>T57: DISC lib64 name=");
                            put(entry->d_name);
                            send();
                            shown++;
                        }
                    }
                } else {
                    total++;
                    if (shown < 32) {
                        put("<5>T57: DISC apex name=");
                        put(entry->d_name);
                        send();
                        shown++;
                    }
                    if (!matched && t61_apex_interesting(entry->d_name, (int)len)) {
                        static const char prefix[] = "system/apex/";
                        int pos = 0;
                        while (prefix[pos]) {
                            t61_apex_fallback[pos] = prefix[pos];
                            pos++;
                        }
                        if (pos + len + 1 <= (long)sizeof(t61_apex_fallback)) {
                            for (long j = 0; j < len; j++)
                                t61_apex_fallback[pos + j] = entry->d_name[j];
                            t61_apex_fallback[pos + len] = 0;
                            matched = 1;
                        }
                    }
                }
            }
            off += (long)record;
        }
        if (error) break;
    }
    close(fd);
    if (error) {
        put("<5>T57: DISC ");
        put(tag);
        put(" err=");
        number(error);
        send();
    }
    if (lib64) {
        put("<5>T57: DISC lib64 count=");
        number(total);
        put(" shown=");
        number(shown);
        send();
    } else {
        put("<5>T57: DISC apex match=");
        if (matched) put(t61_apex_fallback + 12);
        else put("none");
        put(" total=");
        number(total);
        put(" shown=");
        number(shown);
        send();
    }
}

static void t61_discover_links(int root)
{
    char target[96];
    for (size_t i = 0; i < sizeof(t61_link_paths) / sizeof(t61_link_paths[0]); i++) {
        const char *logical = t61_link_paths[i];
        long got = call(readlinkat, root, logical + 1, target, sizeof(target) - 1, 0, 0);
        put("<5>T57: DISC link path=");
        put(logical);
        put(" ret=");
        number(got);
        if (got >= 0) {
            long n = got;
            if (n > (long)sizeof(target) - 1) n = (long)sizeof(target) - 1;
            for (long j = 0; j < n; j++) {
                unsigned char c = (unsigned char)target[j];
                if (c < 0x20 || c > 0x7e) target[j] = '?';
            }
            target[n] = 0;
            put(" target=");
            put(target);
            if (n == (long)sizeof(target) - 1) put(" truncated=1");
        }
        send();
    }
}

static void t61_discover_regular(int root)
{
    for (size_t i = 0; i < sizeof(t61_regular_paths) / sizeof(t61_regular_paths[0]); i++) {
        const char *logical = t61_regular_paths[i];
        __u64 bytes = 0;
        int fd = t61_open_regular(root, logical + 1, &bytes);
        put("<5>T57: DISC reg path=");
        put(logical);
        if (fd >= 0) {
            put(" ok=1 bytes=");
            number((long)bytes);
            close(fd);
        } else {
            put(" ok=0 err=");
            number(fd);
        }
        send();
    }
}

#ifdef T61_EXPLODED_APEX
static const char *const t61_exploded_candidates[] = {
    "/system/apex/com.android.runtime/bin/linker64",
    "/system/apex/com.android.runtime/bin/linker",
    "/system/apex/com.android.runtime/lib64/bionic/libc.so",
    "/system/apex/com.android.runtime/apex_payload.img",
    "/system/apex/com.android.runtime/apex_manifest.pb",
    "/system/apex/com.android.runtime/apex_info.pb",
#ifdef T61_EXEC_DIAGNOSTICS
    "/system/apex/com.android.runtime/etc/ld.config.txt",
    "/system/apex/com.android.runtime/lib64/bionic/libm.so",
    "/system/apex/com.android.runtime/lib64/bionic/libdl.so",
#endif
};

static void t61_discover_exploded(int root)
{
    int fd = call(openat, AT_FDCWD, "/newroot/system/apex/com.android.runtime",
                  O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0, 0, 0);
    if (fd < 0) {
        put("<5>T57: DISC exploded err=");
        number(fd);
        send();
    } else {
        long total = 0, shown = 0, error = 0;
        for (;;) {
            long got = call(getdents64, fd, t61_dirbuf, sizeof(t61_dirbuf), 0, 0, 0);
            if (got < 0) {
                error = got;
                break;
            }
            if (!got) break;
            long off = 0;
            while (off < got) {
                if (got - off < 20) {
                    error = -EIO;
                    break;
                }
                struct t61_dirent64 *entry =
                    (struct t61_dirent64 *)((unsigned char *)t61_dirbuf + off);
                unsigned int record = entry->d_reclen;
                if (record < 20 || (long)record > got - off) {
                    error = -EIO;
                    break;
                }
                long available = (long)record - 19, len = 0;
                while (len < available && entry->d_name[len]) len++;
                if (len > 0 && len < available && t61_safe_name(entry->d_name, (int)len)) {
                    total++;
                    if (shown < 32) {
                        put("<5>T57: DISC exploded name=");
                        put(entry->d_name);
                        send();
                        shown++;
                    }
                }
                off += (long)record;
            }
            if (error) break;
        }
        close(fd);
        if (error) {
            put("<5>T57: DISC exploded err=");
            number(error);
            send();
        }
        put("<5>T57: DISC exploded total=");
        number(total);
        put(" shown=");
        number(shown);
        send();
    }
    for (size_t i = 0; i < sizeof(t61_exploded_candidates) / sizeof(t61_exploded_candidates[0]); i++) {
        const char *logical = t61_exploded_candidates[i];
        __u64 bytes = 0;
        int cfd = t61_open_regular(root, logical + 1, &bytes);
        put("<5>T57: DISC exploded_reg path=");
        put(logical);
        if (cfd >= 0) {
            put(" ok=1 bytes=");
            number((long)bytes);
            close(cfd);
        } else {
            put(" ok=0 err=");
            number(cfd);
        }
        send();
    }
}
#endif

static void t61_discover_root(void)
{
    t61_scan_packages("/newroot/system/apex", 0);
    t61_scan_packages("/newroot/system/lib64", 1);
    int root = open_ro("/newroot");
    if (root < 0) {
        put("<5>T57: DISC root err=");
        number(root);
        send();
        return;
    }
    t61_discover_links(root);
    t61_discover_regular(root);
#ifdef T61_EXPLODED_APEX
    t61_discover_exploded(root);
#endif
    close(root);
}
#endif

#ifdef T61_EXPLODED_APEX
static int t61_mount_exploded_apex(int root)
{
    __u64 bytes = 0;
    int payload = t61_open_regular(root, "system/apex/com.android.runtime/apex_payload.img", &bytes);
    if (payload >= 0) {
        long check = t61_check_payload_ext4(payload, 0, bytes);
        if (!check) {
            put("<5>T57: DISC exploded payload=1 ext4=1 bytes=");
            number((long)bytes);
            send();
            int loop = open_ro("/dev/loop5");
            if (loop < 0) {
                put("<5>T57: DISC exploded payload_loop=0 stage=open err=");
                number(loop);
                send();
            } else {
                long ret = t61_configure_loop(payload, loop, 0, bytes);
                if (!ret) ret = t61_verify_loop(loop, 0, bytes);
#if defined(T62_REAL_INIT_HANDOFF) || defined(T61_READONLY_SUID_ROOTS)
                long flags = MS_RDONLY | MS_NODEV | MS_NOATIME;
#else
                long flags = MS_RDONLY | MS_NODEV | MS_NOSUID | MS_NOATIME;
#endif
                if (!ret) ret = call(mount, "/dev/loop5", "/newroot/apex/com.android.runtime",
                                     "ext4", flags, "noload", 0);
                if (!ret) {
                    t61_apex_loop = loop;
                    t61_apex_backing = payload;
                    t61_apex_mounted = 1;
                    put("<5>T57: STAGE t61_apex mounted=1 source=exploded_loop5 loop=loop5 off=0 bytes=");
                    number((long)bytes);
                    put(" magic=ef53 mounts=");
                    number(t61_mounts);
                    send();
                    return 1;
                }
                close(loop);
                put("<5>T57: DISC exploded payload_loop=0 ret=");
                number(ret);
                send();
            }
        } else {
            put("<5>T57: DISC exploded payload=1 ext4=0 err=");
            number(check);
            send();
        }
        close(payload);
    } else {
        put("<5>T57: DISC exploded payload=0 err=");
        number(payload);
        send();
    }
    long ret = call(mount, "/newroot/system/apex/com.android.runtime",
                    "/newroot/apex/com.android.runtime", 0, MS_BIND, 0, 0);
    if (ret) {
        put("<5>T57: DISC exploded bind=0 err=");
        number(ret);
        send();
        return 0;
    }
    put("<5>T57: DISC exploded bind=1 source=/system/apex/com.android.runtime");
    send();
    t61_apex_loop = -1;
    t61_apex_backing = -1;
    t61_apex_mounted = 1;
    put("<5>T57: STAGE t61_apex mounted=1 source=exploded_bind ro=1 mounts=");
    number(t61_mounts);
    send();
    return 1;
}
#endif

static void t61_prepare_apex(void)
{
    if (!t61_root_mounted[0]) {
        t61_log_apex_fail("system_absent", -ENOENT);
        return;
    }
    long ret = call(mkdirat, AT_FDCWD, "/newroot/apex", 0755, 0, 0, 0);
    if (ret && ret != -EEXIST) {
        t61_log_apex_fail("tmpfs_mkdir", ret);
        return;
    }
    ret = call(mount, "tmpfs", "/newroot/apex", "tmpfs",
               MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,size=1048576", 0);
    if (ret) {
        t61_log_apex_fail("tmpfs_mount", ret);
        return;
    }
    t61_apex_tmpfs = 1;
    ret = call(mkdirat, AT_FDCWD, "/newroot/apex/com.android.runtime", 0755, 0, 0, 0);
    if (ret && ret != -EEXIST) {
        t61_log_apex_fail("apex_target_mkdir", ret);
        return;
    }
    int root = open_ro("/newroot");
    if (root < 0) {
        t61_log_apex_fail("root_open", root);
        return;
    }
    __u64 apex_bytes = 0;
    int apex = t61_open_regular(root, "system/apex/com.android.runtime.apex", &apex_bytes);
#ifdef T61_ROOT_DISCOVERY
    if (apex < 0) {
        long first_err = apex;
        if (!t61_apex_fallback[0]) {
#ifdef T61_EXPLODED_APEX
            if (t61_mount_exploded_apex(root)) {
                close(root);
                return;
            }
#endif
            close(root);
            t61_log_apex_fail("apex_open_nomatch", first_err);
            return;
        }
        apex = t61_open_regular(root, t61_apex_fallback, &apex_bytes);
        if (apex < 0) {
            long fallback_err = apex;
            close(root);
            put("<5>T57: DISC apex fallback name=");
            put(t61_apex_fallback + 12);
            put(" ok=0 err=");
            number(fallback_err);
            send();
            t61_log_apex_fail("apex_fallback_open", fallback_err);
            return;
        }
        put("<5>T57: DISC apex fallback name=");
        put(t61_apex_fallback + 12);
        put(" ok=1 bytes=");
        number((long)apex_bytes);
        send();
    }
#endif
    close(root);
    if (apex < 0) {
        t61_log_apex_fail("apex_open", apex);
        return;
    }
    __u64 payload_offset = 0, payload_bytes = 0;
    const char *why = "zip_init";
    ret = t61_zip_payload(apex, apex_bytes, &payload_offset, &payload_bytes, &why);
    if (ret) {
        t61_log_apex_fail(why, ret);
        close(apex);
        return;
    }
    ret = t61_check_payload_ext4(apex, payload_offset, payload_bytes);
    if (ret) {
        t61_log_apex_fail("payload_ext4_magic", ret);
        close(apex);
        return;
    }
    const char *apex_loop_path = "/dev/loop5";
    int loop = open_ro(apex_loop_path);
    if (loop < 0) {
        t61_log_apex_fail("apex_loop_open", loop);
        close(apex);
        return;
    }
    ret = t61_configure_loop(apex, loop, payload_offset, payload_bytes);
    if (ret) {
        t61_log_apex_fail("apex_loop_configure", ret);
        close(loop);
        close(apex);
        return;
    }
    ret = t61_verify_loop(loop, payload_offset, payload_bytes);
    if (ret) {
        t61_log_apex_fail("apex_loop_verify", ret);
        close(loop);
        close(apex);
        return;
    }
    long flags = MS_RDONLY | MS_NODEV | MS_NOSUID | MS_NOATIME;
    ret = call(mount, apex_loop_path, "/newroot/apex/com.android.runtime", "ext4", flags, "noload", 0);
    if (ret) {
        t61_log_apex_fail("apex_mount", ret);
        close(loop);
        close(apex);
        return;
    }
    t61_apex_loop = loop;
    t61_apex_backing = apex;
    t61_apex_mounted = 1;
    put("<5>T57: STAGE t61_apex mounted=1 loop=loop5 off=");
    number((long)payload_offset);
    put(" bytes=");
    number((long)payload_bytes);
    put(" method=0 magic=ef53 mounts=");
    number(t61_mounts);
    send();
}

#ifdef T61_EXEC_DIAGNOSTICS
struct t61_diag_mount {
    const char *name;
    const char *path;
    const char *type;
    long flags;
};
static const struct t61_diag_mount t61_diag_mounts[] = {
    {"proc", "/newroot/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC},
    {"sys", "/newroot/sys", "sysfs", MS_NOSUID | MS_NODEV | MS_NOEXEC},
    {"dev", "/newroot/dev", "devtmpfs", MS_NOSUID | MS_NOEXEC},
};
static int t61_diag_mounted[3];

#ifdef T62_REAL_INIT_HANDOFF
static int t62_mount_targets_ready(void)
{
    static const char *const paths[] = {"/newroot/apex", "/newroot/mnt"};
    const size_t extra = sizeof(paths) / sizeof(paths[0]);
    for (size_t i = 0; i < extra + sizeof(t61_diag_mounts) / sizeof(t61_diag_mounts[0]); i++) {
        const char *path = i < extra ? paths[i] : t61_diag_mounts[i - extra].path;
        struct statx st;
        if (call(statx, AT_FDCWD, path, AT_SYMLINK_NOFOLLOW, STATX_TYPE, &st, 0) ||
            (st.stx_mode & S_IFMT) != S_IFDIR) {
            put("<5>T62: INVALID mount_target="); put(path); send();
            return 0;
        }
    }
    return 1;
}
#endif

static void t61_mount_diag_fs(void)
{
    for (size_t i = 0; i < sizeof(t61_diag_mounts) / sizeof(t61_diag_mounts[0]); i++) {
        const struct t61_diag_mount *m = &t61_diag_mounts[i];
        long mk = call(mkdirat, AT_FDCWD, m->path, 0755, 0, 0, 0);
        put("<5>T57: DISC diag fs=");
        put(m->name);
        put(" mkdir=");
        number(mk);
        if (mk && mk != -EEXIST) {
            put(" mount=skip mounted=0");
            send();
            continue;
        }
        long ret = call(mount, m->type, m->path, m->type, m->flags, 0, 0);
        put(" mount=");
        number(ret);
        if (!ret) {
            t61_diag_mounted[i] = 1;
            put(" mounted=1");
        } else {
            put(" mounted=0");
        }
        send();
    }
}
#endif

static long t61_raw_clone(void (*entry)(void), void *stack_top)
{
    register long x0 asm("x0") = T61_SIGCHLD;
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

static __attribute__((noreturn)) void t61_child(void)
{
#ifdef T61_EXEC_DIAGNOSTICS
    long dup_out = call(dup3, kmsg, 1, 0, 0, 0, 0);
    long dup_err = call(dup3, kmsg, 2, 0, 0, 0, 0);
    put("<5>T61: DUP kmsg=");
    number(kmsg);
    put(" fd1=");
    number(dup_out);
    put(" fd2=");
    number(dup_err);
    send();
#endif
    long pid = call(getpid, 0, 0, 0, 0, 0, 0);
    long ret = call(chroot, "/newroot", 0, 0, 0, 0, 0);
    put("<5>T61: CHROOT pid=");
    number(pid);
    put(" ret=");
    number(ret);
    send();
    if (ret) {
        call(exit_group, 126, 0, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    ret = call(chdir, "/", 0, 0, 0, 0, 0);
    if (ret) {
        put("<5>T61: CHDIR pid=");
        number(pid);
        put(" ret=");
        number(ret);
        send();
        call(exit_group, 126, 0, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    put("<5>T61: EXEC name=toybox pid=");
    number(pid);
    send();
    ret = call(execve, "/system/bin/toybox", t61_argv, t61_envp, 0, 0, 0);
#ifdef T61_ROOT_DISCOVERY
    if (ret == -ENOENT) {
        put("<5>T61: EXEC ret=");
        number(ret);
        put(" note=file_or_interpreter_unreachable");
        send();
    } else
#endif
    {
        put("<5>T61: EXEC ret=");
        number(ret);
        send();
    }
    call(exit_group, 127, 0, 0, 0, 0, 0);
    __builtin_unreachable();
}

#ifdef T62_REAL_INIT_HANDOFF
#define T62_CLOCK_MONOTONIC 1L
static long t62_wait_toybox(long pid, int *status, long timeout_ms)
{
    long deadline = 0;
    for (;;) {
        long ret = call(wait4, pid, status, T61_WNOHANG, 0, 0, 0);
        if (ret && ret != -EINTR) return ret;
        struct __kernel_timespec ts;
        long err = call(clock_gettime, T62_CLOCK_MONOTONIC, &ts, 0, 0, 0, 0);
        if (err) return err;
        long now = ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
        if (!deadline) deadline = now + timeout_ms;
        if (now >= deadline) return 0;
        delay(0, 10000000);
    }
}

static int t61_probe_toybox(void)
#else
static void t61_probe_toybox(void)
#endif
{
    unsigned long top = (unsigned long)(t61_child_stack + sizeof(t61_child_stack));
    top &= ~15UL;
    long pid = t61_raw_clone(t61_child, (void *)top);
    if (pid < 0) {
        put("<5>T61: STAGE t61_clone ok=0 err=");
        number(pid);
        send();
#ifdef T62_REAL_INIT_HANDOFF
        return 0;
#else
        return;
#endif
    }
    if (pid == 0) {
        t61_child();
        __builtin_unreachable();
    }
    int status = 0;
#ifdef T62_REAL_INIT_HANDOFF
    long waited = t62_wait_toybox(pid, &status, 5000);
    int timed_out = waited == 0;
    if (timed_out && pid > 0) {
        long killed = call(kill, pid, T61_SIGKILL, 0, 0, 0, 0);
        put("<5>T62: TOYBOX_TIMEOUT pid="); number(pid);
        put(" timeout_ms=5000 kill_ret="); number(killed); send();
        waited = t62_wait_toybox(pid, &status, 1000);
    }
    if (waited != pid) {
        put("<5>T62: STOP reason=toybox-unreaped wait_ret="); number(waited); send();
        return -1;
    }
#else
    long waited;
    do {
        waited = call(wait4, pid, &status, 0, 0, 0, 0);
    } while (waited == -EINTR);
    if (waited < 0) {
        put("<5>T61: WAIT pid=");
        number(pid);
        put(" error=");
        number(waited);
        send();
        return;
    }
#endif
    long exited = (status & 0x7f) == 0;
    long code = exited ? ((status >> 8) & 0xff) : 0;
    long signal = exited ? 0 : (status & 0x7f);
    put("<5>T61: WAIT pid=");
    number(pid);
    put(" exited=");
    number(exited);
    put(" code=");
    number(code);
    put(" signal=");
    number(signal);
    send();
#ifdef T62_REAL_INIT_HANDOFF
    return !timed_out && exited && code == 0;
#endif
}

#ifdef T61_INIT_CHILD_PROBE
static long t61_raw_clone_ns(void (*entry)(void), void *stack_top, long flags)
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

#ifdef T61_INIT_ALLOW_SUID
static int t61k_opt_has(const char *opts, long len, const char *wanted)
{
    long p = 0;
    while (p < len) {
        long e = p;
        while (e < len && opts[e] != ',') e++;
        int i = 0;
        while (wanted[i] && p + i < e && opts[p + i] == wanted[i]) i++;
        if (!wanted[i] && p + i == e) return 1;
        p = e + 1;
    }
    return 0;
}

static void t61k_log_root_mountinfo(void)
{
    static char buf[4096];
    int fd = call(openat, AT_FDCWD, "/proc/self/mountinfo", O_RDONLY | O_CLOEXEC, 0, 0, 0);
    if (fd < 0) {
        put("<5>T61K: MOUNTINFO open_err=");
        number(fd);
        send();
        return;
    }
    long n = call(read, fd, buf, sizeof(buf) - 1, 0, 0, 0);
    close(fd);
    if (n <= 0) {
        put("<5>T61K: MOUNTINFO read_ret=");
        number(n);
        send();
        return;
    }
    buf[n] = 0;
    long i = 0;
    while (i < n) {
        long start = i;
        while (i < n && buf[i] != '\n') i++;
        long end = i;
        if (i < n) i++;
        long p = start;
        int field = 1;
        while (field < 5) {
            while (p < end && buf[p] != ' ') p++;
            if (p >= end) break;
            p++;
            field++;
        }
        if (field != 5 || p >= end) continue;
        long f5s = p;
        while (p < end && buf[p] != ' ') p++;
        long f5e = p;
        if (f5e - f5s != 1 || buf[f5s] != '/' || p >= end) continue;
        p++;
        long f6s = p;
        while (p < end && buf[p] != ' ') p++;
        long f6e = p;
        char opts[96];
        long olen = f6e - f6s;
        if (olen > (long)sizeof(opts) - 1) olen = (long)sizeof(opts) - 1;
        for (long j = 0; j < olen; j++) opts[j] = buf[f6s + j];
        opts[olen] = 0;
        put("<5>T61K: MOUNTINFO root_opts=");
        put(opts);
        put(" nosuid=");
        number(t61k_opt_has(opts, olen, "nosuid"));
        put(" ro=");
        number(t61k_opt_has(opts, olen, "ro"));
        put(" nodev=");
        number(t61k_opt_has(opts, olen, "nodev"));
        put(" noexec=");
        number(t61k_opt_has(opts, olen, "noexec"));
        send();
        return;
    }
    put("<5>T61K: MOUNTINFO root_not_found");
    send();
}
#endif

#ifdef T61_FSTAB_FILTER_LOGICAL
#define T61U_FSTAB_MAX 16384
static unsigned char t61u_in[T61U_FSTAB_MAX];
static unsigned char t61u_out[T61U_FSTAB_MAX];

static void t61u_error(const char *stage, long ret)
{
    put("<5>T61U: FSTAB_FILTER error=");
    put(stage);
    put(" stage_ret=");
    number(ret);
    put(" bind=not_attempted");
    send();
}

static int t61u_word(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static int t61u_drop_line(const unsigned char *line, size_t len)
{
    size_t i = 0;
    while (i < len && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) i++;
    if (i < len && line[i] == '#') return 0;
    for (i = 0; i + 7 <= len; i++) {
        if (line[i] == 'l' && line[i + 1] == 'o' && line[i + 2] == 'g' &&
            line[i + 3] == 'i' && line[i + 4] == 'c' && line[i + 5] == 'a' &&
            line[i + 6] == 'l') {
            int prev_word = i > 0 && t61u_word(line[i - 1]);
            int next_word = i + 7 < len && t61u_word(line[i + 7]);
            if (!prev_word && !next_word) return 1;
        }
    }
    return 0;
}

static long t61u_read_file(int fd, unsigned char *buf, size_t cap, size_t *length)
{
    size_t n = 0;
    for (;;) {
        if (n == cap) return -EFBIG;
        long r = call(read, fd, buf + n, cap - n, 0, 0, 0);
        if (r == -EINTR) continue;
        if (r < 0) return r;
        if (!r) {
            *length = n;
            return 0;
        }
        n += (size_t)r;
    }
}

static long t61u_write_file(int fd, const unsigned char *buf, size_t len)
{
    size_t n = 0;
    while (n < len) {
        long r = call(write, fd, buf + n, len - n, 0, 0, 0);
        if (r == -EINTR) continue;
        if (r < 0) return r;
        if (!r) return -EIO;
        n += (size_t)r;
    }
    return 0;
}

static void t61u_filter_fstab(void)
{
    static const char src[] = "/vendor/etc/fstab.mt6765";
    static const char tmp[] = "/mnt/.t61u_fstab";
    size_t in_len = 0;
    long fd = call(openat, AT_FDCWD, src, O_RDONLY | O_CLOEXEC, 0, 0, 0);
    if (fd < 0) {
        t61u_error("open_source", fd);
        return;
    }
    long rr = t61u_read_file(fd, t61u_in, sizeof(t61u_in), &in_len);
    close(fd);
    if (rr < 0) {
        t61u_error("read_source", rr);
        return;
    }
    if (!in_len) {
        t61u_error("empty_source", -EINVAL);
        return;
    }
    size_t pos = 0, out_len = 0;
    long lines = 0, kept = 0, dropped = 0;
    while (pos < in_len) {
        size_t start = pos;
        while (pos < in_len && t61u_in[pos] != '\n') pos++;
        if (pos < in_len) pos++;
        size_t end = pos;
        if (end > start && t61u_in[end - 1] == '\n') end--;
        if (end > start && t61u_in[end - 1] == '\r') end--;
        lines++;
        if (t61u_drop_line(t61u_in + start, end - start)) {
            dropped++;
        } else {
            for (size_t j = start; j < pos; j++) t61u_out[out_len++] = t61u_in[j];
            kept++;
        }
    }
    if (!out_len) {
        t61u_error("empty_output", -EINVAL);
        return;
    }
    fd = call(openat, AT_FDCWD, tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600, 0, 0);
    if (fd < 0) {
        t61u_error("open_private", fd);
        return;
    }
    long wr = t61u_write_file(fd, t61u_out, out_len);
    if (wr < 0) {
        t61u_error("write_private", wr);
        close(fd);
        return;
    }
    long sync_ret = call(fsync, fd, 0, 0, 0, 0, 0);
    long close_ret = close(fd);
    if (sync_ret < 0 || close_ret < 0) {
        t61u_error(sync_ret < 0 ? "fsync_private" : "close_private",
                   sync_ret < 0 ? sync_ret : close_ret);
        return;
    }
#ifdef T61U_FSTAB_LABEL
    const char *t61x_src = tmp;
    static const char t61x_xattr[] = "security.selinux";
    static const char t61x_label[] = "u:object_r:vendor_configs_file:s0";
    long t61x_set = call(setxattr, tmp, t61x_xattr, t61x_label, sizeof(t61x_label), 0, 0);
    long t61x_first = t61x_set;
    long t61x_nul = 1;
    if (t61x_set == -EINVAL) {
        t61x_nul = 0;
        t61x_set = call(setxattr, tmp, t61x_xattr, t61x_label, sizeof(t61x_label) - 1, 0, 0);
    }
    long t61x_set_errno = t61x_set < 0 ? -t61x_set : 0;
    unsigned char t61x_buf[64];
    long t61x_get_len = call(getxattr, tmp, t61x_xattr, 0, 0, 0, 0);
    long t61x_get = call(getxattr, tmp, t61x_xattr, t61x_buf, sizeof(t61x_buf), 0, 0);
    long t61x_get_errno = t61x_get < 0 ? -t61x_get : 0;
    long t61x_match = 0;
    if (t61x_get > 0) {
        if (t61x_get == (long)sizeof(t61x_label) &&
            equal(t61x_buf, (const unsigned char *)t61x_label, sizeof(t61x_label))) t61x_match = 1;
        if (t61x_get == (long)(sizeof(t61x_label) - 1) &&
            equal(t61x_buf, (const unsigned char *)t61x_label, sizeof(t61x_label) - 1)) t61x_match = 1;
    }
    put("<5>T61X: FSTAB_LABEL set_ret=");
    number(t61x_set);
    put(" set_errno=");
    number(t61x_set_errno);
    put(" set_nul=");
    number(t61x_nul);
    put(" set_first_ret=");
    number(t61x_first);
    put(" get_len=");
    number(t61x_get_len);
    put(" get_ret=");
    number(t61x_get);
    put(" get_errno=");
    number(t61x_get_errno);
    put(" value_match=");
    number(t61x_match);
    send();
    if (t61x_set == -EOPNOTSUPP) {
        static const char store[] = "/mnt/.t61x_store";
        static const char storefile[] = "/mnt/.t61x_store/fstab.mt6765";
        static const char opts[] = "mode=0700,size=65536,context=u:object_r:vendor_configs_file:s0";
        long t61x_mkdir = call(mkdirat, AT_FDCWD, store, 0700, 0, 0, 0);
        long t61x_mount = -1, t61x_fd = -1, t61x_wr = -1;
        long t61x_sync = -1, t61x_close = -1;
        long t61x_ctx_len = -1, t61x_ctx_get = -1, t61x_ctx_match = 0;
        long t61x_switched = 0;
        if (!t61x_mkdir) {
            t61x_mount = call(mount, "tmpfs", store, "tmpfs",
                              MS_NOSUID | MS_NODEV | MS_NOEXEC, opts, 0);
            if (!t61x_mount) {
                t61x_fd = call(openat, AT_FDCWD, storefile,
                               O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600, 0, 0);
                if (t61x_fd >= 0) {
                    t61x_wr = t61u_write_file(t61x_fd, t61u_out, out_len);
                    if (t61x_wr >= 0) t61x_sync = call(fsync, t61x_fd, 0, 0, 0, 0, 0);
                    t61x_close = close(t61x_fd);
                    if (t61x_wr >= 0 && t61x_sync >= 0 && t61x_close >= 0) {
                        t61x_src = storefile;
                        t61x_switched = 1;
                    }
                }
                t61x_ctx_len = call(getxattr, storefile, t61x_xattr, 0, 0, 0, 0);
                t61x_ctx_get = call(getxattr, storefile, t61x_xattr, t61x_buf, sizeof(t61x_buf), 0, 0);
                if (t61x_ctx_get > 0) {
                    if (t61x_ctx_get == (long)sizeof(t61x_label) &&
                        equal(t61x_buf, (const unsigned char *)t61x_label, sizeof(t61x_label))) t61x_ctx_match = 1;
                    if (t61x_ctx_get == (long)(sizeof(t61x_label) - 1) &&
                        equal(t61x_buf, (const unsigned char *)t61x_label, sizeof(t61x_label) - 1)) t61x_ctx_match = 1;
                }
            }
        }
        put("<5>T61X: FSTAB_CONTEXT mkdir_ret=");
        number(t61x_mkdir);
        put(" mount_ret=");
        number(t61x_mount);
        put(" mount_errno=");
        number(t61x_mount < 0 ? -t61x_mount : 0);
        put(" open_ret=");
        number(t61x_fd);
        put(" write_ret=");
        number(t61x_wr);
        put(" fsync_ret=");
        number(t61x_sync);
        put(" close_ret=");
        number(t61x_close);
        put(" get_len=");
        number(t61x_ctx_len);
        put(" get_ret=");
        number(t61x_ctx_get);
        put(" value_match=");
        number(t61x_ctx_match);
        put(" switched=");
        number(t61x_switched);
        send();
    }
    long bind_ret = call(mount, t61x_src, src, 0, MS_BIND, 0, 0);
#else
    long bind_ret = call(mount, tmp, src, 0, MS_BIND, 0, 0);
#endif
    put("<5>T61U: FSTAB_FILTER in_bytes=");
    number((long)in_len);
    put(" out_bytes=");
    number((long)out_len);
    put(" lines=");
    number(lines);
    put(" kept=");
    number(kept);
    put(" dropped_logical=");
    number(dropped);
    put(" bind=");
    number(bind_ret);
    send();
#ifdef T61U_FSTAB_LABEL
    put("<5>T61X: FSTAB_SOURCE path=");
    put(t61x_src);
    put(" bind=");
    number(bind_ret);
    send();
#endif
    if (bind_ret) return;
    fd = call(openat, AT_FDCWD, src, O_RDONLY | O_CLOEXEC, 0, 0, 0);
    if (fd < 0) {
        put("<5>T61U: FSTAB_VERIFY readback=open_error ret=");
        number(fd);
        send();
        return;
    }
    size_t vlen = 0;
    long vr = t61u_read_file(fd, t61u_in, sizeof(t61u_in), &vlen);
    close(fd);
    long match = vr == 0 && vlen == out_len && equal(t61u_in, t61u_out, out_len) ? 1 : 0;
    put("<5>T61U: FSTAB_VERIFY readback_bytes=");
    number(vr < 0 ? vr : (long)vlen);
    put(" expected_bytes=");
    number((long)out_len);
    put(" match=");
    number(match);
    send();
}
#endif

#ifdef T61_BYNAME_NODES
#define T76_BYNAME "/dev/block/platform/bootdevice/by-name"
#define T76_ROLE(role, n) { T76_BYNAME "/" role, "PARTNAME=" role, "PARTN=" #n, \
    { "/sys/class/block/mmcblk0p" #n "/uevent", "/sys/class/block/vda" #n "/uevent" }, \
    { "/dev/block/mmcblk0p" #n, "/dev/block/vda" #n }, sizeof("PARTNAME=" role) - 1, sizeof("PARTN=" #n) - 1 }
static const struct {
    const char *link, *partname, *partn;
    const char *event[2], *target[2];
    size_t name_len, num_len;
} t76_roles[] = {
    T76_ROLE("md_udc", 13), T76_ROLE("cache", 40),
    T76_ROLE("protect1", 15), T76_ROLE("protect2", 16),
    T76_ROLE("nvdata", 12), T76_ROLE("nvcfg", 11), T76_ROLE("persist", 18),
#ifdef T61_BYNAME_USERDATA
    T76_ROLE("userdata", 41),
#endif
};
#define T76_COUNT (sizeof(t76_roles) / sizeof(t76_roles[0]))
static int t76_virt;

static int t76_check_roles(void)
{
    const char *compat = "/sys/firmware/devicetree/base/compatible";
    if (sysfs_token(compat, "xiaomi,dandelion", sizeof("xiaomi,dandelion") - 1, 0)) {
        t76_virt = 0;
    } else if (sysfs_token(compat, "linux,dummy-virt", sizeof("linux,dummy-virt") - 1, 0)) {
        static const unsigned char tag[] = "t76-super-fixture";
        unsigned char data[32];
        int fd = open_ro("/sys/block/vda/serial");
        if (fd < 0) return 0;
        long n = call(read, fd, data, sizeof(data), 0, 0, 0);
        close(fd);
        if (n > 0 && data[n - 1] == '\n') n--;
        if (n != (long)sizeof(tag) - 1 || !equal(data, tag, sizeof(tag) - 1)) return 0;
        t76_virt = 1;
    } else {
        return 0;
    }
    for (size_t i = 0; i < T76_COUNT; i++) {
        const char *event = t76_roles[i].event[t76_virt];
        const char *name = t76_roles[i].partname;
        const char *part = t76_roles[i].partn;
        if (!sysfs_token(event, "DEVTYPE=partition", sizeof("DEVTYPE=partition") - 1, '\n') ||
            !sysfs_token(event, part, t76_roles[i].num_len, '\n') ||
            !sysfs_token(event, name, t76_roles[i].name_len, '\n')) {
            put("<5>T76: BYNAME mismatch slot="); number(i + 1); send();
            return 0;
        }
    }
    put("<5>T76: BYNAME verified="); number(T76_COUNT); send();
    return 1;
}

static int t76_create_links(void)
{
    static const char *const dirs[] = {
        "/dev/block", "/dev/block/platform", "/dev/block/platform/bootdevice", T76_BYNAME,
    };
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++)
        if (call(mkdirat, AT_FDCWD, dirs[i], 0755, 0, 0, 0)) return 0;
    for (size_t i = 0; i < T76_COUNT; i++)
        if (call(symlinkat, t76_roles[i].target[t76_virt], AT_FDCWD, t76_roles[i].link, 0, 0, 0))
            return 0;
    put("<5>T76: BYNAME links="); number(T76_COUNT); send();
    return 1;
}
#endif

#ifdef T62_REAL_INIT_HANDOFF
static int t62_directory_ready(const char *path, long mode)
{
    struct statx st;
    return !call(statx, AT_FDCWD, path, AT_SYMLINK_NOFOLLOW, STATX_TYPE | STATX_MODE, &st, 0) &&
           (st.stx_mask & (STATX_TYPE | STATX_MODE)) == (STATX_TYPE | STATX_MODE) &&
           st.stx_mode == (S_IFDIR | mode);
}

static __attribute__((noreturn)) void t62_stop(const char *reason)
{
    put("<5>T62: STOP reason="); put(reason); send();
    // The original mount tree is no longer a safe cleanup target for global PID 1.
    delay(2, 0);
    for (;;) {
        put("<5>T62: STOP_ALIVE pid="); number(call(getpid, 0, 0, 0, 0, 0, 0));
        put(" reason="); put(reason); send();
        delay(60, 0);
    }
}
#define t61_init_fail(reason, code) t62_stop(reason)
#else
#define t61_init_fail(reason, code) do { call(exit_group, code, 0, 0, 0, 0, 0); __builtin_unreachable(); } while (0)
#endif

static __attribute__((noreturn)) void t61_init_child(void)
{
    long dup_out = call(dup3, kmsg, 1, 0, 0, 0, 0);
    long dup_err = call(dup3, kmsg, 2, 0, 0, 0, 0);
    long pid = call(getpid, 0, 0, 0, 0, 0, 0);
    put("<5>T61E: START pid=");
    number(pid);
    put(" newpid=");
    number(t61_init_newpid_flag);
    put(" dup1=");
    number(dup_out);
    put(" dup2=");
    number(dup_err);
    send();
    long ret = call(chroot, "/newroot", 0, 0, 0, 0, 0);
    put("<5>T61E: CHROOT pid=");
    number(pid);
    put(" ret=");
    number(ret);
    send();
    if (ret) {
        t61_init_fail("chroot", 126);
    }
    ret = call(chdir, "/", 0, 0, 0, 0, 0);
    if (ret) {
        put("<5>T61E: CHDIR ret=");
        number(ret);
        send();
        t61_init_fail("chdir", 126);
    }
    ret = call(mount, 0, "/", 0, MS_REC | MS_PRIVATE, 0, 0);
    put("<5>T61E: PRIVATE ret=");
    number(ret);
    send();
    if (ret) {
        t61_init_fail("private", 126);
    }
    long u_dev = call(umount2, "/dev", T61_MNT_DETACH, 0, 0, 0, 0);
#ifdef T61_INIT_BIG_DEV_TMPFS
    long m_dev = call(mount, "tmpfs", "/dev", "tmpfs", MS_NOSUID | MS_NOEXEC,
                      "mode=0755,size=67108864", 0);
#else
    long m_dev = call(mount, "tmpfs", "/dev", "tmpfs", MS_NOSUID | MS_NOEXEC,
                      "mode=0755,size=1048576", 0);
#endif
    long n_null = -1, n_zero = -1, n_random = -1, n_urandom = -1, n_kmsg = -1;
    if (!m_dev) {
        n_null = call(mknodat, AT_FDCWD, "/dev/null", S_IFCHR | 0666, 0x103L, 0, 0);
#ifndef T61_UEVENT_ZERO_OWN
        n_zero = call(mknodat, AT_FDCWD, "/dev/zero", S_IFCHR | 0666, 0x105L, 0, 0);
#endif
        n_random = call(mknodat, AT_FDCWD, "/dev/random", S_IFCHR | 0666, 0x108L, 0, 0);
        n_urandom = call(mknodat, AT_FDCWD, "/dev/urandom", S_IFCHR | 0666, 0x109L, 0, 0);
        n_kmsg = call(mknodat, AT_FDCWD, "/dev/kmsg", S_IFCHR | 0666, 0x10bL, 0, 0);
#ifdef T61_INIT_DEV_DIRS
        long d_socket = call(mkdirat, AT_FDCWD, "/dev/socket", 0755, 0, 0, 0);
        put("<5>T61G: MKDIR path=/dev/socket ret=");
        number(d_socket);
        send();
        long d_pts = call(mkdirat, AT_FDCWD, "/dev/pts", 0755, 0, 0, 0);
        put("<5>T61G: MKDIR path=/dev/pts ret=");
        number(d_pts);
        send();
        long d_shm = call(mkdirat, AT_FDCWD, "/dev/shm", 0755, 0, 0, 0);
        put("<5>T61G: MKDIR path=/dev/shm ret=");
        number(d_shm);
        send();
#ifdef T62_REAL_INIT_HANDOFF
        if (d_socket || d_pts || d_shm || !t62_directory_ready("/dev/socket", 0755) ||
            !t62_directory_ready("/dev/pts", 0755) || !t62_directory_ready("/dev/shm", 0755))
            t62_stop("device-dirs");
#endif
#endif
#ifdef T61_INIT_DEVPTY
        long m_pts = call(mount, "devpts", "/dev/pts", "devpts", 0,
                          "mode=0620,ptmxmode=0666,gid=5", 0);
        long n_ptmx = call(mknodat, AT_FDCWD, "/dev/ptmx", S_IFCHR | 0666, 0x502L, 0, 0);
        long pty_fd = -1;
        if (!m_pts && !n_ptmx) {
            pty_fd = call(openat, AT_FDCWD, "/dev/ptmx", O_RDWR | O_NOCTTY | O_CLOEXEC,
                          0, 0, 0);
            if (pty_fd >= 0) close(pty_fd);
        }
        put("<5>T61L: DEVPTY mount=");
        number(m_pts);
        put(" ptmx=");
        number(n_ptmx);
        put(" open=");
        number(pty_fd);
        send();
#ifdef T62_REAL_INIT_HANDOFF
        if (m_pts || n_ptmx || pty_fd < 0) t62_stop("devpts");
#endif
#endif
    }
#ifdef T61_BYNAME_NODES
    if (m_dev || !t76_create_links()) {
        put("<5>T76: BYNAME setup failed"); send();
        t61_init_fail("device-links", 126);
    }
#endif
    put("<5>T61E: DEV umount=");
    number(u_dev);
    put(" mount=");
    number(m_dev);
    put(" null=");
    number(n_null);
    put(" zero=");
    number(n_zero);
    put(" random=");
    number(n_random);
    put(" urandom=");
    number(n_urandom);
    put(" kmsg=");
    number(n_kmsg);
    send();
#ifdef T61_UEVENT_ZERO_OWN
    put("<5>T61Q: ZERO owner=ueventd mknod=skipped");
    send();
#endif
    long u_proc = call(umount2, "/proc", T61_MNT_DETACH, 0, 0, 0, 0);
    long m_proc = call(mount, "proc", "/proc", "proc",
                       MS_NOSUID | MS_NODEV | MS_NOEXEC, 0, 0);
    put("<5>T61E: PROC umount=");
    number(u_proc);
    put(" mount=");
    number(m_proc);
    send();
#ifdef T61_INIT_MNT_TMPFS
    long m_mnt = call(mount, "tmpfs", "/mnt", "tmpfs",
                      MS_NOEXEC | MS_NOSUID | MS_NODEV,
                      "mode=0755,uid=0,gid=1000,size=67108864", 0);
    put("<5>T61H: MNT path=/mnt flags=nodev_noexec_nosuid size=67108864 ret=");
    number(m_mnt);
    send();
#endif
#if defined(T61_VENDOR_MNT_DIRS) && defined(T61_INIT_MNT_TMPFS)
    if (!m_mnt) {
        static const struct {
            const char *path;
            long mode;
        } t61t_dirs[] = {
            {"/mnt/vendor", 0755},
            {"/mnt/vendor/protect_f", 0771},
            {"/mnt/vendor/protect_s", 0771},
            {"/mnt/vendor/nvdata", 0771},
            {"/mnt/vendor/nvcfg", 0771},
            {"/mnt/vendor/persist", 0771},
        };
        long t61t_ok = 0;
        for (size_t i = 0; i < sizeof(t61t_dirs) / sizeof(t61t_dirs[0]); i++) {
            long r = call(mkdirat, AT_FDCWD, t61t_dirs[i].path, t61t_dirs[i].mode, 0, 0, 0);
            long chmod_ret = -1;
            if (!r) {
                chmod_ret = call(fchmodat, AT_FDCWD, t61t_dirs[i].path, t61t_dirs[i].mode, 0, 0, 0);
#ifdef T62_REAL_INIT_HANDOFF
                if (!chmod_ret && t62_directory_ready(t61t_dirs[i].path, t61t_dirs[i].mode)) t61t_ok++;
#else
                if (!chmod_ret) t61t_ok++;
#endif
            }
            put("<5>T61T: VENDOR_MKDIR path=");
            put(t61t_dirs[i].path);
            put(" mode=");
            number(t61t_dirs[i].mode);
            put(" ret=");
            number(r);
            put(" chmod=");
            number(chmod_ret);
            send();
        }
        put("<5>T61T: VENDOR_DIRS ok=");
        number(t61t_ok);
        put(" expected=6");
        send();
#ifdef T62_REAL_INIT_HANDOFF
        if (t61t_ok != (long)(sizeof(t61t_dirs) / sizeof(t61t_dirs[0]))) t62_stop("vendor-dirs");
#endif
    } else {
        put("<5>T61T: VENDOR_DIRS skipped mount=");
        number(m_mnt);
        send();
    }
#endif
#ifdef T61_FSTAB_FILTER_LOGICAL
    t61u_filter_fstab();
#endif
#ifdef T61_INIT_SELINUXFS
    long m_selinux = call(mount, "selinuxfs", "/sys/fs/selinux", "selinuxfs", 0, 0, 0);
    put("<5>T61J: MOUNT source=selinuxfs target=/sys/fs/selinux ret=");
    number(m_selinux);
    put(" errno=");
    number(m_selinux < 0 ? -m_selinux : 0);
    send();
#ifdef T62_REAL_INIT_HANDOFF
    if (pid != 1 || u_dev || m_dev || n_null || n_random || n_urandom || n_kmsg ||
        u_proc || m_proc || m_mnt || m_selinux) t62_stop("init-filesystems");
#ifndef T61_UEVENT_ZERO_OWN
    if (n_zero) t62_stop("device-zero");
#endif
#endif
#endif
#ifdef T61_INIT_PRINTK_GUARD
    long pg_fd = call(openat, AT_FDCWD, "/dev/.t61n_printk",
                      O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0600, 0, 0);
    long pg_write = -1;
    if (pg_fd >= 0) {
        pg_write = call(write, pg_fd, "7 4 1 7\n", 8, 0, 0, 0);
        close(pg_fd);
    }
    long pg_bind = -1, pg_ro = -1, pg_probe = -1;
    if (pg_fd >= 0 && pg_write == 8) {
        pg_bind = call(mount, "/dev/.t61n_printk", "/proc/sys/kernel/printk",
                       0, MS_BIND, 0, 0);
        if (!pg_bind) {
            pg_ro = call(mount, 0, "/proc/sys/kernel/printk", 0,
                         MS_REMOUNT | MS_BIND | MS_RDONLY, 0, 0);
            pg_probe = call(openat, AT_FDCWD, "/proc/sys/kernel/printk",
                            O_WRONLY | O_CLOEXEC, 0, 0, 0);
            if (pg_probe >= 0) close(pg_probe);
        }
    }
    put("<5>T61N: PRINTK_GUARD open=");
    number(pg_fd);
    put(" write=");
    number(pg_write);
    put(" bind=");
    number(pg_bind);
    put(" ro=");
    number(pg_ro);
    put(" probe=");
    number(pg_probe);
    put(" active=");
    number(pg_bind == 0 ? 1 : 0);
    send();
#endif
#ifdef T61_INIT_ALLOW_SUID
    long nnp = call(prctl, 39, 0, 0, 0, 0, 0);
    put("<5>T61K: PR_GET_NO_NEW_PRIVS=");
    number(nnp);
    send();
    t61k_log_root_mountinfo();
#endif
    put("<5>T61E: EXEC name=init pid=");
    number(pid);
    send();
    ret = call(execve, "/system/bin/init", t61_init_argv, t61_init_envp, 0, 0, 0);
    put("<5>T61E: EXEC ret=");
    number(ret);
    send();
    t61_init_fail("exec-init", 127);
}
#undef t61_init_fail

#ifdef T61_DIAG_STATUS
static void t61_diag_comm_raw(char kind, long value)
{
    static const char hex[] = "0123456789abcdef";
    char name[8];
    if (value < 0) value = -value;
    name[0] = 'i';
    name[1] = kind;
    name[2] = hex[(value >> 4) & 0xf];
    name[3] = hex[value & 0xf];
    name[4] = 0;
    call(prctl, 15, name, 0, 0, 0, 0);
}

static void t61_diag_comm_wait(int status)
{
    if ((status & 0x7f) == 0)
        t61_diag_comm_raw('E', (long)((status >> 8) & 0xff));
    else
        t61_diag_comm_raw('S', (long)(status & 0x7f));
}
#endif

static void t61_log_init_status(const char *tag, long pid, int status, long waited_ms)
{
    long exited = (status & 0x7f) == 0;
    long code = exited ? ((status >> 8) & 0xff) : 0;
    long signal = exited ? 0 : (status & 0x7f);
    put("<5>T61E: ");
    put(tag);
    put(" pid=");
    number(pid);
    put(" exited=");
    number(exited);
    put(" code=");
    number(code);
    put(" signal=");
    number(signal);
    put(" waited_ms=");
    number(waited_ms);
    send();
}

static void t61_probe_init_child(void)
{
#ifdef T61_BYNAME_NODES
    if (!t76_check_roles()) {
        put("<5>T76: SKIP reason=unverified-byname"); send();
        return;
    }
#endif
#ifdef T61_READONLY_SUID_ROOTS
    put("<5>T61P: ROOTS ro=1 nodev=1 nosuid=0 noexec=0 mounts=");
    number(t61_mounts);
    send();
#endif
#ifdef T61_DIAG_STATUS
    t61_diag_preview_rc();
#endif
#ifdef T61_INIT_ALLOW_SUID
    put("<5>T61K: MODE allow_suid system_nosuid=0 ro=1 nodev=1");
    send();
#endif
#ifdef T62_REAL_INIT_HANDOFF
    long handoff_pid = call(getpid, 0, 0, 0, 0, 0, 0);
    put("<5>T62: HANDOFF global_pid=");
    number(handoff_pid);
    put(" root_nosuid=0 ro=1 nodev=1");
    send();
    t61_init_child();
    __builtin_unreachable();
#endif
#ifdef T61_INIT_SELINUX_SETUP
#ifdef T61_DIAG_WINDOW_23S
    put("<5>T61I: MODE selinux_setup wait_rounds=230 timeout_ms=23000");
#else
    put("<5>T61I: MODE selinux_setup wait_rounds=150 timeout_ms=15000");
#endif
    send();
#endif
    unsigned long top = (unsigned long)(t61_child_stack + sizeof(t61_child_stack));
    top &= ~15UL;
    t61_init_newpid_flag = 1;
    long pid = t61_raw_clone_ns(t61_init_child, (void *)top,
                                T61_SIGCHLD | T61_CLONE_NEWNS | T61_CLONE_NEWPID);
    if (pid == 0) {
        t61_init_child();
        __builtin_unreachable();
    }
    if (pid < 0) {
        put("<5>T61E: CLONE mode=newns_newpid err=");
        number(pid);
        send();
        t61_init_newpid_flag = 0;
        pid = t61_raw_clone_ns(t61_init_child, (void *)top, T61_SIGCHLD | T61_CLONE_NEWNS);
        if (pid == 0) {
            t61_init_child();
            __builtin_unreachable();
        }
        if (pid < 0) {
            put("<5>T61E: CLONE mode=newns_only err=");
            number(pid);
            send();
            put("<5>T61E: CLONE failed=1 action=skip");
            send();
#ifdef T61_DIAG_STATUS
            t61_diag_comm_raw('C', pid);
#endif
            return;
        }
        put("<5>T61E: CLONE mode=newns_only fallback=1 pid=");
        number(pid);
        send();
    } else {
        put("<5>T61E: CLONE mode=newns_newpid pid=");
        number(pid);
        send();
    }
    int status = 0;
    long waited_ms = 0;
    for (;;) {
        long ret = call(wait4, pid, &status, T61_WNOHANG, 0, 0, 0);
        if (ret == pid) {
#ifdef T61_DIAG_STATUS
            t61_diag_comm_wait(status);
#endif
            t61_log_init_status("WAIT", pid, status, waited_ms);
            return;
        }
        if (ret < 0) {
            if (ret == -EINTR) continue;
#ifdef T61_DIAG_STATUS
            t61_diag_comm_raw('W', ret);
#endif
            put("<5>T61E: WAIT_ERROR pid=");
            number(pid);
            put(" err=");
            number(ret);
            send();
            return;
        }
        if (waited_ms >= (long)T61_INIT_WAIT_ROUNDS * 100) break;
        delay(0, 100000000);
        waited_ms += 100;
    }
    put("<5>T61E: TIMEOUT pid=");
    number(pid);
    put(" waited_ms=");
    number(waited_ms);
    put(" action=kill");
    send();
    long kill_ret = call(kill, pid, T61_SIGKILL, 0, 0, 0, 0);
    put("<5>T61E: KILL pid=");
    number(pid);
    put(" ret=");
    number(kill_ret);
    send();
#ifdef T61_INIT_SELINUX_SETUP
    if (kill_ret < 0 && kill_ret != -ESRCH) {
#ifdef T61_DIAG_STATUS
        t61_diag_comm_raw('K', kill_ret);
#endif
        put("<5>T61I: REAP_SKIP pid=");
        number(pid);
        put(" kill_err=");
        number(kill_ret);
        send();
        return;
    }
#endif
    long reap;
    do {
        reap = call(wait4, pid, &status, 0, 0, 0, 0);
    } while (reap == -EINTR);
    if (reap < 0) {
#ifdef T61_DIAG_STATUS
        t61_diag_comm_raw('R', reap);
#endif
        put("<5>T61E: REAP_ERROR pid=");
        number(pid);
        put(" err=");
        number(reap);
        send();
        return;
    }
#ifdef T61_DIAG_STATUS
    t61_diag_comm_wait(status);
#endif
    t61_log_init_status("REAP", pid, status, waited_ms);
}
#endif

static void t61_log_umount(const char *name, long ret)
{
    put("<5>T57: STAGE t61_umount name=");
    put(name);
    put(" ret=");
    number(ret);
    put(" mounts=");
    number(t61_mounts);
    send();
}

static void t61_cleanup(void)
{
    if (t61_apex_mounted) {
        long ret = call(umount2, "/newroot/apex/com.android.runtime", 0, 0, 0, 0, 0);
        t61_log_umount("apex", ret);
        if (!ret) {
            t61_apex_mounted = 0;
            if (t61_apex_loop >= 0) {
                close(t61_apex_loop);
                t61_apex_loop = -1;
            }
            if (t61_apex_backing >= 0) {
                close(t61_apex_backing);
                t61_apex_backing = -1;
            }
        }
    } else {
        if (t61_apex_loop >= 0) {
            close(t61_apex_loop);
            t61_apex_loop = -1;
        }
        if (t61_apex_backing >= 0) {
            close(t61_apex_backing);
            t61_apex_backing = -1;
        }
    }
    if (t61_apex_tmpfs) {
        long ret = call(umount2, "/newroot/apex", 0, 0, 0, 0, 0);
        t61_log_umount("apex_tmpfs", ret);
        if (!ret) t61_apex_tmpfs = 0;
    }
#ifdef T61_EXEC_DIAGNOSTICS
    for (int i = (int)(sizeof(t61_diag_mounts) / sizeof(t61_diag_mounts[0])) - 1; i >= 0; i--) {
        if (!t61_diag_mounted[i]) continue;
        long ret = call(umount2, t61_diag_mounts[i].path, 0, 0, 0, 0, 0);
        put("<5>T57: DISC diag_umount fs=");
        put(t61_diag_mounts[i].name);
        put(" ret=");
        number(ret);
        send();
        if (!ret) t61_diag_mounted[i] = 0;
    }
#endif
    for (int i = (int)(sizeof(t61_root_mounted) / sizeof(t61_root_mounted[0])) - 1; i >= 0; i--) {
        if (!t61_root_mounted[i]) continue;
        long ret = call(umount2, t61_targets[i], 0, 0, 0, 0, 0);
        t61_log_umount(partitions[i].name, ret);
        if (!ret) {
            t61_root_mounted[i] = 0;
            if (t61_mounts > 0) t61_mounts--;
            if (t61_root_fds[i] >= 0) {
                close(t61_root_fds[i]);
                t61_root_fds[i] = -1;
            }
        }
    }
}

static void t61_canonical_root(int super)
{
    const long count = (long)(sizeof(partitions) / sizeof(partitions[0]));
    if (mounted != count || !init_ok) {
        put("<5>T57: STAGE t61 skipped=1 mounts=");
        number(mounted);
        put(" init=");
        number(init_ok);
        send();
        return;
    }
    put("<5>T57: STAGE t61_begin mounts=0 apex=0 legacy=");
    number(mounted);
    send();
#ifdef T61_OUTER_DM_LINEAR
    if (!dm_setup(super)) {
        dm_release();
        return;
    }
#endif
    t61_mount_root(super);
#ifdef T61_OUTER_DM_LINEAR
    if (t61_mounts != count) {
        put("<5>T72: SKIP reason=dm-mounts mounted="); number(t61_mounts); send();
        t61_cleanup();
        dm_release();
        return;
    }
#endif
#ifdef T61_ROOT_DISCOVERY
    t61_discover_root();
#endif
#ifdef T62_REAL_INIT_HANDOFF
    if (t62_mount_targets_ready()) {
        t61_prepare_apex();
        if (t61_apex_mounted) t61_mount_diag_fs();
    }
    if (!t61_apex_mounted || !t61_diag_mounted[0] || !t61_diag_mounted[1] || !t61_diag_mounted[2]) {
        put("<5>T62: SKIP reason=handoff-mounts"); send();
        goto cleanup;
    }
#else
    t61_prepare_apex();
#ifdef T61_EXEC_DIAGNOSTICS
    if (t61_root_mounted[0]) t61_mount_diag_fs();
#endif
#endif
    if (t61_root_mounted[0]) {
#ifdef T62_REAL_INIT_HANDOFF
        int toybox = t61_probe_toybox();
        if (toybox < 0) {
            // An unreaped child may still be using the mounts.
            for (;;) delay(60, 0);
        }
        if (!toybox) {
            put("<5>T62: SKIP reason=toybox"); send();
            goto cleanup;
        }
#else
        t61_probe_toybox();
#endif
    } else {
        put("<5>T61: STAGE t61_probe skipped=1 reason=system_absent mounts=");
        number(t61_mounts);
        send();
    }
#ifdef T61_INIT_CHILD_PROBE
    if (t61_root_mounted[0]) {
        t61_probe_init_child();
    } else {
        put("<5>T61E: SKIP reason=system_absent mounts=");
        number(t61_mounts);
        send();
    }
#endif
#ifdef T62_REAL_INIT_HANDOFF
cleanup:
#endif
    t61_cleanup();
#ifdef T61_OUTER_DM_LINEAR
    dm_release();
#endif
}
#endif

__attribute__((noreturn, used)) void _start(void)
{
    long dev = call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0, 0);
    kmsg = call(openat, AT_FDCWD, "/dev/kmsg", O_WRONLY | O_CLOEXEC, 0, 0, 0);
    if (kmsg < 0) kmsg = 2;
    call(mkdirat, AT_FDCWD, "/sys", 0755, 0, 0, 0);
    call(mkdirat, AT_FDCWD, "/proc", 0755, 0, 0, 0);
    long sys = call(mount, "sysfs", "/sys", "sysfs", 0, 0, 0);
    if (!call(mount, "proc", "/proc", "proc", 0, 0, 0)) {
        int ctl = call(openat, AT_FDCWD, "/proc/sys/kernel/printk_devkmsg", O_WRONLY, 0, 0, 0);
        if (ctl >= 0) { call(write, ctl, "on\n", 3, 0, 0, 0); close(ctl); }
    }
    long pid = call(getpid, 0, 0, 0, 0, 0, 0);
    log_value("ENTER pid=", pid);
    int fd = -1;
    if (pid == 1 && !dev && !sys && !call(mkdirat, AT_FDCWD, ROOT, 0700, 0, 0, 0)) {
        fd = open_super();
        if (fd < 0) reject("device", fd);
#ifdef T61_CANONICAL_ROOT
        else if (!probe(fd)) {
            close(fd);
            fd = -1;
        }
#else
        else { probe(fd); close(fd); }
#endif
    } else {
        reject("setup", -1);
    }
    put("<5>T57: DONE mounted="); number(mounted); put(" init="); number(init_ok); send();
#ifdef T59_ANDROID_FOUNDATIONS
    probe_foundations();
#endif
#ifdef T61_CANONICAL_ROOT
    if (fd >= 0) {
        t61_canonical_root(fd);
        close(fd);
    }
#endif
    log_value("HOLD pid=", pid);
#ifdef T58_CAPTURE_EXIT
    delay(2, 0);
    log_value("EXIT pid1 reason=diagnostic-complete after_s=", 2);
    call(exit_group, 0, 0, 0, 0, 0, 0);
    __builtin_unreachable();
#else
    delay(2, 0);
    log_value("ALIVE seconds=", 2);
    delay(33, 0);
    log_value("ALIVE seconds=", 35);
    for (;;) delay(60, 0);
#endif
}
