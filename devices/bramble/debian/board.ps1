$ErrorActionPreference = "Stop"
$ndk = "$env:LOCALAPPDATA\Android\Sdk\ndk\27.3.13750724"
$clang = "$ndk\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
$local = Join-Path $PSScriptRoot "..\..\..\local\debian"
& $clang --target=aarch64-linux-android34 -Wall -Wextra -Werror -Os -shared -fPIC `
    "$PSScriptRoot\board.c" -o "$local\libt3board.so" -llog
if ($LASTEXITCODE -ne 0) { throw "NDK compile failed" }
