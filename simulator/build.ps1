# Builds simulator\build\sim.exe with g++ (WinLibs MinGW-w64, installed by winget).
#   powershell -ExecutionPolicy Bypass -File simulator\build.ps1
# The bots can be built too:  -Bot ..\bot.cpp -Out build\bot_v1.exe
# Engine unit tests:          -Tests  (build\engine_tests.exe)
param([string]$Bot = "", [string]$Out = "", [switch]$Tests)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path

# Find g++: PATH first, then the winget package folder.
$gpp = (Get-Command g++ -ErrorAction SilentlyContinue).Source
if (-not $gpp) {
    $pkg = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Filter "BrechtSanders.WinLibs*" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($pkg) { $gpp = Join-Path $pkg.FullName "mingw64\bin\g++.exe" }
}
if (-not $gpp -or -not (Test-Path $gpp)) { throw "g++ not found. Install: winget install BrechtSanders.WinLibs.POSIX.UCRT" }

# The linker fails when the GCC folder has a space in it (e.g. a user name with a space).
# Using the 8.3 short path of the GCC folder avoids that.
$fso = New-Object -ComObject Scripting.FileSystemObject
$bin = $fso.GetFolder((Split-Path -Parent $gpp)).ShortPath
$root = Split-Path -Parent $bin
$env:PATH = "$bin;$env:PATH"
$env:GCC_EXEC_PREFIX = ($root + "\lib\gcc\").Replace("\", "/")

New-Item -ItemType Directory -Force (Join-Path $here "build") | Out-Null
Push-Location $here
try {
    if ($Bot) {
        if (-not $Out) { $Out = "build\bot.exe" }
        & "$bin\g++.exe" -O2 -std=c++17 -o $Out $Bot -static
    } elseif ($Tests) {
        & "$bin\g++.exe" -O2 -std=c++17 -Wall -o build\engine_tests.exe tests\engine_tests.cpp src\engine.cpp -static
    } else {
        & "$bin\g++.exe" -O2 -std=c++17 -Wall -o build\sim.exe src\engine.cpp src\process.cpp src\cglog.cpp src\main.cpp -static
    }
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
} finally { Pop-Location }
