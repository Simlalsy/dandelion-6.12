#!/bin/bash
# 找出 4.19 树里 -mcpu=armv8-a 的来源并改成 cortex-a53，然后重新编译
set -u
R=/root/src/blossom-4.19-universal
cd "$R" || exit 1

echo "=== 搜索来源 ==="
grep -rn 'armv8-a' arch/arm64/Makefile Makefile 2>/dev/null | head -10

echo
echo "=== 打补丁 ==="
sed -i 's/-mcpu=armv8-a+crc+crypto/-mcpu=cortex-a53+crc+crypto/g' arch/arm64/Makefile Makefile 2>/dev/null
sed -i 's/-mcpu=armv8-a/-mcpu=cortex-a53/g' arch/arm64/Makefile Makefile 2>/dev/null
grep -rn 'mcpu=' arch/arm64/Makefile Makefile 2>/dev/null | head -10

echo
echo "=== 重新编译（不带 KCFLAGS）==="
make ARCH=arm64 LLVM=1 O=out-verify -j"$(nproc)" Image.gz >/tmp/v-build.log 2>&1
RC=$?
echo "  rc=$RC"
if [ $RC -ne 0 ]; then
  grep -iE 'error' /tmp/v-build.log | head -20
  exit 1
fi
ls -l out-verify/arch/arm64/boot/Image.gz
cp out-verify/arch/arm64/boot/Image.gz /mnt/e/dandelion-6.12/out/Image-419verify.gz
printf '  Image 解压后 %.2f MB\n' "$(echo "scale=4;$(stat -c%s out-verify/arch/arm64/boot/Image)/1048576"|bc)"
echo "  → /mnt/e/dandelion-6.12/out/Image-419verify.gz"
