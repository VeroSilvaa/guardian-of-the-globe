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
- **Compilado no Windows 11 (24/12/2026)**, em `E:\gotg`, com o `toolpack.zip` do release `tools-1` e o pacote privado: as 6 etapas passam (DXC fica de fora porque os downloads estão desligados; o Direct3D 12 usa FXC) e sai `dist\Ben 10\Ben 10.exe` com `SDL2.dll`. Aberto sem argumentos: acha a ISO, cria `Saves`, liga os 3 jogadores e chega ao menu do jogo (~560 MB). Na primeira abertura um programa gráfico levou ~16 s para ficar pronto e o som falhou uma vez.
- O programa procura `game` até três pastas acima dele; achada em outro lugar, `Saves` fica ao lado dessa `game`.
- Corrigido: o `env.ps1` do toolpack define `$root` e, como o PowerShell não diferencia maiúsculas, trocava o `$Root` do `compilar.ps1` (o bash não achava `scripts/port.sh`).
- Jogador 3 no Windows (24/12/2026): com `--press3` a partir de `coop.state`, `luta.state` e `usuario.state` ele entra, com anel verde e painel embaixo à esquerda, sem erro. Com `tres.state` o jogo quebra (leituras em 0xFE7E255C, pc 0x193C00): esse ponto foi feito pelo `estado3.py` antigo e já traz os scripts alterados; não use para testar o `coop3.cpp`.
- Controles neste PC: DualShock 4 (porta 1), Xbox 360 USB (2) e Xbox One S Bluetooth (3), na ordem em que o SDL 2.32.10 os acha. Um controle Xbox em repouso não aparece; ao acordar, entra na primeira porta livre.
- Ícone: `app/windows/icone.svg` (o mesmo desenho do app Android) vira `ben10.ico` e entra no `.exe` por `app/windows/icone.rc` (CMake, só com compilador de recursos). Atalho na área de trabalho: "Ben 10 - 3 Jogadores".
- README: seção "Apoie o projeto" com o Pix (`docs/pix-qrcode.png`, o mesmo dos outros projetos do usuário).
- Falta testar no Windows: uma partida real com os três controles, a janela de aviso sem ISO e o `Compilar.cmd` aberto com dois cliques.
- Falta do coop de 3: veja `docs/COOP-3-jogadores.md`.

## Regras
- `generated/`, `games/`, `game/`, `dist/`, `Saves/`, a ISO e o `.exe` compilado contêm o jogo: nunca vão para o git nem são publicados.
- Não remova `-ffp-contract=off`: o LAN depende de resultados iguais em x86 e ARM.
