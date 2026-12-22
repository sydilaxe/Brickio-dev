#!/bin/sh
# HELP: The Brick on an iPad over USB (@TITLE@): see README.txt in this folder
# ICON: app
# One of the "iPad USB" launchers (MustardOS app or NextUI pak): sets the bottom port up as a USB
# audio and MIDI device for an iPad with brick-usb-device.sh, then tests it with ipad-test for a
# while (the screen stays dark meanwhile) and returns to the menu. The port stays set up afterwards,
# for an app, until "iPad USB Off". Everything is logged in ipad-test.log in this folder.
MODE=@MODE@
SECS=@SECS@

echo app >/tmp/act_go 2>/dev/null
cd "$(dirname "$0")" || exit 1
chmod +x ./ipad-test ./brick-usb-device.sh 2>/dev/null
# each step on the card before the next (sync), so a freeze still leaves the log of what froze
{
	echo "==== $(date) iPad USB $MODE, from $(pwd)"
	echo "== dmesg before"
	dmesg 2>/dev/null | tail -n 5
	sync
	if [ "$MODE" = off ]; then
		./brick-usb-device.sh down
	else
		echo "setting the port up (loading the modules)..."
		sync
		if BRICK_USB_FORCE=1 ./brick-usb-device.sh up "$MODE"; then
			sync
			./ipad-test "$MODE" "$SECS" "$(pwd)"
		fi
	fi
	sync
	./brick-usb-device.sh status
	echo "== dmesg"
	dmesg 2>/dev/null | tail -n 40
	echo
} >>ipad-test.log 2>&1
sync
