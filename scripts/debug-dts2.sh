#!/bin/bash
W=/root/src/dts-work2
A=/root/src/ack-6.12
echo "=== 文件是否存在 ==="
ls -l "$W/include/dt-bindings/pinctrl/" 2>&1
echo
echo "=== 重新预处理 ==="
rm -f /tmp/cpp3.err /tmp/roo.dts.pre
cpp -nostdinc -I "$W/include" -I "$A/include" -I "$A/arch/arm64/boot/dts" -I "$W" \
    -undef -D__DTS__ -x assembler-with-cpp -o /tmp/roo.dts.pre "$W/mt6765-nokia-roo.dts" 2>/tmp/cpp3.err
echo "rc=$?"
echo "--- 错误 ---"
cat /tmp/cpp3.err | head -20
echo "--- 预处理产物 ---"
ls -lh /tmp/roo.dts.pre 2>/dev/null
if [ -s /tmp/roo.dts.pre ]; then
  dtc -I dts -O dtb -o "$W/roo.dtb" /tmp/roo.dts.pre 2>/tmp/dtc3.err
  echo "dtc rc=$?"
  head -20 /tmp/dtc3.err
  ls -lh "$W/roo.dtb" 2>/dev/null
fi
