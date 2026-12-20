# T67 真机记录：空尾共享内存引用修复，TEE 加载与用户存储仍未完成

**测试日期：** 2026-12-20（UTC+8）。**对象：** Redmi 9A 当前安装的 Android 13 ROM。**内核：** ACK `android16-6.12`，`6.12.97-gf9211ef4472f-dirty #79`。

**结论：** 这是首次在真机验证空尾共享内存引用修复的记录。`/data` 挂载、F2FS 初始化和部分 Android 初始化步骤成功，但 **TEE 驱动加载仍大量失败，`init_user0` 仍失败，未到 `boot` 阶段，更没有桌面或开机动画**。

## 本轮只改了什么

T67 在 [T64 内核客户端](57-teei-kernel-client-and-loader.md) 的基础上修改 `drivers/tee/teei/300/tee/tee_client_api.c` 的一行逻辑。共享内存引用的边界检查保持原样，调用方看到的 `offset`、`size` 不变。差别只在发给下层 Soter 的内部描述：

```diff
- param->u.memref.shm_offs = offset;
+ param->u.memref.shm_offs = offset == shm->priv->size ? 0 : offset;
```

对于从对象末尾开始的正常空区间，长度仍为 0，但内部地址从对象末尾移到对象开头。Soter 的地址转换函数 `isee_to_msg_param()` 会对零长度引用也调用 `isee_shm_get_pa()`，而后者不接受 `offs >= shm->size`。此前主机模拟后端放宽了这个条件，因此旧的客户端测试没有暴露真实转换函数的拒绝；修正模拟后，原版在输入、输出、双向三种类型各有一个合法空尾用例返回 `EINVAL`，修复后 24 个边界用例中 15 个合法引用全部通过，9 个越界请求仍在客户端被拒绝。

- **增量补丁：** [`patches/t67-teei-empty-memref.patch`](../patches/t67-teei-empty-memref.patch)，1 个文件，+2/-1 行；提交 `bfea4b2`，仅作用于已有 TEEI 树，不是可独立应用到上游内核的补丁。
- **配置：** 与 T66 `#78` 相同，没有新增 Kconfig 选项；没有修改驱动加载计数、版本检查、SELinux、文件系统或 Android 用户态。
- **静态验证：** 24 个真实 Soter 转换往返用例；原有客户端 9 组 526 项检查；原有加载器模拟 30 个请求及错误注入。`vmlinux`、解压 Image 各含一份 32,404 B 的 T63 板级树，旧 QEMU virt 树命中 0；四组无盘启动及坏盘拒绝回归通过。

## 一次实机启动：只记录原始日志可见的步骤

时间取活动内核控制台的相对秒数，不是墙钟。下表只取关键节点，不能把相邻两个标记当作因果证明。

| 相对时间（秒） | 实际证据 | 说明 |
|---|---|---|
| 4.25–4.62 | `T61Z` 五项只读 DM；`T61I` `wait_rounds=230 timeout_ms=23000` | T61z 的运行时 sysfs 设备号与 T61v 用户态基座仍在；DM 映射由外层探针预先建立，不是原生 Android first-stage。 |
| 4.968–5.031 | SELinux `enforcing=1`；`init: init second stage started!` | 真实策略被接受并处于强制模式。 |
| 6.738–7.156 | `lmkd`、`vold` 发出启动请求 | “starting”不表示服务已就绪或常驻。 |
| 7.258–7.653 | metadata 等七个 ext4 分区完成挂载；`--early` 用时 **486 ms**，成功 | 日志有真实 ext4 挂载与文件系统操作；不是纯只读检查。 |
| 8.248–8.344 | F2FS 检查更新超级块；Mounted checkpoint `18a4671e`；`__mount(userdata→/data,f2fs)=0: Success`；`/data is file encrypted` | 与 T61w/T63 一样，内核挂载成功只代表文件系统层可用。 |
| 8.348 | `--late` 用时 **345 ms**，成功 | 用户态仍需完成加密初始化、解锁与数据目录准备。 |
| 8.415–8.771 | `vdc --wait cryptfs enablefilecrypto` 退出 **0** | 只说明该命令返回成功，不能外推用户 0 已解锁。 |
| 8.473–8.571 | `TEEI_BOOT_OK`；开始加载驱动 TA；`Unexpected interrupt (irqnr 154)`；`TEEI load requests=22 failed=21` | 固件启动完成与用户态驱动 TA 加载是两件事。22 个请求中 21 个计为失败，剩下的一个也不能据此认定已就绪。 |
| 8.879 | `keystore2` 退出 1；`vold: Communication with Keystore earlyBootEnded failed error: -129` | Keymaster/Keystore 链仍未正常工作。T63 的相关问题并未被这行小补丁解决。 |
| 9.338–9.343 | `vold: Version mismatch (expected 1)`；`init_user0` 退出 **25** | 用户存储初始化失败的直接近因。版本不匹配与 TEE 加载失败可能相关，但目前没有实验证明二者同源，也不能据此断言密钥已损坏。 |
| 9.348–9.360 | init 请求以 `init_user0_failed` 重启到 recovery；打开 `by-name/para` 失败；`InitFatalReboot: signal 6` | `para` 不在私有设备命名空间，尝试设置启动消息失败，不是写分区成功。 |
| 9.430–11.627 | `Reboot ending`；内层收到 SIGHUP；外层 `Comm: iS01` 的预期诊断 panic | 内层退出后外层回收；不是 23 秒窗口到期，也没有记录到 `lmkd critical`。 |

### 与 T63 的对照

