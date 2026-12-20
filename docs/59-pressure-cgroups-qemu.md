# T66：系统级 PSI 与 Android 13 旧版控制器（离线）

**`#78` 在无盘 QEMU 上通过四组接口对照，未刷机。** 保留此前真机观察到的 `cgroup_disable=pressure` 参数后，系统级内存压力触发器仍能注册，cpuset 和 memory 的 v1 接口可用。这个参数关闭了 cgroup v2 的分组压力文件。没有实际运行手机的 `lmkd`，不能据此断言它不再退出。

## 真机线索与改动

当前 ROM 的 T61z 与 [T63](56-teei-t63-hardware.md) 控制台都记录了 `SetupCgroups` 阶段 cpuset 挂载报 `No such device`，内核报 `Unknown subsys name 'memory'`，另有 `schedtune` 不可用。T61z 可数到 5 条 `lmkd` 退出 0 的记录，随后 init 报告该关键进程在启动完成前反复退出；T63 只记录到 2 次退出 0，最终是 `init_user0_failed`，不能把两次终止原因混用。两次都没有 `lmkd` 自己报告 PSI 或 vmpressure 初始化结果的直接证据。

基于 [T65 `#77`](58-f2fs-quota-qemu.md)，应用 [T66 配置](../patches/t66-pressure-cgroups.config)（代码提交 `5e5da3c`），再运行 `make ARCH=arm64 LLVM=1 olddefconfig` 和 `make ARCH=arm64 LLVM=1 -j16 Image.gz`。实际配置差异为 `PSI`、`MEMCG_V1`、`CPUSETS_V1` 从 n 变成 y，以及新出现的 `PSI_DEFAULT_DISABLED=n`。没有修改手机启动参数或 Android 用户态。

- `init/Kconfig:1030,1212`：已有 `MEMCG` 与 `CPUSETS` 不代表内置两个 v1 接口。仅为当前 ROM 的兼容性启用，不建议新系统依赖旧版接口。
- `kernel/cgroup/cgroup.c:252–264,4075–4081,7020–7051`：`pressure` 是可单独关闭的分组特性；没有编入 PSI 时连该选项名也未注册。系统级 PSI 的开关另见 `kernel/sched/psi.c:143–154,1667`。
- `mm/memcontrol-v1.c:2039–2044`：`memory.pressure_level` 走 legacy vmpressure 事件注册。此接口在本版内核已标记弃用，与 `/proc/pressure/memory` 不同。

## 复现与判据

[测试脚本](../scripts/qemu-pressure.py) 使用 [ARM64 探针](../scripts/qemu-pressure-init.c) 和两份受信任的 `Image.gz`，不接磁盘或网络，不使用手机的 ramdisk、分区或 Android 服务。仅在临时 Image 上使内嵌板级树失效，使用单核 QEMU virt 的设备树。表中列出关注的参数，不是完整真机命令行。

```sh
python3 -B scripts/qemu-pressure.py --headers "$ARM64_UAPI" \
  --embedded-dtb "$BOARD_DTB" "$IMAGE_77_GZ" "$IMAGE_78_GZ"
```

| 内核 | 对照参数 | 全局内存 PSI | v1 cpuset | v1 memory | v2 `memory.pressure` |
|---|---|---|---|---|---|
| `#77` | `cgroup_disable=pressure` | 不存在 | `ENODEV` | `EINVAL` | 不存在 |
| `#78` | `cgroup_disable=pressure` | 注册成功 | 通过 | 通过 | 不存在 |
| `#78` | 两个开关均不传 | 注册成功 | 通过 | 通过 | 可读 |
| `#78` | `psi=0` | 不存在 | 通过 | 通过 | 不存在 |

全局 PSI 检查在两个独立描述符上分别注册 `some`、`full`，同一描述符重复注册均应返回 `EBUSY`。cpuset 检查 `cpus`、`mems`、`tasks` 可读。memory 检查使用量可读，并通过 `cgroup.event_control` 为 `memory.pressure_level` 注册 `medium` 级别 eventfd。未制造内存耗尽，没有验证通知实际送达、杀进程策略、进程组实际迁移或经 Android SELinux 策略访问的结果。**四组的 `schedtune` 均为 `EINVAL`，这是未解决的独立缺口。**

首轮负对照错误地要求未编入 PSI 的 `#77` 打印关闭分组特性的提示。按上述条件编译逻辑更正后重新跑完四组，保留全套接口断言。另用 `#76` 与 `#78` 跑完六组配额对照，用 `#78` 跑完四组旧启动与坏盘拒绝测试。共 14 个场景通过，包含旧内核和预期失败的对照，不是 14 次真机启动。

## 私有产物摘要

| 对象 | SHA-256 |
|---|---|
| `#78` 配置 | `d4a815e10bf0aa9580c312123035e5d2fcb768d664c30697eca04e84855a7cc5` |
| `#78` Image.gz（11,240,897 B） | `a5ef603b907149da2cf7f2564cf62077a5b28018796ac2bf04bb097bd044d155` |
| `#78` vmlinux | `0ae86db4c1a92f0130f316ba1ef3d8471e751c073706fc25e795cda236301d9f` |
| 编译日志（`MAKE_RC=0`） | `d42f084c37477809f480dba32c5b0c3fee408722e36245fdf7ad86b89780eca7` |
| 四组压力接口对照日志 | `5e0edde5e5da722d5b68e3a2c0532772367a69b1ab5c83a5c1db54638373340d` |

`vmlinux` 和解压后的内核各含一份 32,404 B 的 T63 板级树，旧 virt 树命中 0。原 `#70` 内核与配置的哈希保持不变。这轮不改变 [T64 记录的固件风险和用户存储待查项](57-teei-kernel-client-and-loader.md)。
