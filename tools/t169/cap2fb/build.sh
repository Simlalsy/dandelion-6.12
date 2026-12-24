#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$ROOT/build"
NDK_BIN="${NDK_BIN:-/mnt/e/9a/work/ndk/android-ndk-r29/toolchains/llvm/prebuilt/windows-x86_64/bin}"
CLANG="$NDK_BIN/clang.exe"
if [[ "$CLANG" == *.exe ]]; then
  SRC="$(wslpath -w "$ROOT/src/cap2fb.c")"
  OUT="$(wslpath -w "$ROOT/build/cap2fb")"
else
  SRC="$ROOT/src/cap2fb.c"
  OUT="$ROOT/build/cap2fb"
fi
"$CLANG" --target=aarch64-linux-android33 -nostdlib -static -fno-pie -O2 \
  -std=gnu11 -ffreestanding -fno-builtin -fno-stack-protector \
  -fno-unwind-tables -fno-asynchronous-unwind-tables -fvisibility=hidden \
  -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wpedantic \
  -Wl,--build-id=none -Wl,-z,noexecstack -Wl,--gc-sections -s \
  -o "$OUT" "$SRC"
gcc -DCAP2FB_HOST -static -O2 -std=gnu11 -fno-ident -Wall -Wextra -Werror \
  -Wformat=2 -Wpedantic -s -Wl,--build-id=sha1 \
  -o "$ROOT/build/cap2fb-host-x86_64" "$ROOT/src/cap2fb.c"
sha256sum "$ROOT/build/cap2fb" "$ROOT/src/cap2fb.c" "$ROOT/tests/test_cap2fb.py"
if command -v python3 >/dev/null 2>&1; then
  python3 "$ROOT/tests/test_cap2fb.py"
fi
