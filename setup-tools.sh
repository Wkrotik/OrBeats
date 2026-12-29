#!/usr/bin/env bash
# Downloads what the builds need into .tools (about 600 MB, not part of the repository). Nothing is installed on the system.
# Needs: curl, tar, zstd, clang 19 or newer, lld, llvm, make and Python 3.
set -euo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
TOOLS="$ROOT/.tools"
CACHE="$TOOLS/downloads"
SDK="$TOOLS/openorbis/OpenOrbis/PS4Toolchain"
HOOKS="$TOOLS/goldhen-sdk"
for tool in curl sha256sum tar zstd clang clang++ ld.lld llvm-ar llvm-strip make python3; do
    command -v "$tool" >/dev/null || { echo "Please install $tool first." >&2; exit 1; }
done
mkdir -p "$CACHE" "$TOOLS/openorbis" "$HOOKS" "$TOOLS/openssl-1.1"
fetch() {  # <url> <file name> <SHA-256>
    if [[ ! -f "$CACHE/$2" ]]; then
        curl --fail --location --retry 2 --output "$CACHE/$2.part" "$1"
        mv -- "$CACHE/$2.part" "$CACHE/$2"
    fi
    printf '%s  %s\n' "$3" "$CACHE/$2" | sha256sum --check
}
GOLDHEN=bcea3c7ef01dac6d7f9f49ebf9e90fe66d86f5f7
fetch https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/v0.5.4/toolchain-llvm-18.tar.gz toolchain-llvm-18.tar.gz \
    3c7cd5bb593ca74fa1c13fd59f3938dc0fc07985167f7275063019e63abe4526
fetch "https://codeload.github.com/GoldHEN/GoldHEN_Plugins_SDK/tar.gz/$GOLDHEN" goldhen-sdk.tar.gz \
    6257675780de53c5bface9821db92675cf0d908301efd3af8134603fda6dd957
fetch https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2 mbedtls-3.6.8.tar.bz2 \
    bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
# The toolkit's package tool still needs OpenSSL 1.1, which current systems no longer have. It only builds packages with it.
fetch https://archive.archlinux.org/packages/o/openssl-1.1/openssl-1.1-1.1.1.w-2-x86_64.pkg.tar.zst openssl-1.1.pkg.tar.zst \
    5fb600b48d28780d27d2f1a99626c6cf1bdf325167967b9ee1f81f9a172d6b63

tar -xzf "$CACHE/toolchain-llvm-18.tar.gz" -C "$TOOLS/openorbis"
tar -xzf "$CACHE/goldhen-sdk.tar.gz" -C "$HOOKS" --strip-components=1
tar -xjf "$CACHE/mbedtls-3.6.8.tar.bz2" -C "$TOOLS"
tar --zstd -xf "$CACHE/openssl-1.1.pkg.tar.zst" -C "$TOOLS/openssl-1.1" --strip-components=2 usr/lib/libssl.so.1.1 usr/lib/libcrypto.so.1.1

export OO_PS4_TOOLCHAIN="$SDK"
make -C "$HOOKS" clean
mkdir -p "$HOOKS/build"
# The GoldHEN makefile can compile its start file before the folder for it exists.
clang -target x86_64-pc-linux-gnu -ffreestanding -nostdlib -fno-builtin -fPIC -isysroot "$SDK" -isystem "$SDK/include" -c "$HOOKS/crt/crtprx.c" -o "$HOOKS/build/crtprx.o"
make -C "$HOOKS" libGoldHEN_Hook.a
mkdir -p "$SDK/include/GoldHEN"
cp "$HOOKS"/include/* "$SDK/include/GoldHEN/"
cp "$HOOKS/build/crtprx.o" "$HOOKS/libGoldHEN_Hook.a" "$SDK/lib/"
printf '\nReady. "make -C app pkg" builds the plugin and the app.\n'
