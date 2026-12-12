#!/bin/bash
# 装 Neutron clang 24（官方内核用的就是它），用它重编 4.19 对照内核
set -u
R=/root/src/blossom-4.19-universal
OUT=/mnt/e/dandelion-6.12/out
TC=/root/tc/neutron

echo "=== 安装 Neutron clang 24 ==="
if [ ! -x "$TC/bin/clang" ]; then
  mkdir -p "$TC"
  cd "$TC" || exit 1
  if [ ! -x antman ]; then
    curl -fsSL -o antman "https://raw.githubusercontent.com/Neutron-Toolchains/antman/main/antman" || exit 1
    chmod +x antman
  fi
  ./antman -S || { echo "  !! antman 失败"; exit 1; }
fi
"$TC/bin/clang" --version | head -2 || { echo "  !! 没装好"; exit 1; }

cd "$R" || exit 1

echo
echo "=== 清理配置 ==="
rm -rf out-n24

CMD=(make ARCH=arm64 O=out-n24
  CC="$TC/bin/clang"
  LD="$TC/bin/ld.lld"
  AR="$TC/bin/llvm-ar"
  NM="$TC/bin/llvm-nm"
  OBJCOPY="$TC/bin/llvm-objcopy"
  OBJDUMP="$TC/bin/llvm-objdump"
  STRIP="$TC/bin/llvm-strip"
  READELF="$TC/bin/llvm-readelf"
  HOSTCC="$TC/bin/clang"
  CROSS_COMPILE=aarch64-linux-gnu-)

echo "=== defconfig ==="
"${CMD[@]}" blossom_defconfig >/tmp/n24-cfg.log 2>&1
echo "  rc=$?"

echo
echo "=== 编译 ==="
"${CMD[@]}" -j"$(nproc)" Image.gz >/tmp/n24-build.log 2>&1
RC=$?
echo "  rc=$RC"
if [ $RC -ne 0 ]; then
  grep -iE 'error|Error [0-9]' /tmp/n24-build.log | head -15
  exit 1
fi
ls -l out-n24/arch/arm64/boot/Image.gz
cp out-n24/arch/arm64/boot/Image.gz "$OUT/Image-419n24.gz"
printf '  解压后 %.2f MB\n' "$(echo "scale=4;$(stat -c%s out-n24/arch/arm64/boot/Image)/1048576"|bc)"
echo "  → $OUT/Image-419n24.gz"
