# Libera automaticamente a porta UDP 27888 para o Multiplayer 3 Jogadores do Hot Wheels: Beat That!
$isAdmin = ([Security.Principal.WindowsPrincipal] [Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)

if (-not $isAdmin) {
    Write-Host "Solicitando permissao de Administrador para criar a regra no Firewall do Windows..." -ForegroundColor Cyan
    Start-Process powershell.exe -Verb RunAs -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`""
    exit
}

$ruleName = "Hot Wheels Beat That - Multiplayer 3P (UDP 27888)"
Remove-NetFirewallRule -DisplayName $ruleName -ErrorAction SilentlyContinue
New-NetFirewallRule -DisplayName $ruleName -Direction Inbound -Protocol UDP -LocalPort 27888-27892 -Action Allow -Profile Any | Out-Null
New-NetFirewallRule -DisplayName $ruleName -Direction Outbound -Protocol UDP -LocalPort 27888-27892 -Action Allow -Profile Any | Out-Null

Write-Host "[OK] Porta UDP 27888-27892 liberada no Firewall do Windows para o Multiplayer 3 Jogadores!" -ForegroundColor Green
Start-Sleep -Seconds 2
