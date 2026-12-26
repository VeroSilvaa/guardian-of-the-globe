#!/usr/bin/env bash
# Guardian of the Globe no Android: preparar, traduzir, compilar, instalar, depurar e medir. Veja: scripts/android/gotg.sh ajuda
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
PKG=io.github.gotg.android
JOGO="${JOGO:-ben10}"
NDK_VERSAO=27.2.12479018
CMAKE_VERSAO=3.22.1
SDL_VERSAO=2.32.10
WGPU_VERSAO=v29.0.1.1
TERCEIROS="$ROOT/third_party"

ajuda() {
  cat <<'EOF'
Uso: scripts/android/gotg.sh <comando>

Preparo (uma vez)
  preparar              baixa SDL2 e wgpu-native e confere o Android SDK, o NDK e o clang
  situacao              mostra o que já está feito e qual é o próximo passo
  emulador              mostra se o aparelho ou emulador ligado serve (processador, Android, Vulkan, memória)

Do disco ao aplicativo
  traduzir <sua.iso>    traduz o jogo para C++ e testa no Linux (demora na primeira vez)
  jogar-linux           joga no PC; o que faltar na tradução é aprendido enquanto você joga
  compilar [emulador|celular]   gera o APK (padrão: emulador, x86_64)
  instalar              instala o último APK
  iso <sua.iso>         envia a ISO para a pasta B10 do aparelho, de onde o app lê
  demo                  faz tudo acima com um programa de teste próprio, sem precisar do jogo

Depuração
  rodar [opções]        abre o jogo e mostra o registro; aceita PS2_X=valor e --opção
  controle              leva o controle ligado no PC para o emulador (deixe aberto enquanto joga)
  registro              só mostra o registro (logcat)
  depurar               abre o lldb ligado ao jogo que está rodando
  travou                traduz a última queda para nomes de função
  sincronizar           traz do aparelho o código que faltou e refaz a tradução

LAN (2 jogadores: host e um cliente)
  igualdade [quadros]   grava no PC e repete no aparelho, conferindo se os dois jogam exatamente igual
  lan <host> <cliente>  abre o jogo nos dois aparelhos (seriais do adb), que se acham e começam sozinhos, e mostra o registro do LAN;
                        aceita depois PS2_X=valor e --opção (só para o host: --load-state, --press)

Desempenho
  desempenho            traz as medições de CPU, GPU e RAM e mostra o gargalo
  sem-limite            abre o jogo sem limite de velocidade, para medir a folga
  perfil [segundos]     mostra as funções que mais gastam CPU (simpleperf)
  memoria               mostra em que a memória está sendo usada

Variáveis: DEPURACAO=true (compilar celular: versão para depurar, perfil e depurar precisam dela), JOGO=nome (padrão ben10), APARELHO=serial do adb (quando há mais de um)
EOF
}

erro() { echo "ERRO: $*" >&2; exit 1; }
passo() { printf '\n== %s\n' "$*"; }

sdk() {
  local s
  for s in "${ANDROID_HOME:-}" "${ANDROID_SDK_ROOT:-}" "$HOME/Android/Sdk" "$HOME/Android/sdk" /opt/android-sdk; do
    if [ -n "$s" ] && [ -d "$s" ]; then echo "$s"; return; fi
  done
  return 1
}
ndk() { local s; s=$(sdk) || erro "Android SDK não encontrado. Instale o Android Studio ou defina ANDROID_HOME."; [ -d "$s/ndk/$NDK_VERSAO" ] || erro "falta o NDK $NDK_VERSAO. Rode: gotg.sh preparar"; echo "$s/ndk/$NDK_VERSAO"; }

