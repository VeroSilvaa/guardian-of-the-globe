# Fork para Windows (3 jogadores, sem launcher)

O programa abre direto no jogo, como no Android. A ISO fica na pasta `game`, ao lado dele; `Saves` guarda o cartão de memória, as teclas e os registros.

```
Ben 10\
  Ben 10.exe
  game\   <- a sua ISO aqui
  Saves\  <- criada ao abrir
```

## Compilar no Windows
1. Extraia o zip do projeto numa pasta de caminho curto, por exemplo `C:\gotg`.
2. Copie para lá a pasta `toolpack` da versão oficial (https://github.com/EliasM108/guardian-of-the-globe). Ela traz o compilador e as bibliotecas; este projeto não baixa nada.
3. Se tiver o pacote privado, extraia-o por cima: traz os programas gráficos já gravados, e a compilação não precisa explorar o jogo de novo.
4. Ponha a ISO em `C:\gotg\game` e abra `Compilar.cmd`.
5. A pasta pronta sai em `dist\Ben 10`.

O jogador 3 entra com Start no terceiro controle. `PS2_COOP3=0` desliga os 3 jogadores.

## Criar o fork
O git do zip está no branch `android-port`, com o trabalho novo ainda **sem commit**.
```
git checkout -b windows-3-jogadores
git add -A
git status          (confira: nada de games, generated, game, Saves, .iso ou .exe do jogo)
git commit -m "Versao Windows com 3 jogadores, sem launcher"
git remote add fork https://github.com/SEU_USUARIO/SEU_FORK
git push -u fork windows-3-jogadores
```
Para trazer de volta: mande o link do fork e o nome do branch.

## Estado
- Provado no Linux: abre sem argumentos, acha a ISO em `game`, cria `Saves` e avisa quando falta a ISO.
- **Compilado no Windows 11 (24/12/2026)** com o `toolpack.zip` do release `tools-1` e o pacote privado: as 6 etapas passam (DXC fica de fora porque os downloads estão desligados; o Direct3D 12 usa FXC) e sai `dist\Ben 10\Ben 10.exe` com `SDL2.dll`. Aberto sem argumentos: acha a ISO, cria `Saves`, liga os 3 jogadores e chega ao menu do jogo (~560 MB). Na primeira abertura um programa gráfico levou ~16 s para ficar pronto e o som falhou uma vez.
- O programa procura `game` até três pastas acima dele; achada em outro lugar, `Saves` fica ao lado dessa `game`.
- Corrigido: o `env.ps1` do toolpack define `$root` e, como o PowerShell não diferencia maiúsculas, trocava o `$Root` do `compilar.ps1` (o bash não achava `scripts/port.sh`).
- Jogador 3 no Windows (24/12/2026): com `--press3` a partir de `coop.state`, `luta.state` e `usuario.state` ele entra, com anel verde e painel embaixo à esquerda, sem erro. Com `tres.state` o jogo quebra (leituras em 0xFE7E255C, pc 0x193C00): esse ponto foi feito pelo `estado3.py` antigo e já traz os scripts alterados; não use para testar o `coop3.cpp`.
- Controles neste PC: DualShock 4 (porta 1), Xbox 360 USB (2) e Xbox One S Bluetooth (3), na ordem em que o SDL 2.32.10 os acha. Um controle Xbox em repouso não aparece; ao acordar, entra na primeira porta livre.
- Ícone: `app/windows/icone.svg` (o mesmo desenho do app Android) vira `ben10.ico` e entra no `.exe` por `app/windows/icone.rc` (CMake, só com compilador de recursos). Atalho na área de trabalho: "Ben 10 - 3 Jogadores".
- README: seção "Apoie o projeto" com o Pix (`docs/pix-qrcode.png`, o mesmo dos outros projetos do usuário).
- Falta testar no Windows: uma partida real com os três controles, a janela de aviso sem ISO e o `Compilar.cmd` aberto com dois cliques.
- Falta do coop de 3: veja `docs/COOP-3-jogadores.md`.

## Atualizacao
Ao abrir, o `Ben 10.exe` pergunta ao GitHub (ate 3 s) qual e o commit mais novo do fork, lido do `atualizar.ini` ao lado dele (`repositorio`, `branch`, `versao`, `projeto`, `pular`), que o `compilar.ps1` escreve. Versao nova: janela com **Atualizar** e **Pular** (`host/update_win.cpp`). Pular grava `pular = <commit>` e nao pergunta mais por ele. Atualizar roda `scripts/windows/atualizar.ps1`: com git, `git pull --ff-only` (para se houver mudancas locais); sem git, baixa o zip do branch e copia por cima, sem tocar em `game`, `games`, `generated`, `Saves`, `dist`, `build`, `tools`, `third_party`. Depois compila e abre o jogo. O programa compilado tem codigo do jogo, por isso nada compilado e baixado. `PS2_UPDATE=0` desliga a pergunta.

## LAN
`Ben 10 - LAN.cmd`, que o `compilar.ps1` cria na pasta pronta: 2 jogadores, em dois PCs ou em um PC e um celular Android (APK 1.1.2, do mesmo código). Veja `docs/LAN-2-jogadores.md`.

## Regras
- `generated/`, `games/`, `game/`, `dist/`, `Saves/`, a ISO e o `.exe` compilado contêm o jogo: nunca vão para o git nem são publicados.
- Não remova `-ffp-contract=off`: o LAN depende de resultados iguais em x86 e ARM.

## Inimigos bipedes que nao atacam (aberto, 24/12/2026)
- No port os bipedes verdes do Grand Canyon andam sem sair do lugar e nao atacam ninguem; no PCSX2 (mesma ISO) eles atacam e matam o jogador. As baratas voadoras atacam normalmente.
- Nao e o coop de 3: `PS2_COOP3_UNDO=1` (chave de depuracao em `coop3.cpp`) devolve os scripts dos inimigos ao original e o jogador 1 parado leva os mesmos golpes nos mesmos quadros (luta.state, 1 jogador). Com 3 jogadores tambem nao atacam.
- Nao e o VU0 compilado: `PS2_VU0_INTERPRET=1` da o mesmo resultado.
- Comparacao: estado do PCSX2 (`.p2s` e um zip com zstd; `eeMemory.bin` e a RAM) no mesmo trecho de `usuario.state`. Objetos: tabela em G + 8*(handle & 511) (G no ponteiro 0x222594), personagens com bit 0x800 em +0xC; inimigos de `luta.state`: 0x1478 e 0x1479 (tipo 0x900).
- Desempenho a 3x neste PC (usuario.state): PCSX2 29,98 imagens/s, velocidade 100%, CPU 30%; port no modo rapido 30,0 imagens/s, velocidade 100% (com os programas da GPU ja em cache; na primeira vez perdeu 6 s compilando). Os dois desenham 1920x1344 em 3x; o "1080p" do menu e aproximado. O "60" do medidor do port e a velocidade do jogo; o "FPS" do PCSX2 conta imagens.

### Registro de inimigos sem alvo (25/12/2026)
- `coop3::watch` (em `coop3.cpp`, chamado a cada quadro em `latch_pads`, com ou sem coop, só com `PS2_ENEMY_WATCH=1`): a cada 30 quadros percorre a tabela de objetos; um personagem (0x800 em +0xC) que não é jogador (0x200 em +0x10), que já andou 1 unidade desde que apareceu e que passa 10 s a menos de 10 de um jogador sem nenhum registrador do script (r40 a rFF, bloco em +0x1F8) com o número de um jogador ganha uma linha em `Saves/states/gargalos/inimigos.txt` e um ponto salvo `inimigo_<data>_f<quadro>.state` (pelo `quick_slow_save`), uma vez por inimigo. `PS2_ENEMY_WATCH=0` desliga.
- Bípede (script do Grand Canyon em 0x12762AC no trecho de `usuario.state`): o alvo fica em r57 (escolhido em 0x125BE4C/0x125BEA8 entre `[7043]` e `[7044]`, o mais perto vivo), as decisões vêm de uma lista com pesos (0x125E074 adiciona, r51 conta, 0x125E160 sorteia) e a lista depende da distância ao alvo (0x125BA84: até 3 ataca, até 4,5, até 9, longe). No ponto salvo do usuário (1 jogador, `quick_..._f019095`) o bípede tem alvo e acerta o Heatblast (quadro 19314), com ou sem `PS2_COOP3=1`. Em `luta.state` (antigo, do modo de 3) os bípedes 147E e 1482 estão sem alvo (r57 = 0): ficam rodeando. Falta achar a partida que leva a isso: o registro acima avisa quando acontecer.

### Correções do modo de 3 (25/12/2026, tarde)
- Pausa do jogador 3: `look_for_scripts` podia trocar as leituras do jogador 2 do menu por `kSecondHere` antes de `patch_pause`; agora `patch_pause` as devolve a 0x7044 antes de procurar as linhas.
- Lugar de quem entra/renasce: ao lado do jogador 1 (1,5 para trás, na direção do lugar do jogo, na altura do 1); sem o jogador 1, ao lado do parceiro.
- Duplicata do jogador 3: Start do controle 3 ignorado enquanto o 3 está caído (`third_down`: r0A do script da queda = 2 ou bit em kFallen).
- Anel: com o jogador 3 em jogo, 1 e 2 sempre recebem o anel deles (vermelho, azul), também o Chama.
- Objetos que fazem "jogador 1, depois jogador 2": leitura do 1 com kAlive/0x17E308 logo antes → a vez do 2 vai ao mais perto de 2 e 3 (kLookStub/kMeasureStub); turnos inteiros (r = jogador, chamada de parte própria) ganham um turno do 3 (`patch_turns`, cópias em kFree+0x1800): o fogo que o Chama absorve (0x12F635C no Grand Canyon).
- Teste com um controle: `PS2_PAD_FIRST_PORT=3` põe o controle real na porta 3; os virtuais de `PS2_PAD_SCRIPT` ficam com 1 e 2. Os quadros do roteiro são quadros do jogo (absolutos, contam desde o ponto salvo).
- Câmera: enquadra os dois jogadores mais afastados entre si (kFirstFar 0x73F7 nas leituras do jogador 1 perto de kMiddle, kSecondFar nas do 2), com folga de 1,2x para não ficar trocando. PS2_COOP3_CAMERA_OLD=1 volta ao jeito antigo (1 e o mais longe dele). O limite de distância do jogo é a borda da câmera: o 2 e o 3 param igual nela.
- Cena que prende só o jogador 2 ou o 3 por 1 s, com os outros livres: ele é solto. A marca "preso" fica em outro registrador em cada personagem (`hold_mark` a acha no trecho que recebe as mensagens).
- Listas do script dos controles: as de dois lugares viram de três (kOwnLists 0xC4800), os registradores que eram as variáveis globais 7028–7036 voltam a apontar para kLists, os ponteiros antigos na RAM são trocados, cabeçalhos estragados de saves antigos são refeitos (r11 = 0x10, 0x20, 0x40, 0x80 por jogador). Conserta o quadrado do quick-time event com 3.
- Vibração: a do personagem do 3 (0x184DA0, porta 1, jogador nº 2) vai ao controle 3 (stub 21); o controle 3 também treme quando o jogo faz tremer as portas 1 e 2 juntas (cenas).
- Painéis: as mensagens de esconder/mostrar (0xD4A91EC4/0xD491FEC9) para o jogador 1 vão também ao 3 (stub 22); o 3 que entra com os painéis escondidos é escondido na hora (third_pad; os argumentos da 0x16C660 vêm de r5). As leituras de "o mais perto de 2 e 3" (73FB) que mandam essas mensagens voltam a ser do 2. PS2_COOP3_NO_PANELS desliga; PS2_COOP3_TEST_HIDE=1 (ou p1) esconde uma vez, para teste.
- Placas que pedem peso (0x168128: o jogador toca a coisa, e o tipo do alienígena em F07D): a leitura do 2 vira a do mais perto de 2 e 3 do objeto, com a escolha no próprio teste (kLookStub). PS2_COOP3_NO_TOUCH desliga.
- Embaixo da fase: 2 ou 3 mais de 24 abaixo do 1, 8 abaixo do ponto mais baixo em que o 1 pisou nos últimos 30 s, os dois com corpo em jogo (marcas 0x800 em +0xC e 0x200 em +0x10, que as cenas tiram) por 3 s: vai para o lado do 1. PS2_COOP3_RESCUE=0 desliga.
- Duplicata depois de queda: se o 3 ganha um corpo novo enquanto espera voltar (o alienígena vira Ben ao cair), a volta do script é cancelada (no_second_return). PS2_COOP3_TWO_RETURNS volta ao antigo.
- Troca de fase: o jogo guarda qualquer botão do controle 2 (lista 702A) e cria o 2 com ele na fase seguinte, também um 2 que tinha saído. Sem nenhum jogador em jogo, só o Start fica guardado. PS2_COOP3_ANY_BUTTON volta ao do jogo. (7053 = quem joga: 1, 2 ou 3 = ambos.)
- Painéis: esconder/mostrar ao jogador 1 vale para o 3 também (stub 22), contados na memória do jogo (kFree+0x4F24 quantos, +0x4F28 qual 3), para um save no meio não deixar o painel escondido. Um 3 que entra com eles escondidos é escondido (talk_panel, chamado pelo script do próprio 3 a cada quadro). PS2_COOP3_NO_PANELS desliga.
- Falas (legendas do motor, a linha em 0x266840, 0 sem fala): o jogo as desenha antes de todos os painéis, e só o do 3 (embaixo) fica no caminho; ele é posto logo abaixo da caixa da fala na lista de desenho (`panel_under_talks`).
- Nome e botões do golpe do 3: o "ComboName" (0x169320, lado = número do jogador) e os botões (0x16E2B0, "se o número não é 0, à direita") vão para baixo do painel do 3 (stubs 23 e 24; o teste vira "se é 1"). PS2_COOP3_NO_MOVE_TEXT desliga. PS2_COOP3_TRACE_TEXT (stubs 25-29) mostra quem escreve cada texto.
- Desenhos da tela: lista em 0x26FA60+4104 (anterior +0, próximo +4, dono +8); o painel do 3 vai para antes do do 1 a cada quadro (PS2_COOP3_PANEL_FRONT desliga) — não muda as falas, mas deixa a ordem igual à dos outros.
- Save rápido: o tempo com o menu rápido segurando o jogo não conta para "o jogo não responde"; um pedido novo reinicia o relógio.
- Leituras de variável de ambiente na varredura dos scripts são feitas uma vez (static): uma por palavra deixava o jogo lento.
- Cartão "trocado" depois de voltar a um save rápido (o cartão tem saves mais novos): o jogo pergunta 0x184AE8 ("foi trocado?") e compara 0x184AD8 (soma do cartão) com [7063] (a do último save). Os stubs 30 e 31 respondem "não" e devolvem [7063]; trocados nas fases e no código abaixo de 0x800000. A tela só lê os controles 1 e 2. PS2_COOP3_CARD_SWITCH=1 deixa o jogo como era.
- Troca de fase: o mapa grava em [7053] só quem escolheu (pressed[0]: 1, outro controle: 2 sozinho). O coop3 guarda quem estava (kFree+0x4F2C; +0x4F30 quadros sem ninguém, +0x4F34 tempo fora de cada um) e entre fases põe [7053] como estavam; o 3 que estava ganha Start sozinho (10 quadros a cada 1,5 s, até ser feito). Fora 10 s com os outros jogando = saiu. PS2_COOP3_LEVEL_ALONE desliga.
- Entrada do 3 com Start: abre a pausa, como a do 2. A pausa do 3 lê a variável 0x73FE (kPauseThird), que só vale o 3 quando ele apertou Start há menos de 30 quadros e, se entrou sozinho na fase seguinte, depois de 30 quadros nela.

### Correções do modo de 3 (01/01/2027, 1.1.1)
- Ordem dos controles (`order_pads`, `host/window.cpp`): com três jogadores, o controle de quem não está em jogo que aperta Start primeiro vira o 2, e o outro fica com o lugar dele. Quem já joga não muda de lugar, nem na troca de fase. `PS2_COOP3_FIXED_PADS=1` deixa a ordem do sistema.
- Mensagens de cena aos jogadores (0x85839BF7 prende/solta, 0x6F3C2BDF, 0x776FF74C, 0x945DA9E5): iam ao mais perto entre 2 e 3, e quem estava perto no começo ficava preso se o outro estivesse perto no fim. Agora vão ao 2 e, pelo stub 22, ao 3.
- Explosão em dupla (bola perto de outro alien que também a apertou; gasta a carga dos dois): cada um só conhecia um parceiro (o 2 para o 1, o 1 para os outros). Agora o parceiro é o mais perto que espera por ela (stubs 32 e 33, dupla em kFree+0x4F40), para qualquer par e em qualquer ordem.
- Nomes Fnnn de um personagem ([F04F]): tabela do script dele (+0x1E8: quantos em +0x1E, lista em +0x20 com número, registrador e quantidade), lida por 0x186D70. O registrador muda de um personagem para outro.
- Lugar de quem volta (`move_body`): com x e z redondos (0, -2), as mesmas palavras apareciam nos dados do próprio jogo, e a troca parava o jogo no Monte Rushmore. Agora a cópia também precisa ter a mesma altura e estar na memória dos objetos.
- Anel do Chama depois de um Quick Load: a cópia nova podia cair sobre a que estava sendo desenhada (kFree+0x4F3C guarda a última).
