#!/bin/bash
# 关键：pwrap 的 PWRAP_CAP_RESET 会不会因为 dtsi 没有 resets 属性而 probe 失败
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. reset/core.c: __of_reset_control_get 在没有 reset-names 时的行为 ==="
awk '/__of_reset_control_get\(struct device_node/{f=1} f{print NR": "$0} f&&/^}/{c++; if(c==1) exit}' drivers/reset/core.c | head -60

echo
echo "=== B. devm_reset_control_get 定义 ==="
grep -n 'devm_reset_control_get(struct device\|__devm_reset_control_get(struct device\|static struct reset_control \*__devm_reset_control_get' drivers/reset/core.c

echo
echo "=== C. ack-6.12 的 mt6765.dtsi 里有没有 resets 属性 ==="
grep -n 'resets\|reset-names' arch/arm64/boot/dts/mediatek/mt6765.dtsi | head -20

echo
echo "=== D. 主线其它 mt6xxx 板的 pwrap 节点是否有 resets（拿 8183 对照）==="
for f in mt8183-kukui.dtsi mt8183.dtsi mt8192.dtsi; do
  p=arch/arm64/boot/dts/mediatek/$f
  echo "--- $f ---"
  [ -f $p ] && awk '/pwrap@/{f=1} f{print NR": "$0} f&&/};/{exit}' $p
done

echo
echo "=== E. mtk_wdt 是否注册为 reset provider（mt6765-wdt data）==="
awk '/static const struct mtk_wdt_data mt6765_data/{f=1} f{print NR": "$0} f&&/^};/{exit}' drivers/watchdog/mtk_wdt.c
grep -n 'reset_controller_register\|reset-controller' drivers/watchdog/mtk_wdt.c | head
