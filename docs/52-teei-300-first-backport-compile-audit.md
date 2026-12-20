# T62 离线试编译：Microtrust TEEI 300 首次接入 ACK 6.12 的真实错误清单

**状态：**只完成独立实验树的源码接入与原始首轮编译；尚未进行 API 适配，未生成可加载候选，未刷机或修改设备。本报告是离线编译结果，不是 TEE/keymaster 可用的证据。

## 1. 实验隔离与集成

- 已验证的 `#70` 构建树保持不变；另复制至 `/root/src/ack-6.12-t48-teei`（约 4.4 GB），未改动主树配置或设备。
- 从较新的 Blossom 4.19.325 树复制完整 `drivers/tee/teei/`（含父 Kconfig/Makefile 与 300 实现）：105 个文件、18,369 行、478,212 B，清单保存为私有构建记录 `out/t62-teei-source-files.txt`。
- 实验树仅在 `drivers/tee/Kconfig` 增加 `source "drivers/tee/teei/Kconfig"`，在 `drivers/tee/Makefile` 增加 `obj-$(CONFIG_MICROTRUST_TEE_SUPPORT) += teei/`。两项差异保存为 `out/t62-teei-integration-only.patch`（484 B）。
- 未跟踪源码未被提交到主仓库，原厂二进制亦未提交。

## 2. olddefconfig 与配置边界

以已验证 `#70` 配置为基线，在实验树运行 `olddefconfig` 成功。相对基线新增：

- `CONFIG_MICROTRUST_TEE_SUPPORT=y`
- `CONFIG_MICROTRUST_TEE_VERSION="300"`
- `CONFIG_MICROTRUST_TZ_DRIVER=y`
- `CONFIG_MICROTRUST_VFS_DRIVER=y`
- `CONFIG_MICROTRUST_KEYMASTER_DRIVER=y`
- `CONFIG_MICROTRUST_FP_DRIVER=y`（本轮试验配置包含）
- `CONFIG_MICROTRUST_TZ_LOG=y`

`DYNAMIC_CORE`、tests、unittest、debug 未启用；上游 `TEE=y`、`OPTEE=y` 仍保留。配置记录为 `out/t62teei.config`（SHA-256 `f392142d…`）及差异 `out/t62teei.config.diff`。

**尚未解决的结构风险：**TEEI 自带 `tee/tee_core.c` 会导出 `tee_client_*` 等符号，与上游 TEE 子系统存在重名可能；链接阶段预计会暴露，当前仅处于编译阶段。后续宜评估最小集合，关闭当前不必要的 FP、TZ_LOG 依赖，并处理与上游 TEE 的符号/入口关系。

## 3. 实际试编译结果

在实验树执行真实内核编译，保留两种日志：

- `out/t62-teei-firstbuild.log`：并行首轮，输出交错；
- `out/t62-teei-firstbuild-j1-original.log`：`-k -j1` 干净逐文件记录，3521 行，SHA-256 `66443ab7…`。

TEEI 的 **26 个对象编译均被尝试，但首轮没有成功对象**；公共日志头 `imsg_log.h` 的旧时间 API 几乎拖累所有源文件。这属于预期中的 4.19→6.12 API 差异，不是证明驱动无法回移。

### 3.1 第一批真实错误（按影响范围）

| 源位置 | 6.12 编译诊断 | 适配方向（尚未实施） |
|---|---|---|
| `common/include/imsg_log.h:41,43` | `struct timeval` 不完整；`do_gettimeofday` 未声明。日志中该头被大量文件包含，是首要批处理点 | 改用 `struct timespec64`、`ktime_get_real_ts64()` 等现代时间接口，同时调整格式化字段 |
| `tz_driver/include/teei_id.h:93` | `__flush_dcache_area` 未声明（架构内部接口已变化） | 改用 arm64 现行 cache maintenance API，核对参数与范围 |
| `tee/tee_core.c:1056`、`tz_driver/teei_client_main.c:833,1054`、`tz_vfs/vfsFun.c:282`、`teei_fp/fp_func.c:211`、`ut_keymaster/ut_keymaster.c:157` | `class_create()` 仍传 `THIS_MODULE` 与名称两参，6.12 只接受名称 | 六处机械改为单参 `class_create(name)`，保持设备名/权限逻辑不变并用编译复核 |
| `tee/tee_client_api.c:33–79` | `mm_segment_t`、`get_fs/set_fs/KERNEL_DS` 已删除；`__close_fd` 未声明 | 去掉 set_fs 地址空间切换，按现代内核 copy/文件 API 处理；重新选正确 fd 关闭接口 |
| `tee/tee_shm.c:109` 附近 | `dma_buf_ops.map` 字段已不存在 | 按 6.12 dma-buf ops 映射回调重构，检查 mmap 路径 |
| `tee/soter/core.c:280` | `MODULE_SUPPORTED_DEVICE("")` 已删除 | 移除过时模块别名声明，或用版本条件保护 |
| `tee/soter/call.c:249–255` | `struct optee_msg_param params[0]` 被 `-Werror,-Warray-bounds` 报索引越界 | 采用正确 flexible-array/布局声明或禁用局部错误，确保 ABI 大小不变 |
| `tz_driver/backward_driver.c:113–129` | `struct timespec/timeval` 不完整；`get_monotonic_boottime/do_gettimeofday` 不存在 | 改用 `ktime_get_boottime_ts64`/real API，核对安全计时语义 |
| `tz_driver/teei_client_main.c:188–189,197,991,1109–1110` | timeval 全局暂定定义；`DEFINE_KTHREAD_WORKER` 已无；remove 回调返回类型不兼容；`mask` 未声明 | 更新 kthread 创建/停止、platform driver remove 签名；动态 cpumask 选择现行 API 或明确关闭对应特性 |
| `tz_driver/tz_log.c:288,319` | `panic_notifier_list` 缺声明 | 评估显式包含对应头或改用现行 panic notifier 注册；不得只凭符号存在就认定语义相同 |

### 3.2 其他已由静态审计预见、待后续轮次处理

- 厂商 TEEI 与上游 TEE 的导出重名需实际链接验证并隔离；即使全部对象编过，也不等于可链接或可安全启动。
- `soter`/`tee_core` 依赖平台共享内存、reserved-memory 与厂商 secure-world SMC 协议；ACK 现有 DTS 与固件接口尚未验证。
- 编译通过只说明 ABI 匹配；从设备枚举、open、会话、SMC 调用、TA 加载到 Keymaster 注册与 FBE 仍有独立硬件边界。

## 4. 本轮结论与下一步

1. **已取得具体进展：**从“源码可能存在”推进到独立树集成、Kconfig 生效、真实编译 26 个 TEEI 对象并取得逐文件错误。实验树和日志保留供下一轮直接修改。
2. **当前尚未适配：**本报告列举的是原始首轮错误与适配方向，不能写成已修复或已编过。
3. **下一步顺序：**先批量修公共头 `imsg_log.h` 与 `teei_id.h` 使多数文件进入语义错误筛选；再处理 `class_create`、time API、tee_client/TEE shm；随后收敛最小配置、解决重名与链接，最后才讨论设备树共享内存和真机候选。
4. 设备保持原厂 recovery、T61z 测试 boot 和原厂 recovery/vbmeta 基线；本轮无 ADB 写入、无刷机。
