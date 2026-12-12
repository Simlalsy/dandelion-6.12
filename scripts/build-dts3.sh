#!/bin/bash
# 干净重来：用 rabbit 7.3.8 的 dtsi/bindings 编一个参考板 dtb，验证 6.12 头文件链路
set -u
W=/root/src/dts-work3
R=/mnt/e/dandelion-6.12/refs/rabbit-r1
A=/root/src/ack-6.12
T=/tmp/dts3
rm -rf "$W" "$T"; mkdir -p "$W" "$T"

cp "$R/arch/arm64/boot/dts/mediatek/mt6765.dtsi" "$W/"
cp "$R/arch/arm64/boot/dts/mediatek/mt6357.dtsi" "$W/"
cp "$R/arch/arm64/boot/dts/mediatek/mt6765-nokia-roo.dts" "$W/"

# 整目录复制 rabbit 的 mediatek dt-bindings（覆盖 6.12 缺的/旧的头）
mkdir -p "$W/include"
cp -a "$R/include/dt-bindings" "$W/include/"
echo "已复制 rabbit dt-bindings: $(find "$W/include" -type f | wc -l) 个文件"

cd "$W" || exit 1
echo "=== cpp ==="
cpp -nostdinc -I "$W/include" -I "$A/include" -I "$A/arch/arm64/boot/dts" -I "$W" \
    -undef -D__DTS__ -x assembler-with-cpp -o "$T/roo.dts.pre" mt6765-nokia-roo.dts 2>"$T/cpp.err"
RC=$?
echo "cpp rc=$RC"
if [ $RC -ne 0 ] || [ -s "$T/cpp.err" ]; then
  echo "--- cpp 输出 ---"; head -15 "$T/cpp.err"
  [ $RC -ne 0 ] && exit 1
fi
echo "预处理产物: $(stat -c %s "$T/roo.dts.pre" 2>/dev/null || echo 0) 字节"

echo "=== dtc ==="
dtc -I dts -O dtb -o "$W/roo.dtb" "$T/roo.dts.pre" 2>"$T/dtc.err"
echo "dtc rc=$?"
head -20 "$T/dtc.err"
ls -lh "$W/roo.dtb" 2>/dev/null || echo "(无 dtb)"
