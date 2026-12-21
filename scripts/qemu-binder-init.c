// SPDX-License-Identifier: GPL-2.0
#define PROBE "T70"
#include "qemu-binder.h"

static void send_int(int fd, __u32 cmd, __u32 value)
{
    struct __attribute__((packed)) {
        __u32 command;
        struct binder_transaction_data tx;
    } packet = {.command = cmd, .tx = {.data_size = sizeof(value), .data.ptr.buffer = (long)&value}};
    send_command(fd, &packet, sizeof(packet));
}

static void receive(int fd, __u32 expected, __u32 value)
{
    struct binder_transaction_data tx;
    receive_transaction(fd, expected, &tx);
    if (expected == BR_DEAD_REPLY) return;
    if (tx.data_size != sizeof(value) || tx.offsets_size || *(const __u32 *)tx.data.ptr.buffer != value) fail();
    release_transaction(fd, tx.data.ptr.buffer);
}

static __attribute__((noreturn)) void service(int ready)
{
    int fd = connect();
    __u32 enter = BC_ENTER_LOOPER;
    if (ioctl(fd, BINDER_SET_CONTEXT_MGR, 0)) fail();
    send_command(fd, &enter, sizeof(enter));
    if (call(write, ready, "R", 1, 0, 0) != 1) fail();
    close(ready);
    receive(fd, BR_TRANSACTION, 10);
    send_int(fd, BC_REPLY, 11);
    receive(fd, BR_TRANSACTION, 12);
    say("server received second request; exiting before reply");
    call(exit, 1, 0, 0, 0, 0);
    __builtin_unreachable();
}

void _start(void)
{
    int pipe[2], status;
    char ready;
    child = -1;
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = open("/dev/kmsg", O_WRONLY);
    if (call(mount, "binder", "/ipc", "binder", MS_NOSUID | MS_NOEXEC, 0) ||
        call(pipe2, pipe, O_CLOEXEC, 0, 0, 0)) fail();
    child = call(clone, SIGCHLD, 0, 0, 0, 0);
    if (child < 0) fail();
    if (!child) {
        close(pipe[0]);
        service(pipe[1]);
    }
    close(pipe[1]);
    if (call(read, pipe[0], &ready, 1, 0, 0) != 1 || ready != 'R') fail();
    close(pipe[0]);
    int fd = connect();
    send_int(fd, BC_TRANSACTION, 10);
    receive(fd, BR_REPLY, 11);
    say("v8 normal=BR_REPLY");
    send_int(fd, BC_TRANSACTION, 12);
    receive(fd, BR_DEAD_REPLY, 0);
    if (call(wait4, child, &status, 0, 0, 0) != child || status != (1 << 8)) fail();
    disconnect(fd);
    say("inflight=BR_DEAD_REPLY server_exit=1");
    poweroff();
}
