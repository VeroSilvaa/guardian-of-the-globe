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
- **Ainda não compilado nem testado no Windows**: `Compilar.cmd`, `scripts/windows/compilar.ps1` e a janela de aviso.
- Falta do coop de 3: veja `docs/COOP-3-jogadores.md`.

## Regras
- `generated/`, `games/`, `game/`, `dist/`, `Saves/`, a ISO e o `.exe` compilado contêm o jogo: nunca vão para o git nem são publicados.
- Não remova `-ffp-contract=off`: o LAN depende de resultados iguais em x86 e ARM.
