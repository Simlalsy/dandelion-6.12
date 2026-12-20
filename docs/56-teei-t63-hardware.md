# T63：真机进入 Microtrust TEEI 启动流程，Android 停在用户存储初始化

测试对象为 Redmi 9A 当前安装的 Android 13 ROM。`#74` 内核首次在这组实验中打印 `TEEI_BOOT_OK`，`vdc … enablefilecrypto` 退出 0；但内核客户端初始化连续失败 22 次，随后 `vold` 报告版本不匹配，`init_user0` 退出 25。**本轮没有证明用户数据已解锁、Keymaster 功能正常或 Android 已启动完成。**

## 平台改动与归因

- 以 [T62 r3](54-teei-full-kernel-link-with-upstream-tee-isolation.md) 的独立实验内核为基线，应用 [设备树补丁](../patches/t63-teei-platform-dt.patch)（`0a0db92`）。保留 T61z 的 24,650 B 诊断 ramdisk；没有改动当前 ROM 的 init 或密钥检查逻辑。
- `soter-shared-mem` 请求 6 MiB `no-map`、2 MiB 对齐，分配范围 `[0x40000000,0x90000000)`；`utos` 描述 SPI 249/250 上升沿。当前驱动只取第 0 个 IRQ，不能由设备树断言两路都工作。
- **两份 FDT 作用不同。** `arch/arm64/kernel/setup.c` 先调用 `arm64_memblock_init()`，由 `arch/arm64/mm/init.c` 扫描启动加载器传入的 284,225 B FDT 并预留内存；[T47 切换](../patches/bringup_fdt_override.c) 在 `unflatten_device_tree()` 前才换成 32,404 B 内嵌板级树。早期日志确认 `microtrust,shared_mem` 初始化并预留 6144 KiB；不能把早期分配归因于晚切换的内嵌节点。此轮也没有只改 IRQ 或只改内存的实机对照。
- `vmlinux` 与解压 Image 各含一份新 DTB，boot 结构校验 11 项通过。`#74` 的四项 QEMU 回归使用 virt 的设备树，缺少 Microtrust 平台资源，只验证通用启动和拒绝路径，与[前一轮冒烟测试](55-teei-qemu-smoke-without-microtrust-dt.md)同样不能代替实机。

## 同一次启动的时间线

下表为活动内核控制台的相对时间。标记和命令退出码各自只证明所在步骤。

| 秒 | 实际观察 |
|---:|---|
| 4.740 | T61z 外层探针创建的五张 dm-linear 表 `active_ro=5`；不是原生 Android first-stage 已接管挂载的证明。 |
| 7.470–7.966 | 七个真实 ext4 分区的最终挂载均成功。 |
| 8.240–8.270 | init 依次请求启动 `teei_daemon`、`keystore2` 和 Beanpod Keymaster。 |
| 8.814–8.821 | 依次出现 Stage1、NQ、驱动共享内存、CAPI、Load TEES 及 `TEEI_BOOT_OK`。驱动内部的 `Keymaster Unlocked` 标记不代表用户已解锁。 |
| 8.822–8.859 | 批量加载驱动可信应用（TA）时出现 22 条 `TEE_IOC_SET_HOSTNAME failed` 和 22 条 `failed to initialize context 0xffff0008`。这不是已确认的 22 个独立 TA 故障。 |
| 12.213–12.215 | F2FS 最终 `__mount(userdata→/data)=0`，fs_mgr 识别文件加密。仍有 inline encryption 不支持与 quota tracking `-3` 警告。 |
| 12.232–12.236 | 两次 `ctl.interface_start` 未找到 Keymaster 4.0 默认接口的服务声明；单凭这些请求不能判断 HIDL 注册状态。 |
| 12.366 | `vdc --wait cryptfs enablefilecrypto` 退出 0。 |
| 12.475–12.480 | `vold` 报告与 Keystore 的 `earlyBootEnded` 通信错误 `-129`；`keystore2` 退出 1。外层 `vdc keymaster earlyBootEnded` 虽退出 0，仍有内部错误。 |
| 12.968–12.977 | `vold` 报 `Version mismatch, expected 1`；`vdc --wait cryptfs init_user0` 退出 25。init 以 `init_user0_failed` 请求进入恢复模式。 |
| 12.982–13.043 | 内层私有 `/dev` 缺少 `by-name/para`，设置 bootloader message 失败；随后出现 `InitFatalReboot: signal 6` 和重启请求。 |
| 15.263 | 诊断 PID 1 退出触发预期 panic，`Comm: iS01` 表示内层进程以 SIGHUP 收束。不是 23 秒超时，未见旧的 `lmkd` critical 链或内核 Oops。 |

Android 13 参考源码将用户存储初始化失败映射为 `vdc` 退出码 25。版本检查失败、Keystore 通信异常和内核 TEEC 客户端报错是三项不同观测；尚不能确定它们有同一原因，更不能据此断言密钥损坏。该次只看到相关 rc 被解析，没有 Zygote、SurfaceFlinger 或 bootanim 的实际启动记录。旧 `t57-console.py` 验收因缺少 `HOLD pid=1` 返回 1，并非全项通过。

## 写盘和恢复边界

本轮向 `boot` 写入 5,553 个 2,048 B 块，完整分区回读与预测一致。约 542.2 秒后首次再次看到 recovery，原因字符串 `reboot_longkey`，pstore 为空；中途复位次数、是否有人工干预均未观测。**测试 boot 留在 T63，没有恢复为 T61z**，recovery、vbmeta 的回读哈希仍与各自基线一致。

诊断程序的五张映射只读，不代表整个启动只读。真实 init 以读写方式挂载七个 ext4 分区及 F2FS `/data`，`fsck.f2fs` 运行约 3.523 秒，更新了超级块、检查点和 nat_bits 等元数据。没有数据完整性、可恢复性或加密状态不变的保证。

## 私有产物索引

| 对象 | 字节 | SHA-256 |
|---|---:|---|
| 板级 DTB | 32,404 | `877a00d37632f6a888ff8cd9c4cd69cb6a441fdcb112ec95b776c35b2503c2c6` |
| `#74` Image.gz | 11,213,777 | `2fe9d8181f44657b8049258ff36e7b759f7c97c1ee61be4c3d9d72f72ee5d84d` |
| boot 候选 | 11,372,544 | `3db86017dbe39dc04b29b31c2312bd61e2e49341e79fc99ad01c0a6555c013f6` |
| 完整 boot 回读 | 67,108,864 | `f286eabce9bdee3f1daa1be4a163dd9e97a0f634540ceff84cde533c667cd35a` |
| expdb | 20,971,520 | `1ab501ac084d3bc4dd0efe94b9c0c7d7ffd3adea62b0fb1d882a85cc9a9f275e` |
| 活动控制台（1,674 行） | 145,895 | `88fedf9bfb593a1b41342a90210d5de0c698d390a85dcee16c83b3c56f79d07d` |
