# LAN para 2 jogadores

Estado: o item LAN já está no menu principal e abre uma janela que diz "Em desenvolvimento"; a partida em rede ainda não existe. Decisão: **um host e um cliente, sem terceiro jogador**. Atualização de 24/12/2026: se o coop local com 3 for validado (`COOP-3-jogadores.md`), o LAN passa a aceitar um host e dois clientes.

- Host: jogador 1, porta 0.
- Cliente: jogador 2, porta 1.

## Como vai funcionar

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

O fluxo segue a janela COOPERATIVE LAN do projeto `/home/veridiano/Darkwatch-Android`. A aparência é a do Ben 10: fonte, animações, navegação e janelas do próprio jogo.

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
