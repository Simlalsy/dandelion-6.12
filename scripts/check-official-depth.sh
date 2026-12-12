#!/bin/bash
cd /mnt/e/dandelion-6.12/out/official-unpack || exit 1
echo "=== 原文件 ==="
ls -l kernel
file kernel 2>/dev/null
echo
echo "=== 第一层解压 ==="
gzip -dc kernel > /tmp/L1.img 2>/dev/null
ls -l /tmp/L1.img
echo -n "  前4字节: "; head -c 4 /tmp/L1.img | od -A n -t x1
echo
echo "=== 第二层解压 ==="
gzip -dc /tmp/L1.img > /tmp/L2.img 2>/dev/null
if [ -s /tmp/L2.img ]; then
  ls -l /tmp/L2.img
  echo -n "  前16字节: "; head -c 16 /tmp/L2.img | od -A n -t x1
  echo -n "  code0=0x"; od -A none -t x4 -N4 /tmp/L2.img | tr -d ' '
else
  echo "  (第二层不是 gzip)"
  echo -n "  L1 前16字节: "; head -c 16 /tmp/L1.img | od -A n -t x1
fi
