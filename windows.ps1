$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$env:Path = "$PSScriptRoot\build\w64devkit\bin;$PSScriptRoot\build\cmake-3.31.6-windows-x86_64\bin;$env:Path"
cmake -S . -B build/windows -G 'MinGW Makefiles' -DCMAKE_MAKE_PROGRAM=make "-DCMAKE_PREFIX_PATH=$PSScriptRoot/build/SDL3-3.2.28/x86_64-w64-mingw32;$PSScriptRoot/build/SDL3_ttf-3.2.2/x86_64-w64-mingw32;$PSScriptRoot/build/SDL3_image-3.2.4/x86_64-w64-mingw32" "-DCURL_ROOT:PATH=$PSScriptRoot/build/curl-8.24.0_5-win64-mingw" -DCMAKE_BUILD_TYPE=Release
if (!$LASTEXITCODE) { cmake --build build/windows }
