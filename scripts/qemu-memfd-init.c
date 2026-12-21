// SPDX-License-Identifier: GPL-2.0
#include <asm/socket.h>
#include <asm/stat.h>
#include <linux/capability.h>
#include <linux/errno.h>
#include <linux/ioctl.h>
#include <linux/memfd.h>
#include <linux/mman.h>
#include <linux/poll.h>
#include <linux/signal.h>
#include <linux/uio.h>
#include <linux/wait.h>
#include "qemu-probe.h"

#define require(test) do { if (!(test)) finish(__LINE__); } while (0)
#define say(s) call(write, logfd, "<5>Memfd: " s "\n", sizeof("<5>Memfd: " s "\n") - 1, 0, 0)
#define fcntl(fd, cmd, arg) call(fcntl, fd, cmd, arg, 0, 0)
#define ASHMEM_GET_SIZE _IO(0x77, 4)

enum { APP = 10000, SIZE = 4096 + 129, SIZE_SEALS = F_SEAL_SHRINK | F_SEAL_GROW,
       SEALS = SIZE_SEALS | F_SEAL_FUTURE_WRITE };

// ARM64 socket ABI: CMSG_LEN(sizeof(int)) is 20, CMSG_SPACE(sizeof(int)) is 24.
enum { AF_UNIX = 1, SOCK_SEQPACKET = 5, SCM_RIGHTS = 1,
       MSG_CTRUNC = 8, MSG_TRUNC = 32, MSG_CMSG_CLOEXEC = 0x40000000 };
struct rights {
    unsigned long len;
    int level, type, fd;
};
struct message {
    void *name;
    int namelen;
    struct iovec *iov;
    unsigned long iovlen;
    struct rights *control;
    unsigned long controllen;
    unsigned flags;
};
_Static_assert(sizeof(struct message) == 56 && sizeof(struct rights) == 24, "ARM64 socket ABI");

static __attribute__((noreturn)) void finish(int status)
{
    call(exit, status, 0, 0, 0, 0);
    __builtin_unreachable();
}

static int reap(long pid, int rounds)
{
    struct __kernel_timespec delay = {0, 10000000};
    for (int i = 0; i < rounds; i++) {
        int status;
        long r = call(wait4, pid, &status, WNOHANG, 0, 0);
        if (r == pid) return status & 255 ? 254 : status >> 8;
        if (r < 0 && r != -EINTR) return 253;
        call(nanosleep, &delay, 0, 0, 0, 0);
    }
    return 255;
}

static void ordinary(void)
{
    unsigned uid[3], gid[3];
    struct __user_cap_header_struct hdr = { _LINUX_CAPABILITY_VERSION_3, 0 };
    struct __user_cap_data_struct caps[_LINUX_CAPABILITY_U32S_3];
    require(!call(getresuid, uid, uid + 1, uid + 2, 0, 0));
    require(!call(getresgid, gid, gid + 1, gid + 2, 0, 0));
    for (int i = 0; i < 3; i++) require(uid[i] == APP && gid[i] == APP);
    require(!call(getgroups, 0, 0, 0, 0, 0));
    require(!call(capget, &hdr, caps, 0, 0, 0));
    for (unsigned i = 0; i < _LINUX_CAPABILITY_U32S_3; i++)
        require(!(caps[i].effective | caps[i].permitted | caps[i].inheritable));
}

static void readable(int sock)
{
    struct pollfd p = { .fd = sock, .events = POLLIN };
    struct __kernel_timespec timeout = {2, 0};
    require(call(ppoll, &p, 1, &timeout, 0, 0) == 1 && (p.revents & POLLIN));
}

static int transfer(int sock, int fd)
{
    char tag = fd < 0 ? 0 : 'F';
    struct iovec iov = { &tag, 1 };
    struct rights c = {20, SOL_SOCKET, SCM_RIGHTS, fd};
    struct message msg = { .iov = &iov, .iovlen = 1, .control = &c, .controllen = sizeof(c) };
    if (fd >= 0) {
        require(call(sendmsg, sock, &msg, 0, 0, 0) == 1);
        return fd;
    }
    readable(sock);
    require(call(recvmsg, sock, &msg, MSG_CMSG_CLOEXEC, 0, 0) == 1 && tag == 'F');
    require(!(msg.flags & (MSG_CTRUNC | MSG_TRUNC)) && msg.controllen == sizeof(c));
    require(c.len == 20 && c.level == SOL_SOCKET && c.type == SCM_RIGHTS && c.fd >= 0);
    require(fcntl(c.fd, F_GETFD, 0) == FD_CLOEXEC);
    return c.fd;
}

static void expect(int sock, char tag)
{
    char received;
    readable(sock);
    require(call(read, sock, &received, 1, 0, 0) == 1 && received == tag);
}

static unsigned char sample(unsigned pos, unsigned generation)
{
    return (pos * 17 + (pos >> 8) + generation * 79) & 255;
}

