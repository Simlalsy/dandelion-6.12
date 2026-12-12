# 制作 dandelion 的 6.12 boot.img

## 现成参数（从真机 boot.img 解剖得到）

| 项 | 值 |
|---|---|
| magic | `ANDROID!`，header version **2**，page size **2048** |
| kernel load addr | `0x40080000`（gzip 压缩的 Image） |
| ramdisk load addr | `0x51b00000` |
| tags addr | `0x47880000` |
| dtb addr | `0x47880000` |
| second | 无 |
| os version | `17.0.0` / patch `2026-11` |
| 原 cmdline | `bootopt=64S3,32N2,64N2 androidboot.init_fatal_reboot_target=recovery androidboot.serialconsole=0 kpti=off cgroup_disable=pressure cgroup.memory=nokmem,nosocket nodebugmon noirqdebug kasan=off ignore_loglevel log_buf_len=4M printk.devkmsg=on` |

推出 `mkbootimg` 的 base 与各 offset：

```
--base 0x40000000
--kernel_offset  0x00080000     # 0x40000000 + 0x80000  = 0x40080000
--ramdisk_offset 0x11b00000     # 0x40000000 + 0x11b00000 = 0x51b00000
--tags_offset    0x07880000     # 0x40000000 + 0x7880000 = 0x47880000
--dtb_offset     0x07880000
--pagesize 2048
--header_version 2
--os_version 17.0.0 --os_patch_level 2026-11
```

## 验证通道（不需要串口线）

recovery 的 ramoops 由 LK 通过 cmdline 传：`ramoops.mem_address=0x47c90000 ramoops.mem_size=0xe0000`，且 4.19 recovery 内核开了 `CONFIG_PSTORE_RAM` + `CONFIG_PSTORE_LAST_KMSG`。

**因此测试回路是：**

1. 刷入新 `boot.img`（6.12 内核）并重启
2. 新内核 panic → `androidboot.init_fatal_reboot_target=recovery` 让机器回到 recovery
3. recovery 里 `cat /sys/fs/pstore/*` 读到**上一个内核**的完整 console 日志
4. 反复迭代

前提：我们的 6.12 内核要开 `CONFIG_PSTORE=y CONFIG_PSTORE_RAM=y CONFIG_PSTORE_CONSOLE=y CONFIG_PSTORE_PMSG=y`。

## 测试分级

| 级别 | boot.img 组成 | 期望 |
|---|---|---|
| T1 | 6.12 `Image.gz` + `dandelion.dtb` + **原 AOSPA ramdisk** | 内核起不来 → panic → ramoops 里有日志 |
| T2 | 同上，修完 T1 的问题 | 内核进到 init |
| T3 | 同上 + 适配后的 vendor 驱动 | Android 起 |
