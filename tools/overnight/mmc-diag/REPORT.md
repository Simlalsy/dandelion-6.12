# T188 MMC diagnostic build — offline only

**Diagnostic only; not a media fix.** No phone/UART/hardware test was performed. Use is new RAM-boot-only `boot.img`; production remains untouched.

## Actual embedded FDT changed

The Linux-consumed FDT is the 32,678-byte `bringup_board_dtb` initialized in `drivers/misc/bringup_fdt_blob.h`, compiled into `bringup_fdt_override.o`; `bringup_override_fdt()` switches to it. Normal `dandelion.dtb` is not this input.

Patched only the extracted blob with `fdtput`: at `/soc/mmc@11230000`, `max-frequency` 200000000→52000000 (0x03197500), removed `mmc-hs200-1_8v`. Blob 32678→32666 bytes, SHA-256 `1811265bae33b586ac0641d50a123ff2b535ffd64c2ca56c2e02b42c84174bbb`. DTC diff is exactly those two properties; other nodes untouched. Regenerated header SHA-256 `cba4aaba57f52b7b1ba2ae9baadf061900dbc7932727dd1cec7c9f7ebb202c72`. Final Image/vmlinux contain modified blob once at offsets `0x138ad38`/`0x139ad38`, original zero times.

## Driver logging

Private `/root/src/t188-mmc-diag`, originally exact clone of #151. Added `T188_MMC` `dev_err_ratelimited` only on cmd error, data error, DMA stop/inactive timeout. Data log carries mmc host/opcode/arg/timing/mclk, blocks/blksize/xfer bytes/sg, data and host error, events, INT/INTEN/DMA_CFG/DMA_CTRL/SDC_STS; command log adds INT status/RSP0. Error-only register snapshots precede reset; recovery/timeout/clock behavior unchanged. Config SHA-256 `dae7241a7875faa88ebe83bf40827552e5c00472dedd1ac167a7ab919767a9d7`, byte-identical to `config-151`.

## Outputs (`F:\9a\work\overnight\t188-mmc-diag\artifacts`)

- `t188-mmc-diag-ramboot-boot.img`: 67,108,864 B, SHA-256 `ebcfc0e834b2880667fda916be3515b7ba8acd95c43751e8713d5a42e3d88d37`; partial `t188-mmc-diag-ramboot-partial.img`: 12,875,776 B, `4ec9106a0a01b4bc3f9b42640378ca8480ab1bb385f4781c76e9d28a883fc205`.
- `t188-mmc-diag-Image.gz`: 12,726,562 B, `4432558916dc8bccf012df36bb5b21cf24e037ec44e9dda07f8f20ce1e14f9be`; `t188-mmc-diag-Image`: 34,633,736 B, `1fcb3204b71d6efdd7440d49bc9af040b499591da4cf6ad6d2b56edad9de6c8c`; `-vmlinux`: 400,543,976 B, `bac0597d00a4a4f7fc133b80e928e07c57adbb38305b4a414edc3b3cf4f4577e`.
- `build-152.log`, `t188-mmc-diag.patch`, `t188-mmc-fdt.patch`, `bringup_fdt_blob-header.diff`, `SHA256SUMS`; audit evidence under `..\evidence`.

Build `#152 SMP PREEMPT` succeeded; symbols unmangled. Boot embeds new gzip and byte-identical production init `7584d062…0699` (native-watchdog-disabled). Packer's raw CPIO equals t172; its newly compressed ramdisk is SHA-256 `066fdb60…4657b` (t172's compressed bytes differ), so boot-v2 ID was recomputed. External vendor FDT remains original `f8f91273…a256` (126,985 B). Unmodified private rebuild was `#151` but hashed differently because source path is embedded; original #151 gzip remains `a59b4d69…b88c`, unchanged.
