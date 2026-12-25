param(
    [string]$HostIP = "",
    [int]$Port = 27888,
    [switch]$NoAutoIP,
    [bool]$IncludeRemaster = $true,
    [switch]$DeployLocal,
    [string]$GameBinDir = "C:\Users\ithan\OneDrive\Jogos\Hot Wheels\Bin",
    [string]$UmodSourceRoot = "C:\Users\ithan\OneDrive\Jogos\uMod_v1_r44"
)

$ErrorActionPreference = "Stop"
$ProgressPreference    = "SilentlyContinue"
Add-Type -AssemblyName System.IO.Compression.FileSystem

$ProjectDir   = Split-Path -Parent $MyInvocation.MyCommand.Path
$AsiPath      = Join-Path $ProjectDir "build\Release\BeatThatMod.asi"
$BaseIni      = Join-Path $ProjectDir "BeatThatMod.ini"
$LoaderDll    = Join-Path $ProjectDir "tools\asi_loader\dinput8.dll"
$BundleTools  = Join-Path $ProjectDir "tools\friend_bundle"
$DistDir      = Join-Path $ProjectDir "dist"

if (-not (Test-Path $AsiPath)) {
    throw "BeatThatMod.asi nao encontrado em '$AsiPath'. Rode .\build.ps1 primeiro."
}
if (-not (Test-Path $LoaderDll)) {
    throw "Ultimate ASI Loader (dinput8.dll) nao encontrado em '$LoaderDll'."
}

if (-not $NoAutoIP -and [string]::IsNullOrWhiteSpace($HostIP)) {
    $ips = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
        Where-Object { $_.IPAddress -notlike "127.*" -and $_.IPAddress -notlike "169.254.*" } |
        Select-Object -ExpandProperty IPAddress

    $radmin    = $ips | Where-Object { $_ -like "26.*" }  | Select-Object -First 1
    $tailscale = $ips | Where-Object { $_ -like "100.*" } | Select-Object -First 1
    $lan       = $ips | Select-Object -First 1

    if ($radmin) {
        $HostIP = $radmin
        Write-Host "[Rede] IP do Radmin VPN detectado automaticamente: $HostIP" -ForegroundColor Green
    } elseif ($tailscale) {
        $HostIP = $tailscale
        Write-Host "[Rede] IP do Tailscale detectado automaticamente: $HostIP" -ForegroundColor Green
    } elseif ($lan) {
        $HostIP = $lan
        Write-Host "[Rede] IP local detectado: $HostIP" -ForegroundColor Yellow
    }
}

if (Test-Path $DistDir) {
    Remove-Item -Recurse -Force $DistDir
}
New-Item -ItemType Directory -Path $DistDir | Out-Null

$iniContent = Get-Content -Raw -Encoding UTF8 $BaseIni

