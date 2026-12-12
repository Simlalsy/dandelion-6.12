# 首次启动失败分析（T1）

## 结论：致命配置错误 —— `CONFIG_ARM64_VA_BITS=52`

### 证据

```
$ grep -E 'ARM64_(VA|PA)_BITS' /root/src/ack-6.12/.config
CONFIG_ARM64_VA_BITS_52=y
CONFIG_ARM64_VA_BITS=52
CONFIG_ARM64_PA_BITS_52=y
CONFIG_ARM64_PA_BITS=52
```

来源链条：

1. `arch/arm64/Kconfig:1426` —— 6.12 把虚拟地址空间大小的**默认值改成了 52 位**：
   ```
   choice
       prompt "Virtual address space size"
       default ARM64_VA_BITS_52
   ```
2. `arch/arm64/configs/defconfig` **没有显式覆盖**这一项（`grep VA_BITS defconfig` 无输出）
3. 所以我们 `make defconfig` 拿到的就是 **52 位 VA + 52 位 PA**
4. 而 **GKI defconfig 第 66 行明确写着 `CONFIG_ARM64_VA_BITS_39=y`**；原厂 4.19 vendor 的 Kconfig 也只认到 `ARM64_VA_BITS=47`

### 为什么这必然导致"零输出"死机

| 事实 | 后果 |
|---|---|
| CPU 是 **Cortex-A53，ARMv8.0-A** | 不支持 ARMv8.2-LVA，最大 VA = 48 位，最大 PA = 40 位 |
| 内核按 52 位 VA 编译 | `PAGE_OFFSET`、页表布局、`T0SZ` 全部按 52 位生成 |
| 4 KB 页 + 52 位 VA | 需要 5 级页表，只有 LVA 硬件能配合 |
| 打开 MMU 的瞬间 | `__primary_switch` → TTBR0/TCR 按 52 位设置 → A53 上未定义行为 |
| 发生位置 | **在 `start_kernel()` 之前**，`earlycon` 都还没初始化 |

这完全解释了观察到的现象：**串口无输出、USB 无枚举、既不 panic 也不重启**——CPU 在刚开 MMU 时就死了。

### 修复

```bash
scripts/config --file .config \
  --disable ARM64_VA_BITS_52 \
  --disable ARM64_PA_BITS_52 \
  --enable  ARM64_VA_BITS_39 \
  --enable  ARM64_PA_BITS_48
make ARCH=arm64 LLVM=1 olddefconfig
```

修复后：
```
CONFIG_ARM64_VA_BITS=39
CONFIG_ARM64_PA_BITS=48
```

同时为减少变量，首启期关掉 KASLR：`--disable RANDOMIZE_BASE`。
（39 位 VA 下 KASLR 本身可用，但首启不引入不确定性更好。）

## 附带发现

- 我们的 `Image` 与原厂 kernel 的 arm64 镜像头对比：
  | 项 | 我们的 | 原厂 |
  |---|---|---|
  | `code0` | `0xfa405a4d` | `0x145d0000` |
  | `text_offset` | 0x0 | 0x0 |
  | `image_size` | 0x2620000 (38.12 MiB) | 0x21b2000 (33.70 MiB) |
  | `flags` | 0xa | 0xa |
  | `magic` | `ARMd` | `ARMd` |
  | PE header offset | 0x40 | 0x0 |

  `text_offset` 与 `flags` 一致，`magic` 正常 → **镜像格式没问题**，问题纯在配置。
  `code0` 不同是因为两边入口指令不同（我们的走 PE/EFI 头跳转），不影响 LK 冷启动。

- `Image.gz` 校验通过（`gzip -t` OK），解压后 39,053,824 字节，与 `Image` 完全一致。

## 下一轮测试计划（按变量隔离排序）

| 顺序 | 镜像 | 目的 | 判定 |
|---|---|---|---|
| **T0** | 用我们的 `mkbootimg` 重打**原厂 kernel+dtb+ramdisk** | 验证打包链路端到端 | 必须能正常启动进 Android；否则打包参数有问题 |
| **T1a** | 我们新内核 + **原厂 dtb** + 空 ramdisk | 隔离"DTS 是否有罪" | 若出日志 → DTS 是问题；若仍死 → 内核/交接层 |
| **T1b** | 我们新内核 + 我们的 dtb + 空 ramdisk | 完整方案 | 期望出 earlycon 日志 |
| **T2** | T1b + 原厂 ramdisk | 进 Android init | 看能否到 init |

所有 T1x 的 cmdline 都带：
```
ramoops.mem_address=0x47c90000 ramoops.mem_size=0xe0000
ramoops.console_size=0x40000 ramoops.pmsg_size=0x10000
panic=5
```
这样 panic 日志落在 **recovery 能读到的位置**（`/sys/fs/pstore`）。
注意：`dandelion.dts` 里的 `ramoops@b0000000` 节点必须**删掉**，否则 DT 节点会覆盖 cmdline 参数，
日志写到 `0xb0000000`，recovery 就读不到了。

## 教训

1. **不要用 `make defconfig` 当 Android 内核基线** —— 6.12 的 arm64 defconfig 默认 52 位 VA，是给服务器/新硬件用的。Android 必须用 `gki_defconfig`（39 位）或显式覆盖。
2. 首启前应该先做一次"配置体检"：VA_BITS / PA_BITS / PAGE_SIZE / ERRATUM 这类**编译期决定、开机即致命**的项，比驱动缺失重要得多。
