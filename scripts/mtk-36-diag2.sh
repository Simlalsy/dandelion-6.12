#!/bin/bash
echo "=========== disk space ==========="
df -h / /root /tmp 2>&1 | sed 's/^/  /'
echo
echo "=========== inode usage ==========="
df -i / | sed 's/^/  /'
echo
echo "=========== try building fixdep by hand ==========="
cd /root/src/ack-6.12 || exit 1
rm -f scripts/basic/fixdep
clang -O2 -o scripts/basic/fixdep scripts/basic/fixdep.c 2>&1 | head -20
echo "--- result ---"
ls -l scripts/basic/fixdep 2>&1 | sed 's/^/  /'
echo "--- exec test ---"
./scripts/basic/fixdep 2>&1 | head -3; echo "  rc=$?"
echo
echo "=========== mount flags for /root/src ==========="
findmnt -T /root/src/ack-6.12 2>&1 | sed 's/^/  /'
echo
echo "=========== is this an overlayfs / ros? ==========="
stat -f /root/src/ack-6.12 | sed 's/^/  /'
echo
echo "=========== dmesg tail (may show IO errors) ==========="
dmesg 2>/dev/null | tail -20 | sed 's/^/  /'
