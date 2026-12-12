#!/bin/bash
set -u
A=/root/src/ack-6.12
F="$A/drivers/soc/mediatek/mtk-pmic-wrap.c"

echo "=== 修改前 ==="
grep -n 'devm_reset_control_get' "$F"

sed -i 's/devm_reset_control_get(wrp->dev, "pwrap")/devm_reset_control_get_optional(wrp->dev, "pwrap")/' "$F"

echo "=== 修改后 ==="
grep -n 'devm_reset_control_get' "$F"

echo
echo "=== 编译 ==="
cd "$A" || exit 1
make ARCH=arm64 LLVM=1 drivers/soc/mediatek/mtk-pmic-wrap.o 2>&1 | tail -5
