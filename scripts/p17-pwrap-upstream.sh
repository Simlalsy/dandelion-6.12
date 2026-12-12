#!/bin/bash
# 1) 看 reset_control_reset(wrp->rstc) 所在函数 2) 尝试取上游 mt6765.dtsi 的 pwrap 写法
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. reset_control_reset 所在函数（2020-2075）==="
sed -n '2020,2075p' drivers/soc/mediatek/mtk-pmic-wrap.c

echo
echo "=== B. 该函数名 ==="
awk 'NR<=2058 && /^static .*\(/ {last=NR": "$0} END{}' drivers/soc/mediatek/mtk-pmic-wrap.c
grep -n '^static' drivers/soc/mediatek/mtk-pmic-wrap.c | awk -F: '$1<2058' | tail -3

echo
echo "=== C. 网络可用性 + 上游 mt6765.dtsi（用 curl UA 绕 Anubis）==="
for u in \
  "https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git/plain/arch/arm64/boot/dts/mediatek/mt6765.dtsi" \
  "https://raw.githubusercontent.com/torvalds/linux/master/arch/arm64/boot/dts/mediatek/mt6765.dtsi" ; do
  echo "--- $u ---"
  curl -sS --max-time 20 -A 'curl/8.5.0' "$u" -o /tmp/up.dtsi -w 'HTTP %{http_code} size=%{size_download}\n' 2>&1 | tail -2
  if [ -s /tmp/up.dtsi ]; then
    grep -n -A14 'pwrap@1000d000' /tmp/up.dtsi | head -25
    break
  fi
done
