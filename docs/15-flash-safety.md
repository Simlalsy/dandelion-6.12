# 刷写安全红线（必读，后轮次不可绕过）

日期：2026-12-19。**本文记录一次真实事故及其恢复过程。后续任何轮次动 `boot` / `recovery` / `seccfg` 之前，必须先读完本文。**

## 0. 一句话结论

> **不要为了"看一眼内核到底跑没跑"，就往 `recovery` 分区刷未经验证的自制内核。**
> 一旦 `boot` 和 `recovery` 同时不可启动，`adb` / `fastboot` **全部失效**，
> 唯一的救砖通道只剩 **MTK BROM（USB `VID_0E8D&PID_0003` 的 COM 口）**，
> 而走这条通道的代价是 **全盘格式化 + 清数据 + bootloader 重新上锁 + 分区表恢复原厂**。

## 1. 事故经过（实测时间线）

| 步骤 | 操作 | 结果 |
|---|---|---|
| 1 | 为读取物理内存，编译 `DEVMEM=y` / `PROC_KCORE=y` / `STRICT_DEVMEM=n` 的 4.19 内核 `Image-419reader.gz` | 构建成功 |
| 2 | 打包 `out/rec-reader-devmem.img`（45,942,784 B，sha256 `b1d6ef3a…`），外围件用 r39 的 ramdisk/dtb/dtbo | 打包成功 |
| 3 | 此时 `boot` 分区是 **T31（6.12 + 进度梯）**，本身也起不来 | 隐患已埋下 |
| 4 | 用 `adb dd` 把 reader 镜像写入 `recovery` 分区并回读校验 | 校验一致（说明写入没问题） |
| 5 | `adb reboot recovery` | **设备无限重启**：屏幕反复亮灭，`adb` 无设备、`fastboot` 无设备 |
| 6 | 观察 USB 枚举 | 只剩 `MediaTek USB Port (COM6)`，`VID_0E8D&PID_0003` |

**关键点：失败不是"镜像写坏了"，而是"两路可启动分区同时不可用"。** 只要 `boot` 是好的，recovery 刷坏也能进系统用 `dd` 写回；`boot` + `recovery` 同时坏，就没有任何 Android 侧入口。

## 2. 为什么 fastboot 也进不去

`fastboot` 需要 LK 起来并停在 fastboot 模式。本次实测：

- 长按电源 + 音量下、各种组合键 → **均未进入 fastboot**（`fastboot devices` 一直为空）
- 系统侧无 adb，无法 `adb reboot bootloader`

结论：**在这台机器上，"fastboot 一定能救命"是错误假设。** 必须假设 fastboot 可能进不去，并提前准备 BROM 通道。

## 3. 唯一有效的救砖通道（已实测打通）

### 3.1 工具与前提

| 工具 | 路径 / 版本 |
|---|---|
| MTK Auth Bypass Tool | V7.8.0.5（用户侧运行，GUI） |
| SP Flash Tool | `C:\Program Files (x86)\MiFlashPro\SP_Flash_Tool\flash_tool.exe`（v5.2020.00） |
| DA | 同目录 `DA_6765_6785_6768_6873_6885_6853.bin` |
| 官方固件 | `E:\9a\dandelion_images_V12.5.21.0.RCDCNXM_…\images\`（含 `MT6765_Android_scatter.txt`） |

### 3.2 步骤

1. **MTK Auth Bypass Tool** 连上设备，输出：
   ```
   BootMode : BootRom(COM6)
   Chipset  : MT6765
   SecCFG   : SBC+SLA+SDA
   Disable AP Watchdog Timer
   MTK Secure Boot Bypass success!
   ```
2. 打开 **SP Flash Tool（GUI）**，载入官方 scatter 与 DA，进入「下载」页
3. 会报：
   ```
   PMT changed for the ROM; it must be downloaded.
   Please select "Format All + Download" scene and try again.
   ```
   选择 **「全部格式化 + 下载 / Format All + Download」**（官方固件 + 官方 scatter 前提下）
4. 刷写完成 → 设备正常开机进入 MIUI

### 3.3 为什么必须用 GUI，不能用命令行

这是本轮的第二个重要教训，避免下次白费时间：

| 方式 | 结果 | 原因（日志实证） |
|---|---|---|
| GUI（`flash_tool.exe` 正常界面） | ✅ DA 下载成功、DRAM 识别 6 GiB、读到分区表 | 日志 `connection::init_dram`（connection.cpp:554）执行完整 EMI 初始化 |
| 命令行 `flash_tool.exe -i cfg.xml` | ❌ 卡在 `(6/7) enable DRAM` | 日志 `#(connection.cpp:306)` 只做简化使能，**不做 init_dram**；DA 回 ASCII `brom`，报 `<ERR_CHECKPOINT>[810][error][0xc0030004]` |
| 命令行 `write-memory`（按物理地址） | ❌ 同上 | 同一套 connect_da 前置流程 |
| mtkclient（`mtkclient` / `mtk.py`） | ❌ `Couldn't get device configuration` | Windows 下 MTK COM 驱动独占设备；该版本源码把 `LIBUSB_OPTION_USE_USBDK` 注释掉了（`Library/Connection/usblib.py` 第 147–149 行），即便 UsbDk 1.0.22 已安装且 `libusb_set_option(...,1)` 返回 0 也无法接管 |

