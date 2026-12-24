#!/bin/sh
# The Brick's (or Brick Pro's) bottom port as a USB audio and MIDI device, for an iPad, an iPhone or a
# computer: class compliant (USB Audio Class 2 and USB MIDI), so no driver on the other side. Run as
# root over SSH, with usb_f_uac2_bk.ko and usb_f_midi_bk.ko in the same folder as this script.
#
#   brick-usb-device.sh up [record|sample|midi] [rate] [channels] [bits]
#       record   the iPad records the Brick: the Brick is a USB audio input on the iPad, MIDI both ways
#                (the default)
#       sample   the Brick samples the iPad: the Brick is a USB audio output of the iPad, MIDI both ways
#       midi     MIDI only, both ways
#       rate     48000 (the default), or 44100, 96000 ... the iPad runs at the device's one rate
#       channels 2 (the default), up to 8 (16-bit), 6 (24-bit) or 4 (32-bit): one millisecond's audio
#                must fit the port's 1024-byte isochronous packet
#       bits     16, 24 (the default) or 32
#   brick-usb-device.sh down         the port let go (an app's clock link can have it again)
#   brick-usb-device.sh status       what is set up, the port's state, the cards on the Brick's side
#
# Audio goes one way at a time: TrimUI's driver for the port has a single isochronous endpoint, one
# direction (kmod/usb-gadget-bk/README.md). MIDI goes on the port's bulk endpoints, so it runs beside
# the audio either way.
#
# On the Brick, the audio is the ALSA card "USBHost" (its playback in record, its capture in sample) and
# the MIDI the card "Brick" (a raw MIDI port, which brickio's MIDI finds by itself, as any other).
#
# Environment: BRICK_USB_FORCE=1 takes the port even when another gadget (TrimUI's own, an app's clock
# link) has it; BRICK_USB_VOLUME=1 gives the iPad a volume and mute control for the stream.

set -u

CFG=/sys/kernel/config/usb_gadget
G=$CFG/brickiodev
HERE=$(cd "$(dirname "$0")" && pwd)

die() { echo "brick-usb-device: $*" >&2; exit 1; }
put() { printf '%s\n' "$2" > "$1" 2>/dev/null || die "couldn't write $2 to $1"; }

udc_name() { ls /sys/class/udc 2>/dev/null | head -n 1; }

# the model, from the firmware's own board name (MustardOS, NextUI), else the device tree
model() {
	b=$(cat /opt/muos/device/config/board/name 2>/dev/null || echo "${DEVICE:-}")
	[ -n "$b" ] || b=$(tr -d '\0' 2>/dev/null < /proc/device-tree/model)
	case "$b" in
	*smartpro*|*smpro*|*"Smart Pro"*) echo "Smart Pro" ;;
	*pro*|*Pro*) echo "Brick Pro" ;;
	*) echo "Brick" ;;
	esac
}

# a function's module, loaded once (insmod says "File exists" the second time: fine)
load() {
	ko=$HERE/$1
	[ -d "/sys/module/${1%.ko}" ] && return 0
	[ -f "$ko" ] || die "no $2 next to this script"
	out=$(insmod "$ko" 2>&1) || case "$out" in *"File exists"*) ;; *) die "insmod $1: $out (dmesg | tail)" ;; esac
}

