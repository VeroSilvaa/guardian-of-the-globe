# Coop com 3 jogadores (versão separada)

Pedido do usuário (24/12/2026), antes do LAN: uma versão separada com 3 jogadores. Se for validada, o LAN também aceita 3.

## Decisões
- Anéis: com 2 jogadores, azul e vermelho, como no jogo. O do terceiro é **verde**.
- O Omnitrix do jogador 3 fica no **canto inferior esquerdo** da tela.
- Versão separada: a de 2 jogadores continua existindo e não muda.
- Ordem (24/12/2026): primeiro a versão de 2 jogadores a 100%, depois esta. O trabalho foi retomado no mesmo dia, a pedido do usuário. Os pontos salvos de teste estão em `games/ben10/states/coop3` (fora do git).
- O usuário disse que o coop local com 3, quando estiver redondo, será a primeira versão do push. Antes disso, nada de commit ou push sem pedido.

## O que já foi provado (só no PC, por 480 quadros, primeira fase)
`scripts/coop3/estado3.py` altera um ponto salvo para o script criar mais um personagem quando o jogador 2 entra. O jogo mostra os três separados, e o extra pula e ataca. Ele ainda é uma cópia do jogador 2: mesmo controle, mesmo painel de vida.
Os pontos usados ficam em `games/ben10/states/coop3` (fora do git). Atenção: `tres.state` é deste experimento e quebra com o `coop3.cpp` atual; teste o jogador 3 com `coop.state`, `luta.state` ou `usuario.state`. Teste: `--load-state tres.state --press2 33560:circle:4 --press2 33640:start:2 --press2 33740:cross:4` (o X fecha a pausa que abre sozinha), quadros 33550 a 34120.

## Como o jogo funciona (SLUS_216.61)
Os endereços de script (0x7xxxxx e 0x19xxxxx) valem para a primeira fase; outras fases podem carregar em outro lugar.
- Scripts: código de 32 bits em memória. `5a rr 00 00, valor` põe uma constante no registrador rr; `80/81 .. , endereço` chama uma função do executável; `42 rr vvvv` lê a variável global vvvv e `43` grava; `78 00 nnnn` salta nnnn palavras; `7e000000, n` chama o trecho a n bytes dali.
- Variáveis: 0x7043 é o jogador 1, 0x7044 o jogador 2; 0x7047 e 0x7048 os dados que persistem de cada um; 0x7053 diz quem está jogando (1, 2 ou 3 = os dois).
- Criação: função 0x169320 com o molde 0x1a0c7f8, no script em volta de 0x196df60 a 0x196e540. O argumento seguinte ao 6 é 0 ou 1, o número do jogador.
- 0x7043 e 0x7044 são lidas em 268 lugares cada, na memória dessa fase (há cópias repetidas de scripts). É o tamanho do trabalho em câmera, inimigos, morte, painel e menus.
- Controles: gerenciador em 0x266f40, com o ponteiro em 0x266c74. Registros de 0x74 bytes, só para as portas 0 e 1 (laço em 0x123180 e leitura em 0x123348); logo depois deles há outros dados, então o terceiro não cabe ali. As funções que dão os controles aos scripts são 0x177238 a 0x177740 (0x184d30 e 0x184da0 são da vibração).
- Um só script lê os dois controles a cada quadro do jogo (laço em 0x76fadc) e guarda tudo em listas de 2 posições, nas variáveis 0x7028 a 0x7036. O personagem lê a posição do seu número.
- `7e000000, n` é uma chamada, não um salto: empilha a volta, e `88ffffff` retorna. Usado como salto dentro de um laço, enche a pilha do script e o jogo para (0x112AB8). Variável 0x7NNN: `G + 0x1004 + 4*NNN`, com G no ponteiro 0x222594.
- Nada disso precisa mudar a ISO: `hooks/SLUS_216.61.txt` e `game_hook` (`runtime/src/game_menu.cpp`) já interceptam funções do jogo.

