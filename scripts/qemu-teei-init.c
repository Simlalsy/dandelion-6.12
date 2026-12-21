// SPDX-License-Identifier: GPL-2.0
#define __aligned(n) __attribute__((aligned(n)))
#include <tee.h>
#include <linux/errno.h>
#include <linux/mman.h>
#include "qemu-probe.h"

#define say(s) call(write, logfd, "<5>T89: " s "\n", sizeof("<5>T89: " s "\n") - 1, 0, 0)
#define require(ok, stage) do { if (!(ok)) { say("failed " stage); poweroff(); } } while (0)
#define open(path, flags) call(openat, AT_FDCWD, path, (flags) | O_CLOEXEC, 0, 0)
#define ioc(d, op, p) call(ioctl, d, TEE_IOC_##op, p, 0, 0)
#define DEVICE "/dev/isee_tee0"
#define PAGE 4096
#define LENGTH (3 * PAGE)
static int logfd;
static __u64 opener[23], request[19];
_Static_assert(sizeof(opener) == sizeof(struct tee_ioctl_open_session_arg) + 4 * sizeof(struct tee_ioctl_param), "open layout");
_Static_assert(sizeof(request) == sizeof(struct tee_ioctl_invoke_arg) + 4 * sizeof(struct tee_ioctl_param), "invoke layout");

static void exercise(void)
{
    int fd = open(DEVICE, O_RDWR), other = open(DEVICE, O_RDWR);
    struct tee_ioctl_version_data ver;
    struct tee_ioctl_set_hostname_arg host = {.hostname = "t89-user"};
    require(fd >= 0 && other >= 0 && !ioc(fd, VERSION, &ver) && ver.impl_id == 0x743839 &&
            ver.gen_caps == TEE_GEN_CAP_GP && !ioc(fd, SET_HOSTNAME, &host), "probe");
    struct tee_ioctl_shm_alloc_data alloc = {.size = LENGTH - 1};
    int mem = ioc(fd, SHM_ALLOC, &alloc);
    require(mem >= 0 && alloc.size == LENGTH && alloc.id > 0 &&
            alloc.flags == (TEE_IOCTL_SHM_DMA_BUF | TEE_IOCTL_SHM_MAPPED) &&
            call(fcntl, mem, F_GETFD, 0, 0, 0) == FD_CLOEXEC, "shared buffer");
    long addr = map_fd(mem, LENGTH, PROT_READ | PROT_WRITE, MAP_SHARED, 0);
    require(!map_failed(addr), "full mapping");
    volatile __u8 *data = (volatile __u8 *)addr;
    for (unsigned i = 0; i < LENGTH; i++) {
        require(!data[i], "initial zero");
        data[i] = 0x31 + i / PAGE;
    }
    int aliases = 0;
    for (int i = 1; i <= 2; i++) {
        long view = map_fd(mem, PAGE, PROT_READ | PROT_WRITE, MAP_SHARED, i * PAGE);
        require(!map_failed(view), "partial mapping");
        volatile __u8 *part = (volatile __u8 *)view;
        if (part[0] == 0x31 && part[PAGE - 1] == 0x31) aliases++;
        else {
            require(part[0] == 0x31 + i && part[PAGE - 1] == 0x31 + i, "page content");
            part[10] = 0x60 + i;
            require(data[i * PAGE + 10] == 0x60 + i && data[10] == 0x31, "partial write");
        }
        require(!call(munmap, view, PAGE, 0, 0, 0), "partial unmap");
    }
    if (aliases == 2) say("offsets 1 and 2 alias first page");
    else if (!aliases) say("offsets 1 and 2 distinct writable pages");
    else require(0, "inconsistent offsets");
    require(map_fd(mem, PAGE, PROT_READ, MAP_SHARED, LENGTH) == -EINVAL &&
            map_fd(mem, 2 * PAGE, PROT_READ, MAP_SHARED, 2 * PAGE) == -EINVAL, "mapping bounds");
    struct tee_ioctl_open_session_arg *start = (void *)opener;
    start->num_params = 4;
    struct tee_ioctl_buf_data buf = {.buf_ptr = (unsigned long)start, .buf_len = sizeof(opener) - 1};
    require(ioc(fd, OPEN_SESSION, &buf) == -EINVAL, "open length");
    buf.buf_len++;
    require(!ioc(fd, OPEN_SESSION, &buf) && start->session == 89 && !start->ret && start->ret_origin == 4,
            "session open");
    start->session = 0;
    require(!ioc(other, SET_HOSTNAME, &host) && !ioc(other, OPEN_SESSION, &buf) &&
            start->session == 89 && !start->ret, "second live session");
    struct tee_ioctl_invoke_arg *op = (void *)request;
    op->session = start->session;
    op->func = 5;
    op->num_params = 4;
    op->params[0].attr = TEE_IOCTL_PARAM_ATTR_TYPE_VALUE_INOUT;
    op->params[0].a = 17;
    op->params[1].attr = TEE_IOCTL_PARAM_ATTR_TYPE_MEMREF_INOUT;
    op->params[1].a = PAGE - 2;
    op->params[1].b = 5;
    op->params[1].c = alloc.id;
    buf.buf_ptr = (unsigned long)op;
    buf.buf_len = sizeof(request);
    for (int i = 0; i < 5; i++) data[PAGE - 2 + i] = "hello"[i];
    require(ioc(other, INVOKE, &buf) == -EINVAL, "second context");
    require(!ioc(fd, INVOKE, &buf) && !op->ret && op->ret_origin == 4 && op->params[0].a == 23 &&
            op->params[0].b == 29 && op->params[0].c == 0x10000001dULL && op->params[1].b == 4,
            "invoke values");
    for (int i = 0; i < 5; i++) require(data[PAGE - 2 + i] == "ACK!o"[i], "cross-page output");
    struct tee_ioctl_close_session_arg end = {.session = start->session};
    require(!ioc(other, CLOSE_SESSION, &end) && !ioc(fd, CLOSE_SESSION, &end) &&
            !close(other) && !close(fd) && !close(mem), "context release");
    require(data[PAGE - 2] == 'A' && data[2 * PAGE] == 0x33 &&
            !call(munmap, addr, LENGTH, 0, 0, 0), "mapping lifetime");
    say("version hostname session invoke close mapped lifetime");
}

