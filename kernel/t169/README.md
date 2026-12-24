# T169 kernel review material — Linux 6.12.97 `#150`

This directory contains the reviewable December 24 kernel delta and exact build configuration snapshots for the Redroid lab milestone. It contains **no kernel source tree, `vmlinux`, `Image`, DTB or boot image**, and no kernel was rebuilt for publication. The files were copied or generated read-only from the maintainer's WSL build trees and `E:\9a\work\t166-kernel-rw` artifacts.

## Baseline and inherited state

- The actual `#150` source/build directory is `/root/src/t166-kernel-rw150` (WSL Ubuntu 24.04). `git rev-parse HEAD` is `f9211ef4472fbebd7b5676947356400b4bc39f0c` (`android16-6.12`, shallow/grafted), from `https://android.googlesource.com/kernel/common`.
- That working tree is dirty from prior bring-up. `git status --short` lists modified and untracked drivers, DTS, fscrypt/F2FS, TEEI, init and other files. Those are inherited lab changes, not all authored in T169, and the full dirty diff is intentionally not dumped here. In particular the T119 command-filtering code in `drivers/mmc/core/core.c` and non-read rejection in `drivers/mmc/core/queue.c` pre-date T166.
- `#147`–`#150` trees share the same tracked diff. Their recorded December 24 differences in this batch are configuration: T166 MMC gate already in the `#146` lineage, optional `INPUT_UINPUT` for `#147`, networking built-ins for `#148`, one QUOTA2_LOG symbol for `#149`, and one FUSE symbol for `#150`.

## Patch files

### `t166-mmc-rw-gate.patch`

This is the original authored T166 delta, preserved byte-for-byte (1,805 bytes; SHA-256 `aee23a9b10165e3a0ee99440c2f8bf0c0e6abbea160aa1e2d6fb92b7edd4c6b3`). It edits three MMC files relative to the earlier T119-lab state (present in `/root/src/ack-6.12-t145-lkfb`):

- `drivers/mmc/core/block.c`: replace the hard-coded `return 1;` in `mmc_blk_readonly()` with an early normal result when the saved cmdline contains `androidboot.hardware=redroid`; otherwise use the normal read-only/capability check.
- `drivers/mmc/core/core.c`: in `t119_reject_mrq()`, return false for that marker before applying inherited write-command rejection.
- `drivers/mmc/core/queue.c`: allow non-read block requests only when that marker is present.

The result is opt-in only by the cmdline literal; it is not a per-disk or per-partition filter and it disables earlier read-only safeguards for every MMC block disk in that boot. Do not use it on a daily-driver or production device. `t169-final-r1` run records report `BLOCK_RO rc=2 value=0`, `MOUNT ext4 rc=0`, and Android boot completion; this is the practical reason the gate exists.

Read-only verification performed for this publication:

```text
# applies to the earlier T119-lab worktree
git -C /root/src/ack-6.12-t145-lkfb apply --check .../t166-mmc-rw-gate.patch      -> rc 0

# the original post-image is present in current #150
git -C /root/src/t166-kernel-rw150 apply --check --reverse .../t166-mmc-rw-gate.patch -> rc 0
```

A forward apply check against the already-patched `#150` tree fails for the expected reason: the T166 postimage is already present there.

### `150-mmc-gating-vs-f9211ef.patch`

This additional 3,975-byte review snapshot (SHA-256 `41de2d6554581936f3db165aaa654ae29cf804764b8e888b0b6ecfd0e6a661f2`) is the exact `git diff` of only `drivers/mmc/core/{block,core,queue}.c` from the real `#150` tree against upstream `HEAD`, not a reconstruction. It adds 75 lines: 6 in `block.c`, 59 in `core.c`, 10 in `queue.c`, including context helpers. It is useful because the original T166 patch cannot be read as a standalone diff against upstream: it depends on T119 lines inherited from before T166.

In this actual net diff, `core.c` includes inherited `t119_reject_cmd()`/`t119_reject_mrq()` plus the new T166 early-return branch, and `queue.c` includes inherited includes and non-read blocking modified by T166. In `block.c` the inherited T119 `return 1;` has been replaced, so relative to upstream the only addition is the T166 Redroid branch before the unchanged normal capability return. Attribution: those `t119_*` additions are carried earlier lab state; the T166 `androidboot.hardware=redroid` branches in the three files are the newly authored change.

