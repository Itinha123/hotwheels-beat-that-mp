# Lancador 1-Clique (Amigo) - Hot Wheels: Beat That! Remaster HD + Mecanicas + IA + Multiplayer 3P
$ErrorActionPreference = "Stop"

$BinDir   = Split-Path -Parent $MyInvocation.MyCommand.Path
$HotExe   = Join-Path $BinDir "HOT.exe"
$UmodRoot = Join-Path $BinDir "remaster_umod"
$UmodDir  = Join-Path $UmodRoot "uMod"
$UmodExe  = Join-Path $UmodDir "uMod.exe"
$HdZip    = Join-Path $UmodRoot "HotWheels_HD.zip"
$TplDir   = Join-Path $UmodDir "templates"
$TplFile  = Join-Path $TplDir "hotwheels_hd.txt"
$SaveFile = Join-Path $UmodDir "uMod_SaveFiles.txt"

if (-not (Test-Path -LiteralPath $HotExe)) {
    throw "HOT.exe nao encontrado em: $HotExe"
}

$gameProc = Get-Process -Name "HOT" -ErrorAction SilentlyContinue | Select-Object -First 1

# Atualiza caminhos dinamicamente (funciona mesmo se a pasta do jogo mudar de lugar!) e sobe o uMod
if ((Test-Path -LiteralPath $UmodExe) -and (Test-Path -LiteralPath $HdZip)) {
    New-Item -ItemType Directory -Path $TplDir -Force | Out-Null
    $tplLines = @(
        "SaveAllTextures:0",
        "SaveSingleTexture:0",
        "FontColour:255,0,0",
        "TextureColour:0,255,0",
        "OpenPath:$UmodRoot",
        "SavePath:$UmodRoot",
        "Add_true:$HdZip"
    ) -join "`r`n"
    [System.IO.File]::WriteAllText($TplFile, $tplLines, [System.Text.Encoding]::ASCII)

    $mapping = "$HotExe|$TplFile`n"
    [System.IO.File]::WriteAllBytes($SaveFile, [System.Text.Encoding]::Unicode.GetBytes($mapping))

    $uModProc = Get-Process -Name "uMod" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($uModProc -and -not $gameProc) {
        Stop-Process -Name "uMod" -Force -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 400
        $uModProc = $null
    }

    if (-not $uModProc) {
        Start-Process -FilePath $UmodExe -WorkingDirectory $UmodDir -WindowStyle Minimized | Out-Null
        Start-Sleep -Seconds 2
    }
}

if (-not $gameProc) {
    Start-Process -FilePath $HotExe -WorkingDirectory $BinDir | Out-Null
}