> 命令行模式的正确参数是 `-i <config.xml>`（不是 `-c`；`-c` 用于指定 operation）。但**参数正确也没用**，因为 DRAM 初始化缺失。

## 4. 事故代价（必须知道）

`Format All + Download` 之后实测：

| 项 | 事故前 | 事故后 |
|---|---|---|
| bootloader | 解锁 | **`unlocked: no` / `secure: yes`（重新上锁）** |
| `seccfg` | 已解锁标记 | 被擦回默认锁定状态 |
| `super` | 曾被扩到 10/20 GiB | **恢复 4.5 GiB（`0x120000000`）** |
| `userdata` | 自定义 | 恢复约 110 GiB（`0x1b82cfbe00`），数据全清 |
| AVB 状态 | `verifiedbootstate=green` | 先 `green`，重新解锁后 `orange` |

重新解锁后需要重装 Magisk 才能恢复 root。

## 5. 硬性规则（后续轮次必须遵守）

| 编号 | 规则 | 理由 |
|---|---|---|
| **R1** | **非必要不刷 `recovery` 分区。**尤其不要把"未验证能否启动"的自制内核刷进 recovery | 本次事故的直接原因 |
| **R2** | 动 `boot` / `recovery` / `seccfg` 前，先确认三件套就位：USB 线、MTK Auth Bypass Tool、SP Flash Tool + 官方固件包 | fastboot 可能进不去，BROM 是唯一退路 |
| **R3** | **优先用 root + `dd` 在系统内操作**，能随时改回 | 系统在跑 = 有 adb = 有无限次重试机会 |
| **R4** | **绝不点 `Format All + Download`**，除非明确要恢复原厂。它是全盘格式化 | 清数据 + 重置解锁状态 + 恢复原厂分区表 |
| **R5** | 任何写分区操作前，先把目标分区 `dd` 出来备份到 PC，并记录 sha256 | 出问题可原样写回 |
| **R6** | 一次只改一个变量；`boot` 与 `recovery` 不要同时处于"未知状态" | 保留至少一条可启动路径 |

## 6. 附带发现：recovery 的两个坑

### 6.1 正常开机会把 recovery 覆盖回原厂

```
/vendor/bin/install-recovery.sh      ← 回写脚本
/vendor/recovery-from-boot.p         ← 补丁源，11,726,688 字节
```

脚本逻辑（实测 `cat` 内容）：

```sh
applypatch --check EMMC:/dev/block/…/by-name/recovery:67108864:69841d83…   # 目标 sha1
applypatch --patch /vendor/recovery-from-boot.p \
          --source EMMC:/dev/block/…/by-name/boot:67108864:4db39b4f…      # 源 sha1
          --target EMMC:/dev/block/…/by-name/recovery:67108864:69841d83…
```

即：正常开机时若 recovery 的 sha1 不等于 `69841d83…`，就用 `boot` + 补丁把它改回原厂。

**实测有用的副产品**：当 `boot` 被 Magisk 改过（sha1 变了），`applypatch` 的源校验失败 → 回写自动放弃 → **自定义 recovery 反而能留在分区里**。

### 6.2 这台机器的 LK 不解析 BCB，软件方式进不了 recovery

四种方式实测全部落到正常启动（`androidboot.mode=normal`、原厂内核 `4.19.127-perf`）：

| 方式 | 结果 |
|---|---|
| `fastboot reboot recovery` | 正常启动到系统 |
| `su -c reboot recovery` | 正常启动到系统 |
| 往 `para` 分区写 BCB `boot-recovery` | 正常启动到系统 |
| 关闭 VB2.0 后再 `fastboot reboot recovery` | 正常启动到系统 |

补充事实：**本机没有 `misc` 分区**（MTK 用 `para` 承载 BCB），且写 `para` 无效。

→ 结论：**进 recovery 只能靠硬件键组合（音量上 + 电源）**，且该路径尚未验证成功。

## 7. 事故后的安全基线（当前状态）

| 项 | 状态 |
|---|---|
| 系统 | 官方 MIUI 12.5 / Android 11（`RP1A.200720.011`） |
| bootloader | 已重新解锁（`unlocked: yes`，`verifiedbootstate=orange`） |
| root | Magisk 31.1，`boot` 为 `magisk_patched-31100_DwEkg.img`（sha256 `492a6e0d…`） |
| `recovery` 分区 | r39（sha256 `effba0aa…`），但因为 6.2 节原因，**软件方式进不去** |
| 分区表 | 原厂：`super` 4.5 GiB / `userdata` ≈110 GiB |
| 备份 | `/data/local/tmp/{r39.img,para.bak,misc.bak}`、`E:\9a\work\recovery-from-boot.p.bak`、`E:\9a\work\magisk_patched.img` |

**推荐工作方式（R3）**：在系统内用 `su -c dd` 写 `boot`，改完 `su -c reboot` 即可回退；只有在系统都起不来时才动 BROM 通道。
