# LAN para 2 jogadores

Estado (26/12/2026): **funciona no Windows**, em dois PCs, e **no Android**, entre dois emuladores e entre celular (ARM) e emulador ou PC Linux (x86). Desde 27/12/2026 funciona também **entre Windows e Android**, nos dois sentidos.

## Como jogar

1. Os dois lados (PC ou celular) precisam da mesma versão do código e da mesma ISO, na mesma rede. No Android, abra o app. No Windows, abra `Ben 10 - LAN.cmd` e, se o Windows perguntar sobre o firewall, permita.
2. No menu do jogo, **LAN**: um cria a sala, o outro a escolhe na lista e entra.
3. O host clica em **Jogar** e escolhe Novo Jogo ou Continuar. Na primeira fase, o cliente aperta Start; nas seguintes, já começa jogando.
4. O progresso é gravado só no cartão do host. F5 e F8 funcionam no host.


- Host: jogador 1, porta 0.
- Cliente: jogador 2, porta 1.

## Como ficou no Windows

Fluxo decidido pelo usuário (25/12/2026):

1. No menu principal, **LAN**: Criar Jogo, Entrar no Jogo, Voltar. As páginas são linhas do próprio menu do jogo (`game_menu::set_page`), sem janela por cima.
2. O cliente **não digita IP**: vê as salas ativas, escolhe uma e entra. O host vê "Jogador conectado" e escolhe **Jogar**.
3. O host cai no menu do jogo só com **Novo Jogo, Continuar e Cancelar**, com o cursor em Novo Jogo; em Novo Jogo vem a Dificuldade. O cliente vê apenas a janela **Aguarde**, e os botões dele não contam.
4. A fase começa: o cliente vê só o host, aperta Start e entra. Pausa, "Tirar Jogador 2" e volta são as do coop local.
5. Se um dos dois sair ou cair (ou o host cancelar), aparece a mensagem e **os dois voltam ao menu inicial**, cada um com o próprio jogo e cartão. O que o host salvou durante a partida fica no cartão dele.

Peças:

| Peça | Onde |
|---|---|
| Rede: sala, busca, lockstep, envio do estado, conferência | `runtime/src/lan.cpp`, `runtime/include/ps2/lan.hpp` |
| Páginas do menu | `host/lan_page.cpp` (textos), `game_menu.cpp` (desenho e botões) |
| "Aguarde" e avisos | `lan_watch` em `host/window.cpp`, `draw_wait` em `host/quickmenu.cpp` |
| Entrega e devolução do estado | `lan_service` em `runtime/src/quick_keys.inc` |
| Controles de todos os jogadores | `lan_pads` em `runtime/src/system.cpp` |
| Saber se há uma fase rodando | `coop3::in_level` |

- Porta 9160: TCP para sala, estado e cartão; UDP para comandos e busca. O host junta os comandos de todos e devolve o conjunto de cada quadro. Atraso de 2 quadros mais a ida e volta típica: o percentil 75 das últimas 8 medições. A partida espera 12 medições (~1 s, no máximo 2 s), porque as primeiras pegam o Wi-Fi do celular acordando: com elas o atraso ficava em 12 quadros (~200 ms) a partida toda; agora fica em 3 a 5.
- Ao começar, os dois carregam o mesmo estado, e o que fica fora dele é zerado (`restart()` de `game_menu` e `coop3`). Variável nova nesses arquivos que influa no jogo precisa entrar no `restart()`, ou os lados divergem.
- Soma de verificação a cada 15 quadros. Se diferir, o registro diz `DIFFERENT` e o host reenvia o estado sozinho.
- O cliente usa o cartão do host só na memória. O nome do jogador fica em `Saves/lan.ini`.

### Regras

O coop de 3 fica desligado no LAN (`PS2_COOP3=0`, os dois lados têm de concordar): vale o coop de 2 do próprio jogo, e o jogador 2 aparece junto do 1. Saber se há uma fase rodando não depende dele (`coop3::look_for_level`).

Testado entre dois PCs de verdade (placas AMD e Intel, um deles em Wi-Fi), com fases inteiras jogadas: nenhuma diferença entre os dois lados.

Troca de fase: quem jogava a fase anterior já começa a próxima, sem apertar Start (`keep_players` em coop3.cpp, que no LAN roda mesmo com o coop de 3 desligado). Quem saiu pela pausa há mais de 10 s não volta sozinho, e no menu inicial isso é esquecido.

