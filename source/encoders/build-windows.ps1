param(
    [string]$RackSDK = "C:\VCV\sdk\Rack-SDK",
    [string]$MinGW = "C:\msys64\mingw64\bin"
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$manifest = Get-Content -Raw -LiteralPath (Join-Path $root 'plugin.json') | ConvertFrom-Json
$slug = $manifest.slug
$version = $manifest.version
$env:Path = "$MinGW;$env:Path"
$gxx = Join-Path $MinGW 'g++.exe'
$strip = Join-Path $MinGW 'strip.exe'
$dll = Join-Path $root 'plugin.dll'
$cpp = Join-Path $root 'src\plugin.cpp'
& $gxx -std=c++17 -O2 -march=nehalem -D_USE_MATH_DEFINES -municode -Wall -Wextra -Wno-unused-parameter -fPIC "-I$RackSDK\include" "-I$RackSDK\dep\include" -shared $cpp "-L$RackSDK" -lRack -static-libstdc++ -static-libgcc -o $dll
if($LASTEXITCODE -ne 0) { throw 'Rack plugin compile failed.' }

$dist = Join-Path $root 'dist'
$pkg = Join-Path $dist $slug
New-Item -ItemType Directory -Force -Path $pkg | Out-Null
Copy-Item -LiteralPath $dll -Destination (Join-Path $pkg 'plugin.dll') -Force
& $strip -s (Join-Path $pkg 'plugin.dll')
if($LASTEXITCODE -ne 0) { throw 'DLL strip failed.' }
Copy-Item -LiteralPath (Join-Path $root 'plugin.json') -Destination $pkg -Force
New-Item -ItemType Directory -Force -Path (Join-Path $pkg 'res') | Out-Null
Copy-Item -LiteralPath (Join-Path $root 'res\Baudot.svg'),(Join-Path $root 'res\Samuel.svg') -Destination (Join-Path $pkg 'res') -Force

$archive = Join-Path $dist "$slug-$version-win-x64.vcvplugin"
& tar.exe --zstd -cf $archive -C $dist $slug
if($LASTEXITCODE -ne 0) { throw 'VCV plugin packaging failed.' }
& tar.exe -tf $archive
if($LASTEXITCODE -ne 0) { throw 'Package verification failed.' }
Write-Host "Built $archive"

