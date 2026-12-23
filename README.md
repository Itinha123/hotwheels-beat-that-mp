# Hot Wheels: Beat That! — Multiplayer Online 3 Jogadores (`BeatThatMod v2.0`)

Mod em C++ (`Win32 / x86 .asi`) que adiciona **Multiplayer Online para até 3 pessoas — cada uma no seu próprio PC e na sua tela cheia individual** — sincronizando carros, física real (`PhysX 2.4`), colisões, Nitro e bots a **60 Hz via UDP**.

---

## Download Rápido para os Amigos (~7,2 MB)

Acesse a página de [**Releases (v2.0.0)**](../../releases/tag/v2.0.0) e baixe **apenas o pacote do seu número de jogador**:

- **Amigo 1 (`Jogador 2`):** [`Pacote_Amigo1_Jogador2.zip`](../../releases/download/v2.0.0/Pacote_Amigo1_Jogador2.zip)
- **Amigo 2 (`Jogador 3`):** [`Pacote_Amigo2_Jogador3.zip`](../../releases/download/v2.0.0/Pacote_Amigo2_Jogador3.zip)

*(O pacote já vem completo com `dinput8.dll` + `scripts\BeatThatMod.asi` + `scripts\BeatThatMod.ini` pré-configurado com o IP do Host no Radmin VPN.)*

---

## Como Instalar e Jogar (3 Passos Simples)

### 1. Extrair na pasta do jogo
Abra o `.zip` do seu jogador e extraia tudo (`dinput8.dll` e a pasta `scripts`) **diretamente dentro da pasta `Bin` do seu jogo** (onde fica o `HOT.exe`):
```text
...\Hot Wheels\Bin\
 ├── HOT.exe
 ├── dinput8.dll              <-- extraído do zip
 └── scripts\
      ├── BeatThatMod.asi     <-- extraído do zip
      └── BeatThatMod.ini     <-- extraído do zip
```

### 2. Conectar na mesma sala do Radmin VPN
1. Instale e abra o **Radmin VPN** (gratuito).
2. Entre na sala criada pelo **Jogador 1 (Host)**.
3. Na primeira vez que abrir o `HOT.exe`, se o **Firewall do Windows** perguntar, marque **Redes privadas e públicas** e clique em **Permitir**.
   - *Observação:* Caso o IP do Host no Radmin VPN mude no futuro, o mod descobre os jogadores da mesma sala automaticamente via Broadcast UDP; se precisar trocar manualmente, edite `HostIP=` em `Bin\scripts\BeatThatMod.ini` e aperte **`F9`** dentro do jogo.

### 3. Entrar na mesma corrida
1. Todos abrem o jogo normalmente em **tela cheia individual** (um bipe duplo confirma quando cada amigo conecta!).
2. Cada um vai em **1 Jogador → Corrida Única (Single Race)**, escolhe seu carro e entra **na mesma Zona e na mesma Pista**.
3. O mod posiciona automaticamente cada jogador na sua própria vaga de largada (`J1 = P0`, `J2 = G1`, `J3 = G2`) e sincroniza também os outros **3 bots da corrida (`G3..G5`)**.
4. Na largada, o **Jogador 1 (Host)** pode usar:
   - **`F4`** *(sem Alt)*: segura todos parados no grid esperando quem tiver o PC mais lento terminar de carregar.
   - **`F5`**: dispara a **Largada Sincronizada (`3... 2... 1... JÁ!`)** com contagem sonora nos 3 PCs ao mesmo tempo!

---

## Atalhos Dentro do Jogo

| Tecla | Quem usa | Função |
| :--- | :--- | :--- |
| **`Espaço`** *(durante o Nitro)* | Todos | **Super Pulo** vertical com física real |
| **`F10`** | Todos | Liga / Desliga **Atributos Máximos** (velocidade, aceleração e aderência) |
| **`F9`** | Todos | Recarrega o `BeatThatMod.ini` ao vivo sem fechar o jogo |
| **`F4`** *(sem Alt)* | Host (`Jogador 1`) | Segura / Libera os carros no grid de largada |
| **`F5`** | Host (`Jogador 1`) | Dispara a **Largada Sincronizada (`3-2-1-JÁ!`)** para os 3 PCs |

---

## Compilação Manual (Opcional — Desenvolvedores)
Requer Visual Studio 2022 Build Tools (`MSVC x86 / Win32`) e CMake:
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\gerar_pacotes_amigos.ps1
```
