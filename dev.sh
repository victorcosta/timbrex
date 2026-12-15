#!/bin/sh
# Ciclo de desenvolvimento do Timbrex.
#
#   sh dev.sh          compila o que mudou, fecha o app aberto e abre de novo
#   sh dev.sh test     compila e roda os testes
#   sh dev.sh clean    apaga o build e configura do zero
set -e
cd "$(dirname "$0")"

BUILD=build
APP="$BUILD/Timbrex_artefacts/Release/Standalone/Timbrex.app"

if [ "$1" = "clean" ]; then
    rm -rf "$BUILD"
fi

if [ ! -f "$BUILD/CMakeCache.txt" ]; then
    GEN=""
    command -v ninja >/dev/null 2>&1 && GEN="-G Ninja"
    ARCH=""
    [ "$(uname)" = "Darwin" ] && ARCH="-DCMAKE_OSX_ARCHITECTURES=$(uname -m)"
    echo "Configurando (a primeira vez baixa JUCE e NAM e demora alguns minutos)..."
    cmake -B "$BUILD" $GEN $ARCH \
        -DCMAKE_BUILD_TYPE=Release \
        -DTIMBREX_BUILD_TESTS=ON \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
fi

cmake --build "$BUILD" -j

if [ "$1" = "test" ]; then
    ctest --test-dir "$BUILD" --output-on-failure
    exit 0
fi

if [ "$(uname)" = "Darwin" ]; then
    pkill -x Timbrex 2>/dev/null || true
    sleep 0.3
    open "$APP"
else
    pkill -x Timbrex 2>/dev/null || true
    "$BUILD/Timbrex_artefacts/Release/Standalone/Timbrex" &
fi
