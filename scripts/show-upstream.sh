#!/bin/bash
set -u
cd /root/src/ack-6.12 || exit 1
echo "=== upstream remote ==="
git remote -v
echo
echo "=== branch / commit ==="
git rev-parse --abbrev-ref HEAD
git log -1 --format="%H"
git log -1 --format="%ad" --date=iso
git log -1 --format="%s"
echo
echo "=== kernel version ==="
head -5 Makefile
echo
echo "=== tree size ==="
du -sh /root/src/ack-6.12
echo
echo "=== also present ==="
ls -d /root/src/*/ 2>/dev/null
du -sh /root/src/dandelion-4.19 2>/dev/null
