#!/bin/bash
# WSL Ubuntu-24.04 root. Build corrected final raw from our diagnostic raw; never touch t170 or diagnostic raw.
set -euo pipefail
export LC_ALL=C
ROOT=/mnt/f/9a/work/t172-display-runtime/final
SRC=/mnt/f/9a/work/t172-display-runtime/rootfs/t172-vnc-diag-root.img
SRC_SHA=da941b6a20505104569cd6ed93a675cbee2403fada6a6d8ad1909ddc63395400
IMG=$ROOT/rootfs/t172-vnc-fix-root.img
MNT=$ROOT/rootfs/mnt
LOG=$ROOT/evidence
mkdir -p "$ROOT/rootfs" "$MNT" "$LOG" "$ROOT/artifacts"
LOOP=
cleanup() {
  rc=$?
  set +e
  cd /
  sync
  if mountpoint -q "$MNT"; then umount "$MNT" || umount -l "$MNT"; fi
  if [ -n "$LOOP" ] && losetup "$LOOP" >/dev/null 2>&1; then losetup -d "$LOOP"; fi
  echo "cleanup rc=$rc mount_left=$(mountpoint -q "$MNT" && echo yes || echo no)"
  exit "$rc"
}
trap cleanup EXIT
echo "=== verify read-only diagnostic raw base"
sha256sum "$SRC" | tee "$LOG/base-diag-raw-sha256.txt"
grep -q "$SRC_SHA" "$LOG/base-diag-raw-sha256.txt"
if [ -e "$IMG" ]; then echo "refusing to overwrite $IMG" >&2; exit 1; fi
echo "=== copy diagnostic raw to new corrected raw"
cp --sparse=always "$SRC" "$IMG"
sync -f "$IMG"
ls -ls "$SRC" "$IMG"
echo "=== mount only corrected copy"
LOOP=$(losetup --find --show "$IMG")
echo "loop=$LOOP"
mount -t ext4 "$LOOP" "$MNT"
findmnt -no SOURCE,FSTYPE,OPTIONS "$MNT"
cd "$MNT"
test -f vendor/bin/vncserver
test -f vendor/lib64/libvncserver.so
test -f vendor/bin/uinputd
grep -q 'T172 diagnostic candidate' vendor/etc/init/vncserver.rc
cp vendor/etc/init/vncserver.rc "$LOG/vncserver.rc.diagnostic"
install -o 0 -g 2000 -m 0644 "$ROOT/build/libvnc_ahb_shim.so" vendor/lib64/libvnc_ahb_shim.so
cat "$ROOT/rootfs-stage/vncserver.rc" > vendor/etc/init/vncserver.rc
chown 0:0 vendor/etc/init/vncserver.rc
chmod 0644 vendor/etc/init/vncserver.rc
echo "=== installed files"
stat -c '%n inode=%i mode=%a uid=%u gid=%g size=%s' vendor/lib64/libvnc_ahb_shim.so vendor/etc/init/vncserver.rc vendor/bin/vncserver vendor/bin/uinputd vendor/etc/init/uinputd.rc
sha256sum vendor/lib64/libvnc_ahb_shim.so vendor/etc/init/vncserver.rc vendor/bin/vncserver vendor/bin/uinputd vendor/etc/init/uinputd.rc | tee "$LOG/candidate-installed-sha256.txt"
test "$(sha256sum vendor/lib64/libvnc_ahb_shim.so | cut -d' ' -f1)" = "$(sha256sum "$ROOT/build/libvnc_ahb_shim.so" | cut -d' ' -f1)"
echo "=== init rc as installed"
cat vendor/etc/init/vncserver.rc
cd /
sync
umount "$MNT"
losetup -d "$LOOP"
LOOP=
echo "=== read-only filesystem check"
e2fsck -fn "$IMG" > "$LOG/candidate-fsck.txt" 2>&1 || { rc=$?; cat "$LOG/candidate-fsck.txt"; if [ "$rc" -ge 4 ]; then exit "$rc"; fi; }
cat "$LOG/candidate-fsck.txt"
echo "=== readback from unmounted corrected candidate"
debugfs -R 'cat /vendor/etc/init/vncserver.rc' "$IMG" 2> "$LOG/candidate-debugfs-stderr.txt" > "$LOG/candidate-vncserver.rc.readback"
diff -u "$ROOT/rootfs-stage/vncserver.rc" "$LOG/candidate-vncserver.rc.readback"
debugfs -R 'dump /vendor/lib64/libvnc_ahb_shim.so /mnt/f/9a/work/t172-display-runtime/final/evidence/candidate-readback-libvnc_ahb_shim.so' "$IMG" 2>> "$LOG/candidate-debugfs-stderr.txt"
cmp "$ROOT/build/libvnc_ahb_shim.so" "$LOG/candidate-readback-libvnc_ahb_shim.so"
sha256sum "$LOG/candidate-readback-libvnc_ahb_shim.so"
echo "=== final corrected raw hash"
sha256sum "$IMG" | tee "$LOG/candidate-raw-sha256.txt"
echo "=== successful T172 corrected rootfs build"
