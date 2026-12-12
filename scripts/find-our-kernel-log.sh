#!/bin/bash
# 在 expdb 里找我们内核（6.12）的日志，以及最后一条 LK 日志
set -u
F=/mnt/e/dandelion-6.12/out/expdb.bin

echo "=== 1) 有没有 6.12 内核的痕迹 ==="
strings -a -n 8 "$F" | grep -cE 'Linux version 6\.12' || true
strings -a -n 8 "$F" | grep -E 'Linux version' | sort -u | head -10

echo
echo "=== 2) 有没有我们的 dandelion 机型串 ==="
for s in 'Xiaomi Redmi 9A' 'xiaomi,dandelion' 'dandelion' '6.12.97' 'Booting Linux on physical CPU'; do
  n=$(strings -a -n 4 "$F" | grep -c "$s" 2>/dev/null || true)
  printf '  %-32s 命中 %s\n' "$s" "${n:-0}"
done

echo
echo "=== 3) 所有出现过的 Linux version（判断 expdb 里存的是哪次启动的日志）==="
strings -a -n 6 "$F" | grep -oE 'Linux version [0-9]+\.[0-9]+\.[0-9]+[^ ]*' | sort | uniq -c | head

echo
echo "=== 4) LK 跳转内核前后的典型日志 ==="
strings -a -n 10 "$F" | grep -iE 'jump to kernel|kernel entry|boot linux|load boot|\[PART\]|decompress|boot.img|lk boot|start kernel' | sort -u | head -30

echo
echo "=== 5) 我们内核若有日志，看它的开头 60 行 ==="
strings -a -n 8 "$F" | grep -A60 -m1 'Booting Linux on physical CPU' | head -60

echo
echo "=== 6) expdb 里最后 200 条 LK 显示/启动日志（按出现顺序）==="
strings -a -n 10 "$F" | grep -E '^\[[0-9]+\]' | tail -40
