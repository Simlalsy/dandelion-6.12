$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSCommandPath
$Bin = 'E:\9a\work\ndk\android-ndk-r29\toolchains\llvm\prebuilt\windows-x86_64\bin'
New-Item -ItemType Directory -Force "$Root\build","$Root\evidence" | Out-Null
& "$Bin\clang.exe" --target=aarch64-linux-android33 -shared -fPIC -O2 -std=gnu11 `
  -fvisibility=hidden -fstack-protector-strong -D_FORTIFY_SOURCE=2 `
  -Wall -Wextra -Werror -Wformat=2 -Wshadow `
  '-Wl,--no-undefined' '-Wl,-z,noexecstack' '-Wl,-z,relro' '-Wl,-z,now' `
  '-Wl,-soname,libvnc_ahb_shim.so' '-Wl,--build-id=sha1' `
  -o "$Root\build\libvnc_ahb_shim.so" "$Root\src\vnc_ahb_shim.c" -llog -ldl
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& "$Bin\llvm-readelf.exe" -h "$Root\build\libvnc_ahb_shim.so" | Out-File -Encoding ascii "$Root\evidence\target-readelf-header.txt"
& "$Bin\llvm-readelf.exe" -d -W "$Root\build\libvnc_ahb_shim.so" | Out-File -Encoding ascii "$Root\evidence\target-readelf-dynamic.txt"
& "$Bin\llvm-readelf.exe" --dyn-syms -W "$Root\build\libvnc_ahb_shim.so" | Out-File -Encoding ascii "$Root\evidence\target-dynsyms.txt"
& "$Bin\llvm-readelf.exe" -l -W "$Root\build\libvnc_ahb_shim.so" | Out-File -Encoding ascii "$Root\evidence\target-readelf-program.txt"
& "$Bin\llvm-nm.exe" -D --defined-only "$Root\build\libvnc_ahb_shim.so" | Out-File -Encoding ascii "$Root\evidence\target-defined.txt"
& "$Bin\llvm-nm.exe" -D -u "$Root\build\libvnc_ahb_shim.so" | Out-File -Encoding ascii "$Root\evidence\target-undef.txt"
Get-FileHash -Algorithm SHA256 "$Root\build\libvnc_ahb_shim.so" | Format-List Algorithm,Hash,Path
