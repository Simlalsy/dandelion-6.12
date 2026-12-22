// SPDX-License-Identifier: GPL-2.0
#define PROBE "T70"
#include <linux/sched.h>
#include <linux/fs.h>
#include <linux/prctl.h>
#include <linux/wait.h>
#include "qemu-binder.h"

enum { BASELINE, NESTED, UNREGISTERED, THREAD_EXIT };
#ifndef PROBE_CASE
#define PROBE_CASE BASELINE
#endif

static const int nested = PROBE_CASE == NESTED || PROBE_CASE == THREAD_EXIT;

struct identity {
    int local, global;
};

static int take(const char **cursor, const char *text)
{
    const char *p = *cursor;
    while (*text) if (*p++ != *text++) return 0;
    *cursor = p;
    return 1;
}

static int number(const char **cursor)
{
    const char *p = *cursor;
    unsigned int value = 0;
    while (*p >= '0' && *p <= '9') value = value * 10 + (*p++ - '0');
    if (p == *cursor || !value || value > 0x7fffffff) fail();
    *cursor = p;
    return value;
}

static struct identity identify(void)
{
    int local = call(getpid, 0, 0, 0, 0, 0);
    if (!nested) return (struct identity){local, local};
    char buf[4096];
    int fd = open("/proc/self/status", O_RDONLY | O_CLOEXEC);
    if (fd < 0) fail();
    long len = call(read, fd, buf, sizeof(buf) - 1, 0, 0);
    close(fd);
    if (len <= 0) fail();
    buf[len] = 0;
    const char *p = buf;
    while (*p && !take(&p, "\nNSpid:\t")) p++;
    int global = number(&p);
    if (!take(&p, "\t") || number(&p) != local || *p != '\n' || global == local) fail();
    return (struct identity){local, global};
}

static void check_global_pair(int fd, int server, int client)
{
    int released = 0, replied = 0;
    for (;;) {
        char buf[8192];
        long len = call(read, fd, buf, sizeof(buf) - 1, 0, 0);
        if (len == -EAGAIN) break;
        if (len == -EINTR) continue;
        if (len <= 0) fail();
        buf[len] = 0;
        const char *p = buf;
        while (*p && *p != ';') p++;
        if (take(&p, ";binder: release ")) {
            if (released || number(&p) != server || !take(&p, ":") || number(&p) != server ||
                !take(&p, " transaction ")) fail();
            released = number(&p);
            if (!take(&p, " in, still active")) fail();
            if (*p != '\n' && !take(&p, " t98_ks2=0") && !take(&p, " t98_ks2=1")) fail();
            if (*p != '\n' || p[1]) fail();
        } else if (take(&p, ";binder: send failed reply for transaction ")) {
            if (!released || replied || number(&p) != released || !take(&p, " to ") ||
                number(&p) != client || !take(&p, ":") || number(&p) != client) fail();
            if (*p != '\n' && !take(&p, " t98_vold=0") && !take(&p, " t98_vold=1")) fail();
            if (*p != '\n' || p[1]) fail();
            replied = 1;
        }
    }
    if (!replied) fail();
    close(fd);
}

static void send_int(int fd, __u32 cmd, __u32 value)
{
    struct __attribute__((packed)) {
        __u32 command;
        struct binder_transaction_data tx;
    } packet = {.command = cmd, .tx = {.data_size = sizeof(value), .data.ptr.buffer = (long)&value}};
    send_command(fd, &packet, sizeof(packet));
}

static void receive(int fd, __u32 expected, __u32 value, int sender)
{
    struct binder_transaction_data tx;
    receive_transaction(fd, expected, &tx);
    if (expected == BR_DEAD_REPLY) return;
    if (expected == BR_TRANSACTION && tx.sender_pid != sender) fail();
    if (tx.data_size != sizeof(value) || tx.offsets_size || *(const __u32 *)tx.data.ptr.buffer != value) fail();
    release_transaction(fd, tx.data.ptr.buffer);
}

static int open_binder(int server)
{
#ifdef SERVER_COMM
    if (call(prctl, PR_SET_NAME, server ? SERVER_COMM : CLIENT_COMM, 0, 0, 0)) fail();
#else
    (void)server;
#endif
    int fd = connect();
#ifdef RENAME_AFTER_OPEN
    if (call(prctl, PR_SET_NAME, server ? AFTER_SERVER : AFTER_CLIENT, 0, 0, 0)) fail();
#endif
    return fd;
}