Regra do quick event: quem aperta bola primeiro, junto do ícone, faz o evento sozinho; o outro só assiste, sem ajudar nem atrapalhar. É a regra do próprio jogo. Longe do ícone, a bola é só a esquiva.

Vídeos (`.bik` do `GAME.WAD`): o cliente assiste também; o "Aguarde" fica só para as escolhas do host (`disc::film_reads`, `lan::film`).

### Falta

- Segundo cliente (`kMaxClients` em `lan.cpp`), depois de concluir o modo de 3 jogadores.
- Android: dois celulares.
- Windows com Android: uma fase inteira jogada por duas pessoas, minimizar e Quick Load.

## Android (1.1.0)

Mesmo código do Windows. O que é próprio do Android:

| Peça | Onde |
|---|---|
| Número da versão feito dos fontes (runtime e jogo traduzido), igual em x86, ARM e PC | `cmake/lan_build_id.cmake`, `set_build` em `lan.cpp` |
| Busca: broadcast a cada segundo e, a cada 3 s, pergunta a cada endereço da rede (/24) | `ask_for_hosts`, `own_addresses` em `lan.cpp` |
| Wi-Fi sem economia de energia e recebendo broadcast, só durante o LAN | `keepWifi` em `GameActivity.java` |
| A partida continua ligada com o app fora da tela; o outro vê "Esperando..." | `LanService.java`. Sem ele o Android 15 corta a rede em ~5 s |
| Nome do jogador: o nome do aparelho | `PS2_DEVICE_NAME`; muda em `saves/lan.ini` |

Dois emuladores abertos no mesmo PC ficam na mesma rede Wi-Fi virtual e se acham pela busca. Emulador e celular: o celular é o host e o emulador recebe o IP dele; `gotg.sh lan <celular> <emulador>` faz isso. Não abra a suíte de testes do PC junto com os emuladores: a placa integrada perde o dispositivo ("Parent device is lost") e os jogos caem.

Provado entre dois emuladores (26/12/2026), sempre com as somas iguais: busca, sala, Novo Jogo, vídeo, entrada do jogador 2, luta, idiomas diferentes, 1x com 2x, perda e atraso simulados, Quick Save e Quick Load do host, sair pelo menu e entrar de novo, minimizar por 20 s.

Provado com um Galaxy A15 (ARM, Wi-Fi) e o emulador ou o PC (x86), em 2x (26/12/2026): `igualdade` com 6000 quadros; celular como host e como cliente, em luta, sem nenhuma diferença; minimizar o celular por 15 s; Quick Save feito no Windows aberto no celular e jogado em LAN, com Quick Save e Quick Load no meio.

Desempenho no A15, luta em 2x: 60 fps com e sem LAN; o LAN não pesa na CPU (emulação a ~60% de um núcleo nos dois casos). O limite é a GPU (~85%). Na CPU, dois programas da VU0 (`vu0_648195200BEADC0A` e `vu0_1A030B47F3F54225`) somam 14 a 19% de tudo: são o melhor alvo para otimizar.

Testes no PC: `python3 scripts/lan/teste.py` (rede) e `scripts/lan/sincronia.py` (fases, chefes, eventos, troca de fase). O caso `chefe`, o único com o coop de 3 ligado, dá sempre 1 alarme nos primeiros 35 quadros, corrigido pelo reenvio; não vale para o LAN, que usa o coop de 2.

## Windows com Android (27/12/2026)

**Windows 1.1.1 e Android 1.1.2:** saem do mesmo código e da mesma tradução (`generated/`) e conectam entre si; com as 1.1.0 não. O que vale é o número do LAN (`cmake/lan_build_id.cmake`), não o da versão.

O Windows 1.1.0 sai do mesmo código do Android 1.1.0 e joga com ele. As unidades traduzidas são idênticas nos dois (só muda quais programas VU vêm compilados), e o número da versão também.

- As versões 1.0.0 do Windows usam o número antigo (do próprio arquivo) e são recusadas com "As versões do jogo são diferentes".
- **Qualquer mudança em `runtime/` ou no código traduzido muda o número:** é preciso recompilar os dois lados. Mudanças em `host/`, `android/` e nos scripts não mudam.
- No Windows, `PS2_COOP3=0` (o `Ben 10 - LAN.cmd` já faz isso); com o coop de 3 ligado a sala recusa por opções diferentes. A mensagem deveria dizer isso.
- Ao comparar estados completos dos dois lados, a memória de vídeo difere (placa e resolução), e o rascunho do último pacote terminado (`g_scan` em `gif.cpp`) também: ele só é preenchido quando a VU1 roda numa thread própria, e não influi no jogo.

