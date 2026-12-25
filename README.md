# Hot Wheels: Beat That! — Remaster HD + Mecânicas + IA + Multiplayer 3 Jogadores (`BeatThatMod v4.0`)

Pacote completo para **Hot Wheels: Beat That! (PC, 2007)** que entrega a experiência completa do Remaster + Multiplayer Online para **3 pessoas, cada uma no seu próprio PC e na sua tela cheia individual**:

- **Gráficos Remaster HD:** 221 texturas reconstruídas por IA (*Real-ESRGAN*) via `uMod` + **ReShade 6.9** calibrado (sombras de contato 3D `MXAO`, `SMAA`, `Deband`, nitidez `CAS`, sem estouro de branco).
- **Resolução Nativa Widescreen (1080p/4K) + 20 Músicas Restauradas:** libera a resolução nativa do seu monitor com gráficos no máximo e corrige o bug original do jogo que repetia apenas a 1ª música em todas as pistas.
- **Nova Mecânica & Atributos Máximos:** **Super Pulo** vertical com `Espaço` durante o Nitro + modo **MaxStats** (`F10` liga/desliga ao vivo; desativado por padrão na `v4.0` para zero empurrão lateral em curvas/drifts).
- **Nova IA dos Bots (`v1.7`):** bots seguem o melhor traçado, quebram paredes dos atalhos sem hesitar, disputam posição roda-a-roda e **não freiam na frente para esperar**.
- **Multiplayer Online 3 Jogadores (`BeatThatNet v5 / Mod v4.0 — 100 Hz Async`):**
  - **Carros e pinturas fixos** entre corridas e torneios (cada amigo aparece sempre com o carro e a pintura que escolheu);
  - **Nome do Radmin VPN** flutuando acima do carro de cada amigo (com distância em metros quando afastado);
  - **Rodas 100% alinhadas com a lataria** (sincronia antes de `SyncPhysicsAndWheels`, fim das rodas saindo para fora);
  - **Largada e cronômetro nativos sincronizados** (fim da diferença de ~30 segundos no tempo final);
  - **Armas / poderzinhos PvP em tempo real** com retransmissão automática;
  - **Fim do empurrão lateral** em drifts/curvas e suavização anti-pico de Wi-Fi/Radmin;
  - **Descoberta automática contínua** no **Radmin VPN** e relatório pós-corrida em `scripts\BeatThatMod_diag.txt`.
- **Desbloqueio Total Automático (781 Rodas de Fogo):** libera **todos os carros, todas as pinturas, todas as zonas e todas as pistas/arenas** automaticamente em qualquer perfil (inclusive contas novas dos amigos que nunca jogaram a campanha!).

---

## Download Rápido para os Amigos

> **Pré-requisito:** ter o jogo base *Hot Wheels: Beat That! (PC)* instalado no computador.

Acesse a [**Release v2.0.0**](../../releases/tag/v2.0.0) e baixe:

### Opção A — Instalação Completa do Zero (~61 MB, Tudo Incluso)
- **Amigo 1 (`Jogador 2`):** [`Pacote_Amigo1_Jogador2.zip`](../../releases/download/v2.0.0/Pacote_Amigo1_Jogador2.zip)
- **Amigo 2 (`Jogador 3`):** [`Pacote_Amigo2_Jogador3.zip`](../../releases/download/v2.0.0/Pacote_Amigo2_Jogador3.zip)

### Opção B — Atualização Instantânea para `v4.0` (~125 KB, só para quem já instalou antes!)
> **Importante:** todos os 3 jogadores devem usar a `v4.0` (`BeatThatNet v5`, pacote de 244 bytes) para compatibilidade do protocolo de rede.

