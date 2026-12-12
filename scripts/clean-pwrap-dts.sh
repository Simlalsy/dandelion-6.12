#!/bin/bash
# pwrap 驱动已改成 reset optional，DTS 里的假 reset 句柄可以去掉
set -u
D=/root/src/ack-6.12/arch/arm64/boot/dts/mediatek/dandelion.dts
cp "$D" "$D.bak"

python3 - "$D" <<'PY'
import re, sys
p = sys.argv[1]
s = open(p, encoding='utf-8').read()
before = len(s)

# 删掉 &pwrap 里的 resets / reset-names 两行
s = re.sub(r'\n\s*resets = <&watchdog 0>;\n\s*reset-names = "pwrap";\n', '\n', s)

# 更新那段注释
s = s.replace(
""" * The reset is a workaround, not a hardware description: MT6765 has no
 * PMIC-WRAP reset line, but 6.12's pwrap_mt6765 declares PWRAP_CAP_RESET and
 * takes it with the non-optional devm_reset_control_get(), which fails with
 * -ENOENT when the node has no reset-names.  The handle is only ever acted on
 * from pwrap_init(), and that is skipped whenever the bootloader has already
 * initialised the wrapper (PWRAP_INIT_DONE2 set), which is the case on a
 * phone that boots Android.  The proper fix is one word in the driver —
 * devm_reset_control_get_optional() — see the report.""",
""" * MT6765 has no PMIC-WRAP reset line, but 6.12's pwrap_mt6765 declares
 * PWRAP_CAP_RESET.  Upstream takes it with the non-optional
 * devm_reset_control_get(), which fails with -ENOENT when the node has no
 * reset-names and leaves the PMIC without a regmap.  The driver in this tree
 * was changed to devm_reset_control_get_optional() (see
 * docs/04-driver-patches.md), so no reset handle is described here.""")

open(p, 'w', encoding='utf-8').write(s)
print(f"dandelion.dts: {before} -> {len(s)} 字节")
PY

echo "=== 检查 pwrap 段 ==="
sed -n '/&pwrap/,/^};/p' "$D"

echo
echo "=== 重新编译 dtb ==="
cd /root/src/ack-6.12 || exit 1
make ARCH=arm64 LLVM=1 mediatek/dandelion.dtb 2>&1 | tail -6
ls -l arch/arm64/boot/dts/mediatek/dandelion.dtb
