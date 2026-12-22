// SPDX-License-Identifier: GPL-2.0
#include <linux/errno.h>
#include <linux/fiemap.h>
#include <linux/fs.h>
#include <linux/fscrypt.h>
#include <linux/prctl.h>
#include "qemu-probe.h"

#ifdef DE_V1
#define ROOT_V1 "/data/misc/vold/user_keys"
#else
#define ROOT_V1 "/data/v1"
#endif
#ifdef DE_V2
#define ROOT_V2 "/data/misc/vold/user_keys"
#else
#define ROOT_V2 "/data/v2"
#endif

#define say(s) call(write, logfd, "<5>T74: " s "\n", sizeof("<5>T74: " s "\n") - 1, 0, 0)
#define require(ok, reason) do { if (!(ok)) { say("failed: " reason); poweroff(); } } while (0)
#define open(path, flags) call(openat, AT_FDCWD, path, (flags) | O_NOFOLLOW | O_CLOEXEC, 0600, 0)
#define ioctl(fd, cmd, arg) call(ioctl, fd, cmd, arg, 0, 0)

static int logfd;
static unsigned char sample[8311], check[sizeof(sample)];
static union {
    struct fscrypt_add_key_arg add;
    unsigned char bytes[sizeof(struct fscrypt_add_key_arg) + FSCRYPT_MAX_KEY_SIZE];
} material[2];

static int equal(const void *a, const void *b, unsigned int size)
{
    const unsigned char *p = a, *q = b;
    for (unsigned int i = 0; i < size; i++) if (p[i] != q[i]) return 0;
    return 1;
}

static void input(const char *path, void *buf, long length)
{
    int fd = open(path, O_RDONLY);
    require(fd >= 0 && call(read, fd, buf, length, 0, 0) == length, "fixture input");
    close(fd);
}

static void policy(int dir, struct fscrypt_get_policy_ex_arg *info)
{
    info->policy_size = sizeof(info->policy);
    require(!ioctl(dir, FS_IOC_GET_ENCRYPTION_POLICY_EX, info), "policy query");
}

static void key_status(int root, struct fscrypt_key_specifier *spec, __u32 expected)
{
    struct fscrypt_get_key_status_arg status = { .key_spec = *spec };
    require(!ioctl(root, FS_IOC_GET_ENCRYPTION_KEY_STATUS, &status) && status.status == expected,
            "key status");
}

enum marker_kind { CURRENT, OTHER, HOLE, RESERVED };

static void check_extent(int file, enum marker_kind kind)
{
    union {
        struct fiemap map;
        unsigned char bytes[sizeof(struct fiemap) + sizeof(struct fiemap_extent)];
    } reply = { .map = { .fm_length = FIEMAP_MAX_OFFSET, .fm_extent_count = 1 } };
    struct fiemap *map = &reply.map;
    require(!ioctl(file, FS_IOC_FIEMAP, map), "marker fiemap");
    require(map->fm_mapped_extents == (kind != HOLE), "marker extent count");
    if (kind != HOLE) {
        const struct fiemap_extent *extent = map->fm_extents;
        require(!extent->fe_logical && extent->fe_length &&
                !!(extent->fe_flags & FIEMAP_EXTENT_UNWRITTEN) == (kind == RESERVED), "marker extent flags");
    }
}

