// SPDX-License-Identifier: Apache-2.0
#include <android/api-level.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <linux/fscrypt.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <map>
#include <memory>
#include <string>
#include <string_view>

static_assert(__ANDROID_API__ == 33 && sizeof(void*) == 8 && BUFSIZ == 1024);
static int output = 2;
static bool console;

static void mark(const char* text) {
    dprintf(output, "%sVGUARD: %s\n", console ? "" : "<5>", text);
}

[[noreturn]] static void stop(int code) {
    if (getpid() == 1) reboot(RB_POWER_OFF);
    _exit(code);
}

#define require(ok, label) do { if (!(ok)) { mark("failed " label); stop(1); } } while (0)
static constexpr auto root = "/data";
static const std::string user_key_dir = std::string(root) + "/misc/vold/user_keys";
static const auto de = user_key_dir + "/de";
static constexpr auto dev = "/dev/vda";
static constexpr auto serial = "/sys/block/vda/serial";
static constexpr auto tag = "vold-read-fixture";
static constexpr auto bind_source = "/data/another-tree";
static constexpr auto flags = MS_NODEV | MS_NOSUID | MS_NOEXEC;

static bool is_fixture() {
    char buf[64] = {};
    int fd = open(serial, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    ssize_t n = ::read(fd, buf, sizeof(buf));
    close(fd);
    if (n > 0 && buf[n - 1] == '\n') --n;
    return n == static_cast<ssize_t>(strlen(tag)) && !memcmp(buf, tag, n);
}

struct Counts {
    int reads, eof, errors, passed, mismatches, failed;
    ssize_t bytes;
};
static Counts counts;

namespace android::base {
struct unique_fd {
    explicit unique_fd(int f) : fd(f) {}
    ~unique_fd() { if (fd >= 0) close(fd); }
    unique_fd(const unique_fd&) = delete;
    int get() const { return fd; }
    bool operator==(int other) const { return fd == other; }
  private:
    int fd;
};
using borrowed_fd = const unique_fd&;

static ssize_t read(int fd, void* buf, size_t size) {
    const ssize_t rc = ::read(fd, buf, size);
    counts.reads++;
    if (rc == 0) counts.eof++;
    if (rc < 0) counts.errors++;
    if (rc > 0) counts.bytes += rc;
    return rc;
}

#define O_BINARY 0
bool ReadFileToString(const std::string&, std::string*, bool = false);
#include <libbase-read.inc>
#undef O_BINARY
}

namespace {
struct Log {
    Log& operator<<(std::string_view msg) {
        if (msg == "Version mismatch, expected ") counts.mismatches++;
        if (msg == "Failed to read from ") counts.failed++;
        return *this;
    }
    Log& operator<<(unsigned) { return *this; }
};
#define LOG(level) Log{}
#define PLOG(level) Log{}
struct KeyAuthentication {};
struct KeyBuffer {};
struct EncryptionOptions {};
using EncryptionPolicy = int;
using userid_t = unsigned;
const KeyAuthentication kEmptyAuthentication;
std::map<userid_t, EncryptionPolicy> s_de_policies;
constexpr auto DATA_MNT_POINT = root;

#include <storage-read.inc>
#include <version.inc>
    (void)auth;
    (void)key;
    counts.passed++;
    return true;
}

bool IsDotOrDotDot(const dirent& entry) {
    return !strcmp(entry.d_name, ".") || !strcmp(entry.d_name, "..");
}
bool get_data_file_encryption_options(EncryptionOptions*) { return true; }
bool install_storage_key(const char*, const EncryptionOptions&, const KeyBuffer&, EncryptionPolicy* out) {
    *out = 1;
    return true;
}
#include <scan.inc>
}

static void directory(const std::string& dir) {
    require(mkdir(dir.c_str(), 0700) == 0, "mkdir");
}

static void file(const std::string& path, std::string_view value, bool sparse = false) {
    int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    require(fd >= 0, "fixture create");
    if (sparse) require(ftruncate(fd, 1) == 0, "sparse");
    else require(write(fd, value.data(), value.size()) == static_cast<ssize_t>(value.size()), "write");
    require(fsync(fd) == 0 && close(fd) == 0, "sync");
}

