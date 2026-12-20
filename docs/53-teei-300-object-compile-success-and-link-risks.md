# T62 第二轮：TEEI 300 全部 26 个对象编译通过；尚未全内核链接或运行

**状态：**独立离线实验树的编译里程碑。26 个 TEEI300 对象编译成功并归档为 `built-in.a`，但未链接进完整内核、未生成 boot、未刷机。通过编译不等于 TEE 接口、共享内存、安全世界调用或 Keymaster 可用。

## 1. 实验隔离与构建范围

- 实验树：`/root/src/ack-6.12-t48-teei`（独立复制）；已验证 `#70` 主树、T61z 测试 boot、recovery/vbmeta 基线均未改。
- 编译：`ARCH=arm64 LLVM=1`，clang 18 / lld，实际执行 `make ARCH=arm64 LLVM=1 -k -j1 drivers/tee/teei/`，最终返回码 `0`。
- 配置未切换为最小集合：仍使用 `out/t62teei.config`，SHA-256 `f392142dda2b3fcde96fb600a19def00f9d6a28810c63890ee889e58c2a17808`；相对 `#70` 启用七个 `MICROTRUST_*` 项，FP、TZ_LOG 仍为 y，上游 `TEE/OPTEE` 仍保留。
- 最终补丁已纳入仓库：[patches/t62-teei-port-r2.patch](E:/dandelion-6.12/patches/t62-teei-port-r2.patch)，8,577 B，SHA-256 `34826b7bd4f4b14a5eb17d33d76dc519ba87001850d7f2fd108663c88c2b5b34`。它仅含 13 个厂商文件的适配与 2 个父级 TEE 接入文件差异，不含完整原厂源码、对象文件或二进制。

## 2. 已实施的最小机械适配

| 文件/位置 | 适配内容 | 6.12 原因 |
|---|---|---|
| `common/include/imsg_log.h` | `now_ms()` 使用 `timespec64 + ktime_get_real_ts64()`；按 `tv_sec*1000000 + tv_nsec/1000` 换算毫秒 | `timeval/do_gettimeofday` 已删除 |
| `tz_driver/include/teei_id.h` | cache flush 改 `dcache_clean_inval_poc(start,end)` | `__flush_dcache_area` 已移除 |
| `tee/tee_core.c`、`teei_client_main.c`×2、`vfsFun.c`、`fp_func.c`、`ut_keymaster.c` | 六处 `class_create(THIS_MODULE,name)`→`class_create(name)`，保留 ERR_PTR 处理 | class_create 改为单参 |
| `tee/soter/core.c` | 删除 `MODULE_SUPPORTED_DEVICE("")` | 过时模块元数据宏已删除 |
| `tee/soter/optee_msg.h` | 尾零长 `params[0]`→灵活数组 `params[]` | 保持前置字段偏移和 `OPTEE_MSG_GET_ARG_SIZE` 公式，避免数组越界警告 |
| `tz_driver/tz_log.c` | 增加 `<linux/panic_notifier.h>` | 补 panic notifier 声明 |
| `tz_driver/teei_client_main.c` | 删未用 timeval 和旧 kthread worker 宏；remove 回调返回 void；局部声明并初始化 cpumask | 旧 kthread/驱动回调/栈 mask 问题 |
| `tz_driver/backward_driver.c` | `timespec64`；单调时钟改 `ktime_get_boottime_ts64`，实时时间改 `ktime_get_real_ts64` | 旧时间 API 已删除 |
| `tee/tee_core.c:300` | 合法直落增加 `fallthrough;` | 现代编译器要求标注 |
| `tee/tee_shm.c` | ≥6.12 不再填已删除的 `.map`，保留 `map_dma_buf/unmap_dma_buf/release/mmap` | dma-buf ops 字段变更 |
| `tee/tee_client_api.c` | ioctl/teec_open_dev 去掉无意义 set_fs 包裹；`__close_fd`→`close_fd`；一处合法直落 `fallthrough;` | 旧 uaccess/fs API 移除 |
| `drivers/tee/Kconfig`、`Makefile` | 接入厂商 TEEI Kconfig 与对象 | 实验树集成 |

