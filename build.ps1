param(
    [switch]$Clean,
    [switch]$Deploy,
    [switch]$InstallLoader,
    [string]$GameBinDir = "C:\Users\ithan\Downloads\Hot.Wheels.Beat.That\Hot.Wheels.Beat.That\Hot Wheels\Bin"
)

$ErrorActionPreference = "Stop"
$ProjectDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$BuildDir   = Join-Path $ProjectDir "build"

function Resolve-CMake {
    $cmd = Get-Command cmake -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $candidates = @(
        (Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Links\cmake.exe"),
        "C:\Program Files\CMake\bin\cmake.exe",
        "C:\Program Files (x86)\CMake\bin\cmake.exe"
    )
    foreach ($p in $candidates) {
        if (Test-Path $p) { return $p }
    }

    $wingetPkgRoot = Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages"
    if (Test-Path $wingetPkgRoot) {
        $found = Get-ChildItem -Path $wingetPkgRoot -Filter "cmake.exe" -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($found) { return $found.FullName }
    }

    throw "cmake.exe nao encontrado. Instale o CMake ou adicione-o ao PATH."
}

function Test-PeIsX86([string]$FilePath) {
    $bytes = [System.IO.File]::ReadAllBytes($FilePath)
    if ($bytes.Length -lt 64 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) {
        throw "Arquivo '$FilePath' nao e um binario PE valido."
    }
    $peOffset = [BitConverter]::ToInt32($bytes, 0x3C)
    $machine  = [BitConverter]::ToUInt16($bytes, $peOffset + 4)
    return $machine
}

$cmake = Resolve-CMake
Write-Host "[Build] CMake: $cmake" -ForegroundColor Cyan

if ($Clean -and (Test-Path $BuildDir)) {
    Write-Host "[Build] Limpando pasta build..." -ForegroundColor Yellow
    Remove-Item -Recurse -Force $BuildDir
}

Write-Host "[Build] Configurando projeto em Win32 (x86)..." -ForegroundColor Cyan
& $cmake -S $ProjectDir -B $BuildDir -G "Visual Studio 17 2022" -A Win32
if ($LASTEXITCODE -ne 0) {
    throw "Falha na configuracao CMake (codigo $LASTEXITCODE)."
}

Write-Host "[Build] Compilando Release (Win32)..." -ForegroundColor Cyan
& $cmake --build $BuildDir --config Release
if ($LASTEXITCODE -ne 0) {
    throw "Falha na compilacao Release (codigo $LASTEXITCODE)."
}

$asiPath = Join-Path $BuildDir "Release\BeatThatMod.asi"
$iniPath = Join-Path $BuildDir "Release\BeatThatMod.ini"

if (-not (Test-Path $asiPath)) {
    throw "BeatThatMod.asi nao encontrado em '$asiPath'."
}

$machine = Test-PeIsX86 $asiPath
$machineHex = ("0x{0:X}" -f $machine)
if ($machine -ne 0x014C) {
    throw "ERRO CRITICO: BeatThatMod.asi nao e 32-bit x86 (Machine=$machineHex, esperado 0x14C)."
}

$sizeKB = [Math]::Round((Get-Item $asiPath).Length / 1KB, 1)
Write-Host "[OK] BeatThatMod.asi gerado com sucesso ($sizeKB KB, PE Machine=$machineHex = x86 Win32)." -ForegroundColor Green

if ($InstallLoader) {
    $loaderSrc = Join-Path $ProjectDir "tools\asi_loader\dinput8.dll"
    if (-not (Test-Path $loaderSrc)) {
        throw "Ultimate ASI Loader nao encontrado em '$loaderSrc'."
    }
    if (-not (Test-Path $GameBinDir)) {
        throw "Pasta do jogo nao encontrada: '$GameBinDir'."
    }
    Copy-Item -Force $loaderSrc (Join-Path $GameBinDir "dinput8.dll")
    Write-Host "[Deploy] dinput8.dll (Ultimate ASI Loader x86) copiado para '$GameBinDir'." -ForegroundColor Green
}

if ($Deploy) {
    if (-not (Test-Path $GameBinDir)) {
        throw "Pasta do jogo nao encontrada: '$GameBinDir'."
    }
    $scriptsDir = Join-Path $GameBinDir "scripts"
    if (-not (Test-Path $scriptsDir)) {
        New-Item -ItemType Directory -Path $scriptsDir | Out-Null
    }
    Copy-Item -Force $asiPath (Join-Path $scriptsDir "BeatThatMod.asi")
    Copy-Item -Force $iniPath (Join-Path $scriptsDir "BeatThatMod.ini")
    Write-Host "[Deploy] BeatThatMod.asi e BeatThatMod.ini copiados para '$scriptsDir'." -ForegroundColor Green
}