Provado entre um PC com Windows (cabo) e um Galaxy A15 (Wi-Fi), sem nenhuma diferença nos objetos da fase e com 3 quadros de atraso: busca da sala sem IP nos dois sentidos, luta nos dois sentidos, troca de fase e chefe.

## Plano original

Os dois aparelhos rodam o jogo inteiro, cada um com a sua ISO. Pela rede passam só os comandos dos controles de cada quadro (lockstep). São poucos bytes por quadro, e cada tela usa a resolução do próprio aparelho.

Isso só funciona se os dois calcularem exatamente o mesmo jogo. As peças já existem no runtime:

| Peça | Onde |
|---|---|
| Os controles entram no jogo uma única vez por quadro | `latch_pads` em `runtime/src/system.cpp` |
| Ponto para trocar os controles pelos da rede | `pads_hook` em `runtime/src/quick_keys.inc` (a repetição já faz isso) |
| Estado de um controle (botões, 4 eixos, L2 e R2, conectado) | `PadSample` em `runtime/src/system.cpp` |
| Soma de verificação do estado | `frame_check` em `runtime/src/quick_keys.inc` |
| Relógio do jogo fixo | `Options::rtc_epoch` (`--rtc`) |
| Salvar e carregar o estado completo | F5 e F8 (`quick_states`) |

## Etapas, na ordem

1. `gotg.sh demo` funciona no emulador.
2. O jogo funciona no emulador para um jogador.
3. `gotg.sh igualdade` diz IGUAL entre PC e emulador.
4. LAN entre PC e emulador, com `demo` e depois com o jogo.
5. Compilar para o celular e repetir `igualdade` nele. Emulador é x86 e celular é ARM: uma diferença de arredondamento aparece aqui.
6. LAN entre o emulador (ou PC) e o celular.

## Desenho da etapa 4

- Arquivo novo `host/lan.cpp`, com UDP. Cada pacote leva os últimos 8 quadros de comandos, assim um pacote perdido não trava o jogo.
- Atraso fixo de comandos, começando em 3 quadros (50 ms). Se o comando do outro não chegou, a emulação espera no `pads_hook`, com limite de tempo e aviso na tela.
- Na entrada, os dois lados comparam: versão do protocolo, programa do disco (SLUS ou SLES), soma do código traduzido, opções PAL/NTSC, idioma e tela larga. Diferença recusa a conexão com o motivo.
- O host envia o relógio inicial e o cartão de memória. O cliente joga com uma cópia e não altera o cartão dele.
- A cada 15 quadros os lados trocam a soma de verificação. Se divergir, o jogo pausa, grava um relatório dos dois lados e o host reenvia o estado.
- Ficam desligados durante a partida em rede: carregar estado pelo cliente, tradução durante o jogo (`PS2_EE_LIVE`, `PS2_VU_LIVE`) e o modo sem limite.
- Minimizar o app em um lado precisa pausar o outro.
- No Android, `INTERNET` entra no manifesto. A entrada do LAN fica no menu do próprio jogo (seção abaixo), não na tela inicial do app. O IP digitado também serve para VPN.

## Entrada pelo menu do jogo

Decisão: o menu principal ganha **LAN logo abaixo de Continue**:

    New Game
    Continue
    LAN
    Options

O fluxo segue a janela COOPERATIVE LAN do projeto Darkwatch-Android. A aparência é a do Ben 10: fonte, animações, navegação e janelas do próprio jogo.

### Telas

| Tela | Conteúdo | Ações |
|---|---|---|
| 1. LAN | nome do jogador, IP deste aparelho ou "sem Wi-Fi" | Criar, Entrar, Voltar |
| 2. Entrar | hosts encontrados (nome e IP), atualizados sozinhos; campo de IP para quando a busca falha | escolher um host, Conectar, Voltar |
| 3. Sala | situação da conexão, jogadores 1 de 2 ou 2 de 2, nome do host e do cliente, IP | Iniciar (só o host, com os dois na sala), Cancelar |

