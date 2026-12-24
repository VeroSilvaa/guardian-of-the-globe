# Guardian of the Globe: port Android e LAN

Contexto para continuar o trabalho neste computador. O usuário fala português; responda em português.

## Objetivo
Recompilador de *Ben 10: Protector of Earth* (PS2) para Linux, portado para Android. Ordem combinada:
1. depurar no emulador Android x86_64 no Linux Mint;
2. LAN com **2 jogadores apenas** (um host, um cliente), em `docs/LAN-2-jogadores.md`;
3. depois de validado, compilar para o celular (Redmi Note 12S, arm64).

## Estado
- Feito: port C++, app Android, controles na tela, medidor de CPU/GPU/RAM, scripts, programa de teste.
- Testado só no Linux: caminho completo com `tests/demo`, pausa e retorno do vídeo, medidor, gravação e repetição.
- Emulador x86_64 (Android 15, Vulkan 1.3): o APK de `tests/demo` compila com o NDK, roda a 60 fps, volta do segundo plano e passa em `igualdade` (1800 quadros). O jogo (SLUS_216.61) também: chega à primeira fase, a mais de 200 fps sem limite, e passa em 6000 quadros de repetição gravada no PC. Falta testar no emulador: botões de toque do jogo (os toques no menu já passaram), Quick Save/Load, som e o resto do jogo; arm64 ainda não foi compilado.
- A janela Android precisa de `SDL_WINDOW_VULKAN` (`host/window.cpp`): sem isso o SDL cria uma superfície EGL e o Vulkan recusa a janela.
- Sem tela inicial: `StartActivity` confere a permissão e a ISO em `/sdcard/B10` e abre o jogo. "More Settings" (Options e pausa) abre o menu de `host/quickmenu.cpp`; Update instala um APK mais novo achado em `B10`.
- Memory card: `runtime/src/game_menu.cpp` esconde e responde as telas de formatar, criar save e avisos. Cartão danificado, cheio e sobrescrever save continuam aparecendo.
- O jogo não precisa do analógico direito (na horizontal troca de alien, como L2/R2; R3 transforma, como R1): por decisão do usuário, ele não aparece na tela.
- Repetição (`--replay`): use junto a cópia do cartão feita na gravação (`--memcard X.inputs.ps2`), senão diverge no quadro 75.
- LAN: nada implementado. Decidido: item LAN abaixo de Continue no menu do jogo, com o fluxo do Darkwatch (`/home/veridiano/Darkwatch-Android`) e a aparência do Ben 10; veja `docs/LAN-2-jogadores.md`.

## Comandos
`scripts/android/gotg.sh situacao` mostra o próximo passo; `ajuda` lista tudo. Guia: `android/LEIA-ME.md`.
Testes do runtime: configure com CMake e compile os alvos `ps2*test` (exemplo: `ninja ps2savetest`).
Falhas que já existem no projeto original, não são do port: `ps2iopresettest`, `ps2sifdmatest`, `ps2vuregtest` (não liga) e 16 verificações do `ps2padtest`. `ps2striplisttest`, `ps2tilelisttest` e `ps2vucliptest` levam mais de 60 s em 2 núcleos.

## Regras do código
- `generated/`, `games/`, ISOs e APKs contêm o jogo: nunca vão para o git nem são publicados.
- Não remova `-ffp-contract=off`: o LAN depende de resultados iguais em x86 e ARM.
- No Android não há compilador, então código sem tradução para o jogo. O caminho é `gotg.sh sincronizar`.
- O jogo roda no processo `:jogo` e termina com `_Exit`; a superfície de vídeo é solta em `SDL_APP_WILLENTERBACKGROUND` e refeita na volta (`host/window.cpp`).
- NDK 27.2, libc++ 18: sem `std::atomic_ref`. Threads estão na libc, não há `-lpthread`.
