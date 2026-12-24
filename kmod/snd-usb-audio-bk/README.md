# snd-usb-audio-bk

Linux 5.15's USB audio driver for the Brick's 4.9 kernel, as a module that loads beside the driver built
into it. A USB interface moves over to it with one command and back with another; nothing on the
Brick is replaced, and a restart puts everything back as it was.

**Status: built, not yet run on a Brick.** It compiles against the Brick's own kernel source with
TrimUI's own config, with no errors or warnings, and the checks below pass. Whether it plays and
records properly can only be seen on the device: [Testing it on a Brick](#testing-it-on-a-brick).

## Why

The Brick and the Brick Pro run TrimUI's Linux 4.9.191 (2019's driver), built in, so it can't be
unloaded. TrimUI's latest firmware (1.1.1, July 2026) is the same kernel. What 5.15's driver adds:

| | What | Who it helps |
|---|---|---|
| **Low-latency playback** (5.15) | What the app has just written goes straight out in the next USB packets, rather than through a queue filled a few ms ahead | Playback through brickio's direct path (`snd_pcm_writei`): TrimFX's duplex, synths. Not through PipeWire (mmap) |
| **Implicit feedback, reworked** (5.11, 5.12) | Interfaces that take their playback clock from their input stream: no clicks, drift or failed full duplex | Those interfaces only (`/proc/asound/cardN/stream0` says which kind an endpoint is) |
| **Quirks** | Two years of fixes for particular interfaces | Those interfaces |

Not the Brick to Brick link: brickio's own channel doesn't go through this driver.

## What's in it

`src/` is 5.15.227's `sound/usb` (the driver and its MIDI library), `include/` the USB audio class
headers it needs (4.9 has no UAC3). The first commit has them as they are; the port is the commit
after, every change marked `bk:`.

- **`compat/compat.h`**, included ahead of every file: what 5.15 calls and 4.9 hasn't (timers,
  `fallthrough`, proc files, endpoint checks, the 2-argument `usb_maxpacket`, `snd_rawmidi_proceed`),
  each as the later kernel has it, or the 4.9 call that does the same. And the module exports
  nothing: the built-in driver already exports `snd_usbmidi_*` and the rest, and a module exporting
  them again wouldn't load.
- **`pcm.c`**, where 4.9's ALSA core differs:
  - the buffer: 5.5's core allocates it (managed buffers); here `hw_params` does, with vmalloc as
    5.15 does by default, and `hw_free` frees it. `ioctl` and `page` are set, as 4.9 needs.
  - stopping: 5.6's core waits for a stopped stream's USB transfers (`sync_stop`) before
    `hw_params`, `hw_free` and `prepare`; here those three wait themselves, as 5.4's driver did.
  - the low-latency mode is told of each write by the `ack` callback. 4.9 calls it from `write()`
    only, with the stream locked, as 5.15 does; mmap streams (PipeWire) stay on the usual path.
    From `ack`, 5.15 reports a period with `snd_pcm_period_elapsed_under_stream_lock` (5.14), which
    4.9 hasn't: here it's reported right after, from an `irq_work`.
- **`card.c`**: the driver is `snd-usb-audio-bk` on the USB bus, beside `snd-usb-audio`. Its cards
  still say `USB-Audio` in `/proc/asound/cards`, and `stream0` reads as before, so brickio finds them
  unchanged.
- **`endpoint.c`**: 4.9 keeps a stream's state in `runtime->status`.
  A stop whose URBs the host controller hasn't given back within the second (the Brick's EHCI, a
  full-speed interface behind a hub's translator) kills them before going on: one that came back
  after the stream had started again faulted the kernel (brickio 0.7.2).
- **`pcm.c`**, the stream's rules: 4.9's ALSA core takes up to three variables a rule depends on
  (5.12 made it four). A high-speed interface's streams have a fourth (the period time, packets
  under a millisecond), and 4.9 refused the rule, so every open failed with `Invalid argument` and
  no message (the MCHStreamer, the MixPre-6 II in its USB 2 mode; full-speed interfaces were fine).
  The period time is a rule of its own now (brickio 0.7.2).

### Checked

