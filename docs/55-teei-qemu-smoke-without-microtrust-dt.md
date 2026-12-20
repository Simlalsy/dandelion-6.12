# T62 离线 QEMU 冒烟：TEEI300 `#73` 可在 QEMU virt 到达诊断用户态；无 Microtrust DT 时按预期缺共享内存

**状态：**独立 QEMU virt 离线冒烟与源码静态审计。未刷入真机，未做 MTK TrustZone/TEE 验证，不生成或发布真机 boot。QEMU-only 测试镜像、串口原文均私有，不提交二进制或原始日志。

## 1. QEMU-only 镜像与有界测试

- 内核是上一阶段独立实验树生成的 `#73 SMP PREEMPT Sun Dec 20 21:44:00 CST 2026`；以 T61z boot 为模板、保持其 ramdisk `24,650 B` 与 DTB/trailing，仅用于 QEMU。
- 私有测试包 `t62-teei-qemu-smoke-boot.img`：**11,370,496 B**，SHA-256 `b9fe5b022f66d0030d20aaa11c493aeee7b18200a282b641f990a5ebe6f7997d`。包装结构校验 11 项通过；**它不是真机候选**。
- 私有 runner 复用现有 `scripts/qemu-t57.py` 的官方 fixtures/判定，每次设置 32 秒 deadline、`-no-reboot`，结束或超时后 terminate→wait→kill fallback，复查 QEMU 残留进程为 0。
- 第一轮 runner 自测出现三例 FAIL，原因是私有 runner 初始漏做 fixture 注入；修正后完整重跑的四个正式结果如下。首轮是测试装配问题，不计作内核失败。

## 2. 四组正式 QEMU 结果

| 合成场景 | 实际观察（原始串口私有） | 串口字节/SHA-256 前缀 | 判定 |
|---|---|---|---|
| clean | 五个合成 ext4 挂载成功；`T57: DONE mounted=5 init=1`、`HOLD`、2 秒后 `EXIT`，随后预期诊断 panic | 58,010 B / `aa4be8ffd8ad1f38…` | PASS |
| metadata 损坏 | `T57: REJECT metadata ret=-1`，mounted=0，正常 HOLD/EXIT/预期 panic | 36,434 B / `78de3f9d4bdfc476…` | PASS |
| ext4 损坏 | `T57: REJECT ext4 ret=0`，mounted=0，正常 HOLD/EXIT/预期 panic | 36,752 B / `356006925ff5813d…` | PASS |
| 无块设备 | `T57: REJECT device ret=-1`，mounted=0，正常 HOLD/EXIT/预期 panic | 34,614 B / `42b335c6af6c0629…` | PASS |

clean 的串口由主代理独立回读确认：

- 真正的 `#73` banner（Linux 6.12.97，clang/LLD 18.1.3）；
- `T57: MOUNT` 五个合成 ext4、`DONE mounted=5 init=1`、`HOLD pid=1`、`EXIT … after_s=2`；
- 没有 `Oops`、`BUG:`、`Internal error` 或非预期的内核 warning；末尾 panic 是 T61 诊断程序有意退出 PID 1 的预期结果；
- 串口有 QEMU 双重输出重复行，因此不要把每条日志按出现次数解释为多次事件。汇总判定来自官方 marker 检查，不是重复行计数。
- QEMU clean 已见 T59 binderfs/selinuxfs/dm-control 基础检查及 T61 既有探针标记；没有运行真实 Android init、TEE TA 或 Beanpod。未跟踪固件调用，不能据此断言所有路径零 SMC。

汇总记录 `t62-teei-smoke-summary.log`，2,758 B，SHA-256 `35edee29da4724ac798b37b2e10fda7f9e115a94c771c307f947978ee6023073`（私有 out；上述哈希由独立回读确认）。

## 3. TEEI 在缺失 Microtrust DT 的 QEMU 中做了什么

四组串口均出现同一早期日志，例如 clean：

```text
[    0.671414] soter: [tz_driver][ERROR]: cannot find reserved memory in device tree
```

之后系统继续到用户态诊断结束；**未观察到 TEEI initcall 挂死或 Oops**。这条日志只证明 Soter 初始化因 DT 缺共享内存而失败，不证明 `/dev/isee_tee0`、`/dev/tz_vfs`、`/dev/ut_keymaster` 已创建或驱动就绪。QEMU 串口未见更多 TEEI 设备注册日志，符合“缺少 Microtrust 平台资源”的预期。QEMU 的 T61Z 五 DM 仅 `CREATE` 成功、`LOAD` 因 fixture 无对应真实块设备返回 ENXIO，属于虚拟 fixture 边界，不改变 T61z 真机 active_ro=5 的实证。

## 4. 静态初始化/固件风险审计（尚未在硬件验证）

### 4.1 启动早期：单核 QEMU 未覆盖的多核路径