ADB=
adb_() {
  if [ -z "$ADB" ]; then
    ADB=$(command -v adb || true)
    if [ -z "$ADB" ]; then ADB="$(sdk || true)/platform-tools/adb"; fi
    [ -x "$ADB" ] || erro "adb não encontrado (sudo apt install adb)"
  fi
  if [ -n "${APARELHO:-}" ]; then "$ADB" -s "$APARELHO" "$@"; else "$ADB" "$@"; fi
}
aparelho() {
  local n
  adb_ start-server > /dev/null 2>&1 || true
  [ -n "${APARELHO:-}" ] && { adb_ get-state > /dev/null 2>&1 || erro "o aparelho $APARELHO não responde"; return; }
  n=$(adb_ devices | awk 'NR > 1 && $2 == "device"' | wc -l)
  [ "$n" -ge 1 ] || erro "nenhum emulador ou celular ligado. Abra o emulador e confira com: adb devices (Android-x86 em máquina virtual: adb connect IP:5555)"
  [ "$n" -eq 1 ] || erro "há $n aparelhos ligados. Escolha um: APARELHO=serial scripts/android/gotg.sh ... (serial em: adb devices)"
}
prop() { adb_ shell getprop "$1" | tr -d '\r'; }
pasta_app() { echo "/sdcard/Android/data/$PKG/files"; }

# baixar <url> <sha256> <arquivo>
baixar() {
  if [ -f "$3" ] && [ "$(sha256sum "$3" | cut -d' ' -f1)" = "$2" ]; then return; fi
  mkdir -p "$(dirname "$3")"
  echo "baixando ${1##*/}"
  curl -fL --progress-bar --retry 4 --retry-delay 3 --connect-timeout 30 -o "$3.parte" "$1" || erro "não foi possível baixar $1"
  [ "$(sha256sum "$3.parte" | cut -d' ' -f1)" = "$2" ] || { rm -f "$3.parte"; erro "${1##*/} veio diferente do esperado (SHA-256)"; }
  mv "$3.parte" "$3"
}

