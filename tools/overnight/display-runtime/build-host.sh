#!/bin/bash
set -euo pipefail
ROOT=/mnt/f/9a/work/t172-display-runtime/final
mkdir -p "$ROOT/build/host" "$ROOT/evidence"
CC=gcc
COMMON="-O2 -std=gnu11 -fPIC -Wall -Wextra -Werror -Wformat=2"
# Real-symbol stand-ins for host preload testing only.
$CC $COMMON -I"$ROOT/tests" -shared -fPIC -Wl,-soname,libvendor_mock.so -o "$ROOT/build/host/libvendor_mock.so" "$ROOT/tests/vendor_mock.c"
# Same shim source, glibc x86_64 build with host logging/Android mock declarations.
$CC $COMMON -DVNC_SHIM_HOST_TEST -I"$ROOT/src" -shared -fPIC -Wl,-soname,libvnc_ahb_shim_host.so -o "$ROOT/build/host/libvnc_ahb_shim_host.so" "$ROOT/src/vnc_ahb_shim.c"
$CC $COMMON -I"$ROOT/tests" -o "$ROOT/build/host/host_test" "$ROOT/tests/host_test.c" -L"$ROOT/build/host" -lvendor_mock -Wl,-rpath,'$ORIGIN'
set +e
LD_PRELOAD="$ROOT/build/host/libvnc_ahb_shim_host.so" "$ROOT/build/host/host_test" --quiet > "$ROOT/evidence/host-test.txt" 2>&1
rc=$?
set -e
cat "$ROOT/evidence/host-test.txt"
echo "host test exit=$rc"
exit $rc
