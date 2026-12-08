#!/usr/bin/env bash
set -euo pipefail

NDK="$HOME/Android/Sdk/ndk/29.0.14206865"
TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
SYSROOT="$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot"
DIR="$(cd "$(dirname "$0")" && pwd)"
JNI="$DIR/jni"
OUT="$DIR/out"
MODULE="$DIR/module"

mkdir -p "$OUT"/{arm64,arm32}

echo "--- Building arm64-v8a (64-bit) ---"
"$TC/aarch64-linux-android31-clang" \
    -Wall -Wextra -Werror=return-type -O2 -fPIC \
    -DANDROID -D__ANDROID__ \
    -I"$JNI" -I"$JNI/include" \
    -fvisibility=hidden \
    -o "$OUT/arm64/libretune432.so" \
    "$JNI/retune432_effect.c" \
    "$JNI/pitch_shifter.c" \
    --sysroot="$SYSROOT" \
    -shared -llog -lm -ldl -Wl,--no-undefined -static-libstdc++

echo "--- Building armeabi-v7a (32-bit) ---"
"$TC/armv7a-linux-androideabi31-clang" \
    -Wall -Wextra -Werror=return-type -O2 -fPIC \
    -DANDROID -D__ANDROID__ \
    -I"$JNI" -I"$JNI/include" \
    -fvisibility=hidden \
    -mfloat-abi=softfp -mfpu=neon \
    -o "$OUT/arm32/libretune432.so" \
    "$JNI/retune432_effect.c" \
    "$JNI/pitch_shifter.c" \
    --sysroot="$SYSROOT" \
    -shared -llog -lm -ldl -Wl,--no-undefined -static-libstdc++

echo "--- Checking symbols ---"
"$TC/llvm-nm" -D "$OUT/arm64/libretune432.so" | grep -i AELI
"$TC/llvm-nm" -D "$OUT/arm32/libretune432.so" | grep -i AELI

echo "--- Installing to module ---"
cp "$OUT/arm64/libretune432.so" "$MODULE/system/vendor/lib64/soundfx/"
cp "$OUT/arm32/libretune432.so" "$MODULE/system/vendor/lib/soundfx/"

echo "--- Sizes ---"
ls -lh "$OUT"/arm64/libretune432.so "$OUT"/arm32/libretune432.so

echo "DONE"
