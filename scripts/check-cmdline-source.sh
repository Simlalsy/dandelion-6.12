#!/bin/bash
# 验证 MTK LK 到底用不用 boot.img 里的 cmdline：对比 recovery boot.img 的 cmdline 与真机 /proc/cmdline
set -u
OUT=/mnt/e/dandelion-6.12/out
REC=/mnt/e/9a/work/skyward-dandelion-recovery-r39.img
W=/root/src/cmdline-check
rm -rf "$W"; mkdir -p "$W"

echo "=== 1) 反解 recovery boot.img 看它自带的 cmdline ==="
if [ -f "$REC" ]; then
  cd "$W" || exit 1
  /mnt/e/9a/ADB/unpack_bootimg.exe --boot_img "$(wslpath -u "$REC")" --out "$W/rec" 2>&1 | grep -iE 'command line|header version|kernel_size|ramdisk size|dtb size'
  echo
  echo "--- 完整 cmdline 字段 ---"
  /mnt/e/9a/ADB/unpack_bootimg.exe --boot_img "$(wslpath -u "$REC")" 2>&1 | grep -i 'command line'
else
  echo "  recovery 镜像不在: $REC"
fi

echo
echo "=== 2) 原厂 boot.img（Android 那个）的 cmdline ==="
/mnt/e/9a/ADB/unpack_bootimg.exe --boot_img /mnt/e/dandelion-6.12/out/boot-backup-current.img 2>&1 | grep -i 'command line'

echo
echo "=== 3) 真机 /proc/cmdline（从 expdb 里抓到的 recovery 内核那条）==="
strings -a -n 20 "$OUT/expdb.bin" | grep 'Kernel command line' | head -2

echo
echo "=== 4) 原厂 dtb 的 chosen/bootargs ==="
dtc -I dtb -O dts "$OUT/stock.dtb" 2>/dev/null | grep -A3 'chosen {' | head -8
