#!/usr/bin/env bash
# Rebuild the t183 candidate into a NEW directory. Never edits source/final.
set -euo pipefail
SRC=${1:-/mnt/f/9a/work/t172-bt-hal/rootfs/t172-bt-hal-root.img}
OUTDIR=${2:-/mnt/f/9a/work/overnight/t183-rebuilt}
EXPECTED_SOURCE=e25c6a87f649a97a7eedc316fb7a07c6751010695b4573df791093913de5fb41
PATHS=/vendor/etc/init
[ -f "$SRC" ] || { echo "Missing source" >&2; exit 1; }
[ "$(sha256sum "$SRC" | awk '{print $1}')" = "$EXPECTED_SOURCE" ] || { echo "Source hash mismatch" >&2; exit 1; }
[ ! -e "$OUTDIR" ] || { echo "Refusing to overwrite existing $OUTDIR" >&2; exit 1; }
mkdir -p "$OUTDIR"
RAW="$OUTDIR/t183-clean-root.img"
GZ="$RAW.gz"
cp --reflink=auto "$SRC" "$RAW"
[ "$(sha256sum "$RAW" | awk '{print $1}')" = "$EXPECTED_SOURCE" ]
cat > "$OUTDIR/patched.t164cap2fb.rc" <<'EOF'
service vendor.t164cap /system/bin/sh /vendor/bin/t164-cap2fb.sh
    user root
    group root graphics
    class main
    disabled
    stdio_to_kmsg

# t183 cleanup candidate: screenshot relay autostart disabled.
# The service above remains defined and disabled unless explicitly started.
# on property:sys.boot_completed=1
#     start vendor.t164cap
EOF
debugfs -w -R "rm $PATHS/t164cap2fb.rc" "$RAW"
debugfs -w -R "write $OUTDIR/patched.t164cap2fb.rc $PATHS/t164cap2fb.rc" "$RAW"
debugfs -w -R "set_inode_field $PATHS/t164cap2fb.rc mode 0100644" "$RAW"
debugfs -w -R "set_inode_field $PATHS/t164cap2fb.rc uid 0" "$RAW"
debugfs -w -R "set_inode_field $PATHS/t164cap2fb.rc gid 0" "$RAW"
debugfs -R "dump $PATHS/t164cap2fb.rc $OUTDIR/readback.rc" "$RAW"
cmp "$OUTDIR/patched.t164cap2fb.rc" "$OUTDIR/readback.rc"
e2fsck -fn "$RAW"
gzip -6 -n -c "$RAW" > "$GZ"
gzip -t "$GZ"
[ "$(gzip -dc "$GZ" | sha256sum | awk '{print $1}')" = "$(sha256sum "$RAW" | awk '{print $1}')" ]
sha256sum "$SRC" "$RAW" "$GZ" | tee "$OUTDIR/SHA256SUMS.txt"
echo "Built into $OUTDIR. Hardware-untested; boot test pending."
