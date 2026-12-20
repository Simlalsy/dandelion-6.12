# T64 / T64b：TEEI 内核客户端与驱动加载结果（离线）

**`#75`、`#76` 已在独立 ARM64 树链接并完成离线回归，均未刷机。** 最近一次真机仍是 [T63 `#74`](56-teei-t63-hardware.md)：`TEEI_BOOT_OK` 后有 22 次主机名设置失败，`init_user0` 退出 25。这里验证的是代码和模拟行为，未证明 TEE、Keymaster 或 Android 用户存储已恢复。

## T64 · 去掉内核客户端的用户指针路径

T62 r3 已移除旧 `set_fs`，但内核 `TEEC_InitializeContext()` 仍把栈对象交给文件的 ioctl。厂商 `tee/tee_core.c:655–665` 在 `tee_ioctl_set_hostname()` 里调用 `copy_from_user()`；内核地址不符合这个接口的约定。包装层遍历设备后统一返回 `TEEC_ERROR_ITEM_NOT_FOUND`，所以 `0xffff0008` 不等于设备节点不存在。T63 未记录底层 errno，此处是源码归因，不是实测的 `-EFAULT`。

[客户端补丁](../patches/t64-teei-kernel-client.patch)（`588baa0`）改用厂商内核的 `tee_client_open_context`、会话及命令接口和 `struct tee_param`，保留 `tta` / `bta_loader` 选择，排除特权设备。共享内存由 `isee_shm_alloc` 分配并与 `isee_shm_free` 配对，检查所属上下文、方向与引用区间；不向进程安装临时 fd。外部 fd 导入在原 ioctl 分派中没有处理分支，现对合法请求明确返回 `TEEC_ERROR_NOT_SUPPORTED`。不改用户态 ioctl 的用户地址检查、SELinux、SMC 协议或用户存储版本校验。内核私有结构改变，需要重编消费者。

`llvm-nm -u` 核对过客户端对象：直接依赖五个 `tee_client_*` 接口及 `isee_shm_alloc/free`，没有 `filp_open`、`close_fd` 等文件接口。`#75` 链接成功但暴露三条已有格式警告，下一份补丁单独处理。

## T64b · 不把遍历完成当作加载成功

[加载器补丁](../patches/t64b-teei-loader-results.patch)（`3784cdc`）在调用框架前验证请求数量和定长十六进制字段。初始化已开始时不再重入；如果框架返回失败，当前启动中后续尝试返回 `-EBUSY`，不把框架置为就绪。**这不解决固件调用本身不返回的问题。**

- `get_driver_id()` 清零输入，命令失败时返回 `-EIO`，不把未填充的输出值 0 当成成功。调用者可走关会话和回收分支。
- 增加 `TEEI load requests=N failed=M`，只计调用数与非零返回数，不输出标识符。`TEEI_BOOT_OK` 在遍历之前；汇总中返回 0 也可能是重复项，不等于新建了 N 个会话，更不是 HAL 注册或数据解锁证据。批次计数不改变框架成功时原有的 ioctl 返回语义。
- 修正 CPU 日志参数宽度和 sysfs 字符串终止符容量；列表读取与装卸共用互斥锁，按整行限制单页输出。`#76` 的两份受影响源文件重新编译且全内核重新链接，增量日志没有警告，不等于所有厂商文件全量无警告。

## 复现范围和结果

输入为与 T63 一致的独立 ACK 实验树：Blossom `08a33026abbeff9fc4f2f54b382dd83bd4805e64` 的 TEEI300、[T62 r3](54-teei-full-kernel-link-with-upstream-tee-isolation.md) 和 [T63 DT](../patches/t63-teei-platform-dt.patch)。先应用 T64，再应用 T64b；在相应基线上运行 `make ARCH=arm64 LLVM=1 -j16 Image.gz`。两版配置相同（SHA-256 `f811fbb620a6cb165633240904f65ae11fe45186f2c4706ecc636886c67b6678`）。没有加入配额或 inline crypto 选项。

