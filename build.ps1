param(
    [string]$Compiler = 'g++.exe',
    [string]$InnoCompiler = 'ISCC.exe'
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Force -Path $dist | Out-Null
& $Compiler -std=c++17 -O2 -Wall -Wextra -shared -static -static-libgcc -static-libstdc++ (Join-Path $root 'src\CopyFilePath.cpp') (Join-Path $root 'src\CopyFilePath.def') -o (Join-Path $dist 'CopyFilePath.dll') -lshell32 -lole32 -luser32 -luuid
if ($LASTEXITCODE -ne 0) { throw 'DLL build failed.' }
& $Compiler -std=c++17 -municode -mwindows -O2 -Wall -Wextra -static (Join-Path $root 'src\Hotkey.cpp') -o (Join-Path $dist 'CopyFilePathHotkey.exe') -lole32 -loleaut32 -lshell32 -luser32 -luuid
if ($LASTEXITCODE -ne 0) { throw 'Hotkey build failed.' }
& $InnoCompiler (Join-Path $root 'installer\CopyFilePath.iss')
if ($LASTEXITCODE -ne 0) { throw 'Installer build failed.' }
$setup = Join-Path $root 'release\CopyFilePath-Setup-v2.0.0-x64.exe'
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $setup).Hash.ToLowerInvariant()
[IO.File]::WriteAllText((Join-Path $root 'release\SHA256.txt'), "$hash  CopyFilePath-Setup-v2.0.0-x64.exe`r`n", [Text.Encoding]::ASCII)
Write-Host "Built: $setup"
