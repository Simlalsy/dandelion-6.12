# Experimental Bluetooth HAL candidate

## Root cause
Recovered `logcat-t045.txt` and `tombstones/tombstone_01.txt` show `LinkLayerController::Reset+1788` aborting in `__cfi_check_fail`. At ELF offset `0x2e69a4`, Reset checks a stored function pointer with expected TypeId `0x78e0cca4ecf40d05`. The saved target resolves to ELF `0xbf5b0`, `link_manager_destroy`, a Rust-compiled callback in the same ELF. It consumes the pointer in `x0` and returns void; the old pointer and Rust deleter come from the valid prior `link_manager_create` result. Thus CFI's cross-language type rejection is a false positive. The vendor rc only sets `class hal`, `user bluetooth`, `group bluetooth`; configuration cannot correct this check.

## Candidate
Changed one AArch64 instruction at file offset `0x2e69a4`: `bl __cfi_slowpath@plt` (`1fa40094`) to `nop` (`1f2003d5`). Only three bytes differ. The actual `mov x0,x20; blr x19` call is intact. Only two inline checks for this TypeId exist; the constructor's is untouched because its pointer is zero-initialized.

- Rootfs: `F:\9a\work\t172-bt-hal\rootfs\t172-bt-hal-root.img` — SHA-256 `e25c6a87f649a97a7eedc316fb7a07c6751010695b4573df791093913de5fb41`.
- Patched HAL: `F:\9a\work\t172-bt-hal\patched\bin\android.hardware.bluetooth@1.1-service.sim` — SHA-256 `3222f9e23e89d90f79bbc6d8d522b7257bf456515253ccdd904ad03f6fe950d0`.
- Apply script: `F:\9a\work\t172-bt-hal\apply-bt-hal-fix.py`; `--in-place` patches a private copy, or pass a new output path.

## Offline verification
Source HAL hash: `961214bcb4abed4e0617d86cc3008310110adf2a8fdb33999c56745d7413e283`. Source baseline remains `de8232d8df16d0b13ea3ab1860a6100b1c82ad5da7c97c6a0825ee225c4f6ab6`. Re-extraction from the candidate gives the patched hash and matches the standalone binary. Inode 4450, ownership, mode, extent, and checksum are unchanged. `e2fsck -fn` passes.

Confidence: high (~90%) this removes the reported abort; overall Bluetooth functionality is unproven until device testing. No disable-only fallback was built.