- Its version string is `4.9.191 SMP preempt mod_unload aarch64`, the same as MustardOS's own
  module for the Brick (`tui_emmc.ko`), so the kernel takes it (no module signing, no symbol
  versions in TrimUI's config).
- Every one of the 159 kernel functions it calls is in the export table of both the Brick's and the
  Brick Pro's kernel (`kernel.bin` from MustardOS).
- It exports nothing.

### Not checked (only a Brick can say)

- That TrimUI didn't change, in their own copy of the kernel, the layout of a structure the module
  uses (USB, ALSA). The tree is Allwinner's for the A133, which TrimUI's is built from, with the same
  config; TrimUI's source isn't published to compare.
- That it plays, records, takes MIDI and comes and goes with the interface without a fault.

## Testing it on a Brick

Copy `prebuilt/snd-usb-audio-bk.ko` and `bk-usb-audio.sh` to the Brick (into one folder), connect
over SSH, as root. Run each step and keep its output; `dmesg | tail -30` after any that fails.

1. `./bk-usb-audio.sh load` then `dmesg | tail` (expect no errors), `./bk-usb-audio.sh status`
   (both drivers listed).
2. With the interface plugged in: `./bk-usb-audio.sh take`, then `status` (the interface under
   `snd-usb-audio-bk`), `cat /proc/asound/cards` (it's back, `USB-Audio`), `cat
   /proc/asound/cardN/stream0`.
3. Playback, then capture: `speaker-test -D plughw:N -c 2 -t sine -l 1`, `arecord -D plughw:N -f
   S16_LE -r 48000 -c 2 -d 5 /tmp/t.wav`, `aplay -D plughw:N /tmp/t.wav`.
4. TrimFX (or any brickio app) on the interface: its log (`ua_status`, the performance log), and
   `ua_latency_test` at 64 frames. Then the same with `./bk-usb-audio.sh give` (the built-in driver),
   to compare. `load lowlatency=0` (after `unload`) gives 5.15 without the low-latency mode. From brickio
   0.6.1 the log says whether the mode is on for the playback, or why not (`AUDIO driver: card N on
   snd-usb-audio-bk, low-latency playback ON` / `OFF: ...`); by hand: `access:` in
   `/proc/asound/cardN/pcm0p/sub0/hw_params` while it plays (`RW_INTERLEAVED` qualifies, `MMAP_INTERLEAVED`
   doesn't).
5. MIDI, if the interface has it: `amidi -l`, and a brickio app taking clock.
6. Unplug the interface while it plays, plug it back, `take` again.
7. `./bk-usb-audio.sh unload` (everything back to the built-in driver, module out).

If the Brick freezes or restarts, nothing stays changed: the module is only in memory.

## Building

```sh
./setup-kernel.sh            # the Brick's kernel source, TrimUI's config, prepared: ./kernel
make KDIR=kernel/out         # snd-usb-audio-bk.ko
```

Needs an aarch64 cross compiler (`aarch64-linux-gnu-gcc`), make, bc, flex and bison. The source is
Allwinner's Linux 4.9.191 for the A133 from Creality's Sonic Pad SDK, as
[plastron](https://github.com/ericreinsmidt/plastron) keeps it (pinned by sha256);
`config/trimui-brick-4.9.191.config` is the config built into TrimUI's kernels (the Brick's and the
Brick Pro's are the same). `prebuilt/` is this build, debug information stripped:
`sha256 5c8f4d173559b3b4e8134c74f403e41728548f91babd800a2c1597d6471899c0`.

## brickio's additions

- `midi_in_urbs` (1 to 7, default 7, writable at run time): the MIDI input transfers kept queued while a
  port is open. brickio loads the module with 1 (see the changelog: 7 stalled a bluebox's audio).
- `trace` (0/1, default 0, writable at run time): a record of every audio and MIDI transfer the driver sends
  and gets back (`src/bktrace.c`), read from debugfs `snd_usb_audio_bk_trace`. The Brick's kernel has no
  usbmon (`CONFIG_USB_MON` off), so the Probe reads this around each audio gap instead.
- `lowlatency` is writable at run time (taken when a stream is next set up), so the Probe can test
  without low-latency playback without reloading the module.
- A stop whose URB the host controller never gives back (the Brick's EHCI, the feedback endpoint of a
  full-speed interface behind a hub) no longer waits forever: after a second the URB is left to the
  controller, the endpoint refuses to start until it's set up again, and the stream's start fails
  instead of the process freezing in the kernel.

- `ride_out` (read-only, on): an application that asks for its playback to run on when it's late (`writei`,
  a stop threshold of the whole pointer range) keeps the low-latency mode, which 5.15 leaves for it, and a
  packet of silence goes out whenever nothing is written to follow the last one. Before, the driver stopped
  the stream there. brickio looks for this parameter before it asks.
- `stuck_urbs` (read-only): how many URBs the host controller has never given back. While an interface has
  one out, the driver doesn't change its setting: `usb_set_interface` waits for it in the kernel with no end,
  which is where a process still froze after the change above. The stream's start fails, and the interface
  can be used again after a restart. **Not seen working on a Brick yet.**

## Licence

GPL-2.0, as the kernel's: `src/`, `include/` and `compat/` are Linux's, or changes to it. A separate
program from brickio (GPL-3.0-or-later), which doesn't link it: brickio only reads the cards it makes.
