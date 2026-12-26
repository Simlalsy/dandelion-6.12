# t183-clean-rootfs — offline daily/cleanup candidate

> **Public archival copy (2026-12-25).** This report predates hardware validation and is retained as authored history. Its lab-local Markdown links to raw/gzip images, logs, and artifacts that are not redistributed are shown as code references. Lab absolute paths are provenance only; see `docs/82-t195-overnight-daily-candidate.md` and `tools/overnight/README.md` for the later hardware outcomes.

**Status: HARDWARE-UNTESTED; boot test pending.** No phone, COM, ADB, USB, or network action was used for this candidate. The source and final image were never written.

## Deliverables

| File | Bytes | SHA-256 |
|---|---:|---|
| `t183-clean-root.img` | 3,444,244,480 | `CBCAE6BEAE36EF984E239500B8B25C33B2D4EBC07B1527C7D77D0FF913E0B29C` |
| `t183-clean-root.img.gz` | 714,464,598 | `276B626BA7BC45444BB752ABF605CC50FCE5C66A6F06527AA7EF70B56AA9B722` |
| Unchanged source final (verified original; not copied into this folder) | 3,444,244,480 | `E25C6A87F649A97A7EEDC316FB7A07C6751010695B4573DF791093913DE5FB41` |

The source hash was identical before copying, after candidate creation, gzip encoding, and readback. Gzip used `gzip -6 -n`; `gzip -t` exited 0. Decompressing the gzip stream without writing it back to disk produced SHA-256 `CBCAE6BEAE36EF984E239500B8B25C33B2D4EBC07B1527C7D77D0FF913E0B29C`, exactly matching the delivered raw image.

## Patch list: one ext4 file replaced

Only `/vendor/etc/init/t164cap2fb.rc` was changed inside the copied ext4 filesystem.

- Original: inode 5052, regular mode `0644`, uid/gid `0:0`, 208 bytes, SHA-256 `5D94B9F121F26C8DBC1870DD9478589B7449BA4304868D093C64658FD86875DC`.
- Patched: inode 5052 reused, regular mode `0644`, uid/gid `0:0`, 351 bytes, SHA-256 `0156727341F81A6E02AAF95AD51A7BD2F393DEC99745433E5F7F2503E9A6ECEE`.
- The original service stanza is untouched, including `disabled`. Only `on property:sys.boot_completed=1` and its `start vendor.t164cap` child were commented out, with two explanatory comments added. Exact diff: `artifacts/t164cap2fb.patch.txt`.
- `debugfs` dumped the installed candidate file to `artifacts/installed.t164cap2fb.rc`; byte comparison with the intended patch returned 0. Note `installed.t164cap2fb.rc` was also used as a text log; `artifacts/candidate.rc.txt` is the direct `debugfs cat` readback.
- Absolute source timestamps/generation changed on the replaced inode; old file content is preserved in `artifacts/original.t164cap2fb.rc`. Extent mapping changed for that file only as part of remove/write.

No other ext4 path was modified. `t164-diag.rc`, `t164-snap.rc`, `t164fbrelay.rc`, `t164-cap2fb.sh`, `t164-diag.sh`, `t164-snap.sh`, and `cap2fb` read back identically from source and candidate. No recovery-critical file was removed. No audio, camera, sensor, power, or other behavior was changed.

## Filesystem and compression checks

- e2fsck 1.47.0 (5-Feb-2023), `e2fsck -fn t183-clean-root.img`: exit 0; Passes 1–5 complete; filesystem `clean`; `5055/212992 files (0.5% non-contiguous), 449899/840880 blocks`. Raw log: `artifacts/e2fsck.txt`.
- Before/after `debugfs stat`: `artifacts/source.inode.txt`, `artifacts/candidate.inode.txt`.
- `gzip -t` and decompressed-stream hash: `artifacts/gzip.txt`.
- All artifact hashes: `artifacts/SHA256SUMS.txt`.
- Self-contained rebuild recipe (writes a new output directory and refuses to overwrite): `reproduce-t183.sh`.

## Expected effect and pending work

On a future boot, `vendor.t164cap` should remain disabled, so the autostarted ~0.61-second `screencap | cap2fb` loop and its repeated `E cutils-trace` warnings should stop. This is an offline inference only, **not verified by booting**. If the framebuffer/VNC readback path depends on this relay, that display path must be tested. `t164diag` and `t164snap` remain installed and unchanged; one-shot boot-time trace warnings from other native processes and diagnostic relay behavior are not removed by this patch. The candidate is a boot/relay-isolation experiment for daily cleanup, not a claim of general device readiness.
