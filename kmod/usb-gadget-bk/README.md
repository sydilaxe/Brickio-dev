# usb-gadget-bk

Linux 5.15's USB Audio Class 2 and USB MIDI gadget functions, built as modules for the Brick's 4.9
kernel, so the Brick's (or Brick Pro's) **bottom port** can be a class-compliant audio and MIDI device
for an iPad, an iPhone or a computer. No driver on the other side. `brick-usb-device.sh` sets it up.

**Status: works on a Brick Pro (MustardOS, 2026-12-22), with an iPad over USB-C on the bottom port:** record (60 s, no underruns), sample (30 s, no overruns or clicks), MIDI both ways (notes heard in GarageBand; AUM's MIDI-CI SysEx received). The Brick (non-Pro) is still to be run. It compiles against the same Allwinner A133 tree and TrimUI
config as `snd-usb-audio-bk`, with no errors or warnings, and its version string matches the Brick's
kernel. Whether the iPad takes it can only be seen on the device: [docs/ipad.md](../../docs/ipad.md).

## Why modules

TrimUI's kernel has USB gadget support (configfs, FunctionFS, mass storage, MTP: the clock link uses
FunctionFS) but no audio or MIDI function (`CONFIG_USB_CONFIGFS_F_UAC1/UAC2/MIDI` are off; measured by
`tools/probe-gadget.sh`). The gadget core is built in and exports what a function needs, so a function
can come as a module: `insmod` registers it, and configfs then takes `functions/uac2.x` and
`functions/midi.x` as if it were built in.

## Why audio goes one way at a time

The bottom port's controller driver (`drivers/usb/sunxi_usb/udc`, built into the kernel) gives a gadget
a fixed set of endpoints: two bulk each way (ep1, ep2), **one isochronous endpoint** (`ep3-iso`) and
one interrupt endpoint (`ep4-int`). Its header says it: *"ep3_iso_name and ep4_int_name cannot be tx
or rx simultaneously."* USB audio needs an isochronous endpoint for each direction, so:

- **record**: the iPad records the Brick. The Brick is a USB audio input (isochronous IN,
  asynchronous: the host follows the data, no feedback endpoint needed).
- **sample**: the Brick samples the iPad. The Brick is a USB audio output (isochronous OUT,
  *adaptive*: the Brick follows the host's clock, since an asynchronous OUT stream needs a feedback
  endpoint, a second isochronous one, which isn't there).

**MIDI** uses two bulk endpoints, so it runs both ways beside either. Two way audio would need a
kernel whose controller driver offers a second isochronous endpoint (whether the controller itself
could, with a different FIFO table, is untested); that means a custom kernel, out of reach of a module.

One millisecond's audio must fit the endpoint's 1024 bytes: at 48 kHz, up to 8 channels at 16 bits,
6 at 24, 4 at 32 (half that at 96 kHz). The iPad gets the one rate the device offers (48 kHz by
default).

## What's in it

`src/` is 5.15.227's `drivers/usb/gadget/function` files (`f_uac2.c`, `u_audio.c`, `f_midi.c` and
their headers). The first commit has them as they are; the port is the commit after, every change
marked `bk:`.

- **`u_audio.c`**: 4.9's ALSA core has no managed buffers (5.5): the buffer is allocated in
  `hw_params` and freed in `hw_free`, with 4.9's preallocation and `ioctl` set, as 4.9's own u_audio
  did.
- **`f_uac2.c`**: the card on the Brick's side is `USBHost` ("USB host"), as it stands for the host at
  the other end; 5.15 calls it `UAC2_Gadget`.
- **`f_midi.c`, `f_uac2.c`**: the rawmidi ops and configfs item types are not `const`, as 4.9 takes
  them.
- **`compat/compat.h`**: `struct_size` (5.0).
- 5.15's audio class headers come from `../snd-usb-audio-bk/include` (4.9's `audio-v2.h` lacks the
  feature unit's size).

Why 5.15's functions and not 4.9's own: 4.9's `f_uac2` always has both directions (two isochronous
endpoints, which this port can't bind), no adaptive OUT, no channel mask of 0. 5.15's has all three.

### Checked

- Version string `4.9.191 SMP preempt mod_unload aarch64`, as `snd-usb-audio-bk`'s and MustardOS's own
  modules.
- Every symbol the two modules call is exported by the A133 tree (the gadget core is built in:
  `CONFIG_USB_LIBCOMPOSITE=y`, `CONFIG_USB_CONFIGFS=y`; ALSA's raw MIDI too: `CONFIG_SND_RAWMIDI=y`).
- `brick-usb-device.sh` against a stand-in for configfs: what it writes for each mode.

### Not checked (only a Brick can say)

- That TrimUI's own kernel exports the same (checked against Allwinner's tree, not TrimUI's
  `kernel.bin`): `insmod` says so at once if not.
- That the iPad enumerates it, streams, and takes MIDI. That the Brick Pro's device port is the same
  one (same SoC and kernel config; the board may route it to the other connector).

## Building

```
../snd-usb-audio-bk/setup-kernel.sh        # the tree, once (about 1 GB)
make KDIR=../snd-usb-audio-bk/kernel/out
cp *.ko prebuilt/ && aarch64-linux-gnu-strip --strip-debug prebuilt/*.ko
```

## Using it

Copy `prebuilt/*.ko` and `brick-usb-device.sh` into one folder on the Brick (the BrickIO Probe's folder
has them), quit any brickio app (its clock link holds the bottom port), then over SSH as root:

```
./brick-usb-device.sh up record      # the iPad records the Brick, MIDI both ways
./brick-usb-device.sh up sample      # the Brick samples the iPad, MIDI both ways
./brick-usb-device.sh up midi        # MIDI only
./brick-usb-device.sh status
./brick-usb-device.sh down
```

`up` takes a rate, channels and bits after the mode (`up record 48000 2 24`, the defaults). On the
Brick's side the audio is the ALSA card `USBHost` and the MIDI the card `Brick`: brickio's MIDI opens
it by itself, and the audio should show as a device in SETUP's list (not yet seen on a Brick).
