# =============================================================================
# Instalador Completo (Sem Python!) - Hot Wheels: Beat That! Remaster + MP 3P
# Aplica automaticamente no PC do amigo:
#   1. Patch seguro no HOT.exe (1080p/4K Widescreen + HKCU + todas as 20 musicas!)
#   2. Resolucao nativa do monitor + graficos no maximo no Registro (HKCU)
#   3. Caminhos dinamicos do uMod + pacote de 221 texturas IA (HotWheels_HD.zip)
#   4. Regra opcional do Firewall UDP 27888 + Atalho na Area de Trabalho
# =============================================================================

param(
    [string]$TargetBinDir = ""
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($TargetBinDir)) {
    $TargetBinDir = Split-Path -Parent $MyInvocation.MyCommand.Path
}

$hotExe = Join-Path $TargetBinDir "HOT.exe"
$hotBak = Join-Path $TargetBinDir "HOT.exe.orig.bak"

Write-Host "====================================================================" -ForegroundColor Cyan
Write-Host "  HOT WHEELS: BEAT THAT! - INSTALADOR REMASTER HD + MULTIPLAYER 3P" -ForegroundColor Cyan
Write-Host "====================================================================" -ForegroundColor Cyan

if (-not (Test-Path -LiteralPath $hotExe)) {
    Write-Host "[ERRO] HOT.exe nao foi encontrado nesta pasta:" -ForegroundColor Red
    Write-Host "       $TargetBinDir" -ForegroundColor Yellow
    Write-Host "Extraia todo o conteudo do ZIP diretamente dentro da pasta 'Hot Wheels\Bin' (onde fica o HOT.exe)!" -ForegroundColor Yellow
    Read-Host "Pressione ENTER para sair"
    exit 1
}

function Convert-HexToBytes([string]$Hex) {
    $clean = $Hex -replace "\s+", ""
    $len = $clean.Length / 2
    $out = New-Object byte[] $len
    for ($i = 0; $i -lt $len; $i++) {
        $out[$i] = [Convert]::ToByte($clean.Substring($i * 2, 2), 16)
    }
    return $out
}

function Test-SliceEquals([byte[]]$Buf, [int]$Offset, [byte[]]$Expected) {
    if ($Offset -lt 0 -or ($Offset + $Expected.Length) -gt $Buf.Length) { return $false }
    for ($i = 0; $i -lt $Expected.Length; $i++) {
        if ($Buf[$Offset + $i] -ne $Expected[$i]) { return $false }
    }
    return $true
}

function Copy-Slice([byte[]]$Buf, [int]$Offset, [byte[]]$Patch) {
    [Array]::Copy($Patch, 0, $Buf, $Offset, $Patch.Length)
}

# 1. Aplica patch de 1080p/4K + HKCU + 20 Musicas no HOT.exe (com backup automatico)
$sourceForPatch = if (Test-Path -LiteralPath $hotBak) { $hotBak } else { $hotExe }
$exeBytes = [System.IO.File]::ReadAllBytes($sourceForPatch)

$origGetTrack = Convert-HexToBytes "6868358b00e8c605050083c404b860358b00c3cccccccccccccccccccccccccc"
$newGetTrack  = Convert-HexToBytes "e8d98becff8d909c0603008b4c240433c03b4a0473098b1285d274038b04cac3"

