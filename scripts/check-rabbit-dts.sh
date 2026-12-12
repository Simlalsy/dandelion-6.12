#!/bin/bash
# 检查 rabbit 7.3.8 的 mt6765 dtsi 所需头文件在 6.12 里是否齐备
set -u
R=/mnt/e/dandelion-6.12/refs/rabbit-r1-extract/dts
A=/root/src/ack-6.12
echo "=== rabbit dtsi/dts 的 include 及在 6.12 的存在性 ==="
for f in "$R"/*.dts "$R"/*.dtsi; do
  [ -e "$f" ] || continue
  echo "--- $(basename "$f") ---"
  grep -hE '^#include' "$f" | sed -E 's/#include *[<"]([^>"]+)[>"]/\1/' | sort -u | while read -r h; do
    if [ -e "$A/include/$h" ]; then s="OK"
    elif [ -e "$A/arch/arm64/boot/dts/$h" ]; then s="OK(dts)"
    elif [ -e "$R/$h" ]; then s="本地"
    else s="缺失"; fi
    printf '  %-52s %s\n' "$h" "$s"
  done
done
echo
echo "=== 6.12 interconnect bindings ==="
ls "$A/include/dt-bindings/interconnect/" 2>/dev/null
echo
echo "=== rabbit dtsi 行数与顶层节点 ==="
wc -l "$R/mt6765.dtsi" 2>/dev/null
grep -oE '^\s+[a-z0-9_]+: [a-z0-9_,-]+@[0-9a-f]+' "$R/mt6765.dtsi" 2>/dev/null | sed 's/^[[:space:]]*//' | head -40