- O interpretador dos scripts está em 0x193BA8 (tabela em 0x23E7D0). `scripts/coop3/desmonta.py <ponto.state> <início> <fim>` mostra um trecho legível, e `--usa 7044` acha quem lê uma variável.
- Variáveis novas, escritas pelo host a cada quadro para os scripts que só conhecem o "jogador 2": 0x73FA (quem está no lugar dele), 0x73FB (o mais perto de quem pergunta), 0x73F9 (o mais longe do jogador 1, para a câmera). `look_for_scripts` troca as leituras de 0x7044 por elas.
- Operando 1xxx (como 106F, quem mandou a mensagem) é campo do próprio objeto do script, não variável global.

## Etapas
1. **Feito no PC (24/12/2026)**: controle próprio do jogador 3, em `runtime/src/coop3.cpp`, ligado só com `PS2_COOP3=1`. Muda os scripts na memória, sem traduzir de novo: listas com 3 posições em 0xC0000, laço até 3 e a entrada com Start no controle 3 (jogador na variável 0x73FC). No host, terceiro controle e `--press3`; a gravação ganha linhas `p3`.
   Provado: entra antes ou depois do jogador 2, anda, pula e ataca sozinho; salvar, carregar e repetir dão imagens idênticas; ligando o jogo do zero também entra; três controles virtuais pela janela. Com a opção desligada, 72 de 72 imagens iguais às de antes. Ligada e sem o jogador 3, 11 de 43 imagens diferem em pontos soltos (até 0,17%), causa provável mas não provada: o tempo gasto pelo script a mais.
   Falta: outra fase, celular, e o Start do jogador 3 não abre a pausa.
2. **Feito no PC (24/12/2026)**: vida, energia e alien próprios (variável 0x73FD), transformação e volta.
3. **Feito no PC (24/12/2026)**: painel no canto inferior esquerdo e anel verde.
4. **Feito no PC, na primeira fase (24/12/2026)**: Start do jogador 3 abre a pausa com "Tirar Jogador 3", e ele sai e pode voltar; os inimigos miram o mais perto entre os três; a câmera segue o jogador 1 e o mais longe dos outros dois; quem cai volta, em fila se caírem juntos, e só há derrota quando ninguém está de pé (`fell`, `next_fallen`); salvar e carregar dão imagens idênticas; soco e transformação do 3 soam como os do 2.
   Falta: trocar de fase com os três (a tabela de 0x7053 só conhece 1 a 3, então o jogador 3 deve precisar entrar de novo), outras fases, posição dos textos de COMBO do jogador 3 e uma partida real.
5. Desempenho no A15: a fase com 2 jogadores já pesa na CPU.
6. App separado (outro nome e identificador) para testar ao lado do atual.
7. Validado, o LAN passa a 3: um host e dois clientes.

## Windows

O usuário leva esta versão num zip para o Windows, faz o fork lá e traz o link quando estiver 100% (24/12/2026). Passos em `docs/FORK-WINDOWS.md`.

## Alvos dos inimigos e entrada perto do jogador 1 (24/12/2026)
- `PS2_COOP3_TARGETS=1` registra quem cada inimigo escolhe entre os jogadores 2 e 3 (o jogo original compara essa escolha com o jogador 1). luta.state: 3 de 3 inimigos escolheram o jogador 3 ao menos uma vez (um deles 226 vezes contra 136 do 2); coop.state: 4 de 4. usuario.state: poucas escolhas. chefe3.state: nenhuma escolha registrada (falta conferir o chefe). 91 lugares leem o jogador 2 sem medir distancia (`player 2 only`): nao se sabe se algum e de inimigo.
- Entrada: o jogo poe os jogadores 2 e 3 num ponto fixo da fase (na luta, 380,8 0,4 -26,3, ~28 unidades do jogador 1). `place_new` (estado em `kSpawn`, memoria do jogo): quem ficou fora por 30 quadros ou mais e aparece longe e posto a 3 unidades do jogador 1, 8 quadros depois. A posicao tem ~30 copias (objeto +0x50, +0x1A0, +0x210, +0x240, +0x270, +0x350, corpo de colisao e outras); escrever so +0x50 nao adianta, entao todas as que tem o mesmo x e z, bit a bit, sao trocadas, menos dentro do jogador 1 e do outro parceiro. Vale tambem na volta depois de cair. `PS2_COOP3_SPAWN=0` desliga; `PS2_COOP3_TRACE=1` mostra as posicoes. Falta: os dois entrarem no mesmo quadro, outras fases, partida real.
