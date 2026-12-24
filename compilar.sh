#!/bin/sh
# ARM64: P=aarch64-w64-mingw32- SAIDA=Caramelo-ARM64.exe ./compilar.sh  (com llvm-mingw no PATH)
# Linux/WSL: apt install g++-mingw-w64-x86-64     MSYS2: use o g++ do ambiente MINGW64
set -e
cd "$(dirname "$0")"
P=${P-x86_64-w64-mingw32-}; SAIDA=${SAIDA-Caramelo-x64.exe}
${P}windres -Isrc -i src/app.rc -o app.o
CXX=${P}g++-posix; command -v $CXX >/dev/null || CXX=${P}g++
$CXX -std=c++17 -O2 -s -municode -mwindows -DNTDDI_VERSION=0x0A000007 -D_WIN32_WINNT=0x0A00 -Wall -Wno-unknown-pragmas -Wno-unused \
  src/main.cpp src/motor.cpp src/gpu.cpp src/captura.cpp src/fsr_const.cpp app.o -o "$SAIDA" \
  -static -ld3d11 -ldxgi -ld3dcompiler_47 -ldwmapi -lcomctl32 -lgdi32 -lole32 -luuid -ldxguid -lshell32
rm -f app.o
echo "Pronto: $SAIDA"