- Situações da sala: criando, procurando, entrando, aguardando o segundo jogador, jogador conectado, aguardando o host iniciar, iniciando, falha com o motivo.
- Se o outro sair ou cair, um aviso aparece sobre o jogo e a sessão termina.
- Não há senha nem conta. O "login" é o nome mais Criar ou Entrar. O Darkwatch usa o nome do perfil do jogo; aqui o nome fica nas configurações do app, com o modelo do aparelho como valor inicial.

### Depois da sala

Decisão: com os dois na sala, aparecem as janelas normais do jogo, New Game e Continue. Em New Game vem a janela normal de Difficulty. **Quem escolhe é o host; o cliente vê as mesmas telas e espera**, com o aviso "Aguardando o host". Ou seja, o lockstep começa no menu principal e os comandos do cliente não contam até a fase começar.

### Aparência e navegação

- Fonte do jogo, com o item escolhido em amarelo e os outros em branco, como em New Game.
- Janela do jogo: a moldura verde de Difficulty, com a mesma animação de abrir e fechar e o personagem ao lado.
- Rodapé e botões iguais aos do jogo: X seleciona, triângulo volta, direcional move. Usar também os sons do menu.
- O toque direto nos itens funciona, além dos botões da tela. O campo de IP e o nome abrem o teclado do Android.

### O que vem do Darkwatch

Referência: `src/android/native/lan.cpp`, `src/android/src/common/lan_mode.h` e o trecho `g_lan` de `src/android/src/game/graphics.cpp`.

- Aproveitar a ideia: anúncio do host por UDP a cada segundo, busca por broadcast mais pergunta direta a cada endereço da rede /24 (celulares em economia de energia perdem broadcast), IP do Wi-Fi antes do IP da rede móvel, host some da lista após 6 s sem resposta.
- Usar portas e identificação próprias, para não misturar com o Darkwatch (9157 e 9158, `DWLAN1`).
- Não aproveitar: a sessão (lá é o system link do próprio jogo; aqui é o lockstep da etapa 4) e o desenho em ImGui.
- A licença do Darkwatch é MIT (`src/LICENSE`): código copiado leva o aviso de copyright, registrado no `NOTICE.md`.

### Como pôr o item no menu

Visto na memória do jogo (SLUS_216.61, na tela de título):

- Os textos do menu não estão no executável. Eles são carregados do `GAME.WAD` com os scripts do jogo.
- Junto de "New Game", "Continue" e "Options" existe "Level Select(debug)", um item que não aparece. Isso sugere que a lista aceita uma quarta linha, mas ainda não foi confirmado.
- Os textos têm chaves (`Panel-LoadGame-12` é "New Game"), e a tela se chama `Ben10MainMenu`.

Dois caminhos, nesta ordem:

1. **Item de verdade:** descobrir como o script monta a lista e pôr LAN nela, na memória e ao carregar, sem alterar a ISO. Fonte, animação e sons vêm de graça. O item de depuração é o ponto de partida.
2. **Reserva:** o host desenha por cima, com a fonte e as molduras lidas da ISO do usuário em tempo de execução. Nenhuma arte do jogo entra no git.

### Cuidado com o lockstep

As telas do LAN rodam em momentos diferentes em cada aparelho, então nada delas pode contar como partida. Ao tocar em Iniciar, o host envia o estado completo e os dois começam do mesmo quadro. A alteração do menu precisa ser igual nos dois lados e entra na comparação feita na conexão.

### Etapas do menu

1. Descobrir como a lista do menu é montada e mostrar LAN abaixo de Continue, sem função.
2. Telas 1 a 3 com dados falsos, no PC e no emulador.
3. Busca, conexão e sala de verdade entre PC e emulador.
4. Iniciar: envio do estado e começo do lockstep (etapa 4 do plano).

Idioma: a tradução troca as linhas na lista de desenho, que fica na memória do jogo. Por isso os dois lados precisam usar o mesmo idioma (o do host), ou a soma de verificação diverge.

## Riscos conhecidos

- **Leitura da GPU pelo jogo**: se o jogo ler a imagem de volta para a memória, GPUs diferentes podem dar valores diferentes. Se a divergência aparecer só entre GPUs, procure em `gs::render_read_image`.
- **x86 e ARM**: ponto flutuante da unidade vetorial. A compilação usa `-ffp-contract=off` por isso; não remova.
- **Traduções diferentes**: os dois APKs devem sair da mesma pasta `generated/`.
