# t192 crash-fix + keyboard-default rootfs candidate — offline build only

Built a **new** candidate by combining the already DDR-tested t185 keyboard-default rootfs with t184's 15,400-byte patched `ipconfigstore` binary. No phone, USB, ADB, fastboot, network, or GitHub was used. Existing artifacts were not modified; both input raws were re-hashed before and after and matched.

## Artifacts (new)

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| `F:\9a\work\overnight\t192-crash-keyboard-rootfs\t192-crash-keyboard-root.img` | 3,444,244,480 | `ccbdb06e147b189d1d99a442d36676004839f7272bd9f3e586080522422b852f` |
| `F:\9a\work\overnight\t192-crash-keyboard-rootfs\t192-crash-keyboard-root.img.gz` | 775,787,336 | `63b81c92a13f8d6b8e9dd2402e730c64a36cbe4486f225e3217267cd142ae654` |

Base raw (t185): `d775ae70a6aa2196d22d9c3059b5b7742fb66928ce70f8389c54bfee9b9c072f`.
t184 source raw: `6db4bba3cfcc1d230eb0dfbe85eae4aef9a6cb21c8ee35011dc94b2fef95ca41`.

## What changed

- Copied t185 raw with `cp --reflink=auto` into the new t192 path; verified the copy's hash before patching.
- t185 `/vendor/bin/ipconfigstore` dump: original SHA-256 `762338667e513ae7b09708ff7f9cda68162370ba7f47580a3ca0726c777ceb66`, 15,400 bytes.
- Extracted t184's patched binary by read-only `debugfs dump`: SHA-256 `9ecabfe10a51e4d9e63b927053be3dacb3554fd4412feca841ec7d88a1203114`, 15,400 bytes.
- Confirmed t185 inode 4476, regular `0755`, uid/gid `0:2000`, links 1, blockcount 32, data extent `(0-3):357841-357844`. Raw data offset `1465716736` (`0x575d1000`); bytes at that offset matched the original dump.
- Used `dd ... bs=1 seek=1465716736 count=15400 conv=notrunc iflag=fullblock status=none` to overwrite the embedded data only. No `debugfs` write, allocation, or metadata edit was performed.

## Validation

- Readback via `debugfs dump` from t192: 15,400 bytes, SHA-256 `9ecabfe10a51e4d9e63b927053be3dacb3554fd4412feca841ec7d88a1203114`; byte-identical to the t184 extraction.
- Target inode stat, data extents/allocated blocks, and absent xattrs were identical before/after the overwrite.
- Full raw comparison, t185 versus t192: **exactly 68 differing byte positions**, `0x575d2218..0x575d354f`, each exactly the original-to-patched embedded byte change. No other raw bytes differ.
- t185's `/vendor/bin/t185-ime-default.sh` (SHA-256 `9bab819b3c15500b1749146266b02d0ee52ab74c2aa3337f4b989d7767e06ab6`) and `/vendor/etc/init/t185-ime-default.rc` (SHA-256 `4f3f651870485f1baaf4d8b70d021a82927f91f82e1dac495cf4d89f14d8a415`) were readable and byte-identical to their staged originals; their inode snapshots matched untouched t185.
- `e2fsck -fn` exit **0**; 5057/212992 files, 0.5% non-contiguous, 449901/840880 blocks.
- `gzip -1 -n -c` output passed `gzip -t`. Decompressed stream: 3,444,244,480 bytes, SHA-256 equal to final t192 raw.

Evidence is in the new `artifacts` directory: raw and gzip hashes in `SHA256SUMS.txt`, complete build output in `build-validation.txt`, all 68 raw changes with offsets/values in `raw-diff.txt`, plus `e2fsck.txt`, `inodes`, and `readback`.

## Scope and rollback

The scoped claim for the binary patch is **only removal of the original `ipconfigstore` null-pointer crash**. It does **not** establish valid network configuration or Internet access; the t184 configuration was rejected. t192 is a **new, unflashed candidate and was not hardware tested**; it was not flashed or booted. t185 base behavior was tested separately under the DDR kernel, while t184's patched binary is separately documented as offline/harness-validated only. Existing rollback artifacts t191, t185, and t172 remain untouched; t185 raw was re-verified unchanged at the end of this build.
