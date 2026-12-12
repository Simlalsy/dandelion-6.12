#!/bin/bash
# 删掉 dandelion.dts 里的 ramoops DT 节点，让 cmdline 的 ramoops.mem_address 生效
# （recovery 读的是 0x47c90000，日志必须落在那里才能取证）
set -u
A=/root/src/ack-6.12
D="$A/arch/arm64/boot/dts/mediatek/dandelion.dts"
cp "$D" "$D.bak2"

python3 - "$D" <<'PY'
import re, sys
p = sys.argv[1]
s = open(p, encoding='utf-8').read()
before = len(s)

# 删掉整个 ramoops@b0000000 节点（含前面的注释块）
s = re.sub(
    r'\t/\*\n(?:[^\n]*\n)*?\t \*[^\n]*\n(?:\t \*[^\n]*\n)*?\t \*/\n\treserved-memory \{.*?\n\t\};\n',
    '', s, count=1, flags=re.S)

open(p, 'w', encoding='utf-8').write(s)
print(f"dandelion.dts: {before} -> {len(s)} 字节")
PY

echo
echo "=== 检查是否还有 ramoops 节点 ==="
grep -n 'ramoops\|reserved-memory' "$D" || echo "  ✅ 已无 ramoops / reserved-memory 节点"

echo
echo "=== 重新编译 dtb ==="
cd "$A" || exit 1
make ARCH=arm64 LLVM=1 mediatek/dandelion.dtb 2>&1 | tail -5
ls -l arch/arm64/boot/dts/mediatek/dandelion.dtb
cp arch/arm64/boot/dts/mediatek/dandelion.dtb /mnt/e/dandelion-6.12/out/dandelion.dtb
echo "  已拷贝到 out/dandelion.dtb"
