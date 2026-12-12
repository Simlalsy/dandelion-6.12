#!/bin/bash
set -u
OUT=/mnt/e/dandelion-6.12/out
W=/root/src/lk-dt

echo "=== 1) stock.dtb 是否与 boot.img 里的 dtb 逐字节相同 ==="
sha256sum "$OUT/stock.dtb" "$OUT/boot-unpack/dtb" 2>/dev/null
cmp -s "$OUT/stock.dtb" "$OUT/boot-unpack/dtb" && echo "  -> 完全相同" || echo "  -> 不同！"

echo
echo "=== 2) LK 加的 mblock-12-pstore / mblock-11-ram_console 节点内容 ==="
for n in 11 12 13 14; do
  echo "--- mblock-$n ---"
  awk -v pat="mblock-$n-" '
    index($0, pat) { f=1 }
    f { print }
    f && /};/ { exit }
  ' "$W/lk.dts"
done

echo
echo "=== 3) LK DT 里 chosen/bootargs 是否与 boot.img cmdline 拼接 ==="
echo "  boot.img 里的 dtb chosen/bootargs:"
dtc -I dtb -O dts "$OUT/stock.dtb" 2>/dev/null | grep 'bootargs =' | head -1
