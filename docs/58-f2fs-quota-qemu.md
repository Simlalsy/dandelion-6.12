# T65：在合成 F2FS 上复现配额错误并验证修正

**仅离线，未刷机。** 以 [T64b `#76`](57-teei-kernel-client-and-loader.md) 为对照，`#77` 加入 `CONFIG_QFMT_V2=y` 后，合成盘上用户和组配额查询都返回 `QFMT_VFS_V1`，新建文件也能正确计入两类配额。**只替换内核不会自动清除已有的检查标志。** 这解释了一个可能反复触发文件系统检查的条件，不能解释或证明已解决 [T63 真机](56-teei-t63-hardware.md) 的 `vold` 版本不匹配。

## 为什么挂载成功仍然报错

`#74` 的真实控制台显示，自动检查时已有 `quota_need_fsck`，之后 F2FS 报 `Failed to enable quota tracking (type=0, err=-3)`，但最终 `/data` 挂载成功。`#76` 也有 `CONFIG_QUOTA=y`，但没有配额格式提供者。相关代码位置按本轮 ACK 6.12 树：

- `fs/f2fs/super.c:3090–3110`：有配额 inode 时请求 `QFMT_VFS_V1`。若已有 `CP_QUOTA_NEED_FSCK_FLAG`，会跳过配额加载；否则加载失败会设置 `SBI_QUOTA_NEED_REPAIR`。
- `fs/quota/dquot.c:2443–2445`：找不到格式时返回 `-ESRCH`，即 `-3`。`fs/quota/quota_v2.c:436` 提供 vfsv1；需要 `QFMT_V2`，不是名字相近的旧 `QFMT_V1`。
- `fs/f2fs/checkpoint.c:1620–1626`：写检查点时，待修复状态会带上 `CP_QUOTA_NEED_FSCK_FLAG`（位 `0x800`）。所以仅靠错误日志消失不能判断配额恢复：也可能是直接跳过了加载。

在独立树应用 [配置片段](../patches/t65-f2fs-quota.config)，`olddefconfig` 的实际差异只有 `QFMT_V2 n → y` 和自动选入的 `QUOTA_TREE=y`。`make ARCH=arm64 LLVM=1 -j16 Image.gz` 返回 0，重新编译 `quota_v2.o` 和 `quota_tree.o`，链接符号含 `v2r1_quota_format`。设备树、TEEI 和用户态均没有为修复配额而改动。

## 六次 QEMU 启动

[测试脚本](../scripts/qemu-f2fs-quota.py) 只在临时目录创建 128 MiB 普通文件，用 `mkfs.f2fs -O encrypt,verity,quota` 生成两个字节相同的副本。这里只开启文件系统特性位，不创建或解锁加密用户。[ARM64 探针](../scripts/qemu-f2fs-quota-init.c) 只认专用标记的 virtio 盘，在客体内挂载、通过 `quotactl_fd` 读取两类格式、创建和移除样本文件、卸载、关机。主机不挂载文件系统。`Q_GETFMT` 正常时还用 `Q_GETQUOTA` 比较创建前后的 inode 数。

| 内核与输入 | 用户 / 组格式查询 | 卸载后检查点标志（本轮） | 观察 |
|---|---|---|---|
| `#76` 干净副本 A | `-3 / -3` | `0x945` | 复现 type 0 错误，写入检查标志 |
| `#77` 标记不符的 B | 不挂载 | `0x185` | 拒绝访问，整盘 SHA-256 未变 |
| `#77` 干净副本 B | `4 / 4` | `0x145` | 用户和组 inode 数各增加 1 |
| `#77` 重挂 B | `4 / 4` | `0x145` | 再次确认两类记账 |
| `#77` 接手 A | `-3 / -3` | `0x945` | 旧标志仍在，跳过加载，没有首次的 type 0 报错 |
| `#77` 检查后重挂 A | `4 / 4` | `0x145` | 合成 A 卸载后由主机的 `fsck.f2fs -a` 检查，返回 0，随后两类记账均正常 |

首次跑到自动检查时，测试脚本误判标志仍在：两个检查点版本相同，第一份为 `0x181`，镜像副本为 `0x945`。原先按元组大小取最大值，会偏向标志数字更大的副本。对照 `fs/f2fs/checkpoint.c:1189–1193` 后，改为仅比较版本、同版本保留第一份。重新从空文件运行，六项均通过。脚本只针对本次固定布局、短时且版本不回绕的合成盘，不替代内核完整校验或面向存量设备的检查工具。

## 复现与证据范围

代码提交 `a00ec99`。需要受信的两个 `Image.gz`、相同的内嵌 DTB、导出的 ARM64 UAPI 头文件，以及 Clang/LLD、AArch64 binutils、`fdtput`、QEMU 和 `f2fs-tools`。本次使用 QEMU 8.2.2、f2fs-tools 1.16.0，单核 virt、无网络。

```sh
python3 -B scripts/qemu-f2fs-quota.py --headers "$ARM64_UAPI" \
  --embedded-dtb "$BOARD_DTB" "$IMAGE_76_GZ" "$IMAGE_77_GZ"
```

测试不需要手机分区、LP 头、Android ramdisk 或厂商固件。脚本只接收内核、头文件和 DTB，不接受盘路径。未对手机运行检查或修复。另用 [T57 脚本](../scripts/qemu-t57.py) 分别复测 `#77` 和旧 T60 的 clean、损坏元数据、错误 ext4 和无设备路径，共 8 项通过。两版配额对照均不证明硬件配额、TEE、FBE 或启动动画已经正常。

| 对象 | SHA-256 |
|---|---|
| `#76` Image.gz | `c11c302660606257c6305b8409a19870c2fde557e72a938a85737afe7df29da1` |
| `#77` 配置 | `1bdb4c8706cae018c84836946f141f979393205d1ea24abf3fa444694b36fedd` |
| `#77` Image.gz（11,219,626 B） | `734643fd0e9100550aa5fc330ad7e7e75c0ed3c7a2c350075c15930c9a072306` |
| `#77` vmlinux | `1180fad1c7b96a3a5f1bd6c5214bfddcdb77ea862a95df1161787d08fc2d6486` |
| 编译日志 | `8a30b59a879cebbba0be8dbf9d7428bdcbbc635d010ff6ca338934c552665d1b` |
| 六项对照最终日志 | `12e7fce11da9417a9c9a6c2fd28afeae576a25c2d1eca0d082c1632ae7c86f71` |
