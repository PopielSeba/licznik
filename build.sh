#!/bin/bash
# Cross-build speedo dla TomTom (ARM OABI, gcc-3.3.4 / glibc-2.3.2).
# Uruchamiane w CI (Ubuntu 18.04, 32-bit libs). Arg1 = katalog roboczy.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${1:-$HERE/_build}"
mkdir -p "$WORK/out"

TC_URL="http://download.tomtom.com/open/gpl/toolchain_redhat_gcc-3.3.4_glibc-2.3.2-20060131a.tar.gz"
cd "$WORK"
if [ ! -d gcc-3.3.4_glibc-2.3.2 ]; then
  echo "== pobieram toolchain TomTom (~75 MB) =="
  wget -q "$TC_URL" -O toolchain.tar.gz
  tar xf toolchain.tar.gz
fi
CROSS="$PWD/gcc-3.3.4_glibc-2.3.2"
export PATH="$CROSS/bin:$PATH"

CC="$CROSS/bin/arm-linux-gcc"
[ -x "$CC" ] || CC="$(find "$CROSS" -name 'arm-linux-gcc' -type f 2>/dev/null | head -1)"
STRIP="$CROSS/bin/arm-linux-strip"
READELF="$CROSS/bin/arm-linux-readelf"

echo "== DIAG: host =="
uname -a || true
echo "== DIAG: zawartosc $CROSS/bin =="
ls -la "$CROSS/bin" 2>&1 | head -20 || true
echo "== DIAG: file(CC) = $CC =="
file "$CC" 2>&1 || true
echo "== DIAG: ldd(CC) =="
ldd "$CC" 2>&1 || true
echo "== DIAG: proba uruchomienia CC --version =="
"$CC" --version 2>&1 | head -3 || echo "  (CC nie uruchomil sie, rc=$?)"

echo "== kompilator: $CC =="
"$CC" -v 2>&1 | head -2 || true

SDK="$HERE/sdk"
LIBS=""
for l in libSDL_ttf-2.0.so.0 libSDL-1.2.so.0 libfreetype.so.6; do
  [ -f "$SDK/lib/$l" ] && LIBS="$LIBS $SDK/lib/$l"
done
echo "== linkowane biblioteki:$LIBS =="

echo "== kompilacja =="
"$CC" -std=gnu99 -O2 -march=armv5te -mtune=arm9tdmi -fno-omit-frame-pointer -D_GNU_SOURCE \
  -I"$SDK/include" -I"$SDK/include/SDL" \
  "$HERE/speedo.c" \
  $LIBS -lm \
  -Wl,--allow-shlib-undefined -Wl,--unresolved-symbols=ignore-in-shared-libs \
  -Wl,-rpath-link,"$SDK/lib" \
  -o "$WORK/out/speedo"

"$STRIP" "$WORK/out/speedo" 2>/dev/null || true
cp "$HERE/assets/speedo.ttf" "$WORK/out/speedo.ttf"
cp "$HERE/device/speedo.sh" "$WORK/out/speedo.sh"

echo "== WYNIK =="
ls -la "$WORK/out"
file "$WORK/out/speedo" || true
echo "== zaleznosci (NEEDED) =="
"$READELF" -d "$WORK/out/speedo" 2>/dev/null | grep -E 'NEEDED|SONAME' || true
