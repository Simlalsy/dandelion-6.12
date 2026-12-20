# T62 第三阶段：隔离上游通用 TEE 后，TEEI300 实验内核完成全内核链接

**状态：**独立离线实验树已真实生成 `vmlinux`、`System.map`、`Image`、`Image.gz` 并通过静态镜像校验；**未制作或刷入 boot，未运行 QEMU/真机，不是 TEE 可用或可启动的证明。**

## 1. 从对象编译到全内核链接

上一阶段 [docs/53](53-teei-300-object-compile-success-and-link-risks.md) 中，TEEI300 经最小适配后 26 个对象均已编译通过，但实验配置同时保留上游通用 `TEE/OPTEE`，存在六个 `tee_client_*` 导出重名风险，尚未链接。

本轮在独立树 `/root/src/ack-6.12-t48-teei` 中进行真实全内核构建并处理链接层冲突。最终构建日志 `out/t62-teei-fullbuild.log`（1,223 B，SHA-256 `ba135ecd8cfa70f8303fb5c79d990d7b385f51cac49b1b9ebf1186d0fd8c148c`）记录：

```text
AR      vmlinux.a
LD      vmlinux.o
MODPOST vmlinux.symvers
LD      .tmp_vmlinux1
NM      .tmp_vmlinux1.syms
KSYMS   .tmp_vmlinux1.kallsyms.S
LD      .tmp_vmlinux2
KSYMS   .tmp_vmlinux2.kallsyms.S
LD      vmlinux
NM      System.map
SORTTAB vmlinux
OBJCOPY arch/arm64/boot/Image
GZIP    arch/arm64/boot/Image.gz
```

构建生成版本计数 `out/t62teei-full.version` 为 `73`（实验树 `include/generated/utsversion.h` / 内核 `.version`；不是已验证发布版本）。原始源码树、主 `#70` 构建树、项目 tracked 源码和设备未改。

## 2. 消除链接阻断的实际调整

### 2.1 通用 TEE 消费者导致未定义符号

首次直接抑制上游 `tee.o` 后，其他通用的 OPTEE 消费者仍被编入，链接器实际报告未定义，例如：

- `tee_shm_alloc_kernel_buf`、`tee_shm_free`、`tee_shm_get_va`、`tee_shm_alloc_priv_buf`、`tee_shm_get_va`、`tee_shm_get_from_id`、`tee_shm_put`、`tee_shm_get_pa`、`tee_shm_pool_alloc_res_mem`；
- `tee_bus_type`、`tee_client_system_session`、`tee_device_alloc/register/unregister`、`teedev_open/close_context`、`tee_get_drvdata`、`tee_session_calc_client_uuid` 等。

首轮与中间轮错误分别保存在 `out/t62-teei-fullbuild-attempt1.log`、`out/t62-teei-fullbuild-attempt2.log`。这些错误说明：上游 `drivers/tee/tee_core.c/tee_shm.c` 不能一边被删除、一边留下使用其内部通用 TEE API 的消费者。

### 2.2 最终实验配置调整

在 `out/t62teei.config` 基础上生成 `out/t62teei-full.config`（SHA-256 `f811fbb620a6cb165633240904f65ae11fe45186f2c4706ecc636886c67b6678`），仅关闭依赖上游通用 TEE 实现的跨平台消费者：

- `CONFIG_ARM_SCMI_TRANSPORT_OPTEE=n`
- `CONFIG_TEE_BNXT_FW=n`
- `CONFIG_HW_RANDOM_OPTEE=n`

相应 `ARM_SCMI_HAVE_MSG` 等自动失去选择；差异为 `out/t62teei-full.config.diff`。厂商 `MICROTRUST_*` 全保留，`CONFIG_TEE=y` 作为 Kconfig 可见性父符号保留，但实际构建不再编入通用上游 `tee.o/optee/...`。

### 2.3 Makefile 实验隔离

最终补丁在 `drivers/tee/Makefile` 中对 `CONFIG_MICROTRUST_TEE_SUPPORT=y` 情况不编译上游通用 `tee.o` 以及 `optee/amdtee/tstee` 目录，改为编入 `teei/`；`Kconfig` 仍 source 厂商配置。它是实验性互斥桥，不是最终优雅的上游化方案。

