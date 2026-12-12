#!/bin/bash
# 4.19 树在 LLVM=1 下不支持交叉（4.19 没有 LLVM=1 支持），改用 clang + aarch64 交叉 binutils
set -u
R=/root/src/blossom-4.19-universal
OUT=/mnt/e/dandelion-6.12/out

echo "=== 安装 aarch64 交叉 binutils ==="
export DEBIAN_FRONTEND=noninteractive
apt-get install -y --no-install-recommends binutils-aarch64-linux-gnu >/tmp/apt2.log 2>&1
echo "  rc=$?"
which aarch64-linux-gnu-ld aarch64-linux-gnu-as aarch64-linux-gnu-objcopy 2>/dev/null

cd "$R" || exit 1

echo
echo "=== 清理并重新配置 ==="
rm -rf out-verify
MAKEFILE_CMD=(make ARCH=arm64 O=out-verify
  CC=clang CROSS_COMPILE=aarch64-linux-gnu-
  LD=ld.lld AR=llvm-ar NM=llvm-nm OBJCOPY=llvm-objcopy OBJDUMP=llvm-objdump
  STRIP=llvm-strip READELF=llvm-readelf HOSTCC=clang)

echo "=== defconfig ==="
"${MAKEFILE_CMD[@]}" blossom_defconfig >/tmp/v-cfg.log 2>&1
echo "  rc=$?"

echo
echo "=== 编译 ==="
"${MAKEFILE_CMD[@]}" -j"$(nproc)" Image.gz >/tmp/v-build.log 2>&1
RC=$?
echo "  rc=$RC"
if [ $RC -ne 0 ]; then
  echo "--- 错误摘要 ---"
  grep -iE 'error|Error [0-9]' /tmp/v-build.log | head -20
  exit 1
fi
ls -l out-verify/arch/arm64/boot/Image.gz
cp out-verify/arch/arm64/boot/Image.gz "$OUT/Image-419verify.gz"
printf '  Image 解压后 %.2f MB\n' "$(echo "scale=4;$(stat -c%s out-verify/arch/arm64/boot/Image)/1048576"|bc)"
echo "  → $OUT/Image-419verify.gz"