static __attribute__((noreturn)) void service(int ready, int client)
{
    int fd = open_binder(1);
    if (PROBE_CASE == UNREGISTERED) {
        say("server exiting before registration");
        call(exit, 1, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    struct identity server = identify();
    if (call(getppid, 0, 0, 0, 0, 0) != client) fail();
    __u32 enter = BC_ENTER_LOOPER;
    if (ioctl(fd, BINDER_SET_CONTEXT_MGR, 0)) fail();
    send_command(fd, &enter, sizeof(enter));
    if (call(write, ready, &server, sizeof(server), 0, 0) != sizeof(server)) fail();
    close(ready);
    receive(fd, BR_TRANSACTION, 10, client);
    send_int(fd, BC_REPLY, 11);
    receive(fd, BR_TRANSACTION, 12, client);
    if (PROBE_CASE == THREAD_EXIT) {
        say("server received second request; releasing Binder thread");
        if (ioctl(fd, BINDER_THREAD_EXIT, 0)) fail();
        send_command(fd, &enter, sizeof(enter));
        receive(fd, BR_TRANSACTION, 13, client);
        send_int(fd, BC_REPLY, 14);
        receive(fd, BR_TRANSACTION, 15, client);
        send_int(fd, BC_REPLY, 16);
        disconnect(fd);
        call(exit, 0, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    say("server received second request; exiting before reply");
    call(exit, 1, 0, 0, 0, 0);
    __builtin_unreachable();
}

static void expect_exit(int code)
{
    int status;
    if (call(wait4, child, &status, 0, 0, 0) != child || status != (code << 8)) fail();
}

static void run(void)
{
    int pipe[2];
    struct identity client = identify(), server;
    if (client.local != 1 || call(pipe2, pipe, O_CLOEXEC, 0, 0, 0)) fail();
    child = call(clone, SIGCHLD, 0, 0, 0, 0);
    if (child < 0) fail();
    if (!child) {
        close(pipe[0]);
        service(pipe[1], client.local);
    }
    close(pipe[1]);
    long n = call(read, pipe[0], &server, sizeof(server), 0, 0);
    close(pipe[0]);
    if (PROBE_CASE == UNREGISTERED) {
        if (n != 0) fail();
        expect_exit(1);
        int fd = connect();
        send_int(fd, BC_TRANSACTION, 10);
        receive(fd, BR_DEAD_REPLY, 0, 0);
        disconnect(fd);
        say("unregistered=BR_DEAD_REPLY server_exit=1");
        return;
    }
    if (n != sizeof(server) || server.local != child || server.global == client.global) fail();
    int fd = open_binder(0);
    send_int(fd, BC_TRANSACTION, 10);
    receive(fd, BR_REPLY, 11, 0);
    say("v8 normal=BR_REPLY");
#ifdef EXPIRE_HINTS
    struct __kernel_timespec wait = {31, 0};
    if (call(nanosleep, &wait, 0, 0, 0, 0)) fail();
#endif
    int events = -1;
    if (nested) {
        events = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (events < 0 || call(lseek, events, 0, SEEK_END, 0, 0) < 0) fail();
    }
    send_int(fd, BC_TRANSACTION, 12);
    receive(fd, BR_DEAD_REPLY, 0, 0);
    if (PROBE_CASE == THREAD_EXIT) {
        int status;
        if (call(wait4, child, &status, WNOHANG, 0, 0)) fail();
        check_global_pair(events, server.global, client.global);
        say("inflight=BR_DEAD_REPLY WNOHANG=alive");
        send_int(fd, BC_TRANSACTION, 13);
        receive(fd, BR_REPLY, 14, 0);
        if (call(wait4, child, &status, WNOHANG, 0, 0)) fail();
        say("same-fd=BR_REPLY WNOHANG=alive");
        send_int(fd, BC_TRANSACTION, 15);
        receive(fd, BR_REPLY, 16, 0);
        expect_exit(0);
        say("finish=BR_REPLY server_exit=0");
    } else {
        expect_exit(1);
        if (nested) check_global_pair(events, server.global, client.global);
        say("inflight=BR_DEAD_REPLY server_exit=1");
    }
    disconnect(fd);
    if (nested) say("NSpid verified; sender=local release=global reply=global");
}

void _start(void)
{
    child = -1;
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = open("/dev/kmsg", O_WRONLY);
    if (call(mount, "binder", "/ipc", "binder", MS_NOSUID | MS_NOEXEC, 0)) fail();
    if (nested) {
        // The outer procfs exposes both namespace levels in NSpid.
        if (call(mount, "proc", "/proc", "proc", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, 0)) fail();
        child = call(clone, CLONE_NEWPID | SIGCHLD, 0, 0, 0, 0);
        if (child < 0) fail();
        if (!child) {
            run();
            call(exit, 0, 0, 0, 0, 0);
            __builtin_unreachable();
        }
        expect_exit(0);
        say("outer reaped namespace init");
    } else {
        run();
    }
    poweroff();
}
