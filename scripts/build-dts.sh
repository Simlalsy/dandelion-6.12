#!/bin/bash
# 用 cpp + dtc 单独编译 dts（不依赖内核构建系统，避免和正在跑的构建打架）
set -u
W=/root/src/dts-work
cd "$W" || exit 1

echo "=== 预处理 ==="
A=/root/src/ack-6.12
cpp -nostdinc -I "$W/include" -I "$A/include" -I "$A/arch/arm64/boot/dts" -I "$W" \
    -undef -D__DTS__ -x assembler-with-cpp \
    -o /tmp/dandelion.dts.pre dandelion.dts 2>/tmp/cpp.err
CPP_RC=$?
echo "cpp rc=$CPP_RC  错误行数=$(grep -c 'error' /tmp/cpp.err 2>/dev/null || echo 0)"
head -20 /tmp/cpp.err 2>/dev/null

if [ $CPP_RC -ne 0 ]; then
  echo "预处理失败，停止"
  exit 1
fi

echo "=== dtc 编译 ==="
dtc -I dts -O dtb -o /root/src/dts-work/dandelion.dtb /tmp/dandelion.dts.pre 2>/tmp/dtc.err
DTC_RC=$?
echo "dtc rc=$DTC_RC"
echo "--- dtc 警告/错误（前 30 行）---"
head -30 /tmp/dtc.err
echo "--- 错误统计 ---"
echo "error: $(grep -c 'Error' /tmp/dtc.err 2>/dev/null || echo 0)  warning: $(grep -c 'Warning' /tmp/dtc.err 2>/dev/null || echo 0)"
ls -lh /root/src/dts-work/dandelion.dtb 2>/dev/null || echo "(未生成 dtb)"
