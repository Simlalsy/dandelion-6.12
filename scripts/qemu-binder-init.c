// SPDX-License-Identifier: GPL-2.0
#define PROBE "T70"
#include <linux/sched.h>
#include <linux/fs.h>
#include "qemu-binder.h"

enum { BASELINE, NESTED, UNREGISTERED };
#ifndef PROBE_CASE
#define PROBE_CASE BASELINE
#endif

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
    if (PROBE_CASE != NESTED) return (struct identity){local, local};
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
            if (!take(&p, " in, still active\n")) fail();
        } else if (take(&p, ";binder: send failed reply for transaction ")) {
            if (!released || replied || number(&p) != released || !take(&p, " to ") ||
                number(&p) != client || !take(&p, ":") || number(&p) != client || *p != '\n') fail();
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

static __attribute__((noreturn)) void service(int ready, int client)
{
    int fd = connect();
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
    int fd = connect();
    send_int(fd, BC_TRANSACTION, 10);
    receive(fd, BR_REPLY, 11, 0);
    say("v8 normal=BR_REPLY");
    int events = -1;
    if (PROBE_CASE == NESTED) {
        events = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (events < 0 || call(lseek, events, 0, SEEK_END, 0, 0) < 0) fail();
    }
    send_int(fd, BC_TRANSACTION, 12);
    receive(fd, BR_DEAD_REPLY, 0, 0);
    expect_exit(1);
    if (PROBE_CASE == NESTED) check_global_pair(events, server.global, client.global);
    disconnect(fd);
    say("inflight=BR_DEAD_REPLY server_exit=1");
    if (PROBE_CASE == NESTED) say("NSpid verified; sender=local release=global reply=global");
}

void _start(void)
{
    child = -1;
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = open("/dev/kmsg", O_WRONLY);
    if (call(mount, "binder", "/ipc", "binder", MS_NOSUID | MS_NOEXEC, 0)) fail();
    if (PROBE_CASE == NESTED) {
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