Read-only verification:

```text
git -C /root/src/t166-kernel-rw150 apply --check --cached .../150-mmc-gating-vs-f9211ef.patch -> rc 0
git -C /root/src/t166-kernel-rw150 apply --check --reverse .../150-mmc-gating-vs-f9211ef.patch -> rc 0
```

No kernel was modified by these checks and no other inherited files were selected for publication. This is not a clean upstream contribution candidate; it is a transparent snapshot of the code actually present in `#150`.

## Configurations and build

Snapshots are complete expanded `.config` files, not defconfig fragments. Deltas were generated from those files. All four build trees had the same inherited tracked-diff fingerprint during inspection; `.config` hashes matched these retained copies for the corresponding WSL trees.

| File | Purpose |
|---|---|
| `config-147` | `#147` starting snapshot, including T166 gate lineage and optional `CONFIG_INPUT_UINPUT=y`. 243,153 bytes, SHA-256 `5982b35cfeafbb5a3b64c55fc3685e0b81ed094dbd6d316fa5cfb068fc00f091`. |
| `config-147-to-148.diff` | Unified diff +362/−246 lines. 362 CONFIG symbols change values, all toward enabling/built-in support; IPv6, XFRM/IPsec, netfilter/conntrack/NFLOG, tables and xtables, traffic control/BPF and related options are the substantive additions. 25,387 bytes. |
| `config-148` | `#148` networking built-ins. 244,875 bytes, SHA-256 `9423877a8c74c9d46569033509e496bba49a6fd3b8a549f976d198f36236a0f3`. |
| `config-148-to-149.diff` | One line: `CONFIG_NETFILTER_XT_MATCH_QUOTA2_LOG` becomes `=y`. 466 bytes. |
| `config-149` | `#149` QUOTA2_LOG variant. 244,864 bytes, SHA-256 `fc6b845db1d68591db971ff081719820c8a59a51b7704db459a6bb80cb0503e3`. |
| `config-149-to-150.diff` | One line: `CONFIG_FUSE_FS` becomes `=y` from `=m`. 350 bytes. |
| `config-150` | Final `#150` built-in FUSE configuration. 244,864 bytes, SHA-256 `dbea9cdcfcbe5d8bfd41eeaf6d60ddda29860ccfb30f48e4d8c654ebf38c874b`. |
| `build-150.log` | Retained build output, 2,232 bytes, SHA-256 `7c62f96f2b2946bff2356ade50782ba76f5def1c8b8a376d69f2f91995e3292c`. |

The `#147` snapshot already contains the optional UINPUT selection from T166's earlier work; optional `#148` changed symbol values through `scripts/config --enable` followed by `make ... olddefconfig`; `#149` and `#150` used the same pattern for their single new symbols. The raw added/removed line count in the large `#147`→`#148` diff is larger than the number of changed symbols because old `# CONFIG_... is not set` lines are replaced by `CONFIG_...=y` and built-in changes replace `=m` lines.

Retained `#150` command from `/root/src/t166-kernel-rw150`:

```sh
make ARCH=arm64 LLVM=1 KBUILD_BUILD_VERSION=150 -j16 Image.gz
```

`build-150.log` records start `2026-12-24T16:38:15+08:00`, the built-in FUSE compilation, final `LD vmlinux`, `GZIP arch/arm64/boot/Image.gz`, and `BUILD_RC=0`. The resulting gzip payload is 12,725,918 bytes, SHA-256 `0c030f53999f1c8d38ae4855d5ed23575150c826ed4894878ee80c8109bf5043`, and is byte-identical to the kernel extracted from the local final boot artifact (`bbe8da3e…57db`). The Settings capture on the hardware run shows `6.12.97-gf9211ef4472f-dirty #150 Thu Dec 24 16:38:32 CST 2026`. The publication verified the log, configs, payload hash and artifact structure; it did not rebuild or boot the kernel again.
