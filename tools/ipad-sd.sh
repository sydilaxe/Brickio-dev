#!/bin/sh
# The iPad USB test launchers for the SD card's root, into build/ipad-sd: for each mode a MustardOS app
# (MUOS/application/iPad USB <Mode>) and a NextUI pak (Tools/tg5040/iPad USB <Mode>.pak), each with
# the modules, brick-usb-device.sh and ipad-test. Run by `make ipad-sd` from the repository's root.
set -eu
OUT=build/ipad-sd
K=kmod/usb-gadget-bk
mkdir -p "$OUT"
for m in record:Record:60 sample:Sample:30 midi:MIDI:30 off:Off:0; do
	mode=${m%%:*} rest=${m#*:}
	title=${rest%%:*} secs=${rest#*:}
	for d in "$OUT/MUOS/application/iPad USB $title:mux_launch.sh" "$OUT/Tools/tg5040/iPad USB $title.pak:launch.sh"; do
		dir=${d%:*} sh=${d##*:}
		mkdir -p "$dir"
		sed "s/@MODE@/$mode/; s/@SECS@/$secs/; s/@TITLE@/$title/" "$K/sd/launch.sh" > "$dir/$sh"
		cp build/aarch64/ipad-test "$K/brick-usb-device.sh" "$K"/prebuilt/*.ko "$K/sd/README.txt" "$dir/"
		chmod +x "$dir/$sh" "$dir/ipad-test" "$dir/brick-usb-device.sh"
	done
done
echo "$OUT"
