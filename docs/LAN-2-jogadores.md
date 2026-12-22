# LAN para 2 jogadores

Estado: planejado, nada implementado. Decisão: **um host e um cliente, sem terceiro jogador**.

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
- No Android, `INTERNET` entra no manifesto e a tela inicial ganha "Criar sala" e "Entrar", com o IP. O mesmo caminho serve para VPN, porque basta o IP.

## Riscos conhecidos

- **Leitura da GPU pelo jogo**: se o jogo ler a imagem de volta para a memória, GPUs diferentes podem dar valores diferentes. Se a divergência aparecer só entre GPUs, procure em `gs::render_read_image`.
- **x86 e ARM**: ponto flutuante da unidade vetorial. A compilação usa `-ffp-contract=off` por isso; não remova.
- **Traduções diferentes**: os dois APKs devem sair da mesma pasta `generated/`.