static void fixture_policy(bool create) {
    static union {
        fscrypt_add_key_arg arg;
        unsigned char bytes[sizeof(fscrypt_add_key_arg) + FSCRYPT_MAX_KEY_SIZE];
    } fixture;
    auto& arg = fixture.arg;
    int fd = open(user_key_dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    require(fd >= 0, "fixture directory");
    if (create) {
        arg.key_spec.type = FSCRYPT_KEY_SPEC_TYPE_IDENTIFIER;
        arg.raw_size = FSCRYPT_MAX_KEY_SIZE;
        require(getentropy(arg.raw, arg.raw_size) == 0, "fixture entropy");
    } else {
        fscrypt_get_key_status_arg status{};
        status.key_spec = arg.key_spec;
        require(!ioctl(fd, FS_IOC_GET_ENCRYPTION_KEY_STATUS, &status) &&
                status.status == FSCRYPT_KEY_STATUS_ABSENT && access(de.c_str(), F_OK) && errno == ENOENT,
                "absent after remount");
    }
    require(!ioctl(fd, FS_IOC_ADD_ENCRYPTION_KEY, &arg), "fixture install");
    if (!create) {
        volatile unsigned char* bytes = arg.raw;
        for (unsigned i = 0; i < arg.raw_size; ++i) bytes[i] = 0;
    }
    fscrypt_policy_v2 policy{};
    policy.version = FSCRYPT_POLICY_V2;
    policy.contents_encryption_mode = FSCRYPT_MODE_AES_256_XTS;
    policy.filenames_encryption_mode = FSCRYPT_MODE_AES_256_CTS;
    policy.flags = FSCRYPT_POLICY_FLAGS_PAD_16;
    memcpy(policy.master_key_identifier, arg.key_spec.u.identifier, sizeof(policy.master_key_identifier));
    if (create) require(!ioctl(fd, FS_IOC_SET_ENCRYPTION_POLICY, &policy), "fixture policy");
    require(!close(fd), "directory close");
    fd = open((create ? user_key_dir : de).c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    fscrypt_get_policy_ex_arg actual{};
    actual.policy_size = sizeof(actual.policy);
    require(fd >= 0 && !ioctl(fd, FS_IOC_GET_ENCRYPTION_POLICY_EX, &actual) &&
            actual.policy_size == sizeof(policy) && !memcmp(&policy, &actual.policy.v2, sizeof(policy)) &&
            !close(fd), "fixture inheritance");
    if (!create) mark("v2 absent then inherited on read-only mount");
}

static void populate(std::string_view which, bool encrypted) {
    directory("/data/misc");
    directory("/data/misc/vold");
    directory(user_key_dir);
    if (encrypted) fixture_policy(true);
    directory(de);
    if (which == "bind") directory(bind_source);
    const std::string dir = which == "bind" ? bind_source : de;
    directory(dir + "/skip");
    file(dir + "/skip/version", "bad");
    file(dir + "/7", "bad");
    directory(dir + "/0");
    const auto path = dir + "/0/version";
    if (which == "clean" || which == "secondary") {
        file(path, "1");
        directory(dir + "/001");
        file(dir + "/001/version", which == "clean" ? "1" : "X");
    } else if (which == "single" || which == "bind" || which == "alias" || which == "jail" ||
               which == "renamed" || which == "other-exe" || which == "nested") file(path, "X");
    else if (which == "empty") file(path, "");
    else if (which == "sparse") file(path, "", true);
    else if (which == "reserved") {
        int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        require(fd >= 0 && !fallocate(fd, 0, 0, 1) && !fsync(fd) && !close(fd), "reserved");
    } else if (which == "nul") file(path, std::string_view("1\0", 2));
    else if (which == "newline") file(path, "1\n");
    else if (which == "long") file(path, std::string(1025, '1'));
    else if (which == "directory") directory(path);
    else if (which == "symlink") require(symlink("../skip/version", path.c_str()) == 0, "symlink");
    else require(which == "missing", "unknown case");
}

static void* worker(void*) {
    require(pthread_setname_np(pthread_self(), "binder:fixture") == 0, "worker name");
    mark("scan started");
    const bool ok = load_all_de_keys();
    require(counts.passed == static_cast<int>(s_de_policies.size()), "install stub");
    if (ok) require(counts.passed == 2 && !counts.failed && !counts.mismatches, "accepted");
    else require(counts.failed + counts.mismatches == 1, "failure class");
    dprintf(output, "%sVGUARD: ok=%d pass=%d mismatch=%d failure=%d reads=%d eof=%d errors=%d bytes=%zd\n",
            console ? "" : "<5>", ok, counts.passed, counts.mismatches, counts.failed,
            counts.reads, counts.eof, counts.errors, counts.bytes);
    return nullptr;
}

static void check_paths(std::string_view which) {
    const auto path = de + "/0/version";
    if (which == "symlink") {
        std::string value;
        require(android::base::ReadFileToString(path, &value, true) && value == "bad", "link target");
        counts = {};
    }
    if (which != "alias" && which != "jail") return;
    struct stat actual, other;
    const char* alias = "/mirror/misc/vold/user_keys/de/0/version";
    require(!stat(path.c_str(), &actual) && !stat(alias, &other) && actual.st_dev == other.st_dev &&
            actual.st_ino == other.st_ino, "alias identity");
    const int fd = open(which == "alias" ? alias : path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    require(fd >= 0, "comparison open");
    if (which == "jail") require(!chroot("/sandbox") && !chdir("/"), "worker root");
    char byte;
    mark("comparison started");
    require(::read(fd, &byte, 1) == 1 && byte == 'X' && !close(fd), "comparison read");
    mark("comparison finished");
}

static int run_scan(std::string_view which) {
    char name[16] = {};
    require(is_fixture() && getuid() == 0 && geteuid() == 0, "reader guard");
    require(prctl(PR_GET_NAME, name, 0, 0, 0) == 0 && !strcmp(name, "vold"), "leader name");
    if (which == "renamed" || which == "nested") {
        require(pthread_setname_np(pthread_self(), "binder:17_2") == 0 &&
                prctl(PR_GET_NAME, name, 0, 0, 0) == 0 && !strcmp(name, "binder:17_2"), "renamed leader");
        mark("leader renamed");
    }
    check_paths(which);
    pthread_t thread;
    require(pthread_create(&thread, nullptr, worker, nullptr) == 0 && pthread_join(thread, nullptr) == 0,
            "worker");
    return 0;
}

int main(int argc, char** argv) {
    if (getpid() != 1) {
        if (argc != 3 || strcmp(argv[0], "vold")) return 1;
        console = !strcmp(argv[1], "console");
        return run_scan(argv[2]);
    }
    if (argc != 1 || mount("devtmpfs", "/dev", "devtmpfs", 0, nullptr)) return 1;
    console = access("/console", F_OK) == 0;
    output = open(console ? "/dev/ttyAMA0" : "/dev/kmsg", O_WRONLY | O_NOCTTY);
    require(output >= 0 && !mount("sysfs", "/sys", "sysfs", MS_RDONLY, nullptr) &&
            !mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, nullptr), "mounts");
    if (!is_fixture()) { mark("rejected"); stop(0); }
    int fd = open(dev, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    uint64_t size = 0;
    require(fd >= 0 && !ioctl(fd, BLKGETSIZE64, &size) && size == (128ULL << 20) && !close(fd), "capacity");
    char label[24] = {};
    fd = open("/case", O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    require(fd >= 0 && ::read(fd, label, sizeof(label) - 1) > 0 && !close(fd), "case");
    const bool encrypted = !strncmp(label, "enc-", 4);
    const char* test = encrypted ? label + 4 : label;
    const std::string_view which(test);
    require(mount(dev, root, "f2fs", flags, "noinline_data") == 0, "writer mount");
    populate(which, encrypted);
    require(umount(root) == 0, "writer unmount");
    const char* options = encrypted && !console ? "norecovery,inlinecrypt" : "norecovery";
    require(mount(dev, root, "f2fs", flags | MS_RDONLY, options) == 0, "reader mount");
    if (encrypted) fixture_policy(false);
    if (which == "bind") require(!mount(bind_source, de.c_str(), nullptr, MS_BIND, nullptr), "bind");
    if (which == "alias" || which == "jail") {
        directory("/mirror");
        require(!mount(root, "/mirror", nullptr, MS_BIND, nullptr), "mirror");
    }
    if (which == "jail" || which == "nested") {
        directory("/sandbox");
        directory("/sandbox/data");
        require(!mount(root, "/sandbox/data", nullptr, MS_BIND, nullptr), "private data");
    }
    if (which == "nested") {
        directory("/sandbox/system");
        directory("/sandbox/sys");
        directory("/sandbox/dev");
        // On the 4.19 guest Bionic can need /dev/urandom before main().
        int target = open("/sandbox/dev/urandom", O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW, 0400);
        require(target >= 0 && !close(target) &&
                !mount("/dev/urandom", "/sandbox/dev/urandom", nullptr, MS_BIND, nullptr), "random device");
        require(!mount("/system", "/sandbox/system", nullptr, MS_BIND, nullptr) &&
                !mount("/sys", "/sandbox/sys", nullptr, MS_BIND, nullptr), "private roots");
    }
    pid_t child = fork();
    require(child >= 0, "fork");
    if (!child) {
        require(dup2(output, STDERR_FILENO) == STDERR_FILENO, "stderr");
        if (which == "nested") require(!chroot("/sandbox") && !chdir("/"), "service root");
        const char* program = which == "other-exe" ? "/vold" : "/system/bin/vold";
        execl(program, "vold", console ? "console" : "kmsg", test, nullptr);
        stop(2);
    }
    int status = 0;
    require(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0, "reader");
    if (which == "nested") require(!umount("/sandbox/dev/urandom") && !umount("/sandbox/sys") &&
                                   !umount("/sandbox/system"), "roots unmount");
    if (which == "jail" || which == "nested") require(!umount("/sandbox/data"), "private data unmount");
    if (which == "alias" || which == "jail") require(!umount("/mirror"), "mirror unmount");
    if (which == "bind") require(umount(de.c_str()) == 0, "unbind");
    require(umount(root) == 0, "reader unmount");
    mark("unmounted");
    stop(0);
}
