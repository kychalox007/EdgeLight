$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force dist, build | Out-Null
if (Get-Command x86_64-w64-mingw32-g++.exe -ErrorAction SilentlyContinue) {
    Push-Location src
    try {
        & x86_64-w64-mingw32-windres.exe app.rc -O coff -o ../build/app.res
        if ($LASTEXITCODE -ne 0) { throw 'Resource compilation failed' }
    } finally { Pop-Location }
    & x86_64-w64-mingw32-g++.exe -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -municode -mwindows -static -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 src/main.cpp src/overlay_renderer.cpp src/laptop_brightness.cpp build/app.res -o dist/EdgeLight.exe -lcomctl32 -lshell32 -lole32 -loleaut32 -lwbemuuid -luuid -ladvapi32 -lgdi32 -luser32 -luxtheme -lshcore
    if ($LASTEXITCODE -ne 0) { throw 'Compilation failed' }
} elseif (Get-Command cl.exe -ErrorAction SilentlyContinue) {
    Push-Location src
    try {
        & rc.exe /nologo /fo ../build/app.res app.rc
        if ($LASTEXITCODE -ne 0) { throw 'Resource compilation failed' }
    } finally { Pop-Location }
    & cl.exe /nologo /std:c++17 /O2 /W4 /EHsc /MT /utf-8 /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 src/main.cpp src/overlay_renderer.cpp src/laptop_brightness.cpp build/app.res /Fobuild/ /Fedist/EdgeLight.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:NO comctl32.lib shell32.lib ole32.lib oleaut32.lib wbemuuid.lib uuid.lib advapi32.lib gdi32.lib user32.lib uxtheme.lib shcore.lib
    if ($LASTEXITCODE -ne 0) { throw 'Compilation failed' }
} else {
    throw 'Install llvm-mingw and add its bin folder to PATH, or use an x64 Native Tools Command Prompt for Visual Studio.'
}
Write-Host 'Built dist/EdgeLight.exe'
