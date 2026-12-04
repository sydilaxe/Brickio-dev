#!/bin/sh
# Sets up the tree snd-usb-audio-bk builds against: Allwinner's Linux 4.9.191
# for the A133, as Creality published it in their Sonic Pad SDK (the archive
# plastron keeps, pinned by its sha256), with TrimUI's own config, the one
# built into the Brick's and the Brick Pro's kernels (config/, identical in
# both), prepared for building modules.
#
#   ./setup-kernel.sh [folder]      (default: ./kernel)
#   make KDIR=<folder>/out
#
# Needs an aarch64 cross compiler (aarch64-linux-gnu-gcc), make, bc, flex,
# bison. About 1 GB.
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
DIR=${1:-$HERE/kernel}
BASE=linux-4.9.191-a133
SHA256=93710f3a1f1a54678641fe15b7898fd64bc151b63377ac698c5eced8806fa743
URL=https://github.com/ericreinsmidt/plastron/releases/download/brick-linux-4.9.191-base/$BASE.tar.xz

mkdir -p "$DIR"
cd "$DIR"
[ -f "$BASE.tar.xz" ] || curl -fsSL --retry 3 -o "$BASE.tar.xz" "$URL"
echo "$SHA256  $BASE.tar.xz" | sha256sum -c -
rm -rf linux out
mkdir -p linux out
tar -C linux --strip-components=1 -xJf "$BASE.tar.xz"

# dtc, built on the way, declares yylloc twice, which GCC 10 and later refuse
# to link; extern, as mainline Linux has had it since 2020
sed -i 's/^YYLTYPE yylloc;$/extern YYLTYPE yylloc;/' \
	linux/scripts/dtc/dtc-lexer.l linux/scripts/dtc/dtc-lexer.lex.c_shipped

cp "$HERE/config/trimui-brick-4.9.191.config" out/.config
k() { make -s -C linux O="$DIR/out" ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- "$@"; }
# what the config names and Creality's tree hasn't (TrimUI's own screen,
# power and board drivers) drops out here; nothing of USB or sound does
k olddefconfig
k -j"$(nproc)" modules_prepare
echo "ready: make KDIR=$DIR/out"