static void close_memfd(int fd)
{
    require(!close(fd) && fcntl(fd, F_GETFD, 0) == -EBADF);
}

static void receiver(int sock)
{
    ordinary();
    int fd = transfer(sock, -1);
    struct stat st;
    require(!call(fstat, fd, &st, 0, 0, 0) && st.st_size == SIZE);
    require(fcntl(fd, F_GET_SEALS, 0) == SEALS);
    require(call(ioctl, fd, ASHMEM_GET_SIZE, 0, 0, 0) == -ENOTTY);
    require(call(ftruncate, fd, SIZE - 1, 0, 0, 0) == -EPERM);
    require(call(ftruncate, fd, SIZE + 1, 0, 0, 0) == -EPERM);
    require(call(write, fd, "X", 1, 0, 0) == -EPERM);
    require(map_fd(fd, SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, 0) == -EPERM);
    long addr = map_fd(fd, SIZE, PROT_READ, MAP_SHARED, 0);
    require(!map_failed(addr));
    const volatile unsigned char *p = (const volatile unsigned char *)addr;
    for (unsigned i = 0; i < SIZE; i++) require(p[i] == sample(i, 0));
    close_memfd(fd);
    require(call(write, sock, "R", 1, 0, 0) == 1);
    expect(sock, 'D');
    for (unsigned i = 0; i < SIZE; i++) require(p[i] == sample(i, 1));
    require(!call(munmap, addr, SIZE, 0, 0, 0) && !close(sock));
    finish(0);
}

static void application(void)
{
    require(!call(close_range, 0, ~0U, 0, 0, 0));
    require(!call(setgroups, 0, 0, 0, 0, 0));
    require(!call(setresgid, APP, APP, APP, 0, 0));
    require(!call(setresuid, APP, APP, APP, 0, 0));
    ordinary();
    require(call(faccessat, AT_FDCWD, "/dev/ashmem", 0, 0, 0) == -ENOENT);
    int pair[2];
    require(!call(socketpair, AF_UNIX, SOCK_SEQPACKET | O_CLOEXEC | O_NONBLOCK, 0, pair, 0));
    long child = call(clone, SIGCHLD, 0, 0, 0, 0);
    require(child >= 0);
    if (!child) {
        require(!close(pair[0]));
        receiver(pair[1]);
    }
    require(!close(pair[1]));
    int fd = call(memfd_create, "sample", MFD_CLOEXEC | MFD_ALLOW_SEALING, 0, 0, 0);
    require(fd >= 0 && fcntl(fd, F_GETFD, 0) == FD_CLOEXEC);
    require(!call(ftruncate, fd, SIZE, 0, 0, 0));
    require(!fcntl(fd, F_ADD_SEALS, SIZE_SEALS) && fcntl(fd, F_GET_SEALS, 0) == SIZE_SEALS);
    long addr = map_fd(fd, SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, 0);
    require(!map_failed(addr));
    volatile unsigned char *p = (volatile unsigned char *)addr;
    for (unsigned i = 0; i < SIZE; i++) p[i] = sample(i, 0);
    require(!fcntl(fd, F_ADD_SEALS, F_SEAL_FUTURE_WRITE) && fcntl(fd, F_GET_SEALS, 0) == SEALS);
    transfer(pair[0], fd);
    expect(pair[0], 'R');
    for (unsigned i = 0; i < SIZE; i++) p[i] = sample(i, 1);
    require(!call(munmap, addr, SIZE, 0, 0, 0));
    close_memfd(fd);
    require(call(write, pair[0], "D", 1, 0, 0) == 1 && !close(pair[0]));
    finish(reap(child, 400));
}

void _start(void)
{
    if (call(mount, "devtmpfs", "/dev", "devtmpfs", MS_NOSUID | MS_NOEXEC, 0)) poweroff();
    long app = call(clone, SIGCHLD, 0, 0, 0, 0);
    if (!app) application();
    int logfd = call(openat, AT_FDCWD, "/dev/kmsg", O_WRONLY, 0, 0);
    int status = app > 0 ? reap(app, 1000) : 252;
    if (status) {
        char failure[] = "<3>Memfd: failed line/status=000\n";
        for (int i = 0; i < 3; i++, status /= 10) failure[sizeof(failure) - 3 - i] += status % 10;
        call(write, logfd, failure, sizeof(failure) - 1, 0, 0);
    } else if (call(wait4, -1, 0, WNOHANG, 0, 0) != -ECHILD) {
        say("unreaped child");
    } else {
        say("sender+receiver uid=gid=10000 caps=empty clone-before-create");
        say("SCM_RIGHTS cloexec size=4225 seals=shrink+grow+future-write");
        say("shrink grow write new-shared-rw=EPERM");
        say("existing writer updated shared data; reader verified after both fd closes");
        say("both mappings unmapped and children reaped");
        say("/dev/ashmem absent; ASHMEM_GET_SIZE on memfd=ENOTTY");
    }
    poweroff();
}