static void marker_file(int parent, int create, const struct fscrypt_get_policy_ex_arg *expected,
                        enum marker_kind kind, int verify_mapping)
{
    const char name[] = { '0' + kind, 0 };
    const char byte = kind == CURRENT ? '1' : kind == OTHER ? 'X' : 0;
    const char attribute[] = "user.fixture";
    const char tag[] = "short-file";
    char attr[sizeof(tag)], value[2];
    int flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    if (create) require(!call(mkdirat, parent, "staging", 0700, 0, 0), "marker staging");
    int dest = call(openat, parent, "de", flags, 0, 0);
    require(dest >= 0, "marker destination open");
    if (create) {
        int tmp = call(openat, parent, "staging", flags, 0, 0);
        require(tmp >= 0, "staging open");
        int file = call(openat, tmp, "version", O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW, 0600, 0);
        require(file >= 0, "marker create");
        if (kind == HOLE) require(!call(ftruncate, file, 1, 0, 0, 0), "marker truncate");
        else if (kind == RESERVED) require(!call(fallocate, file, 0, 0, 1, 0), "marker reserve");
        else require(call(write, file, &byte, 1, 0, 0) == 1, "marker write");
        require(!call(fsetxattr, file, attribute, tag, sizeof(tag) - 1, 0), "marker xattr write");
        require(!call(fsync, file, 0, 0, 0, 0) && !close(file), "marker sync");
        require(!call(fsync, tmp, 0, 0, 0, 0) && !close(tmp), "staging sync");
        require(!call(renameat, parent, "staging", dest, name, 0), "marker rename");
        require(!call(fsync, dest, 0, 0, 0, 0) && !call(fsync, parent, 0, 0, 0, 0), "parent sync");
    }
    require(call(openat, parent, "staging", flags, 0, 0) == -ENOENT, "staging remained");
    int dir = call(openat, dest, name, flags, 0, 0);
    require(dir >= 0, "renamed directory");
    int file = call(openat, dir, "version", O_RDONLY | O_NOFOLLOW, 0, 0);
    require(file >= 0, "marker open");
    struct fscrypt_get_policy_ex_arg info = { .policy_size = sizeof(info.policy) };
    if (expected) {
        policy(file, &info);
        require(info.policy_size == expected->policy_size &&
                equal(&info.policy, &expected->policy, info.policy_size), "marker policy");
    } else {
        require(ioctl(file, FS_IOC_GET_ENCRYPTION_POLICY_EX, &info) == -ENODATA, "plain marker policy");
    }
    require(call(read, file, value, sizeof(value), 0, 0) == 1 && value[0] == byte &&
            !call(read, file, value, sizeof(value), 0, 0), "marker exact content");
#ifdef DE_IO
    if (verify_mapping) {
        require(!call(lseek, file, 0, 0, 0, 0), "marker rewind");
        value[0] = ~byte;
        require(call(read, file, value, sizeof(value), 0, 0) == 1 && value[0] == byte &&
                !call(read, file, value, sizeof(value), 0, 0), "cached marker exact content");
    }
#endif
    if (verify_mapping) check_extent(file, kind);
    require(call(fgetxattr, file, attribute, attr, sizeof(attr), 0) == sizeof(tag) - 1 &&
            equal(attr, tag, sizeof(tag) - 1), "marker xattr read");
    require(!close(file) && !close(dir) && !close(dest), "marker close");
}

static void check_marker(int parent, int create, const struct fscrypt_get_policy_ex_arg *expected)
{
    int selected = 0;
#ifdef DE_MAPPING
    selected = expected && expected->policy.version == DE_MAPPING;
#endif
    if (create) require(!call(mkdirat, parent, "de", 0700, 0, 0), "marker destination");
    marker_file(parent, create, expected, CURRENT, selected);
    if (selected) {
        marker_file(parent, create, expected, OTHER, 1);
        marker_file(parent, create, expected, HOLE, 1);
        marker_file(parent, create, expected, RESERVED, 1);
    }
    if (expected) say("encrypted marker exact after rename with xattr");
    else say("plain marker exact after rename with xattr");
}

