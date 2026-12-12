#!/bin/bash
# 等设备回到 recovery，立刻抓 ramoops/pstore 内容
set -u
ADB=/mnt/e/9a/ADB/adb.exe
OUT=/mnt/e/dandelion-6.12/out
LOG="$OUT/pstore-capture.txt"

echo "等待设备..." > "$LOG"
for i in $(seq 1 240); do
  if "$ADB" devices 2>/dev/null | grep -qE '\t(device|recovery)$'; then
    echo "第 $((i*5)) 秒检测到设备" | tee -a "$LOG"
    break
  fi
  sleep 5
done

if ! "$ADB" devices 2>/dev/null | grep -qE '\t(device|recovery)$'; then
  echo "超时：设备未出现" | tee -a "$LOG"
  exit 1
fi

sleep 2
{
  echo "==================== 抓取时间 $(date) ===================="
  echo "---- adb devices ----"
  "$ADB" devices -l 2>&1
  echo
  echo "---- /sys/fs/pstore 列表 ----"
  "$ADB" shell 'ls -la /sys/fs/pstore/'
  echo
  echo "---- pstore 全部内容 ----"
  "$ADB" shell 'for f in /sys/fs/pstore/*; do echo "########## $f ##########"; cat "$f"; echo; done'
  echo
  echo "---- dmesg（recovery 自己的）尾部 ----"
  "$ADB" shell 'dmesg | tail -40'
  echo
  echo "---- /proc/cmdline ----"
  "$ADB" shell 'cat /proc/cmdline'
} >> "$LOG" 2>&1

echo "已写入 $LOG"
wc -l "$LOG"