Se você **já instalou** o pacote completo anteriormente e só quer atualizar para o **Multiplayer v4.0 (Carros/Pinturas Fixos + Nomes Radmin + Rodas Alinhadas + Armas PvP + Cronômetro Sincronizado + Fim do Empurrão Lateral)** sem mexer no seu `PlayerSlot`:
- **Qualquer amigo (`Jogador 2` ou `Jogador 3`):** [`Atualizacao_Rapida_Desbloqueio_781.zip`](../../releases/download/v2.0.0/Atualizacao_Rapida_Desbloqueio_781.zip) *(extraia dentro de `Hot Wheels\Bin\` substituindo `scripts\BeatThatMod.asi` com o jogo fechado)*.

---

## Como Instalar e Jogar (3 Passos em 1 Minuto)

### 1. Extrair na pasta `Bin` do jogo e clicar em `1_INSTALAR_TUDO.bat`
Abra o `.zip` do seu jogador e extraia **todos os arquivos** diretamente dentro da pasta **`Hot Wheels\Bin\`** (a mesma pasta onde fica o `HOT.exe`):

```text
...\Hot Wheels\Bin\
 ├── HOT.exe
 ├── 1_INSTALAR_TUDO.bat        <-- Dê 2 cliques aqui (1 única vez!)
 ├── 2_JOGAR_REMASTER_MP.bat
 ├── d3d9.dll / d3d9_umod.dll / dinput8.dll
 ├── reshade-shaders\
 ├── remaster_umod\HotWheels_HD.zip
 └── scripts\BeatThatMod.asi + BeatThatMod.ini
```

Dê dois cliques em **`1_INSTALAR_TUDO.bat`**. Ele aplica automaticamente (sem precisar de Python!):
1. Resolução Widescreen nativa do seu monitor (ex.: `1920x1080`) + gráficos no máximo;
2. Correção das **20 músicas** exclusivas das corridas (fazendo backup `HOT.exe.orig.bak`);
3. Vínculo automático do pacote de texturas IA (`HotWheels_HD.zip`) no `uMod`;
4. Liberação da porta UDP `27888` no Firewall do Windows;
5. Criação do atalho **`Hot Wheels Beat That! (Remaster + Multiplayer)`** na sua Área de Trabalho!

### 2. Entrar na mesma sala do Radmin VPN
1. Instale e abra o **Radmin VPN** (gratuito).
2. Entre na sala criada pelo **Jogador 1 (Host)** — o mod encontra os 3 jogadores da sala automaticamente sem precisar digitar IP!

### 3. Abrir pelo atalho novo e correr juntos
1. Abra **sempre** pelo atalho **`Hot Wheels Beat That! (Remaster + Multiplayer)`** da Área de Trabalho (ou por `2_JOGAR_REMASTER_MP.bat`), pois ele inicia o `uMod` com as texturas HD em segundo plano antes do jogo.
2. Um bipe duplo confirma quando cada amigo conecta!
3. Todos entram em **1 Jogador → Corrida Única (Single Race)**, escolhem seu carro e entram **na mesma Zona e na mesma Pista**.
4. **Largada Simultânea 100% Automática (sem `F4` / `F5`):**
   - Quem terminar a câmera inicial e o `"3... 2... 1... GO!"` primeiro aguarda automaticamente alinhado no grid até todos os amigos online da sala terminarem de carregar a pista.
   - Assim que o último amigo estiver pronto, o mod toca **`"BEEP — JÁ!"`** e **libera todos os jogadores juntos no mesmo milissegundo**!
   - *(Atalho opcional: pressione **`Tab`** se quiser largar imediatamente sem esperar um amigo que ficou parado no menu.)*

---

## Mapa de Atalhos no Jogo

| Tecla | Quem usa | Função |
| :--- | :--- | :--- |
| **`Espaço`** *(durante o Nitro)* | Todos | **Super Pulo** vertical com física real |
| **`F10`** | Todos | Liga / Desliga **Atributos Máximos** + FPS |
| **`F11`** | Todos | Abre / Fecha menu do **ReShade** |
| **`F12`** | Todos | Salva **Screenshot PNG** |
| **`F9`** | Todos | Recarrega `BeatThatMod.ini` ao vivo |
| **`Tab`** *(opcional)* | Qualquer jogador | Pula a espera na largada caso um amigo esteja AFK no menu |
