#!/bin/bash
# 用 Neutron clang 24 重编 4.19 对照内核（修正 PATH，避免混用系统 LLVM 18 工具）
set -u
R=/root/src/blossom-4.19-universal
OUT=/mnt/e/dandelion-6.12/out
TC=/root/tc/neutron

export PATH="$TC/bin:$PATH"
echo "=== 工具链版本（必须都是 24）==="
clang --version | head -1
ld.lld --version | head -1
llvm-ar --version | head -1
llvm-objcopy --version | head -1
which clang ld.lld llvm-ar llvm-objcopy llvm-strip llvm-nm llvm-objdump

cd "$R" || exit 1

echo
echo "=== 彻底清理 ==="
rm -rf out-n24

CMD=(make ARCH=arm64 O=out-n24 CC=clang CROSS_COMPILE=aarch64-linux-gnu-
     LD=ld.lld AR=llvm-ar NM=llvm-nm OBJCOPY=llvm-objcopy OBJDUMP=llvm-objdump
     STRIP=llvm-strip READELF=llvm-readelf HOSTCC=clang)

echo "=== defconfig ==="
"${CMD[@]}" blossom_defconfig >/tmp/n24-cfg.log 2>&1
echo "  rc=$?"

echo
echo "=== 编译 ==="
"${CMD[@]}" -j"$(nproc)" Image.gz >/tmp/n24-build.log 2>&1
RC=$?
echo "  rc=$RC"
if [ $RC -ne 0 ]; then
  grep -iE 'error' /tmp/n24-build.log | head -15
  exit 1
fi
ls -l out-n24/arch/arm64/boot/Image.gz
cp out-n24/arch/arm64/boot/Image.gz "$OUT/Image-419n24.gz"
printf '  解压后 %.2f MB\n' "$(echo "scale=4;$(stat -c%s out-n24/arch/arm64/boot/Image)/1048576"|bc)"
echo "  → $OUT/Image-419n24.gz"
