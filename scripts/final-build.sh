#!/bin/bash
# 最终构建：dandelion 6.12 Image.gz + dandelion.dtb，并打包 boot.img
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$A" || exit 1

echo "=== 配置确认 ==="
grep -cE '^CONFIG_' .config
for k in CONFIG_ARCH_MEDIATEK CONFIG_PINCTRL_MT6765 CONFIG_MTK_PMIC_WRAP CONFIG_MMC_MTK \
         CONFIG_SERIAL_8250_MT6577 CONFIG_MTK_SCPSYS_PM_DOMAINS CONFIG_MEDIATEK_WATCHDOG \
         CONFIG_MFD_MT6397 CONFIG_REGULATOR_MT6357 CONFIG_PSTORE_RAM; do
  printf '  %-34s %s\n' "$k" "$(grep -E "^${k}=" .config 2>/dev/null || echo 'NOT SET')"
done

echo
echo "=== 串行引导主机工具（避免 -j16 撞车）==="
make ARCH=arm64 LLVM=1 -j1 prepare scripts >/tmp/boot.log 2>&1
echo "  rc=$?"

echo
echo "=== 全量构建 ==="
START=$(date +%s)
make ARCH=arm64 LLVM=1 -j16 Image Image.gz dtbs >/tmp/build-final.log 2>&1
RC=$?
END=$(date +%s)
echo "  rc=$RC  耗时 $((END-START)) 秒"

if [ $RC -ne 0 ]; then
  echo "=== 失败，最后 40 行 ==="
  tail -40 /tmp/build-final.log
  exit 1
fi

echo
echo "=== 产物 ==="
ls -lh arch/arm64/boot/Image arch/arm64/boot/Image.gz arch/arm64/boot/dts/mediatek/dandelion.dtb 2>/dev/null

echo
echo "=== 拷贝到 out ==="
cp arch/arm64/boot/Image.gz "$OUT/Image.gz"
cp arch/arm64/boot/dts/mediatek/dandelion.dtb "$OUT/dandelion.dtb"
ls -lh "$OUT/Image.gz" "$OUT/dandelion.dtb"

echo
echo "=== 关键符号进镜像验证 ==="
for s in 'mt6765-power-controller' 'mediatek,mt6765-mmc' 'mediatek,mt6765-wdt' 'mediatek,mt6765-m4u'; do
  n=$(strings arch/arm64/boot/Image.gz 2>/dev/null | grep -c "$s" || true)
  n2=$(strings vmlinux 2>/dev/null | grep -c "$s" || true)
  printf '  %-30s vmlinux=%s\n' "$s" "$n2"
done

echo
echo "=== 错误/告警统计 ==="
echo "  error: $(grep -c 'Error' /tmp/build-final.log || true)   warning: $(grep -c 'warning:' /tmp/build-final.log || true)"
