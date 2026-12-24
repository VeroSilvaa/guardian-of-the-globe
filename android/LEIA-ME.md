# Guardian of the Globe no Android

Port do projeto [EliasM108/guardian-of-the-globe](https://github.com/EliasM108/guardian-of-the-globe) para Android x86_64 (emulador) e arm64 (celular). Nenhum arquivo do jogo vem junto: você usa a sua ISO.

Todos os comandos são de `scripts/android/gotg.sh`, na pasta do projeto.

`scripts/android/gotg.sh situacao` mostra em que etapa você está e o próximo passo.

## 1. Preparar o PC (uma vez)

Linux Mint 22:

    sudo apt install clang-18 lld-18 libc++-18-dev libc++abi-18-dev cmake ninja-build python3 unzip curl adb openjdk-17-jdk pkg-config libsdl2-dev ccache
    scripts/android/gotg.sh preparar

Também é preciso ter o Android Studio (ou só o Android SDK). O comando confere e instala o NDK 27.2.12479018.

## 2. Validar o emulador sem o jogo

Com o emulador aberto:

    scripts/android/gotg.sh emulador
    scripts/android/gotg.sh demo

Deve aparecer uma tela azul com oito quadrados em movimento. É um programa de PS2 próprio deste port, que passa pelo mesmo caminho do jogo. Se ele funciona, vídeo, som, controles e instalação estão certos.

Se o emulador for do Android Studio, abra com `emulator -avd NOME -gpu host -feature Vulkan`. Dê 4 GB de memória e 4 núcleos.

## 3. O jogo

    scripts/android/gotg.sh traduzir /caminho/ben10.iso
    scripts/android/gotg.sh jogar-linux
    scripts/android/gotg.sh sincronizar --so-pc
    scripts/android/gotg.sh compilar
    scripts/android/gotg.sh instalar
    scripts/android/gotg.sh iso /caminho/ben10.iso
    scripts/android/gotg.sh rodar

`jogar-linux` é importante. No PC, código que a tradução não conhece é traduzido na hora e guardado. No Android não há compilador, então o jogo para nesse ponto. Quanto mais você jogar no PC antes, menos paradas haverá no emulador.

Se parar no emulador: `gotg.sh sincronizar`, depois `compilar`, `instalar` e `rodar`.

### No aparelho

O app não tem tela inicial: o ícone abre o jogo.

- **ISO**: lida direto de `B10/`, na raiz do armazenamento (`gotg.sh iso` já a coloca lá). Na primeira vez o Android pede acesso aos arquivos. Sem a ISO, aparece "ISO não encontrada em B10".
- **More Settings**: fica em Options, abaixo de Subtitles, e no menu de pausa. O botão MENU da tela abre o mesmo menu, com idioma (inglês ou português), imagem, controles na tela, medidor e botões do controle.
- **Update**: procura em `B10/` um APK mais novo deste app e o entrega ao instalador do Android. Não usa internet, porque o APK contém o jogo traduzido e não pode ser publicado.
- **Save**: sempre ativo, em `Android/data/io.github.gotg.android/files/saves/ben10.ps2`. As perguntas sobre formatar o cartão e criar o save são respondidas sozinhas. O Android apaga essa pasta quando o app é desinstalado; atualizar não apaga.

## 4. Depurar

| Preciso | Comando |
|---|---|
| Ver o registro ao vivo | `gotg.sh registro` |
| Entrar com o lldb no jogo aberto | `gotg.sh depurar` |
| Passo a passo no código do port | `PASSOAPASSO=ON gotg.sh compilar` (fica lento) |
| Entender uma queda | `gotg.sh travou` |
| Ver os controles que o jogo recebe | `gotg.sh rodar PS2_PAD_LOG=1` |
| Repetir uma partida gravada | `gotg.sh rodar --replay /sdcard/...` |

A pasta `android/` também abre no Android Studio.

## 5. CPU, GPU e RAM

Com o "Medidor" ligado em More Settings, um painel aparece sobre o jogo e cada segundo é gravado em um arquivo CSV.

    gotg.sh desempenho                       # traz as medições e diz qual é o gargalo
    gotg.sh desempenho antes.csv depois.csv  # compara duas medições
    gotg.sh sem-limite                       # quanto o aparelho aguenta além dos 60 fps
    gotg.sh perfil 20                        # funções que mais gastam CPU
    gotg.sh memoria                          # onde está a RAM

"Folga" é o tempo que sobra em cada quadro. Folga perto de zero com menos de 60 fps indica o limite do aparelho. O tempo da GPU só aparece se o driver oferecer marcação de tempo; sem ela o relatório diz "GPU-provavel".

O desempenho do emulador não prevê o do celular. Use o emulador para corrigir erros e o celular para otimizar.

## 6. Celular

    gotg.sh compilar celular
    gotg.sh instalar

## 7. LAN: 2 jogadores

Um host e um cliente. O jogo só aceita dois controles, então não há terceiro jogador. O plano está em `docs/LAN-2-jogadores.md`. Antes de começar, este teste precisa passar:

    gotg.sh igualdade

## O que mudou no código

- `host/android_main.cpp`: entrada do app, registro no logcat, controles na tela.
- `host/perfmon.cpp`: medidor de CPU, GPU e RAM (também funciona no Linux com `PS2_PERF=1`).
- `host/window.cpp`, `runtime/src/gs/gpu/gpu.cpp`: superfície de vídeo do Android e pausa ao sair do app.
- `hooks/`, `runtime/src/game_menu.cpp`: item More Settings nos menus do jogo e telas de memory card automáticas. O tradutor chama `game_hook` nos endereços listados em `hooks/`.
- `host/quickmenu.cpp`, `host/gameart.cpp`: o menu, com as fontes e texturas lidas da memória do jogo.
- `runtime/src/kernel.cpp`: troca de `std::atomic_ref`, que o NDK 27 não tem.
- `CMakeLists.txt`, `android/`: biblioteca `libmain.so` e o aplicativo.
- `tests/demo/`: o programa de teste.
