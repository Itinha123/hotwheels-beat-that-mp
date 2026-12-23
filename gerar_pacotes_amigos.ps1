param(
    [string]$HostIP = "",
    [int]$Port = 27888,
    [switch]$NoAutoIP,
    [switch]$DeployLocal,
    [string]$GameBinDir = "C:\Users\ithan\Downloads\Hot.Wheels.Beat.That\Hot.Wheels.Beat.That\Hot Wheels\Bin"
)

$ErrorActionPreference = "Stop"
$ProgressPreference    = "SilentlyContinue"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$ProjectDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$AsiPath    = Join-Path $ProjectDir "build\Release\BeatThatMod.asi"
$BaseIni    = Join-Path $ProjectDir "BeatThatMod.ini"
$LoaderDll  = Join-Path $ProjectDir "tools\asi_loader\dinput8.dll"
$DistDir    = Join-Path $ProjectDir "dist"

if (-not (Test-Path $AsiPath)) {
    throw "BeatThatMod.asi nao encontrado em '$AsiPath'. Rode .\build.ps1 primeiro."
}
if (-not (Test-Path $LoaderDll)) {
    throw "Ultimate ASI Loader (dinput8.dll) nao encontrado em '$LoaderDll'."
}

# Tenta detectar automaticamente IP de Radmin VPN (26.x.x.x), Tailscale (100.x.x.x), ZeroTier ou LAN
if (-not $NoAutoIP -and [string]::IsNullOrWhiteSpace($HostIP)) {
    $ips = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
        Where-Object { $_.IPAddress -notlike "127.*" -and $_.IPAddress -notlike "169.254.*" } |
        Select-Object -ExpandProperty IPAddress

    $radmin = $ips | Where-Object { $_ -like "26.*" } | Select-Object -First 1
    $tailscale = $ips | Where-Object { $_ -like "100.*" } | Select-Object -First 1
    $lan = $ips | Select-Object -First 1

    if ($radmin) {
        $HostIP = $radmin
        Write-Host "[Rede] IP do Radmin VPN detectado automaticamente: $HostIP" -ForegroundColor Green
    } elseif ($tailscale) {
        $HostIP = $tailscale
        Write-Host "[Rede] IP do Tailscale/CGNAT detectado automaticamente: $HostIP" -ForegroundColor Green
    } elseif ($lan) {
        $HostIP = $lan
        Write-Host "[Rede] IP local detectado: $HostIP (se usar Radmin VPN depois, rode com -HostIP SEU_IP_RADMIN)" -ForegroundColor Yellow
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

    $readme = @"
====================================================================
  HOT WHEELS: BEAT THAT! - MULTIPLAYER 3 JOGADORES (VOCE = JOGADOR $Slot)
====================================================================

1. Extraia o conteudo deste ZIP (dinput8.dll e a pasta scripts)
   diretamente dentro da pasta Bin do seu jogo:
   ...\Hot Wheels\Bin\

2. Entre na mesma sala do Radmin VPN (ou Tailscale) com os outros 2 amigos.
   - Se o IP do Jogador 1 (Host) no Radmin VPN mudou, abra:
     ...\Hot Wheels\Bin\scripts\BeatThatMod.ini
     e coloque o IP dele em: HostIP=26.xxx.xxx.xxx
     (Se estiverem na mesma sala do Radmin VPN, ele tambem conecta sozinho!)

3. Abra o jogo normalmente (tela cheia individual!), escolha seu carro,
   e entrem todos juntos na MESMA pista em Corrida Unica (1 Jogador).

4. Na linha de largada, o Jogador 1 (Host) pode apertar F4 para esperar
   todos carregarem e F5 para disparar a LARGADA SINCRONIZADA (3-2-1-JA!).

Atalhos extras no jogo:
  Espaco (com Nitro ativo) = Super Pulo
  F10                      = Atributos Maximos ON/OFF
  F9                       = Recarrega BeatThatMod.ini sem fechar o jogo
"@
    Set-Content -Path (Join-Path $stageDir "LEIA-ME_JOGADOR_$Slot.txt") -Value $readme -Encoding UTF8

    $zipPath = Join-Path $DistDir $ZipName
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
    [System.IO.Compression.ZipFile]::CreateFromDirectory($stageDir, $zipPath)
    Remove-Item -Recurse -Force $stageDir
    Write-Host "[OK] Pacote gerado: $zipPath (PlayerSlot=$Slot, HostIP='$HostIP')" -ForegroundColor Cyan
}

New-FriendPackage -Slot 2 -ZipName "Pacote_Amigo1_Jogador2.zip"
New-FriendPackage -Slot 3 -ZipName "Pacote_Amigo2_Jogador3.zip"

if ($DeployLocal -and (Test-Path $GameBinDir)) {
    $hotProc = Get-Process -Name "HOT" -ErrorAction SilentlyContinue
    if ($hotProc) {
        Write-Host "[Aviso] HOT.exe esta aberto! Feche o jogo e rode novamente com -DeployLocal para atualizar seu PC (Jogador 1)." -ForegroundColor Yellow
    } else {
        $destScripts = Join-Path $GameBinDir "scripts"
        New-Item -ItemType Directory -Path $destScripts -Force | Out-Null
        Copy-Item -Force $AsiPath (Join-Path $destScripts "BeatThatMod.asi")
        Copy-Item -Force $BaseIni (Join-Path $destScripts "BeatThatMod.ini")
        Write-Host "[Deploy] Jogador 1 (Host) atualizado com sucesso em '$destScripts'!" -ForegroundColor Green
    }
}
