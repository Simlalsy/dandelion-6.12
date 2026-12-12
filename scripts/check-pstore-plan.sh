#!/bin/bash
cd /root/src/ack-6.12 || exit 1
D=arch/arm64/boot/dts/mediatek/dandelion.dts

echo "=== dandelion.dts 结构（节点行）==="
grep -n -E '^\s*[a-z0-9_@-]+\s*\{|^\s*\};|reserved-memory|chosen' "$D" | head -40

echo
echo "=== 当前 pstore 相关配置 ==="
grep -E '^CONFIG_(PSTORE|PSTORE_|RAMOOPS|PMSG)' .config | sort
echo "--- 未设置的 ---"
grep -E '^# CONFIG_PSTORE' .config | head -20

echo
echo "=== dts 里是否已有 reserved-memory ==="
grep -n 'reserved-memory' "$D" || echo "  没有"