if (Test-SliceEquals $exeBytes 0x138B20 $newGetTrack) {
    Write-Host "[OK] HOT.exe ja esta com os patches de 1080p/Widescreen e 20 Musicas aplicados!" -ForegroundColor Green
} elseif ($exeBytes.Length -eq 5861376 -and (Test-SliceEquals $exeBytes 0x138B20 $origGetTrack)) {
    if (-not (Test-Path -LiteralPath $hotBak)) {
        Copy-Item -LiteralPath $hotExe -Destination $hotBak -Force
        Write-Host "[Backup] Backup original salvo em HOT.exe.orig.bak" -ForegroundColor Gray
    }

    # Patch 1: Limite de resolucao 1600x1200 -> 3840x2160
    Copy-Slice $exeBytes 0x14FB4D ([BitConverter]::GetBytes([uint32]3840))
    Copy-Slice $exeBytes 0x14FB55 ([BitConverter]::GetBytes([uint32]3840))
    Copy-Slice $exeBytes 0x14FB5A ([BitConverter]::GetBytes([uint32]2160))

    # Patch 2: HKLM (0x80000002) -> HKCU (0x80000001) para salvar/ler resolucao sem Admin
    $oldHklm = Convert-HexToBytes "68c09c89006802000080"
    $newHkcu = Convert-HexToBytes "68c09c89006801000080"
    $replacedCount = 0
    for ($pos = 0; $pos -le ($exeBytes.Length - $oldHklm.Length); $pos++) {
        if ($exeBytes[$pos] -eq 0x68 -and $exeBytes[$pos + 1] -eq 0xC0) {
            if (Test-SliceEquals $exeBytes $pos $oldHklm) {
                Copy-Slice $exeBytes $pos $newHkcu
                $replacedCount++
            }
        }
    }
    if ($replacedCount -ne 2) {
        throw "Esperadas 2 ocorrencias HKLM no HOT.exe, encontradas $replacedCount."
    }

    # Patch 3A: Music::GetTrackName (0x138B20)
    Copy-Slice $exeBytes 0x138B20 $newGetTrack

    # Patch 3B: Music::SelectByName (0x138F91)
    $newSelectLoop = Convert-HexToBytes ("53e889fbffff5550e8927d070083c40c84c0751083c301eb96" + ("90" * 11))
    Copy-Slice $exeBytes 0x138F91 $newSelectLoop

    # Patch 3C: WorldInit zone21/31/41 -> zone24/34/44 (0x7C549)
    $newWorldInit = Convert-HexToBytes "897c244c8db5100200008dbc24d80000006a0859f3a5807fe5317504c647e53433f63974244c907674"
    Copy-Slice $exeBytes 0x07C549 $newWorldInit

    # Patch 3D: PCMusicPlayer::QueueCommand m_Cmd8Flag (0x13A7C5)
    Copy-Slice $exeBytes 0x13A7C5 (Convert-HexToBytes "9090")

    # Patch 3E: Neutralizar 4 entradas .reloc sobre os stubs 3A/3B
    foreach ($relOff in @(0x565CB6, 0x565CB8, 0x565CD4, 0x565CD6)) {
        Copy-Slice $exeBytes $relOff ([BitConverter]::GetBytes([uint16]0))
    }

    [System.IO.File]::WriteAllBytes($hotExe, $exeBytes)
    Write-Host "[OK] Patches aplicados no HOT.exe (1080p/4K Widescreen + 20 Musicas das Corridas)!" -ForegroundColor Green
} else {
    Write-Host "[Aviso] Build diferente do HOT.exe detectada; mantendo executavel intacto sem patch binario." -ForegroundColor Yellow
}

# 2. Configura resolucao nativa do monitor e qualidade maxima no Registro (HKCU)
$screenW = 1920
$screenH = 1080
try {
    Add-Type -AssemblyName System.Windows.Forms -ErrorAction SilentlyContinue
    $bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    if ($bounds.Width -ge 800 -and $bounds.Height -ge 600) {
        $screenW = [int]$bounds.Width
        $screenH = [int]$bounds.Height
    }
} catch {}

$gameRootDir = Split-Path -Parent $TargetBinDir
$regPath = "HKCU:\SOFTWARE\Activision Value\Hot Wheels"
if (-not (Test-Path $regPath)) {
    New-Item -Path $regPath -Force | Out-Null
}
Set-ItemProperty -Path $regPath -Name "ScreenResW"         -Value $screenW -Type DWord
Set-ItemProperty -Path $regPath -Name "ScreenResH"         -Value $screenH -Type DWord
Set-ItemProperty -Path $regPath -Name "ModelDetail"        -Value 2        -Type DWord
Set-ItemProperty -Path $regPath -Name "DrawDistance"       -Value 2        -Type DWord
Set-ItemProperty -Path $regPath -Name "ShadowDetail"       -Value 3        -Type DWord
Set-ItemProperty -Path $regPath -Name "Particles"          -Value 1        -Type DWord
Set-ItemProperty -Path $regPath -Name "PostProcessEffects" -Value 1        -Type DWord
Set-ItemProperty -Path $regPath -Name "VSync"              -Value 1        -Type DWord
Set-ItemProperty -Path $regPath -Name "Installed"          -Value 1        -Type DWord
Set-ItemProperty -Path $regPath -Name "InstallDir"         -Value $gameRootDir -Type String
Write-Host "[OK] Graficos configurados no maximo em ${screenW}x${screenH} (Widescreen Nativo)!" -ForegroundColor Green

