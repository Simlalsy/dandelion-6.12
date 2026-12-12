#!/bin/bash
echo "=== toolchain ==="
for t in make gcc g++ clang ld.lld llvm-ar bc flex bison python3 git rsync zip unzip cpio; do
  p=$(command -v "$t" 2>/dev/null)
  printf '%-10s %s\n' "$t" "${p:--}"
done
echo "=== versions ==="
make --version 2>/dev/null | head -1
gcc --version 2>/dev/null | head -1
clang --version 2>/dev/null | head -1
python3 --version 2>/dev/null
echo "=== resources ==="
nproc
free -g | head -2
df -h /mnt/e / 2>/dev/null | tail -3
