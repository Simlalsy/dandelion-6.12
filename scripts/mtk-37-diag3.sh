#!/bin/bash
cd /root/src/ack-6.12 || exit 1
echo "=========== umask ==========="
umask | sed 's/^/  /'
echo
echo "=========== build just fixdep ==========="
make ARCH=arm64 LLVM=1 scripts/basic/fixdep 2>&1 | sed 's/^/  /'
echo
echo "=========== inspect it ==========="
ls -l scripts/basic/fixdep 2>&1 | sed 's/^/  /'
file scripts/basic/fixdep 2>&1 | sed 's/^/  /'
getfacl -p scripts/basic/fixdep 2>/dev/null | sed 's/^/  /'
echo
echo "=========== exec test ==========="
./scripts/basic/fixdep; echo "  rc=$?"
echo
echo "=========== mount for scripts/basic ==========="
findmnt -T scripts/basic 2>&1 | sed 's/^/  /'
echo
echo "=========== lsattr ==========="
lsattr -d scripts/basic 2>&1 | sed 's/^/  /'
lsattr scripts/basic/fixdep 2>&1 | sed 's/^/  /'
echo
echo "=========== noexec check via a tiny C program ==========="
printf 'int main(void){return 42;}\n' > /tmp/t.c
cc -o /root/src/ack-6.12/t_exit42 /tmp/t.c && chmod +x /root/src/ack-6.12/t_exit42
ls -l /root/src/ack-6.12/t_exit42 | sed 's/^/  /'
/root/src/ack-6.12/t_exit42; echo "  tiny prog rc=$? (42 means exec works)"
rm -f /root/src/ack-6.12/t_exit42 /tmp/t.c
