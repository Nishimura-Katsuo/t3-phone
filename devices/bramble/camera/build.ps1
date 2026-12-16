$ErrorActionPreference = "Stop"
$ndk = "$env:LOCALAPPDATA\Android\Sdk\ndk\27.3.13750724"
$clang = "$ndk\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
$stage = Join-Path $PSScriptRoot "..\..\..\local\camera"
& $clang --target=aarch64-linux-android34 -O2 -Wall -Wextra -Werror -isystem "$stage\include" `
    "$PSScriptRoot\camera.c" -o "$stage\t3-camera" -ldl -llog
if ($LASTEXITCODE -ne 0) { throw "NDK camera compile failed" }
& $clang --target=aarch64-linux-android34 -O2 -Wall -Wextra -Werror -shared -fPIC -DT3_CAMERA `
    "$PSScriptRoot\..\debian\board.c" -o "$stage\libt3camboard.so" -llog
if ($LASTEXITCODE -ne 0) { throw "NDK camera board compile failed" }
& $clang --target=aarch64-linux-android34 -O2 -Wall -Wextra -Werror -shared -fPIC -std=c++17 `
    -fno-exceptions -fno-rtti -nostdlib++ -isystem "$stage\include" "-L$stage\link" `
    "$PSScriptRoot\pixel.cpp" -o "$stage\libt3pixel.so" -lgooglecamerahal -lgooglecamerahalutils -lcamera_metadata -lc++
if ($LASTEXITCODE -ne 0) { throw "NDK camera provider compile failed" }