static void exercise(int root, int v2, int create)
{
    const char *name = v2 ? ROOT_V2 : ROOT_V1;
    const char *file = v2 ? ROOT_V2 "/fixture-two-blocks-and-tail" : ROOT_V1 "/fixture-two-blocks-and-tail";
    struct fscrypt_add_key_arg *arg = &material[v2].add;
    struct fscrypt_get_policy_ex_arg expected = {0}, actual;
    struct fscrypt_policy_v1 *p1 = &expected.policy.v1;
    struct fscrypt_policy_v2 *p2 = &expected.policy.v2;
    arg->raw_size = FSCRYPT_MAX_KEY_SIZE;
    if (v2) {
        arg->key_spec.type = FSCRYPT_KEY_SPEC_TYPE_IDENTIFIER;
        expected.policy_size = sizeof(*p2);
        p2->version = FSCRYPT_POLICY_V2;
        p2->contents_encryption_mode = FSCRYPT_MODE_AES_256_XTS;
        p2->filenames_encryption_mode = FSCRYPT_MODE_AES_256_CTS;
        p2->flags = FSCRYPT_POLICY_FLAGS_PAD_16;
#ifdef V2_IV
        p2->flags |= V2_IV;
#endif
#ifdef V2_SUBBLOCK
        p2->log2_data_unit_size = 9;
#endif
    } else {
        arg->key_spec.type = FSCRYPT_KEY_SPEC_TYPE_DESCRIPTOR;
        expected.policy_size = sizeof(*p1);
        p1->version = FSCRYPT_POLICY_V1;
        p1->contents_encryption_mode = FSCRYPT_MODE_AES_256_XTS;
        p1->filenames_encryption_mode = FSCRYPT_MODE_AES_256_CTS;
        p1->flags = FSCRYPT_POLICY_FLAGS_PAD_4;
        __builtin_memcpy(arg->key_spec.u.descriptor, "virt-fbe", FSCRYPT_KEY_DESCRIPTOR_SIZE);
        __builtin_memcpy(p1->master_key_descriptor, arg->key_spec.u.descriptor, FSCRYPT_KEY_DESCRIPTOR_SIZE);
    }
    if (create) require(!call(mkdirat, AT_FDCWD, name, 0700, 0, 0), "mkdir");
    int dir = open(name, O_RDONLY | O_DIRECTORY);
    require(dir >= 0, "directory");
    if (!create) {
        policy(dir, &actual);
        if (v2) __builtin_memcpy(arg->key_spec.u.identifier, actual.policy.v2.master_key_identifier,
                                  FSCRYPT_KEY_IDENTIFIER_SIZE);
        key_status(root, &arg->key_spec, FSCRYPT_KEY_STATUS_ABSENT);
        require(open(file, O_RDONLY) == -ENOENT, "name visible before install");
        close(dir);
    }
    input(v2 ? "/second" : "/first", arg->raw, arg->raw_size);
    require(!ioctl(root, FS_IOC_ADD_ENCRYPTION_KEY, arg), "install");
    for (unsigned int i = 0; i < FSCRYPT_MAX_KEY_SIZE; i++) ((volatile __u8 *)arg->raw)[i] = 0;
    key_status(root, &arg->key_spec, FSCRYPT_KEY_STATUS_PRESENT);
    if (v2) __builtin_memcpy(p2->master_key_identifier, arg->key_spec.u.identifier, FSCRYPT_KEY_IDENTIFIER_SIZE);
    if (create) {
        require(!ioctl(dir, FS_IOC_SET_ENCRYPTION_POLICY, &expected.policy), "apply policy");
    } else {
        dir = open(name, O_RDONLY | O_DIRECTORY);
        require(dir >= 0, "directory reopen");
    }
    policy(dir, &actual);
    require(actual.policy_size == expected.policy_size &&
            equal(&actual.policy, &expected.policy, expected.policy_size), "policy mismatch");
    check_marker(dir, create, &expected);
    close(dir);
    for (unsigned int i = 0; i < sizeof(sample); i++) sample[i] = (i * 29 + v2 * 17) ^ (i >> 8);
    if (create) {
        int fd = open(file, O_CREAT | O_EXCL | O_WRONLY);
        require(fd >= 0, "create encrypted file");
        require(call(write, fd, sample, sizeof(sample), 0, 0) == sizeof(sample), "write");
        require(!call(fsync, fd, 0, 0, 0, 0) && !close(fd), "fsync");
    }
    int fd = open(file, O_RDONLY);
    require(fd >= 0, "file open");
    policy(fd, &actual);
    require(actual.policy_size == expected.policy_size &&
            equal(&actual.policy, &expected.policy, expected.policy_size), "policy inheritance");
    require(call(read, fd, check, sizeof(check), 0, 0) == sizeof(check) &&
            equal(sample, check, sizeof(sample)) && !call(read, fd, check, 1, 0, 0), "content");
    close(fd);
#ifdef V2_SUBBLOCK
    say("v2 512-byte policy and data verified");
#else
    if (v2) say("v2 policy and data verified");
    else say("v1 policy and data verified");
#endif
}

void _start(void)
{
    int reader = is_vold_reader();
    if (!reader) call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
#ifdef VIRT419_CONSOLE
    // This vendor 4.19 tree discards userspace writes to kmsg even on a successful write.
    logfd = open("/dev/ttyAMA0", O_WRONLY | O_NOCTTY);
#else
    logfd = open("/dev/kmsg", O_WRONLY);
#endif
    if (!reader) require(!call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0), "sysfs");
    if (!fixture_present("t74-fbe-fixture")) {
        say("fixture rejected");
        poweroff();
    }
#if defined(DE_V1) || defined(DE_V2)
    if (!reader) require(!exec_vold_reader(), "reader exec");
#endif
    char mode[2];
    input("/mode", mode, sizeof(mode));
    require((mode[0] == 'W' || mode[0] == 'R') && (mode[1] == 'I' || mode[1] == 'F'), "mode");
    const char *opts = mode[1] == 'I' ? "inlinecrypt" : "";
    require(!call(mount, "/dev/vda", "/data", "f2fs", MS_NOSUID | MS_NODEV | MS_NOEXEC, opts), "mount");
    int fd = open("/data", O_RDONLY | O_DIRECTORY);
    require(fd >= 0, "root");
#if defined(DE_V1) || defined(DE_V2)
    if (mode[0] == 'W') {
        require(!call(mkdirat, fd, "misc", 0700, 0, 0), "fixture root");
        require(!call(mkdirat, fd, "misc/vold", 0700, 0, 0), "fixture parent");
    }
#endif
    check_marker(fd, mode[0] == 'W', 0);
#ifndef V2_SUBBLOCK
    exercise(fd, 0, mode[0] == 'W');
#endif
    exercise(fd, 1, mode[0] == 'W');
    close(fd);
    require(!call(umount2, "/data", 0, 0, 0, 0), "unmount");
    if (mode[0] == 'W') say("created and unmounted");
    else say("absent then reinstalled and unmounted");
    poweroff();
}
