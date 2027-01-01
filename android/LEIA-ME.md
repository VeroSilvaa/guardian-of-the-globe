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
- **More Settings**: fica em Options, abaixo de Subtitles, e no menu de pausa. O botão MENU da tela abre o mesmo menu, com idioma (inglês ou português), tela cheia, imagem, controles na tela, medidor e botões do controle.
- **Idioma**: troca no menu principal, entre LAN e Options, ou em More Settings. Vale para menus, dicas, falas e legendas; as vozes continuam em inglês. O que faltar na tabela (`runtime/src/game_text_pt.inc`) sai no registro como `[text] no Portuguese for`.
- **Dois jogadores**: ligue dois controles; na fase, o segundo aperta Start para entrar.
- **Versão nova**: ponha o APK novo na pasta `B10`. Ao abrir, o app avisa e deixa pular ou atualizar. Desde a 1.1.1, ele também pergunta ao GitHub (no máximo a cada 6 horas, sem atrasar o jogo) se saiu uma versão Android nova e avisa na vez seguinte que abrir, com o link da página. Nada é baixado: compile o APK com a sua ISO.
- **Tela cheia**: estica a imagem 4:3 até preencher a tela.
- **LAN**: item do menu principal, em desenvolvimento.
- **Controle**: com um controle ligado ao aparelho, os botões da tela somem sozinhos e voltam quando ele é desligado. Nele, Select + Start abre o More Settings. O emulador não enxerga o controle do PC; `gotg.sh controle` faz a ponte.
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

No Samsung A15, em 2x, os trechos leves da primeira fase ficam a 60 fps; as cenas pesadas caem para 50 a 58 e o menu inicial para 20 a 35. Isso é com o "Limite de FPS" em 60 (More Settings). O padrão no Android é Ilimitado; ele e o 30 mantêm a velocidade do jogo e desenham menos imagens (menu inicial a 60, ou ~57 na parte mais pesada). 3x (~22) e 4x (~12) são lentos demais para jogar. "Imagem: Melhorada" também é (16 a 21 fps): use "Imagem: Original".
Se a imagem tiver algum defeito, o modo de desenho antigo volta com `PS2_GPU_HW=0`.

O desempenho do emulador não prevê o do celular. Use o emulador para corrigir erros e o celular para otimizar.

## 6. Celular

    gotg.sh compilar celular
    gotg.sh instalar

Isto gera a versão limpa, sem depuração. Para usar `depurar` ou `perfil`, compile com `DEPURACAO=true gotg.sh compilar celular`; ela instala por cima da outra, sem perder os saves. O APK contém o jogo: é para o seu aparelho, não para publicar.

### Versões
- **1.0.0**: 1 ou 2 jogadores no mesmo aparelho, menu em português, traçado pela GPU, limite de FPS e troca de resolução com o jogo aberto. Testada no Samsung A15 em 2x.
- **1.1.0**: LAN para 2 jogadores, um em cada aparelho. Testada entre o Galaxy A15 e o Redmi Note 12S (em 1x, 60 fps estáveis), entre celular e PC e entre dois emuladores. O medidor mostra também o som.
- **1.1.1**: aviso ao abrir quando sai uma versão nova no GitHub; LAN com o Windows 1.1.1 (o mesmo código). Não conecta com as 1.1.0. O código do jogo ganhou as correções do coop de 3 feitas no Windows; esta versão não foi compilada nem testada em um aparelho antes de publicar.
- **1.1.2**: o mesmo código do Windows 1.1.1 com as correções de 01/01/2027; conecta em LAN com ele. Os dois lados precisam da mesma pasta `generated/`: uma tradução feita em outro PC pode dar outro número de LAN.
- Próximas atualizações: LAN com 3 jogadores.

## 7. LAN: 2 jogadores

Um host e um cliente. O jogo só aceita dois controles, então não há terceiro jogador. Os dois precisam da mesma versão do app, da mesma ISO e da mesma rede Wi-Fi. No menu do jogo, **LAN**: um cria, o outro entra e escolhe a sala. Detalhes em `docs/LAN-2-jogadores.md`.

    gotg.sh igualdade                  # o aparelho calcula o mesmo jogo que o PC?
    gotg.sh lan <host> <cliente>       # liga dois aparelhos sozinho e mostra o registro (seriais em: adb devices)

## O que mudou no código

- `host/android_main.cpp`: entrada do app, registro no logcat, controles na tela.
- `host/perfmon.cpp`: medidor de CPU, GPU e RAM (também funciona no Linux com `PS2_PERF=1`).
- `host/window.cpp`, `runtime/src/gs/gpu/gpu.cpp`: superfície de vídeo do Android e pausa ao sair do app.
- `hooks/`, `runtime/src/game_menu.cpp`: item More Settings nos menus do jogo e telas de memory card automáticas. O tradutor chama `game_hook` nos endereços listados em `hooks/`.
- `host/quickmenu.cpp`, `host/gameart.cpp`: o menu, com as fontes e texturas lidas da memória do jogo.
- `runtime/src/kernel.cpp`: troca de `std::atomic_ref`, que o NDK 27 não tem.
- `CMakeLists.txt`, `android/`: biblioteca `libmain.so` e o aplicativo.
- `tests/demo/`: o programa de teste.