void _start(void)
{
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = open("/dev/kmsg", O_WRONLY);
    require(call(getpid, 0, 0, 0, 0, 0) == 1 && !call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0), "init");
    char compat[64];
    int info = open("/sys/firmware/devicetree/base/compatible", O_RDONLY);
    require(info >= 0 && call(read, info, compat, sizeof(compat), 0, 0) == sizeof("linux,dummy-virt") &&
            !close(info), "compatible");
    for (unsigned i = 0; i < sizeof("linux,dummy-virt"); i++)
        require(compat[i] == "linux,dummy-virt"[i], "machine");
    int tag = open("/sys/firmware/devicetree/base/t89-echo-fixture", O_RDONLY);
    require(tag == -ENOENT || (tag >= 0 && !close(tag)), "fixture");
    if (sizeof(void *) == 4) say("ARMv7");
    else say("AArch64");
    for (int i = 0; i < 2; i++) {
        require(open(DEVICE, O_RDWR) == -ENOENT, "unexpected device");
        int mod = open("/t89echo.ko", O_RDONLY);
        require(mod >= 0, "module");
        int rc = call(finit_module, mod, "", 0, 0, 0);
        require(!close(mod), "module close");
        if (tag == -ENOENT) {
            require(rc == -ENODEV && open(DEVICE, O_RDWR) == -ENOENT, "guard");
            say("missing fixture refused");
            poweroff();
        }
        require(!rc, "registration");
        exercise();
        require(!call(delete_module, "t89echo", O_NONBLOCK, 0, 0, 0) && open(DEVICE, O_RDWR) == -ENOENT,
                "unload");
        say("unloaded");
    }
    poweroff();
}
