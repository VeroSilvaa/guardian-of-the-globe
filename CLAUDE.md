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
- **Nunca executado em Android.** O APK ainda não foi gerado: o código nativo foi compilado contra os cabeçalhos do bionic, não com o NDK, e o Java contra a API 35. Os primeiros erros de Gradle ou NDK são esperados e devem ser corrigidos aqui.
- LAN: nada implementado.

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