preparar() {
  local faltam=() p s gerente cxx_ok=0 c
  passo "Programas do Linux"
  for p in cmake ninja python3 unzip curl adb java pkg-config; do command -v "$p" > /dev/null || faltam+=("$p"); done
  for c in $(compgen -c clang++- | grep -E '^clang\+\+-[0-9]+$' | sort -u || true) clang++; do
    command -v "$c" > /dev/null && [ "$("$c" -dumpversion 2> /dev/null | cut -d. -f1)" -ge 17 ] 2> /dev/null && cxx_ok=1
  done
  [ "$cxx_ok" = 1 ] || faltam+=("clang 17 ou mais novo")
  pkg-config --exists sdl2 2> /dev/null || faltam+=("libsdl2-dev")
  if [ ${#faltam[@]} -gt 0 ]; then
    echo "Faltam: ${faltam[*]}"
    echo "No Mint 22:  sudo apt install clang-18 lld-18 libc++-18-dev libc++abi-18-dev cmake ninja-build python3 unzip curl adb openjdk-17-jdk pkg-config libsdl2-dev ccache"
    echo "No Mint 21 o clang é antigo: instale o clang-18 pelo script de https://apt.llvm.org e o resto com o comando acima, sem os pacotes -18."
    exit 1
  fi
  c=$(java -version 2>&1 | sed -n 's/.*version "\([0-9]*\).*/\1/p' | head -1)
  [ "${c:-0}" -ge 17 ] || erro "o Java é o ${c:-?}; o Gradle do Android precisa do 17 (sudo apt install openjdk-17-jdk)"
  echo "tudo certo"

  passo "SDL2 $SDL_VERSAO"
  baixar "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSAO/SDL2-$SDL_VERSAO.tar.gz" 5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165 "$ROOT/downloads/SDL2-$SDL_VERSAO.tar.gz"
  if [ ! -f "$TERCEIROS/SDL2-src/CMakeLists.txt" ]; then
    rm -rf "$TERCEIROS/SDL2-src"; mkdir -p "$TERCEIROS/SDL2-src"
    tar -xzf "$ROOT/downloads/SDL2-$SDL_VERSAO.tar.gz" -C "$TERCEIROS/SDL2-src" --strip-components=1
  fi

  passo "wgpu-native $WGPU_VERSAO (PC, emulador e celular)"
  local base="https://github.com/gfx-rs/wgpu-native/releases/download/$WGPU_VERSAO"
  baixar "$base/wgpu-linux-x86_64-release.zip" 95a4d90c071005a98d03eab348beaa6b07e16eb00d1dcdb9f8348f75eb97ec5a "$ROOT/downloads/wgpu-linux-x86_64-release.zip"
  baixar "$base/wgpu-android-x86_64-release.zip" ef16fc0644bf0e308a39ac4516742da8e22d8c201d3a542cc5baf533d272c491 "$ROOT/downloads/wgpu-android-x86_64-release.zip"
  baixar "$base/wgpu-android-aarch64-release.zip" 721741f1b05a20c1738166bedf7a5efb2ba4b382da689526d3fc33de22bdd573 "$ROOT/downloads/wgpu-android-aarch64-release.zip"
  mkdir -p "$TERCEIROS/wgpu-native" "$TERCEIROS/wgpu-native-android"/{x86_64,arm64-v8a}
  [ -f "$TERCEIROS/wgpu-native/lib/libwgpu_native.a" ] || unzip -oq "$ROOT/downloads/wgpu-linux-x86_64-release.zip" -d "$TERCEIROS/wgpu-native"
  [ -f "$TERCEIROS/wgpu-native-android/x86_64/lib/libwgpu_native.a" ] || unzip -oq "$ROOT/downloads/wgpu-android-x86_64-release.zip" -d "$TERCEIROS/wgpu-native-android/x86_64"
  [ -f "$TERCEIROS/wgpu-native-android/arm64-v8a/lib/libwgpu_native.a" ] || unzip -oq "$ROOT/downloads/wgpu-android-aarch64-release.zip" -d "$TERCEIROS/wgpu-native-android/arm64-v8a"

  passo "Android SDK"
  s=$(sdk) || erro "Android SDK não encontrado. Instale o Android Studio, abra uma vez, e rode de novo (ou defina ANDROID_HOME)."
  echo "$s"
  local pedir=()
  [ -d "$s/ndk/$NDK_VERSAO" ] || pedir+=("ndk;$NDK_VERSAO")
  [ -d "$s/cmake/$CMAKE_VERSAO" ] || pedir+=("cmake;$CMAKE_VERSAO")
  [ -d "$s/platforms/android-35" ] || pedir+=("platforms;android-35")
  if [ ${#pedir[@]} -gt 0 ]; then
    gerente="$s/cmdline-tools/latest/bin/sdkmanager"
    if [ ! -x "$gerente" ]; then
      echo "Faltam no SDK: ${pedir[*]}"
      erro "instale pelo Android Studio: Settings > Languages & Frameworks > Android SDK > SDK Tools (marque Show Package Details), ou instale lá o \"Android SDK Command-line Tools\" e rode de novo"
    fi
    echo "instalando ${pedir[*]} (o sdkmanager vai pedir para aceitar a licença)"
    "$gerente" "${pedir[@]}"
  fi
  printf 'sdk.dir=%s\n' "$s" > "$ROOT/android/local.properties"
  chmod +x "$ROOT"/scripts/*.sh
  echo; echo "Pronto. Próximo passo: scripts/android/gotg.sh demo   (ou: traduzir sua.iso)"
}

emulador() {
  aparelho
  local abi api mem ok=1 vk
  abi=$(prop ro.product.cpu.abilist); api=$(prop ro.build.version.sdk)
  echo "Aparelho:     $(prop ro.product.manufacturer) $(prop ro.product.model)"
  echo "Android:      $(prop ro.build.version.release) (API $api)"
  echo "Processador:  $abi, $(adb_ shell nproc | tr -d '\r') núcleos"
  mem=$(adb_ shell cat /proc/meminfo | awk '/MemTotal/ { printf "%d", $2 / 1024 }')
  echo "Memória:      $mem MB"
  case ",$abi," in *,x86_64,*|*,arm64-v8a,*) ;; *) echo "NÃO SERVE: o jogo precisa de um sistema de 64 bits (x86_64 ou arm64-v8a)"; ok=0 ;; esac
  [ "$api" -ge 28 ] || { echo "NÃO SERVE: precisa do Android 9 (API 28) ou mais novo"; ok=0; }
  [ "$mem" -ge 2500 ] || echo "AVISO: pouca memória; dê 4096 MB ao emulador"
  vk=$(adb_ shell pm list features 2> /dev/null | tr -d '\r' | sed -n 's/^feature:android.hardware.vulkan.version=//p')
  if [ -n "$vk" ]; then
    printf 'Vulkan:       %d.%d (%s)\n' $((vk >> 22 & 127)) $((vk >> 12 & 1023)) "$(prop ro.hardware.vulkan)"
  else
    echo "Vulkan:       NÃO encontrado. No emulador do Android Studio, abra assim: emulator -avd NOME -gpu host -feature Vulkan"
    ok=0
  fi
  [ "$ok" = 1 ] && echo "Serve para o jogo." || echo "Corrija o que está acima antes de continuar."
}

abi_do_alvo() { case "${1:-emulador}" in emulador|x86_64) echo x86_64 ;; celular|arm64|arm64-v8a) echo arm64-v8a ;; *) erro "alvo desconhecido: $1 (use emulador ou celular)" ;; esac; }

traduzir() {
  [ $# -ge 1 ] || erro "diga onde está a ISO: gotg.sh traduzir /caminho/jogo.iso"
  [ -e "$1" ] || erro "$1 não existe"
  [ -f "$TERCEIROS/wgpu-native/lib/libwgpu_native.a" ] || erro "rode antes: gotg.sh preparar"
  "$ROOT/scripts/port.sh" "$JOGO" "$1" --native-only "${@:2}"
  echo; echo "Tradução pronta em generated/$JOGO. Próximo passo: gotg.sh compilar   (ou, melhor antes: gotg.sh jogar-linux)"
}

jogar_linux() {
  local exe="$ROOT/build/native-$JOGO/ps2run"
  [ -x "$exe" ] || erro "ainda não há tradução. Rode: gotg.sh traduzir sua.iso"
  PS2_PERF="${PS2_PERF:-1}" "$exe" --disc "$ROOT/games/$JOGO/disc.iso" --window --game-dir "$ROOT/games/$JOGO" --memcard "$ROOT/games/$JOGO/$JOGO.ps2" "$@" || true
  echo "Se partes novas foram encontradas, rode: gotg.sh sincronizar --so-pc e depois gotg.sh compilar"
}

compilar() {
  local abi api=29 real tipo=debug tarefa=assembleDebug
  abi=$(abi_do_alvo "${1:-emulador}")
  [ -f "$ROOT/generated/$JOGO/units.hpp" ] || erro "falta o código traduzido de $JOGO. Rode: gotg.sh traduzir sua.iso"
  [ -f "$TERCEIROS/wgpu-native-android/$abi/lib/libwgpu_native.a" ] || erro "rode antes: gotg.sh preparar"
  # Android 9 (Android-x86 9, por exemplo) também serve; o 10 em diante roda um pouco mais rápido
  if real=$(adb_ shell getprop ro.build.version.sdk 2> /dev/null | tr -d '\r') && [ "$real" = 28 ]; then api=28; fi
  # celular: versão limpa, sem depuração. DEPURACAO=true (ou TESTES=true) gera a que o lldb, o simpleperf e o run-as aceitam
  if [ "$abi" = arm64-v8a ] && [ "${DEPURACAO:-false}" != true ] && [ "${TESTES:-false}" != true ]; then tipo=release; tarefa=assembleRelease; fi
  passo "Compilando $JOGO para $abi, versão $tipo (Android API $api ou mais novo)"
  (cd "$ROOT/android" && ./gradlew "$tarefa" -Pjogo="$JOGO" -Pabi="$abi" -PminApi="$api" -Ppassoapasso="${PASSOAPASSO:-OFF}" -Ptestes="${TESTES:-false}")
  mkdir -p "$ROOT/build/apk"
  cp "$ROOT/android/app/build/outputs/apk/$tipo/app-$tipo.apk" "$ROOT/build/apk/gotg-$JOGO-$abi.apk"
  echo "$ROOT/build/apk/gotg-$JOGO-$abi.apk" > "$ROOT/build/apk/ultimo"
  # as bibliotecas com os nomes das funções, para o lldb, o simpleperf e o relatório de quedas
  rm -rf "$ROOT/build/simbolos/$abi"; mkdir -p "$ROOT/build/simbolos/$abi"
  find "$ROOT/android/app/build/intermediates/merged_native_libs/$tipo" -path "*/$abi/*.so" -exec cp {} "$ROOT/build/simbolos/$abi/" \;
  echo; echo "APK: build/apk/gotg-$JOGO-$abi.apk"
}

instalar() {
  aparelho
  local apk
  apk=$(cat "$ROOT/build/apk/ultimo" 2> /dev/null) || erro "nenhum APK. Rode: gotg.sh compilar"
  adb_ install -r "$apk"
}

enviar_iso() {
  [ $# -ge 1 ] && [ -e "$1" ] || erro "diga onde está a ISO: gotg.sh iso /caminho/jogo.iso"
  aparelho
  adb_ shell pm path "$PKG" > /dev/null 2>&1 || erro "o app não está instalado. Rode: gotg.sh instalar"
  adb_ shell mkdir -p /sdcard/B10
  adb_ push "$(readlink -f "$1")" "/sdcard/B10/$JOGO.iso"
  # a mesma permissão que o app pede ao abrir ("acesso a todos os arquivos"); no Android 10 é a de armazenamento
  adb_ shell appops set "$PKG" MANAGE_EXTERNAL_STORAGE allow > /dev/null 2>&1 || adb_ shell pm grant "$PKG" android.permission.WRITE_EXTERNAL_STORAGE
}

registro() { aparelho; adb_ logcat -v time -s GuardianGlobe:V SDL:W AndroidRuntime:E DEBUG:F libc:F; }

abrir() {
  local env= args= a
  for a in "$@"; do
    case "$a" in
      PS2_*=*) env="${env:+$env;}$a" ;;
      *) args="${args:+$args|}$a" ;;
    esac
  done
  adb_ shell am force-stop "$PKG"
  adb_ logcat -c || true
  adb_ shell "am start -n $PKG/.GameActivity ${env:+--es env '$env'} ${args:+--es args '$args'}"
}
controle() {
  aparelho
  local cmd=("$ADB"); [ -z "${APARELHO:-}" ] || cmd+=(-s "$APARELHO")
  exec python3 -I "$ROOT/scripts/android/controle.py" "${cmd[@]}"
}
rodar() { aparelho; abrir "$@"; registro; }

pid_do_jogo() { adb_ shell pidof "$PKG:jogo" | tr -d '\r' | awk '{ print $1 }'; }

depurar() {
  aparelho
  local n abi arq pid servidor lldb bits soquete="$PKG-lldb"
  n=$(ndk); abi=$(prop ro.product.cpu.abi)
  case "$abi" in x86_64) arq=x86_64 ;; arm64-v8a) arq=aarch64 ;; *) erro "processador $abi não suportado" ;; esac
  pid=$(pid_do_jogo); [ -n "$pid" ] || erro "o jogo não está aberto. Abra com: gotg.sh rodar (em outro terminal)"
  bits="$n/toolchains/llvm/prebuilt/linux-x86_64"
  servidor=$(find "$bits/lib" -path "*/$arq/lldb-server" | head -1)
  [ -n "$servidor" ] || erro "lldb-server não encontrado no NDK"
  lldb="$bits/bin/lldb.sh"; [ -x "$lldb" ] || lldb="$bits/bin/lldb"
  adb_ push "$servidor" /data/local/tmp/lldb-server > /dev/null
  adb_ shell "run-as $PKG sh -c 'cp /data/local/tmp/lldb-server ./lldb-server && chmod 700 ./lldb-server'"
  adb_ shell "run-as $PKG ./lldb-server platform --server --listen unix-abstract://$soquete" > /dev/null 2>&1 &
  local servidor_pid=$!
  trap 'kill '"$servidor_pid"' 2> /dev/null || true' EXIT
  sleep 1
  echo "Ligando ao processo $pid. O jogo para até você digitar: continue"
  # SIGSEGV e SIGUSR1 são usados pelo próprio Android dentro do processo; SIGUSR2 pelo vigia do jogo
  "$lldb" -o "platform select remote-android" \
    -o "platform connect unix-abstract-connect://$soquete" \
    -o "settings append target.exec-search-paths $ROOT/build/simbolos/$abi" \
    -o "process attach -p $pid" \
    -o "process handle SIGUSR1 SIGUSR2 SIGPIPE -n false -p true -s false"
}

travou() {
  aparelho
  local n abi
  n=$(ndk); abi=$(prop ro.product.cpu.abi)
  adb_ logcat -d -v time -s GuardianGlobe:E | tail -40
  adb_ logcat -b crash -d | "$n/ndk-stack" -sym "$ROOT/build/simbolos/$abi" || true
}

# O que o aparelho (ou o PC) encontrou e a tradução ainda não tem: endereços de código e programas da unidade vetorial.
sincronizar() {
  local d="$ROOT/games/$JOGO" veio
  [ -d "$d" ] || erro "não há games/$JOGO. Rode: gotg.sh traduzir sua.iso"
  if [ "${1:-}" != --so-pc ]; then
    aparelho
    veio=$(mktemp -d)
    adb_ pull "$(pasta_app)/descobertas" "$veio" > /dev/null 2>&1 || echo "nada para trazer do aparelho"
    mkdir -p "$d/vu0" "$d/vu1"
    cp -n "$veio"/descobertas/vu0/*.bin "$d/vu0/" 2> /dev/null || true
    cp -n "$veio"/descobertas/vu1/*.bin "$d/vu1/" 2> /dev/null || true
    python3 -I "$ROOT/scripts/android/juntar_entradas.py" "$d/entries.txt" "$veio/descobertas/misses.txt"
    rm -rf "$veio"
  fi
  "$ROOT/scripts/port.sh" "$JOGO" "$d/disc.iso" --native-only --no-explore
  echo; echo "Tradução atualizada. Agora: gotg.sh compilar && gotg.sh instalar"
}

desempenho() {
  local destino="$ROOT/build/desempenho"
  if [ $# -ge 1 ]; then python3 -I "$ROOT/scripts/android/relatorio_desempenho.py" "$@"; return; fi
  aparelho
  mkdir -p "$destino"
  adb_ pull "$(pasta_app)/saves/desempenho/." "$destino" > /dev/null || erro "ainda não há medições. Jogue um pouco com o medidor ligado"
  local ultimo
  ultimo=$(find "$destino" -name 'perf_*.csv' | sort | tail -1)
  [ -n "$ultimo" ] || erro "ainda não há medições"
  python3 -I "$ROOT/scripts/android/relatorio_desempenho.py" "$ultimo"
}

perfil() {
  aparelho
  local n abi pid seg="${1:-15}" saida="$ROOT/build/desempenho"
  n=$(ndk); abi=$(prop ro.product.cpu.abi); pid=$(pid_do_jogo)
  [ -n "$pid" ] || erro "o jogo não está aberto"
  mkdir -p "$saida"
  echo "Medindo $seg segundos: fique na cena que está lenta"
  cd "$saida"  # o simpleperf guarda aqui, em binary_cache, uma cópia das bibliotecas (com o jogo dentro)
  # :u = só o código do app; o Galaxy A15 recusa medir a parte do sistema
  # o simpleperf procura o adb no PATH e, com mais de um aparelho ligado, o serial nesta variável
  PATH="$(sdk)/platform-tools:$PATH" ANDROID_SERIAL="${APARELHO:-}" python3 "$n/simpleperf/app_profiler.py" -p "$PKG" -r "-e task-clock:u -f 1000 -g --duration $seg" -lib "$ROOT/build/simbolos/$abi" -o "$saida/perf.data" \
    || erro "o simpleperf não conseguiu medir. Em emuladores isso depende da imagem; no celular funciona"
  python3 "$n/simpleperf/report.py" -i "$saida/perf.data" --sort comm,symbol --percent-limit 0.7 | head -60
  python3 "$n/simpleperf/report_html.py" -i "$saida/perf.data" -o "$saida/perfil.html" --no_browser > /dev/null && echo "Gráfico completo: build/desempenho/perfil.html"
}

memoria() { aparelho; local pid; pid=$(pid_do_jogo); [ -n "$pid" ] || erro "o jogo não está aberto"; adb_ shell dumpsys meminfo "$pid" | sed -n '1,60p'; }

demo() {
  JOGO=demo
  traduzir "$ROOT/tests/demo/demo.iso" --frames 200 --rounds 1
  aparelho
  compilar "$(prop ro.product.cpu.abi)"
  instalar
  enviar_iso "$ROOT/tests/demo/demo.iso"
  echo "Deve aparecer uma tela azul com oito quadrados coloridos em movimento."
  rodar PS2_PERF=1
}

# O LAN troca só os comandos dos controles, então os dois lados precisam calcular o mesmo jogo. Este teste prova isso entre o PC e o aparelho:
# a gravação guarda os controles por quadro e uma soma do estado a cada 15 quadros (runtime/src/quick_keys.inc, frame_check).
igualdade() {
  local quadros="${1:-3600}" exe="$ROOT/build/native-$JOGO/ps2run" d="$ROOT/build/igualdade" f linha
  [ -x "$exe" ] || erro "ainda não há tradução de $JOGO. Rode: gotg.sh traduzir sua.iso"
  aparelho
  rm -rf "$d"; mkdir -p "$d"
  local toques=(--press 300:start)
  for ((f = 600; f < quadros; f += 300)); do toques+=(--press "$f:cross"); done
  echo "gravando $quadros quadros no PC"
  "$exe" --disc "$ROOT/games/$JOGO/disc.iso" --game-dir "$ROOT/games/$JOGO" --memcard "$d/cartao.ps2" --rtc 1700000000 --record "$d/teste.inputs" --frames "$quadros" "${toques[@]}" > "$d/pc.log" 2>&1 \
    || erro "a gravação no PC falhou (build/igualdade/pc.log)"
  adb_ push "$d/teste.inputs" "$(pasta_app)/teste.inputs" > /dev/null
  [ ! -f "$d/teste.inputs.ps2" ] || adb_ push "$d/teste.inputs.ps2" "$(pasta_app)/teste.inputs.ps2" > /dev/null
  # com a cópia do cartão feita na gravação: o cartão do app pode ter outro conteúdo, e o teste não deve escrever nele
  abrir PS2_NO_LIMIT=1 --memcard "$(pasta_app)/teste.inputs.ps2" --replay "$(pasta_app)/teste.inputs" > /dev/null
  echo "repetindo no aparelho (não toque nele)"
  for ((f = 0; f < 600; ++f)); do
    linha=$(adb_ logcat -d -s GuardianGlobe:V | tr -d '\r' | grep -oE '\[replay\] (same to the end|DIFFERENT|ended early).*|\[ee\] halted: .*' | head -1 || true)
    [ -z "$linha" ] || break
    sleep 2
  done
  case "$linha" in
    *"same to the end"*) echo "IGUAL: $linha" ;;
    "") erro "sem resposta em 20 minutos. Veja: gotg.sh registro" ;;
    *) erro "DIFERENTE ou interrompido: $linha" ;;
  esac
}

# Dois aparelhos (ou emuladores) na mesma rede: um cria a sala, o outro a procura, e a partida começa sem tocar em nada (PS2_LAN_AUTO).
lan() {
  [ $# -ge 2 ] || erro "diga os dois aparelhos: gotg.sh lan <serial do host> <serial do cliente>   (seriais em: adb devices)"
  local host="$1" cliente="$2" entrar=join ip a; shift 2
  case "$host/$cliente" in
    emulator-*/emulator-*) ;;
    emulator-*/*) erro "com emulador e celular, o host tem de ser o celular (o emulador fica atrás do PC, e o celular não o alcança)" ;;
    */emulator-*)  # o emulador não procura fora da rede dele: recebe o IP do celular (o PC e o celular na mesma rede)
      APARELHO="$host"; aparelho
      ip=$(adb_ shell ip -4 -o addr show wlan0 | sed -nE 's/.* inet ([0-9.]+).*/\1/p' | head -1)
      [ -n "$ip" ] || erro "o celular está sem Wi-Fi"
      entrar="join:$ip" ;;
  esac
  local comuns=(); for a in "$@"; do case "$a" in PS2_*=*) comuns+=("$a") ;; esac; done
  APARELHO="$host"; aparelho; abrir PS2_LAN=host PS2_LAN_AUTO=1 "$@" > /dev/null
  APARELHO="$cliente"; aparelho; abrir "PS2_LAN=$entrar" PS2_LAN_AUTO=1 "${comuns[@]}" > /dev/null
  trap 'kill $(jobs -p) 2> /dev/null || true' EXIT
  for a in "$host" "$cliente"; do
    APARELHO="$a"
    adb_ logcat -v time -s GuardianGlobe:V | grep --line-buffered -E '\[lan\]|\[crash\]|halted' | sed -u "s/^/$([ "$a" = "$host" ] && echo host || echo cliente): /" &
  done
  wait
}

situacao() {
  local proximo= abi
  marca() { if [ "$1" = 1 ]; then echo "  [x] $2"; else echo "  [ ] $2"; [ -n "$proximo" ] || proximo="$3"; fi; }
  sim() { "$@" > /dev/null 2>&1 && echo 1 || echo 0; }
  echo "Jogo: $JOGO"
  marca "$(sim test -f "$TERCEIROS/wgpu-native-android/x86_64/lib/libwgpu_native.a" -a -f "$TERCEIROS/SDL2-src/CMakeLists.txt" -a -f "$ROOT/android/local.properties")" "PC preparado" preparar
  marca "$(sim test -f "$ROOT/build/apk/gotg-demo-x86_64.apk")" "programa de teste compilado para o emulador" demo
  marca "$(sim test -f "$ROOT/generated/$JOGO/units.hpp" -a -x "$ROOT/build/native-$JOGO/ps2run")" "jogo traduzido" "traduzir sua.iso"
  marca "$(sim test -f "$ROOT/games/$JOGO/$JOGO.ps2")" "jogado no PC" jogar-linux
  for abi in x86_64 arm64-v8a; do
    marca "$(sim test -f "$ROOT/build/apk/gotg-$JOGO-$abi.apk")" "APK do jogo para $abi" "$([ $abi = x86_64 ] && echo compilar || echo compilar celular)"
  done
  echo "  Próximo passo: gotg.sh ${proximo:-igualdade, e depois lan (docs/LAN-2-jogadores.md)}"
}

comando="${1:-ajuda}"; [ $# -eq 0 ] || shift
case "$comando" in
  preparar|situacao|igualdade|lan|emulador|traduzir|compilar|instalar|registro|controle|rodar|depurar|travou|sincronizar|desempenho|perfil|memoria|demo|ajuda) "$comando" "$@" ;;
  jogar-linux) jogar_linux "$@" ;;
  iso) enviar_iso "$@" ;;
  sem-limite) rodar PS2_NO_LIMIT=1 PS2_PERF=1 "$@" ;;
  -h|--help) ajuda ;;
  *) ajuda; erro "comando desconhecido: $comando" ;;
esac
