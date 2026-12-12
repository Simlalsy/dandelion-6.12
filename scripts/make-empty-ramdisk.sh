#!/bin/bash
# 造一个空 ramdisk（T1 用：不挂 Android，让内核自己跑到 panic，日志进 ramoops）
set -u
W=/root/src/emptyrd
rm -rf "$W"; mkdir -p "$W"
cd "$W" || exit 1
# 只放一个空目录树，最小化
find . | cpio -o -H newc 2>/dev/null | gzip -9 > /mnt/e/dandelion-6.12/out/ramdisk-empty.gz
ls -l /mnt/e/dandelion-6.12/out/ramdisk-empty.gz
