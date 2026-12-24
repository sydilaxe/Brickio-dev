#!/bin/sh
# Bring a brickio version into an app: its src/ copied into a folder of the app (lib/brickio by default),
# with BRICKIO_VERSION saying which, and the driver module for the Brick in its kmod/ (from 0.3.0). Run from the app's own repository, then build, test and commit.
#
#   tools/brickio-sync.sh v0.1.0             # a release (a tag)
#   tools/brickio-sync.sh main lib/brickio   # the latest, into lib/brickio
#
# In README.md, only the text between the "brickio popup-rows" marks is brought up to date (docs/popup-rows.md), if
# it has them. Nothing else in the app is touched: the app chooses which modules it compiles (see brickio's
# README, "Taking it into an app"). The copy is plain files, so `git diff` shows what changed.
set -eu
ref=${1:?usage: brickio-sync.sh <tag or branch> [folder]}
dir=${2:-lib/brickio}
url=${BRICKIO_URL:-https://github.com/sydilaxe/Brickio-dev}
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
git clone -q --depth 1 --branch "$ref" "$url" "$tmp/brickio"
mkdir -p "$dir"
# brickio's files replace their old copies; any other file in the folder is left as it is
cp "$tmp"/brickio/src/*.c "$tmp"/brickio/src/*.h "$dir"/
# the newer USB audio driver, built for the Brick's kernel (0.3.0 on): shipped beside the app for
# <APP>_DRIVER=bk (kdrv.c loads it), with the script that does the same by hand
if [ -d "$tmp/brickio/kmod/snd-usb-audio-bk/prebuilt" ]; then
	mkdir -p "$dir/kmod"
	cp "$tmp"/brickio/kmod/snd-usb-audio-bk/prebuilt/*.ko "$tmp"/brickio/kmod/snd-usb-audio-bk/bk-usb-audio.sh "$dir/kmod/"
fi
# the iPad's USB audio and MIDI gadget (0.7.5 on): shipped beside the app, the pop-up's IPAD USB row loads them
# (usbaudio, uaipad.h); without them the row isn't shown
if [ -d "$tmp/brickio/kmod/usb-gadget-bk/prebuilt" ]; then
	mkdir -p "$dir/kmod"
	cp "$tmp"/brickio/kmod/usb-gadget-bk/prebuilt/*.ko "$dir/kmod/"
fi
# what an app's build and its update test share (after 0.7.7): Mbed TLS for https.c, a stand-in for GitHub, the SDL stub
if [ -d "$tmp/brickio/tools/app" ]; then
	mkdir -p "$dir/tools"
	cp "$tmp"/brickio/tools/app/* "$dir/tools/"
fi
# the words for players about the pop-up's rows, the same in every app: into README.md, between the marks it has
rows="$tmp/brickio/docs/popup-rows.md"
b='<!-- brickio popup-rows:' e='<!-- end brickio popup-rows -->'
if [ -f "$rows" ] && [ -f README.md ] && [ "$(grep -cF -e "$b" -e "$e" README.md)" = 2 ]; then
	awk -v b="$b" -v e="$e" '
		NR == FNR { if (index($0, b)) on = 1; if (on) text = text $0 "\n"; if (index($0, e)) on = 0; next }
		index($0, b) { printf "%s", text; skip = 1 }
		!skip { print }
		index($0, e) { skip = 0 }' "$rows" README.md > "$tmp/README.md"
	cmp -s "$tmp/README.md" README.md || cat "$tmp/README.md" > README.md
fi
printf '%s %s\n' "$ref" "$(git -C "$tmp/brickio" rev-parse --short HEAD)" > "$dir/BRICKIO_VERSION"
echo "brickio $(cat "$dir/BRICKIO_VERSION") in $dir"
