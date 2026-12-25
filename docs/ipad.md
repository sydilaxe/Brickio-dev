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

**Status:** works on a Brick Pro (MustardOS) with an iPad over USB-C on the bottom port (2026-12-22): record, sample and MIDI both ways at once, no dropouts. The Brick is still to be run.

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

## Testing it with only the iPad (no computer, no SSH)

`make ipad-sd` makes `build/BrickIO-iPad-USB.zip` (each release carries it): four launchers, each as a
MustardOS app and a NextUI tool, **iPad USB Record**, **Sample**, **MIDI** and **Off**. Each sets the
port up, runs a test for a while with the screen dark (`tools/ipad-test.c`), returns to the menu and
adds what happened to `ipad-test.log` in its own folder.

1. On the iPad, unzip it in Files, then put the SD card in the iPad's card reader.
   **Copy only the `iPad USB ...` folders**, into the card's existing `MUOS/application` (MustardOS)
   or `Tools/tg5040` (NextUI). Never move the zip's `MUOS` or `Tools` folder onto the card's own:
   Files would replace the card's folder.
2. Card back in the Brick. Plug the iPad into the Brick's bottom port, then launch **iPad USB MIDI**.
   On the iPad, a MIDI app (a MIDI monitor, AUM, GarageBand) shows a "Brick" port and gets C, E, G
   notes every 2 seconds for 30 s; play some notes back to "Brick" meanwhile. The screen stays dark
   until the test ends (up to 45 s waiting for the iPad, then the test): that is expected.
3. **iPad USB Record**: in a recording app (GarageBand, AUM, Voice Memos with the input chosen), record
   the "Brick" input: a 440 Hz tone with a click each second, for a minute. Listen for crackle.
4. **iPad USB Sample**: within the first seconds, play music on the iPad with the output set to
   "Brick" (Control Centre's output picker). The Brick records 30 s into `ipad-sample.wav` in the
   launcher's folder: listen to it from Files on the iPad.
5. **iPad USB Off**.
6. Card in the iPad: send the four `ipad-test.log` files (one per launcher folder) and say what you
   heard. If a log says the iPad never took the port, try the other USB-C port (Brick Pro) and launch
   again.

## Testing it over SSH (Brick, then Brick Pro)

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

## Inside the apps (brickio 0.7.5): the IPAD USB row

Hold MENU for the audio pop-up and press A on **MORE**: **IPAD USB** is one of its rows, shown when the app ships the two
modules. Left / right (or A) steps OFF → RECORD → RECORD 4 CH → RECORD 8 CH → SAMPLE → SAMPLE 4 CH → SAMPLE 8 CH:

- **RECORD**: the iPad records the app. A copy of the app's output goes to the iPad, while the app keeps
  playing to its own interface (or the speaker) as before. Record the "Brick" input in AUM or GarageBand.
- **RECORD 4 CH** and **RECORD 8 CH** (0.9.0; the apps that take every channel): the iPad records the app's outputs
  1-4 or 1-8, each on its own, as the app's routing page sends them, whatever the interface has. A stereo interface
  plays outputs 1-2, so a lane routed only to 3-4 is heard on the iPad and not there, unless it's kept in the mix.
- **SAMPLE**: the app samples the iPad. Play to the "Brick" output on the iPad, and that is the app's input
  in place of its interface's (a sampler records it, effects process it).
- **SAMPLE 4 CH** and **SAMPLE 8 CH** (0.9.0; the apps that take every channel): the iPad's channels are the app's
  inputs 1-4 or 1-8, each its own for the app's routing page. They replace the interface's channels of the same
  numbers; any past them stay. 24-bit for 4 channels, 16-bit for 8 (both at 48 kHz); at 88.2 and 96 kHz, 4 at most.
- MIDI both ways in either, on the "Brick" MIDI port, which the app lists among its MIDI ports.

**To test the channels** (not done yet): TrimFX on SAMPLE 4 CH, ROUTING on PER EFFECT. In AUM, one track to the
Brick's outputs 1-2 and another to 3-4: the first should be heard through TONE only, the second through MOD only, each
from its module's own output (on a stereo interface, both in the mix). Then SAMPLE 8 CH, with tracks on 5-6 and 7-8
too. For RECORD 4 CH: ROUTING on PER EFFECT, a signal into inputs 1-2 and 3-4; in AUM, the Brick's inputs 1-2 have
only TONE and 3-4 only MOD (Conduit: MIX + TRACKS, RECORD 8 CH, the tracks on 3-6). If AUM shows fewer outputs than the row says, unplug and re-plug the iPad and look again.

The row says `plug in the iPad` until the iPad takes the port, then `iPad connected`. The app's clock link
(Brick to Brick) is off while the iPad has the port, and back when the row is OFF; leaving the app turns it
OFF. The iPad runs on its own clock: between it and the app is the same drift-following ring as the input's,
so the app's audio never waits on the iPad (an iPad not recording just gets nothing).
