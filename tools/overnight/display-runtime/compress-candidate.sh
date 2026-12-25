#!/bin/bash
set -euo pipefail
ROOT=/mnt/f/9a/work/t172-display-runtime/final
IMG=$ROOT/rootfs/t172-vnc-fix-root.img
GZ=$ROOT/artifacts/t172-vnc-fix-root.img.gz
mkdir -p "$ROOT/artifacts"
if [ -e "$GZ" ]; then echo "refusing to overwrite $GZ" >&2; exit 1; fi
echo "compressor=gzip -6 start=$(date -u +%FT%TZ)"
gzip -6 -c "$IMG" > "$GZ"
echo "end=$(date -u +%FT%TZ)"
ls -l "$IMG" "$GZ"
sha256sum "$IMG" "$GZ" | tee "$ROOT/artifacts/SHA256SUMS"
gzip -t "$GZ"
echo "gzip_test_exit=$?"