| 项目 | T63 `#74` | T67 `#79` |
|---|---|---|
| `/data` F2FS 挂载 | 成功 | 成功 |
| `TEE_IOC_SET_HOSTNAME failed` / `failed to initialize context` | 各 22 次 | **活动控制台均未再出现** |
| `TEEI load requests` | 旧版没有这一计数 | **22 个请求，21 个失败** |
| 配额 `-3`、cpuset 不可用 | 出现 | 本轮活动控制台未再出现；仅一次运行且同时升级了其他配置，不单独归因 T67 的客户端修改 |
| `enablefilecrypto` | 退出 0，初始化仍失败 | 退出 0，初始化仍失败 |
| 用户存储初始化 | `init_user0` 退出 25 | `init_user0` 仍退出 25 |
| Android 阶段 | T63 因同样恢复失败终止；此前 T61w 曾到 `boot` 并发出许多服务启动请求 | **T67 只确认到 `post-fs-data`，日志没有 `processing action (boot)`、`class_start core`、Zygote 或 SurfaceFlinger 启动请求** |

T61w 的更晚阶段属于另一轮、另一组内核和用户态条件，不能回填到 T67。

## 边界：哪些结论必须保留限定

1. **驱动 TA 加载远未完成。** 旧版 TEEI 的加载循环返回请求数和失败计数，但本报告不把未计为失败的请求写成“成功加载”。日志中也没有足够证据逐项确认 22 个请求对应哪些 TA 或各自错误码。
2. **IRQ 154 警告的后果未知。** `drivers/irqchip/irq-gic-v3.c` 对未取得处理器的中断打印 `Unexpected interrupt` 并 deactivate。日志中出现一次，发生在驱动 TA 加载窗口；之后系统继续执行了数秒。不能据此证明它导致 vold 错误，也不能忽略它。
3. **版本检查是当前最明确的直接阻断。** `earlyBootEnded -129` 和 `init_user0` 失败是 Vold/Keystore 链异常的直接证据；尚未证明原因是某份 TA 未加载、通信失败、密钥状态还是其他条件。不得公开或猜测恢复密钥、策略版本或密钥内容。
4. **`TEEI_BOOT_OK` 不等于安全服务可用。** 它只证明 TEEI 启动流程报告完成；Keymaster 4.0/Keystore2 的实际服务注册与调用仍未通过。
5. **仍使用诊断 init 和外层回收。** 这不是正常 Android first-stage 接管；没有 Zygote、bootanim、SurfaceFlinger 初始化或 UI 证据。

## 写盘、恢复与私有归档

- **授权范围：** 用户明确确认在场、具备手动 Recovery 条件和救砖工具，授权备份后只刷 T67 测试 boot 并发起一次重启；测试结束后要求停止，不再自动续跑或再次重启。实际只发送一次 `adb reboot` 命令。
- **测试前保护：** Recovery 中核对目标机型、电量 99%、原 recovery/vbmeta 哈希和 super 分区表头。完整 boot 备份 `out/pre-t67-boot.img`，67,108,864 B，SHA-256 `f286eabce9bdee3f1daa1be4a163dd9e97a0f634540ceff84cde533c667cd35a`；前 11,372,544 B 与上次保留的 T63 boot 哈希一致。
- **写入范围：** 仅写 `boot` 前 11,399,168 B（5,566 × 2,048 B）。写入后前缀哈希等于候选，完整 boot 与预测一致。recovery、vbmeta 与 super 表头回读未变。
- **真实写盘：** 真实挂载/文件系统检查操作了 eMMC 上的 metadata、cache、protect、nvdata、nvcfg、persist、userdata 等分区；`fsck.f2fs` 更新了 userdata 超级块并写回检查点。这会改变真实数据或恢复/加密相关元数据，不保证数据完整、可恢复或原厂加密状态不变。
- **测试后状态：** 一次重启后约 80.5 秒首次重新观察到 Recovery，`ro.bootmode=recovery`、`ro.boot.bootreason=reboot_longkey`，pstore 为空。保留 T67 `#79` 测试 boot，recovery、vbmeta、super 表头保持基线；没有再次重启或恢复原 boot。
- **校验说明：** 旧 `t57-console.py` 专用于早期只读探针，本轮返回 exit 1，原因是缺少 `HOLD pid=1`，并非内核崩溃。以真实控制台及对应分区摘要为准。

| 私有产物或摘要 | 大小 | SHA-256 |
|---|---:|---|
| `out/t67-memref-Image.gz` | 11,240,229 B | `ad975e6ca660b177b9390ca5eee20300e3692d768e5171adfd8de10fdc846d23` |
| `out/t67-memref-vmlinux` | 326,625,800 B | `58c842b38a3990e0906f2c6c991bac246d383a0ed5bfcb0520e29aa1d9e80d77` |
| `out/boot-t67-memref-offline.img` | 11,399,168 B | `9a871ac5a5cc98f9413358fbe08fb9964bd1f7ad75094872613d0577b8683e6d` |
| 测试后完整 boot | 67,108,864 B | `aa161b8e5e7f905cfb4cd588253fdfa81157d35bda1c06a7f8b80a2a631106f8` |
| `out/t67-console.bin`（活动控制台） | 131,954 B / 1,554 行 | `b138752b57d682b06d6ba2c2917ba43655f42b3526f081d70c255857d426ef17` |
| `out/expdb-after-t67.bin` | 20,971,520 B | `676208263e80ea0330c275b13690d4a21dee1f70a8cca06b8d678f1886a51c86` |
| `out/t67-memref-check.log`（主机与加载器回归） | 私有测试日志 | `beb94b3b67fe0c03c91572be314cc072d9d0f2290fa72a09394a00f71fa6b156` |

原始日志、ELF、镜像与完整 expdb 不入 Git；此页只保留脱敏标记、摘要及可公开复现的补丁。