**后续复核（T63/T64）：** 不能从 Soter 的缺 DT 返回推导出所有 initcall 都不会调用安全固件。`tz_driver/teei_client_main.c` 定义了 `TEEI_SWITCH_BIG_CORE`；在 `CONFIG_MICROTRUST_DYNAMIC_CORE` 未启用且 CPU 6 在线时，`teei_client_init()` 可以先调用 `teei_move_cpu_context(6, 0)`，再通过 `teei_secure_call(N_SWITCH_CORE, …)` 发起 SMC。已在 `#74` 的链接产物核实这个条件分支；这不是固件返回值的实机追踪。此处单核 virt 测试没有覆盖该分支，用户态超时和 SIGKILL 也不能保证收回不返回的固件调用。

- 子系统 `tee_init` 创建 class/chrdev；后续 device initcall 顺序为 `soter_driver_init` → `teei_client_init` → `vfs_init` → `fp_init` → `keymaster_init`。这些入口主要注册设备、线程；早期 OF 检查仅在 Soter 的 `shared_mem_pool_setup()` 查 `compatible="microtrust,shared_mem"`。
- 无该节点时，`soter_config_shm_memremap()` 返回 `-EINVAL`，`soter_driver_init` 路径退出、不发 SMC；有节点时它会 `ioremap_cache(base,size)` 并登记共享池，再注册 `isee_tee` 设备；**这本身仍没有固件握手**。
- `teei_client_init()` 注册 `microtrust,utos` 平台 driver；仅 DT 匹配后 probe 才取第 0 个 IRQ 并请求中断。缺 `utos` 则驱动不运行；如果未来节点存在但缺 `interrupts`，现有代码对负 IRQ 检查不足，属中风险，须适配/核对。

### 4.2 用户态触发后：高风险，QEMU 无法证明安全

- `teei_secure_call()` 直接 `arm_smccc_smc()` 并只取 `res.a0`，没有读取或校验 PSCI conduit/固件能力；QEMU 的 generic PSCI 并不实现 Microtrust handler。
- `teei_config_ioctl(TEEI_CONFIG_IOCTL_INIT_TEEI)` 会进入 `init_teei_framework → boot_stage1 → down(&boot_sema)`，后续路径经 `switch_queue → irq_register` 调 `teei_smc()`；若固件返回不支持/未知，`ut_smc_handler` 的 default 分支直接退出，却无人 `up(&boot_sema)`，调用线程可能永久阻塞。图像加载或 forward call 也可能等永久不回的固件。
- 缺共享内存时 `teei_new_capi_init()` 返回 `-ENOMEM`，`teei_capi_ready` 未置位、设备初始化无法完成；若补上节点但固件实际不通，`/dev/isee_tee0` 存在而 `soter_open()` 等共享池登记完成，HAL/守护进程同样可能卡死。
- TZ 驱动无硬编码共享物理基址或 Linux IRQ；从 DT 读 base/size、用 DMA 页物理地址交固件。硬编码的是 CPU context ID 与 SMC 功能号，不保证与原厂 ATF/secure world 对 ACK6.12 的调用约定一致。

### 4.3 原厂 DTS 线索（仅参考，未加入当前树）

- 原厂 4.19 `mt6765.dts` 有 `microtrust,shared_mem` 节点：`no-map`、size 线索 `0x600000`，以及分配范围等参数；也有 `compatible="microtrust,utos"` 节点与两个 GIC SPI IRQ 线索。安全视频/相机配置可能有不同 shared-mem size/alignment，需核对本机实际固件配置，不能盲抄一个尺寸。
- 当前 ACK 实验树 `dandelion.dts` 只有 ramoops reserved-memory，**未添加任何 `microtrust,shared_mem` 或 `utos` 节点**，所以 QEMU 的行为符合当前 DT。原厂资源是否可与主线内存保留、SMC conduit、固件互操作尚未设计或验证。

## 5. 结论与下一阶段门槛

**本轮真实进展：`#73` TEEI 实验内核在 QEMU virt 完成启动并到达受控诊断用户态，四组官方检查全部通过；缺 Microtrust DT 时只观察到预期的 Soter 共享内存缺失日志，没有早期 initcall 崩溃。** 这只证明在缺少平台节点的 QEMU 环境里的基线兼容性，不是 TEE 或真机启动验证，也不能证明给 DT 添加节点、Linux 驱动和固件真正握手后安全。

下一阶段应先根据本机原厂 DT/驱动参数和固件能力评估最小 reserved-memory 与 IRQ/SMC 配置，补足现代只读/保留内存接口及锁等待超时/失败流程，再设计离线可观测的受控 QEMU/真机验证。任何真正的真机 TEE 调用都涉及未知固件行为和潜在永久等待，须在明确授权、可恢复性及更充分的静态审查后才讨论；当前不从 QEMU PASS 外推 TEE 可用或 FBE 解锁。