function New-FriendPackage([int]$Slot, [string]$ZipName) {
    $stageDir   = Join-Path $DistDir ("stage_J" + $Slot)
    $scriptsDir = Join-Path $stageDir "scripts"
    New-Item -ItemType Directory -Path $scriptsDir -Force | Out-Null

    # 1. Multiplayer 3P + Mecanica de Salto com Nitro + IA dos Bots v1.7 + MaxStats
    Copy-Item -Force $LoaderDll (Join-Path $stageDir "dinput8.dll")
    Copy-Item -Force $AsiPath   (Join-Path $scriptsDir "BeatThatMod.asi")

    $fwScript = Join-Path $ProjectDir "liberar_firewall_mp.ps1"
    if (Test-Path $fwScript) {
        Copy-Item -Force $fwScript (Join-Path $stageDir "liberar_firewall_mp.ps1")
    }

    $customIni = $iniContent -replace "(?m)^PlayerSlot\s*=.*$", ("PlayerSlot=" + $Slot)
    $customIni = $customIni -replace "(?m)^Port\s*=.*$", ("Port=" + $Port)
    $customIni = $customIni -replace "(?m)^HostIP\s*=.*$", ("HostIP=" + $HostIP)
    Set-Content -Path (Join-Path $scriptsDir "BeatThatMod.ini") -Value $customIni -Encoding UTF8

    # 2. Graficos Remaster HD (ReShade calibrado + uMod + 221 texturas IA) + Patcher 1080p/20 Musicas
    if ($IncludeRemaster) {
        foreach ($binFile in @("d3d9.dll", "d3d9_umod.dll", "d3dx9_43.dll", "ReShade.ini", "ReShadePreset.ini")) {
            $srcFile = Join-Path $GameBinDir $binFile
            if (-not (Test-Path -LiteralPath $srcFile)) {
                throw "Arquivo Remaster ausente em '$GameBinDir': $binFile"
            }
            Copy-Item -LiteralPath $srcFile -Destination (Join-Path $stageDir $binFile) -Force
        }

        $shadersSrc = Join-Path $GameBinDir "reshade-shaders"
        if (-not (Test-Path -LiteralPath $shadersSrc)) {
            throw "Pasta reshade-shaders nao encontrada em '$shadersSrc'."
        }
        Copy-Item -LiteralPath $shadersSrc -Destination (Join-Path $stageDir "reshade-shaders") -Recurse -Force

        $umodDestRoot = Join-Path $stageDir "remaster_umod"
        New-Item -ItemType Directory -Path $umodDestRoot -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $UmodSourceRoot "HotWheels_HD.zip") -Destination (Join-Path $umodDestRoot "HotWheels_HD.zip") -Force
        Copy-Item -LiteralPath (Join-Path $UmodSourceRoot "uMod") -Destination (Join-Path $umodDestRoot "uMod") -Recurse -Force

        # Remove caminhos locais do PC do desenvolvedor de dentro do uMod empacotado!
        Remove-Item -Force (Join-Path $umodDestRoot "uMod\uMod_SaveFiles.txt") -ErrorAction SilentlyContinue
        Remove-Item -Recurse -Force (Join-Path $umodDestRoot "uMod\templates") -ErrorAction SilentlyContinue
        New-Item -ItemType Directory -Path (Join-Path $umodDestRoot "uMod\templates") -Force | Out-Null

        # Scripts de instalacao e inicializacao 1-clique (sem exigir Python!)
        Copy-Item -Force (Join-Path $BundleTools "instalar_remaster_amigo.ps1") (Join-Path $stageDir "instalar_remaster_amigo.ps1")
        Copy-Item -Force (Join-Path $BundleTools "iniciar_remaster_mp.ps1")     (Join-Path $stageDir "iniciar_remaster_mp.ps1")

        $installBat = "@echo off`r`npowershell.exe -NoProfile -ExecutionPolicy Bypass -File `"%~dp0instalar_remaster_amigo.ps1`"`r`npause`r`n"
        $playBat    = "@echo off`r`nstart `"`" powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"%~dp0iniciar_remaster_mp.ps1`"`r`n"
        [System.IO.File]::WriteAllText((Join-Path $stageDir "1_INSTALAR_TUDO.bat"), $installBat, [System.Text.Encoding]::ASCII)
        [System.IO.File]::WriteAllText((Join-Path $stageDir "2_JOGAR_REMASTER_MP.bat"), $playBat, [System.Text.Encoding]::ASCII)
    }

    $readme = @"
========================================================================
  HOT WHEELS: BEAT THAT! - PACOTE COMPLETO REMASTER HD + MULTIPLAYER 3P
  (VOCE = JOGADOR $Slot)
========================================================================

O QUE VEM NESTE PACOTE:
  - Texturas Remasterizadas com IA (221 texturas HD via uMod)
  - ReShade 6.9 calibrado (Sombras 3D MXAO, SMAA, Deband, nitidez CAS)
  - Resolucao Nativa Widescreen (1080p/4K) + Qualidade Grafica Maxima
  - Correcao das 20 Musicas Exclusivas das Corridas
  - Nova Mecanica: Super Pulo vertical com Espaco durante o Nitro
  - Nova IA dos Bots: tracado ideal, quebra atalhos e nao freia na frente
  - Modo Atributos Maximos (F10 liga/desliga ao vivo; desligado por padrao na v4.0 para evitar empurrao lateral)
  - Desbloqueio Total Automatico: 781 Rodas de Fogo + Todos os Carros e Pistas
  - Multiplayer Online 3 Jogadores v4.0 (BeatThatNet v5 100 Hz: Carros/Pinturas Fixos, Nomes Radmin, Rodas Alinhadas, Armas PvP e Cronometro Sincronizado!)

COMO INSTALAR (1 MINUTO):
  1. Extraia TODO o conteudo deste ZIP diretamente dentro da pasta Bin
     do seu jogo (a mesma pasta onde fica o arquivo HOT.exe):
     ...\Hot Wheels\Bin\

  2. De dois cliques em:
     1_INSTALAR_TUDO.bat
     (Ele configura resolucao 1080p, musicas, texturas HD, firewall e
      cria o atalho 'Hot Wheels Beat That! (Remaster + Multiplayer)'
      na sua Area de Trabalho!)

COMO JOGAR ONLINE EM 3 PESSOAS (100% AUTOMATICO):
  1. Abra o Radmin VPN e entre na mesma sala do Jogador 1 (Host).
  2. Abra o jogo SEMPRE pelo atalho novo da Area de Trabalho
     (ou clicando em 2_JOGAR_REMASTER_MP.bat) para carregar as texturas HD!
     O mod encontra e conecta os amigos na sala automaticamente!
  3. Va em 1 Jogador -> Corrida Unica e escolham a MESMA Zona e Pista.
     Quem terminar o "3-2-1-GO" primeiro aguarda automaticamente alinhado
     no grid ate todos os amigos carregarem, e todos largam juntos no
     mesmo milissegundo ao som do bipe "BEEP - JA!" (sem precisar de F4/F5!).
     (Opcional: aperte TAB se quiser largar na hora sem esperar amigo AFK.)