# other gadgets holding the port: their names
holders() {
	for d in "$CFG"/*; do
		[ -d "$d" ] && [ "$d" != "$G" ] || continue
		[ -n "$(cat "$d/UDC" 2>/dev/null)" ] && basename "$d"
	done
}

down() {
	[ -d "$G" ] || { echo "not set up"; return 0; }
	echo "" > "$G/UDC" 2>/dev/null
	for l in "$G"/configs/c.1/*.x; do [ -L "$l" ] && rm -f "$l"; done
	rmdir "$G/configs/c.1/strings/0x409" "$G/configs/c.1" 2>/dev/null
	for f in "$G"/functions/*.x; do [ -d "$f" ] && rmdir "$f"; done
	rmdir "$G/strings/0x409" "$G" 2>/dev/null
	[ -d "$G" ] && die "couldn't remove $G"
	echo "the port let go"
}

up() {
	mode=${1:-record} rate=${2:-48000} ch=${3:-2} bits=${4:-24}
	case "$mode" in record|sample|midi) ;; *) die "record, sample or midi, not $mode" ;; esac
	case "$bits" in 16|24|32) ;; *) die "bits: 16, 24 or 32" ;; esac
	[ "$ch" -ge 1 ] 2>/dev/null && [ "$ch" -le 8 ] || die "channels: 1 to 8"
	[ "$rate" -ge 8000 ] 2>/dev/null && [ "$rate" -le 192000 ] || die "rate: 8000 to 192000"
	ssize=$((bits / 8))
	# one millisecond's frames (and one more, for 44.1 kHz's odd ones) must fit 1024 bytes
	need=$(( (rate / 1000 + 1) * ch * ssize ))
	[ "$mode" = midi ] || [ "$need" -le 1024 ] || die "$ch channels of $bits bits at $rate Hz need $need bytes a millisecond: the port takes 1024"
	[ -d "$CFG" ] || die "no USB gadget configfs here"
	udc=$(udc_name)
	[ -n "$udc" ] || die "no USB device controller (the bottom port)"

	h=$(holders)
	if [ -n "$h" ]; then
		[ "${BRICK_USB_FORCE:-0}" = 1 ] || die "the port is in use by: $h (an app's clock link is trimuilink: quit the app, or BRICK_USB_FORCE=1)"
		for d in $h; do echo "" > "$CFG/$d/UDC" 2>/dev/null && echo "let go of $d"; done
	fi
	down >/dev/null

	load usb_f_midi_bk.ko
	[ "$mode" = midi ] || load usb_f_uac2_bk.ko

	m=$(model)
	mkdir "$G" || die "couldn't make $G"
	put "$G/idVendor" 0x1d6b    # the Linux Foundation's, as the clock link
	put "$G/idProduct" 0x0105   # (the clock link is 0x0104)
	# a mode of its own, so a host that remembers the device by its identity sees the change
	case "$mode" in record) bcd=0x0101 ;; sample) bcd=0x0102 ;; midi) bcd=0x0103 ;; esac
	[ "$mode" != midi ] && [ "$ch" -gt 2 ] && bcd=0x01${ch}${bcd#0x010}
	put "$G/bcdDevice" $bcd
	put "$G/bcdUSB" 0x0200
	if [ "$mode" != midi ]; then
		# a composite device's class: the audio function comes in an interface association (IAD)
		put "$G/bDeviceClass" 0xEF
		put "$G/bDeviceSubClass" 0x02
		put "$G/bDeviceProtocol" 0x01
	fi
	mkdir "$G/strings/0x409"
	put "$G/strings/0x409/manufacturer" "TrimUI"
	put "$G/strings/0x409/product" "$m"
	# the same every time (the host knows it again): the Wi-Fi chip's address
	sn=$(tr -d ':\n' 2>/dev/null < /sys/class/net/wlan0/address)
	put "$G/strings/0x409/serialnumber" "${sn:-brickio}"
	mkdir "$G/configs/c.1" "$G/configs/c.1/strings/0x409"
	put "$G/configs/c.1/strings/0x409/configuration" "brickio $mode"
	# the Brick runs on its battery: it asks the host for little (an iPad gives a device 100 mA or less
	# through Apple's camera adapter; this is what a device may draw before it asks)
	put "$G/configs/c.1/MaxPower" 100
	put "$G/configs/c.1/bmAttributes" 0xC0  # self powered

	if [ "$mode" != midi ]; then
		F=$G/functions/uac2.x
		mkdir "$F" || die "couldn't make the audio function (is usb_f_uac2_bk loaded? dmesg | tail)"
		mask=$(( (1 << ch) - 1 ))
		vol=${BRICK_USB_VOLUME:-0}
		if [ "$mode" = record ]; then
			# to the host (its input): asynchronous, no feedback needed
			put "$F/p_chmask" $mask; put "$F/p_srate" "$rate"; put "$F/p_ssize" $ssize
			put "$F/c_chmask" 0
		else
			# from the host (its output): adaptive, the Brick follows the host's clock, as no
			# second isochronous endpoint is left for the feedback an asynchronous one needs
			put "$F/c_chmask" $mask; put "$F/c_srate" "$rate"; put "$F/c_ssize" $ssize
			put "$F/c_sync" adaptive
			put "$F/p_chmask" 0
		fi
		for d in p c; do
			put "$F/${d}_mute_present" "$vol"; put "$F/${d}_volume_present" "$vol"
		done
		ln -s "$F" "$G/configs/c.1/uac2.x"
	fi
	F=$G/functions/midi.x
	mkdir "$F" || die "couldn't make the MIDI function (is usb_f_midi_bk loaded? dmesg | tail)"
	put "$F/id" "Brick"
	put "$F/in_ports" 1
	put "$F/out_ports" 1
	put "$F/buflen" 512
	ln -s "$F" "$G/configs/c.1/midi.x"

	echo "$udc" > "$G/UDC" 2>/dev/null || { err=$(dmesg | tail -n 5); down >/dev/null; die "the port refused it: $err"; }
	case "$mode" in
	record) echo "up: the iPad records the $m ($ch ch, $bits bit, $rate Hz), MIDI both ways, on $udc" ;;
	sample) echo "up: the $m samples the iPad ($ch ch, $bits bit, $rate Hz), MIDI both ways, on $udc" ;;
	midi)   echo "up: MIDI both ways, on $udc" ;;
	esac
	echo "plug the bottom port into the iPad; 'status' says configured once the iPad has it"
}

status() {
	udc=$(udc_name)
	echo "== the port: ${udc:-no device controller}"
	[ -n "$udc" ] && echo "state $(cat /sys/class/udc/$udc/state 2>/dev/null), speed $(cat /sys/class/udc/$udc/current_speed 2>/dev/null)"
	echo "== gadgets"
	for d in "$CFG"/*; do [ -d "$d" ] && echo "$(basename "$d"): UDC '$(cat "$d/UDC" 2>/dev/null)'"; done
	if [ -d "$G" ]; then
		echo "== brickiodev: $(cat "$G/configs/c.1/strings/0x409/configuration" 2>/dev/null)"
		for f in "$G"/functions/*.x; do
			[ -d "$f" ] || continue
			echo "$(basename "$f"):"
			for a in p_chmask p_srate p_ssize c_chmask c_srate c_ssize c_sync id in_ports out_ports; do
				[ -f "$f/$a" ] && echo "  $a $(cat "$f/$a")"
			done
		done
	fi
	echo "== modules"
	lsmod 2>/dev/null | grep -E "usb_f_(uac2|midi)_bk" || echo "(none loaded)"
	echo "== cards on the Brick's side"
	cat /proc/asound/cards
	ls /dev/snd/ 2>/dev/null | tr '\n' ' '; echo
}

case "${1:-}" in
up) shift; up "$@" ;;
down) down ;;
status) status ;;
*) sed -n '2,25p' "$0"; exit 1 ;;
esac
