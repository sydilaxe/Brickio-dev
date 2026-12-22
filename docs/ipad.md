# A Brick on an iPad (USB audio and MIDI)

An iPad or iPhone is a USB **host**, so the Brick has to be the USB **device**. Of the Brick's two
USB-C ports only the **bottom** one can be a device (the same port as the clock link and a computer's
ADB / MTP); the top port is host only. The Brick Pro has the same SoC (A133) and kernel config, so
the same holds for it, on whichever of its ports TrimUI wired to the device controller: step 2 below
finds it.

```
  iPad (USB-C) ───── USB-C cable ───── Brick bottom port        Brick top port ── its own interface
  iPad (Lightning) ─ Lightning to USB 3 Camera Adapter ─ cable ─ Brick bottom port      (optional)
```

What it is: a class-compliant USB Audio Class 2 device plus a USB MIDI port, so iOS needs no
driver, and any app that takes a USB interface (GarageBand, AUM, Loopy Pro, Koala, ...) sees it.
`kmod/usb-gadget-bk` has the modules and `brick-usb-device.sh`, which sets the port up.

| Mode | Audio | MIDI |
|---|---|---|
| `record` (default) | Brick → iPad: the iPad records the Brick (an input on the iPad) | both ways |
| `sample` | iPad → Brick: the Brick samples the iPad (an output of the iPad) | both ways |
| `midi` | none | both ways |

Audio goes **one way at a time**: TrimUI's driver for the port has one isochronous endpoint, in one
direction ([why](../kmod/usb-gadget-bk/README.md#why-audio-goes-one-way-at-a-time)). MIDI runs on
the bulk endpoints, beside the audio, in every mode. 48 kHz by default, other rates and up to 8
channels (16-bit) as the 1024-byte packet allows.

On the Brick's side the audio is the ALSA card **`USBHost`** (its playback in `record`, its capture in
`sample`) and the MIDI the card **`Brick`**, which brickio's MIDI opens by itself like any USB MIDI port.

**Power:** the iPad powers the port. Over USB-C the Brick may charge from the iPad. Through Apple's
Lightning camera adapter, an iPad gives a device little power: use the USB 3 adapter with its charger
plugged in if iOS says the accessory needs too much power.

## Testing it (Brick, then Brick Pro)

No brickio app open (its clock link holds the bottom port). The BrickIO Probe's folder on the card has
`usb_f_uac2_bk.ko`, `usb_f_midi_bk.ko` and `brick-usb-device.sh`; SSH in as root over Wi-Fi and `cd`
there. Keep each step's output, and `dmesg | tail -30` after any that fails.

1. **The modules load.** `./brick-usb-device.sh up midi`, then `dmesg | tail`.
   Expect `up: MIDI both ways, on <controller>` and no `Unknown symbol` in dmesg.
   If it says the port is in use by a gadget other than `trimuilink`, send `status`.
2. **The port.** Plug the iPad into the **bottom** port (Brick Pro: try each port; the one where
   `status` turns to `state configured` is the device port). `./brick-usb-device.sh status`:
   expect `state configured, speed high-speed`.
3. **MIDI, iPad to Brick.** On the iPad, an app with MIDI out (GarageBand's keyboard with a USB
   MIDI destination, or AUM) sends to "Brick". On the Brick: `cat /dev/snd/midiC<n>D0 | od -An -tx1`
   (`<n>` is the `Brick` card in `status`): bytes appear as you play.
4. **MIDI, Brick to iPad.** `printf '\x90\x3c\x64' > /dev/snd/midiC<n>D0; sleep 1; printf '\x80\x3c\x00' > /dev/snd/midiC<n>D0`:
   a note on the iPad app listening to "Brick".
5. **Record mode.** `./brick-usb-device.sh up record`. Re-plug if the iPad doesn't notice the change.
   On the iPad, a recording app (GarageBand, AUM) shows "Brick" as an input, 2 channels. On the Brick:
   `speaker-test -D plughw:USBHost -c 2 -r 48000 -t sine -f 440` (or `aplay -D plughw:USBHost some.wav`; whichever the firmware has):
   the iPad records a clean tone. Listen for clicks over a minute.
6. **Record mode with MIDI at once.** While step 5's tone plays, repeat step 3: MIDI still arrives,
   the tone stays clean.
7. **Sample mode.** `./brick-usb-device.sh up sample`, re-plug. On the iPad, "Brick" is an output
   (Control Centre's AirPlay picker, or AUM's output). Play something on the iPad. On the Brick:
   `arecord -D plughw:USBHost -c 2 -r 48000 -f S16_LE -d 10 /tmp/ipad.wav`, copy it off and listen.
8. **Multichannel.** `./brick-usb-device.sh up record 48000 4 24`: AUM shows 4 inputs.
   `./brick-usb-device.sh up record 96000 2 24`: the iPad records at 96 kHz.
9. **A brickio app on it.** `./brick-usb-device.sh up record`, then open TrimFX (or any app): its
   clock link says the port is in use and stays off (expected); in SETUP, the output list has the
   `USBHost` device: pick it, and the iPad records the app. MIDI: the app lists "Brick" among its
   MIDI ports.
10. **Unplug and re-plug** the iPad mid-stream (steps 5 and 7): the Brick's side keeps running, the
    iPad finds it again.
11. `./brick-usb-device.sh down`, and an app's clock link works again.

Send the outputs, and for steps 5 to 8 whether the audio was clean. Then the same on the Brick Pro.

## Next, once the test passes

- A brickio call (and a row in the apps' audio pop-up) for the mode, so no SSH is needed: the
  script's steps in C, beside the clock link (`link.c`), with the modules loaded the way `kdrv.c`
  loads the newer audio driver.
- `usbaudio` lists `USBHost` by name ("IPAD / USB HOST"), on the direct path, with the ring
  following the iPad's clock when the app's own interface runs on another.
