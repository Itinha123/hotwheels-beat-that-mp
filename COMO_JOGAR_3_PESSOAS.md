# Como Jogar de 3 Pessoas (Cada Um na Sua Tela / Seu Próprio PC)

O **Hot Wheels: Beat That! (PC, 2007)** original não possui código de rede nem tela dividida para 3 pessoas. Com o **`BeatThatMod v2.0` (`BeatThatNet UDP 60 Hz`)**, cada um dos **3 jogadores** roda o jogo no **seu próprio computador em tela cheia individual (1080p)**, enquanto o mod sincroniza os 3 carros humanos + os outros 3 bots da corrida em tempo real pela internet.

---

## 1. Conectar os 3 PCs na mesma rede virtual (1 minuto)
1. Instale o **Radmin VPN** (gratuito e sem cadastro) nos 3 computadores — ou usem **Tailscale** / **ZeroTier**.
2. **Você (Jogador 1 / Host)** cria uma rede no Radmin VPN (nome + senha) e os **2 amigos** entram nela.
3. Copie o seu IPv4 do Radmin VPN (começa com `26.x.x.x`) clicando com o botão direito no seu PC dentro do Radmin.

> **Firewall do Windows:** Na primeira vez que abrir o `HOT.exe` com o `v2.0`, se o Windows perguntar sobre acesso à rede, marque **Redes privadas e públicas** e clique em **Permitir**.

---

## 2. Enviar os pacotes prontos para os 2 amigos
Com o seu Radmin VPN aberto, rode no PowerShell para embutir seu IP automaticamente nos pacotes dos amigos (e atualizar o seu jogo se o `HOT.exe` estiver fechado):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File "C:\Users\ithan\OneDrive\Jogos\BeatThatMod\gerar_pacotes_amigos.ps1" -DeployLocal
```
*(Ou passe `-HostIP "26.XX.XX.XX"` se quiser fixar um IP específico.)*

Isso gera na pasta `BeatThatMod\dist\`:
- **`Pacote_Amigo1_Jogador2.zip`** → mande para o **Amigo 1** (`PlayerSlot=2`)
- **`Pacote_Amigo2_Jogador3.zip`** → mande para o **Amigo 2** (`PlayerSlot=3`)

Cada amigo só precisa **extrair o conteúdo do seu `.zip` dentro da pasta `Hot Wheels\Bin\`** do jogo dele (já inclui o `dinput8.dll`, `scripts\BeatThatMod.asi` e `scripts\BeatThatMod.ini` configurado).
- No **Radmin VPN**, mesmo que o campo `HostIP` fique em branco, a descoberta automática via Broadcast UDP na porta `27888` encontra os 3 jogadores sozinha, e o **Jogador 1 (Host)** apresenta e faz *relay* automático entre o **Jogador 2** e o **Jogador 3**.

---

## 3. Como iniciar a corrida sincronizada (sem ninguém largar antes!)
1. Os 3 abrem o jogo (quando cada amigo entra, você ouve um bipe duplo de conexão e o console registra `>>> JOGADOR 2 CONECTADO <<<` e `>>> JOGADOR 3 CONECTADO <<<`).
2. Cada um vai no modo **1 Jogador → Corrida Única (Single Race)**, escolhe o carro que quiser e seleciona **exatamente a mesma Zona e a mesma Pista**.
3. **Alinhamento automático do Grid:**
   - **Jogador 1 (Você):** vaga `P0`
   - **Jogador 2 (Amigo 1):** vaga `G1`
   - **Jogador 3 (Amigo 2):** vaga `G2`
   - **Bots 4, 5 e 6:** sincronizados pelo PC do Jogador 1 nas vagas `G3`, `G4` e `G5`!
4. **Largada Sincronizada (comandos do Host — Jogador 1):**
   - **`F4`** *(sem Alt)*: **Segura/Libera o Grid** (útil se o notebook de um amigo demorar alguns segundos a mais para carregar a pista).
   - **`F5`**: Dispara a **Largada Sincronizada `3... 2... 1... JÁ!`** com contagem sonora idêntica nos 3 computadores, soltando os 3 carros no mesmo milissegundo!

---

## 4. Testar sozinho agora mesmo (Simulador de 2 Amigos Virtuais)
Quer testar no seu PC antes de chamar os amigos? Com o jogo aberto em uma corrida, rode em outro terminal:

```powershell
C:\Users\ithan\OneDrive\Jogos\.venv\Scripts\python.exe "C:\Users\ithan\OneDrive\Jogos\BeatThatMod\tools\test_mp_3p_sim.py" --bot-friends
```
Ele conecta um **Jogador 2** e um **Jogador 3** virtuais via UDP (`127.0.0.1:27888`) correndo ao seu lado em tempo real.