# 3. Configura caminhos reais do uMod + HotWheels_HD.zip neste PC
$umodRoot = Join-Path $TargetBinDir "remaster_umod"
$umodDir  = Join-Path $umodRoot "uMod"
$hdZip    = Join-Path $umodRoot "HotWheels_HD.zip"
$tplDir   = Join-Path $umodDir "templates"
$tplFile  = Join-Path $tplDir "hotwheels_hd.txt"
$saveFile = Join-Path $umodDir "uMod_SaveFiles.txt"

if ((Test-Path -LiteralPath $umodDir) -and (Test-Path -LiteralPath $hdZip)) {
    New-Item -ItemType Directory -Path $tplDir -Force | Out-Null
    $tplLines = @(
        "SaveAllTextures:0",
        "SaveSingleTexture:0",
        "FontColour:255,0,0",
        "TextureColour:0,255,0",
        "OpenPath:$umodRoot",
        "SavePath:$umodRoot",
        "Add_true:$hdZip"
    ) -join "`r`n"
    [System.IO.File]::WriteAllText($tplFile, $tplLines, [System.Text.Encoding]::ASCII)

    $mapping = "$hotExe|$tplFile`n"
    [System.IO.File]::WriteAllBytes($saveFile, [System.Text.Encoding]::Unicode.GetBytes($mapping))
    Write-Host "[OK] Pacote de Texturas IA (HotWheels_HD.zip - 221 texturas) vinculado ao uMod!" -ForegroundColor Green
}

# 4. Cria atalho na Area de Trabalho do amigo apontando para o lancador Remaster + Multiplayer
$launcherPs1 = Join-Path $TargetBinDir "iniciar_remaster_mp.ps1"
try {
    $desktopDir = [Environment]::GetFolderPath("Desktop")
    if (-not [string]::IsNullOrWhiteSpace($desktopDir) -and (Test-Path $desktopDir)) {
        $lnkPath = Join-Path $desktopDir "Hot Wheels Beat That! (Remaster + Multiplayer).lnk"
        $wsh = New-Object -ComObject WScript.Shell
        $sc = $wsh.CreateShortcut($lnkPath)
        $sc.TargetPath = "C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe"
        $sc.Arguments = "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$launcherPs1`""
        $sc.WorkingDirectory = $TargetBinDir
        $sc.IconLocation = "$hotExe,0"
        $sc.Save()
        Write-Host "[OK] Atalho criado na Area de Trabalho: 'Hot Wheels Beat That! (Remaster + Multiplayer)'" -ForegroundColor Green
    }
} catch {
    Write-Host "[Aviso] Nao foi possivel criar o atalho na Area de Trabalho automaticamente." -ForegroundColor Yellow
}

# 5. Libera porta UDP 27888 no Firewall do Windows (pede confirmacao UAC)
$fwScript = Join-Path $TargetBinDir "liberar_firewall_mp.ps1"
if (Test-Path -LiteralPath $fwScript) {
    try {
        & $fwScript
    } catch {
        Write-Host "[Aviso] Se o Firewall do Windows perguntar ao abrir o jogo, clique em Permitir." -ForegroundColor Yellow
    }
}

Write-Host ""
Write-Host "====================================================================" -ForegroundColor Green
Write-Host "  INSTALACAO CONCLUIDA COM SUCESSO!" -ForegroundColor Green
Write-Host "  Para jogar sempre com Texturas HD + ReShade + Mecanicas + MP 3P:" -ForegroundColor White
Write-Host "  -> Use o atalho 'Hot Wheels Beat That! (Remaster + Multiplayer)'" -ForegroundColor Cyan
Write-Host "     na sua Area de Trabalho (ou clique em 2_JOGAR_REMASTER_MP.bat)!" -ForegroundColor Cyan
Write-Host "====================================================================" -ForegroundColor Green
