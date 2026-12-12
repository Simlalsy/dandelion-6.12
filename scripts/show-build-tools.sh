#!/bin/bash
set -u
R=/root/src/blossom-4.19-universal
cd "$R" || exit 1

echo "=== build-tools 全部内容 ==="
ls -la build-tools/
echo

echo "=== refs 目录（含已知可用的 1020boot.dtb）==="
ls -l build-tools/refs/ 2>/dev/null
if [ -f build-tools/refs/1020boot.dtb ]; then
  echo "  sha256: $(sha256sum build-tools/refs/1020boot.dtb)"
  echo "  大小  : $(stat -c%s build-tools/refs/1020boot.dtb)"
fi
echo

echo "=== build_sashimi.sh ==="
cat build-tools/build_sashimi.sh 2>/dev/null
echo

echo "=== pack_boot.py 头部 ==="
head -60 build-tools/pack_boot.py 2>/dev/null
echo

echo "=== append_cmdline.py 头部 ==="
head -40 build-tools/append_cmdline.py 2>/dev/null
echo

echo "=== patches/ 清单 ==="
ls -1 build-tools/patches/ 2>/dev/null