## 3. 逐轮真实编译证据

| 轮次 | 日志（私有构建记录） | 结果 |
|---|---|---|
| 原始首轮 | `out/t62-teei-firstbuild-j1-original.log`，SHA `66443ab7…` | 26 对象全失败，公共头/API 差异 103 条诊断 |
| 批次 1 后 | `out/t62-teei-secondbuild-j1.log`，SHA `8012520d…` | 21/26 对象通过；余下 `tee_core`（fallthrough）、`tee_shm`（.map）、`tee_client_api`（旧 fs API）、`teei_client_main`（mask）、`backward_driver`（旧时间） |
| 批次 2 后 | `out/t62-teei-thirdbuild-j1.log`，SHA `d7766b7a…` | 上述前四者通过；只剩 `tee_client_api.c:408` 未标注 fallthrough |
| 最终 | `out/t62-teei-fourthbuild-j1.log`，SHA `0c244a51…` | `tee_client_api.o` 编译通过，归档全部 built-in.a，`MAKE_RC=0`，0 个编译错误 |

最终成功的 26 个对象共 2,902,672 B：`tee/` 6 个（含 `tee_core/tee_shm/tee_shm_pool/tee_client_api/soter core/call`），`tz_driver/` 14 个，`tz_vfs/` 2 个，`teei_fp/`、`ut_keymaster/`、`tz_dcih/` 合计 4 个。它们是真实 clang 生成的对象，不是桩造的日志。

## 4. 尚未跨过的关键边界

### 4.1 全内核链接与重名符号

尚未执行完整 `Image.gz`/`vmlinux` 链接。静态核对已发现 TEEI `tee_core.o` 与 ACK 上游 `drivers/tee/tee_core.o` 有六个重名导出：

- `tee_client_open_context`
- `tee_client_close_context`
- `tee_client_open_session`
- `tee_client_close_session`
- `tee_client_invoke_func`
- `tee_client_get_version`

当前配置两者都启用，直接全内核链接预计冲突。下一步需在实验配置/补丁中协调上游 TEE/OPTEE 与厂商 TEEI 的互斥或符号隔离，然后真正链接验证；不能仅凭对象编译推断链接成功。

### 4.2 `tee_client_api.c` 仅恢复编译，不保证内核侧调用正确

该文件的旧 `set_fs(KERNEL_DS)` 包装被去掉后，vendor `tee_core` 的 ioctl 处理仍可能对传入参数使用 `copy_from_user/copy_to_user`。这些内核栈指针在现代内核下可能得到 `-EFAULT`。不能简单改成 `memcpy` 绕过，否则普通用户传递的非法地址可能被内核解引用。未来应让内核侧 TEEC 走直接内核 API，或提供明确的受信任内核入口并经测试；目前的编译通过绝不代表该路径运行正确。

### 4.3 运行期依赖完全没有验证

- TEEI `soter` 依赖 `microtrust,shared_mem` reserved-memory；当前启动 DTS 是否具备、TZ 固件和 SMC conduit 是否兼容均未检查或测试。
- `DYNAMIC_CORE` 未启用；本构建针对静态 TEEI300 路径，不代表其他版本/配置。
- 没有加载过 `.ko`，没有生成或启动 TEE 内核。要确认 `/dev/isee_tee*`、`/dev/tz_vfs`、`teei_daemon`、Beanpod 与 keymaster/FBE 进展，后续仍需解决链接、DTS/共享内存、启动顺序，并在充分静态验证后才讨论独立真机候选。

## 5. 结论

**本轮真实进展是编译可行性：Blossom 4.19.325 TEEI300 经最小机械适配后，26 个对象均在 ACK 6.12 工具链下编译成功并归档。** 这显著缩小了未知范围，但当前仍是一个未链接、未运行、内核侧 TEEC 路径有已知语义风险的实验补丁，不是可刷机 TEE 驱动，更不是 Android 加密已解决。下一步优先处理全内核符号冲突与实际链接错误。