| 验证 | 观察 |
|---|---|
| 补丁重放 | 从四份修改前源码顺序应用两份补丁，与实际构建树逐字节相同；逆序应用后四份原件逐字节恢复。不是从裸 ACK 重建整台设备。 |
| 客户端主机回归 | GCC + ASan/UBSan，独立复跑启用泄漏检测。真实客户端源与头文件、模拟驱动后端：9 组 526 项检查全部通过。覆盖上下文筛选、会话生命周期、取消、临时输入与值输出、越界拒绝、短缓冲区、分配失败清理及 fd 导入拒绝。 |
| 加载器主机回归 | 提取 `#76` 的 `teei_config_ioctl()` 和 `get_driver_id()` 函数体，以模拟输入和后端检查错误传播。非法格式被拒、框架失败后拒绝重入、预设 30 项中的 28 项失败得到准确计数、ID 查询失败不覆盖原值。未测试真实并发、内核地址隔离或固件。 |
| 镜像 | `vmlinux` 与解压 Image 各含且只含一份 T63 DTB（32,404 B），旧 virt DTB 命中 0，生成头一致。私有离线包保留 T61z 的 24,650 B ramdisk 与 T63 尾部，校验了对齐、加载地址、本地 v2 摘要及头部字段。 |
| QEMU | `#75`、`#76` 以及旧 T60 对照各通过 clean、错误元数据、错误 ext4、无块设备四项；`#75` 搭配旧 T56 DTB 被拒绝。临时 Image 内的板级树失效后使用单核 virt，不运行真实 Android 服务，不验证 [CPU 6 启动分支或固件调用](55-teei-qemu-smoke-without-microtrust-dt.md)。 |

[QEMU 脚本](../scripts/qemu-t57.py) `8d68abf` 新增 `--embedded-dtb`。使用本地受信任的测试包、设备树和私有 LP 头，执行：

```sh
python3 -B scripts/qemu-t57.py --embedded-dtb "$BOARD_DTB" --capture-exit \
  --android-foundations --live-android-audit "$QEMU_BOOT" "$LP_HEAD"
```

| SHA-256 | T64 `#75` | T64b `#76` |
|---|---|---|
| 增量补丁 | `83af66e4905469963f5ca60e374b144caf8d06a7df87e31b8c4d4f381b49fdbe` | `ff6a60b7b24b59c896ea62b871771fb5b6ccb295702166134bb99a31df116e8a` |
| Image.gz | `ebbf306887a4be83688357d7f6684145291747ffe1f8b4c267502258f3d6c156` | `c11c302660606257c6305b8409a19870c2fde557e72a938a85737afe7df29da1` |
| vmlinux | `7877ad689aa2ac0592a9ed2a0b89c87d94e5270ec66914884eecf817e1364cff` | `87477b2ab400f3794df3edc0b15ccd1a1abb223ceea8a7c972e43dce2553965a` |
| 私有离线包 | `db90109051cdff7f6f8ebb0d45ba8224b0f5fc718d288906232b71adda627f9d` | `2415a2e60a721fd2a9bd6e6cb5f3306bd1db2157e6984f55911c1da8e2c50c5d` |
| Linux 构建日志 | `a2dc676380d2d1a9c784bbd2aad4738195485bb73a2644f50bd547715df9ac93` | `f1b1ec60b22c9d1ff3fb56e8f3c3ee0cafad6ae1d4f9a3629e59f3975c26c7bc` |

最初的 Windows 日志转发因编译警告中止，改为 Linux 直接保存 `make` 返回码；T64b 首个日志名未通过本地脚本校验，改名后才实际构建。上述两份有效日志均以 `MAKE_RC=0` 结束。构建产物、原始日志与本地主机模拟夹具未上传。

## 未闭合的问题

T63 的 `earlyBootEnded -129`、`keystore2` 退出及 `vold` 版本检查失败仍须分别验证。配置还缺 `QFMT_V2`：`fs/f2fs/super.c` 需要 `QFMT_VFS_V1`，`fs/quota/dquot.c` 找不到格式时返回 `-ESRCH`，与实测 `-3` 相符。这是单独的挂载依赖，不是版本不匹配已证实的原因。任何后续实机启动仍可能引起写盘和固件副作用。
