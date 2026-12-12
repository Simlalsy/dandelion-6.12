#!/bin/bash
cd /root/src/ack-6.12 || exit 1
echo "=========== contents of scripts/basic ==========="
ls -la scripts/basic/ | head -30 | sed 's/^/  /'
echo
echo "=========== git status: any deleted/missing source files? ==========="
git status --porcelain | grep -v '^??' | sed 's/^/  /'
echo "  --- count of deleted tracked files:"
git status --porcelain | grep -c '^ D' | sed 's/^/  /'
echo
echo "=========== is scripts/basic/fixdep.c tracked and present? ==========="
git ls-files scripts/basic/ | sed 's/^/  /'
echo
echo "=========== does make see the rule from a subdir? ==========="
make -C scripts/basic 2>&1 | head -10 | sed 's/^/  /'
echo
echo "=========== try building scripts_basic phony ==========="
make ARCH=arm64 LLVM=1 scripts_basic 2>&1 | tail -20 | sed 's/^/  /'
echo
echo "=========== resulting binary ==========="
ls -la scripts/basic/fixdep 2>&1 | sed 's/^/  /'