最终完整实验补丁另存为 [patches/t62-teei-port-r3.patch](E:/dandelion-6.12/patches/t62-teei-port-r3.patch)，8,848 B，SHA-256 `27aaa54d17f58dc682482d14328a81f33ce468ba4d4036c918f05819ef143a9e`。上一提交的 r2 补丁保留历史不变；r3 比 r2 增加全内核链接所需的配置/Makefile 隔离信息，仍不含原厂完整源码、内核二进制或日志。

## 3. 实验内核产物与独立静态验收

| 产物（私有 out，不提交二进制） | 大小 | SHA-256 / 结果 |
|---|---:|---|
| `out/vmlinux-t62-teei-full` | 324,755,440 B | `921e6fc7aba3f6a1a3cd2102cee3b12dba19d1a56b2e66df386983476b1d42f0` |
| `out/Image-t62-teei-full.gz` | 11,212,059 B | `869eeb9c9881d29f31dfcf2a4eee6fbaaed8619ca726cc155d1e3b2d2c045f41` |
| `out/t62-teei-full-System.map` | 6,755,365 B | `b995d479458ac9868a1a9be5a71d90dada1f1845aa6b15bce0e3da9aa30e936b` |
| 解压 raw `Image` | 31,432,712 B | `23b6c6c27273ddf55343ad3b070654e839afcc1aceec18f68cbceef0d8bdba4a` |

主代理独立运行现有 `scripts/verify-kernel-image.py` 对实验产物做只读静态校验，返回码 `0`：

- vmlinux 中 good DTB 出现 1 次，解压 Image 中 good DTB 出现 1 次；
- 内嵌 DTB 与已验证 `out/dandelion-t56-override.dtb` 匹配；未出现此前错误的 QEMU virt DTB；
- gzip 解压成功且 raw Image SHA-256 与上表一致；
- banner 为 Linux `6.12.97-gf9211ef4472f-dirty`，clang/LLD 18.1.3；最终 `MAKE_RC=0`，`.version=73`，vmlinux/解压 Image 均含完整 `#73 SMP PREEMPT Sun Dec 20 21:44:00 CST 2026`。
- 构建代理的 `llvm-nm` 计数：已链接 83 个 TEEI/tz 驱动符号、27 个 `isee_*`/`tee_client_*` 符号；五处 TEEI 系 initcall 及 `isee_tee`、`tz_vfs`、`ut_keymaster` 字串可见。仅证明链接产物含实现，不证明 initcall 在运行期成功。

`System.map` 真实包含厂商 TEEI 关键符号，例如：

- `tee_client_open_context`（T，已链接导出）
- `teei_new_capi_init`、`teei_client_init`、`teei_init_task_link`
- `tz_vfs_llseek/read/write/ioctl/open/release`
- `soter_driver_init`

因此本轮不再只是零散 `.o`：实验构建已把这些对象在内核级链接并形成可校验的 ARM64 Image。但仍不能由符号存在推断初始化顺序、设备注册或 SMC 通信正确。

## 4. 未验证边界与风险

1. **未运行。** 未做 QEMU 启动，更未刷机；`.version=73`、good DTB 和符号存在不代表内核能成功启动。
2. **实验性互斥通用 TEE。** 为消除重名临时不构建上游通用 TEE/OPTEE，仅保留厂商 TEEI；这对其他子系统有配置影响，后续需更干净的符号隔离/Kconfig 设计并验证。
3. **TEEC 内核侧路径仅通过编译。** `tee_client_api.c` 旧 `set_fs` 去除后，vendor ioctl 的 usercopy 与内核栈地址之间仍存在语义风险；不能将“已链接”理解为 TEE 客户端运行正确。
4. **平台接口与固件完全未测。** Soter 所需 `microtrust,shared_mem` reserved-memory、TZ 共享内存、SMC conduit、secure-world 固件入口、TEEI300 与 MT6762 的真实兼容性尚未验证。当前镜像仅使用原有 DTD/ramdisk 基线，未为 TEEI 新增任何 reserved-memory。
5. **没有生成 boot 候选。** 实验 Image 存在私有 out，未打包，不属于可刷机系列；下一次离线步骤应先做 QEMU/静态初始化风险审计，确认不会在早期访问不存在的共享内存或引入未定义行为后，才考虑受控真机验证授权与回滚计划。

**结论：TEEI300 已在 ACK6.12 工具链上完成从源码回移到全部对象编译、再到受控配置下全内核链接的实验里程碑；这仍只是离线可构建性证据，距离 TEE 可用和 Android FBE 解锁还有运行期初始化、共享内存/固件、安全边界与硬件验证多个阶段。**