"@
    Set-Content -Path (Join-Path $stageDir "LEIA-ME_JOGADOR_$Slot.txt") -Value $readme -Encoding UTF8

    $zipPath = Join-Path $DistDir $ZipName
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
    [System.IO.Compression.ZipFile]::CreateFromDirectory($stageDir, $zipPath)
    Remove-Item -Recurse -Force $stageDir
    $mb = [Math]::Round((Get-Item $zipPath).Length / 1MB, 2)
    Write-Host "[OK] Pacote completo gerado: $zipPath ($mb MB, PlayerSlot=$Slot, HostIP='$HostIP')" -ForegroundColor Cyan
}

New-FriendPackage -Slot 2 -ZipName "Pacote_Amigo1_Jogador2.zip"
New-FriendPackage -Slot 3 -ZipName "Pacote_Amigo2_Jogador3.zip"

# Pacote ultraleve (~110 KB) para quem JA instalou o pacote completo e so quer atualizar o .asi (sem sobrescrever PlayerSlot no .ini!)
$quickStage = Join-Path $DistDir "stage_quick"
$quickScripts = Join-Path $quickStage "scripts"
New-Item -ItemType Directory -Path $quickScripts -Force | Out-Null
Copy-Item -Force $AsiPath (Join-Path $quickScripts "BeatThatMod.asi")
$quickReadme = @"
ATUALIZACAO RAPIDA v4.0 (BeatThatNet v5 - 100 Hz) - CARROS/PINTURAS FIXOS + NOMES RADMIN + RODAS + ARMAS PvP

IMPORTANTE: Todos os 3 jogadores (Host + Amigo 1 + Amigo 2) devem estar na v4.0 (protocolo BeatThatNet v5, 244 bytes)!

Novidades desta atualizacao:
- Carros e pinturas escolhidos por cada amigo permanecem fixos em todas as corridas e torneios.
- Nome do Radmin VPN flutuando acima do carro de cada amigo (com distancia em metros quando longe).
- Rodas 100% alinhadas com a lataria (fim das rodas saindo para fora).
- Fim do empurrao lateral em drifts, curvas e retas (boost antigo desativado automaticamente).
- Largada e cronometro nativos 100% sincronizados (fim da diferenca de ~30s no tempo final).
- Armas / poderzinhos PvP sincronizados em tempo real com retransmissao automatica.

Para quem JA instalou o pacote completo anteriormente:
1. Feche o jogo (HOT.exe).
2. Extraia a pasta 'scripts' deste ZIP dentro da pasta 'Hot Wheels\Bin\' e confirme substituir o BeatThatMod.asi.
   (Isso NAO altera o seu PlayerSlot=2 ou PlayerSlot=3 no BeatThatMod.ini! O console e o boost lateral ficam desativados automaticamente.)
3. Abra o jogo e joguem normalmente!
"@
Set-Content -Path (Join-Path $quickStage "LEIA-ME_ATUALIZACAO_V4.txt") -Value $quickReadme -Encoding UTF8
$quickZip = Join-Path $DistDir "Atualizacao_Rapida_Desbloqueio_781.zip"
if (Test-Path $quickZip) { Remove-Item -Force $quickZip }
[System.IO.Compression.ZipFile]::CreateFromDirectory($quickStage, $quickZip)
Remove-Item -Recurse -Force $quickStage
$qKb = [Math]::Round((Get-Item $quickZip).Length / 1KB, 1)
Write-Host "[OK] Atualizacao rapida gerada: $quickZip ($qKb KB)" -ForegroundColor Cyan

if ($DeployLocal -and (Test-Path $GameBinDir)) {
    $hotProc = Get-Process -Name "HOT" -ErrorAction SilentlyContinue
    if ($hotProc) {
        Write-Host "[Aviso] HOT.exe esta aberto! Feche o jogo para atualizar localmente." -ForegroundColor Yellow
    } else {
        $destScripts = Join-Path $GameBinDir "scripts"
        New-Item -ItemType Directory -Path $destScripts -Force | Out-Null
        Copy-Item -Force $AsiPath (Join-Path $destScripts "BeatThatMod.asi")
        Copy-Item -Force $BaseIni (Join-Path $destScripts "BeatThatMod.ini")
        Write-Host "[Deploy] Jogador 1 (Host) atualizado com sucesso em '$destScripts'!" -ForegroundColor Green
    }
}
