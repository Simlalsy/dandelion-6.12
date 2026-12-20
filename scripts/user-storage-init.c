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

static void probe(int fd)
{
    __u64 capacity = 0;
    if (ioctl(fd, BLKGETSIZE64, &capacity) || capacity != SUPER_BYTES) {
        reject("device", -1);
        return;
    }
    if (!matches(fd, 4096, geometry, sizeof(geometry)) || !matches(fd, 8192, geometry, sizeof(geometry)) ||
        !matches(fd, LP_PRIMARY, metadata, sizeof(metadata)) || !matches(fd, LP_BACKUP, metadata, sizeof(metadata))) {
        reject("metadata", -1);
        return;
    }
    const size_t count = sizeof(partitions) / sizeof(partitions[0]);
    for (size_t i = 0; i < count; i++) {
        if (!clean_ext4(fd, &partitions[i])) { reject("ext4", i); return; }
    }
    log_value("LAYOUT confirmed=", count);
    for (size_t i = 0; i < count; i++) if (!probe_extent(fd, &partitions[i])) break;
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
    if (pid == 1 && !dev && !sys && !call(mkdirat, AT_FDCWD, ROOT, 0700, 0, 0, 0)) {
        int fd = open_super();
        if (fd < 0) reject("device", fd);
        else { probe(fd); close(fd); }
    } else {
        reject("setup", -1);
    }
    put("<5>T57: DONE mounted="); number(mounted); put(" init="); number(init_ok); send();
#ifdef T59_ANDROID_FOUNDATIONS
    probe_foundations();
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
