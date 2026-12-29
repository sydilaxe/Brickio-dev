# brickio

USB audio, MIDI and sync for the sydilaxe TrimUI apps (TrimFX, Conduit, Columbia Street, HI5,
Jaffedrone, RadioScan) on MustardOS, and on NextUI (from 0.7.5, not yet run on a Brick there; see `plat.h`): one shared library, so each app gets the same low latency, the
same device handling, the same MIDI and the same sync, and a fix made once reaches every app.

**Version 0.10.2** · GPL-3.0-or-later · C on SDL2 and the kernel's ALSA files; libasound is loaded at run
time (as SDL does), so there is nothing to ship.

**The promise: nothing breaks.** Every protocol the apps already speak to one another (the USB clock
link, its position message, HI5S Wi-Fi sync) is kept byte for byte, and the tests check it against the
apps' own code. Anything new is opt-in, but for 0.4's audio mode and newer driver, which are on by default (each turned off by a setting).

## The modules

| Module | What | From |
|---|---|---|
| `usbaudio.c/h` | The audio devices: USB first (by name or the kernel's USB-Audio cards), hot-plug, the choice kept (`audio.txt`), DIRECT `plughw` (skips PipeWire / dmix), native channels and pairs, the buffer (AUTO or per interface), real-time threads on cores of their own, the watchdog, a round-trip latency test, the log | TrimFX |
| `duplex.c/h` | One USB interface straight through ALSA from one real-time thread: **full duplex** (a period in, the app's process, the same period out: no cushion, ~4 ms round trip at 64 frames) or **playback only** (a synth: ~2.7 ms out at 64 frames). 44.1 / 48 / 88.2 / 96 kHz; float to the interface's own 24- or 32-bit format | TrimFX |
| `dxlog.h` | Part of `duplex.c`: `<APP>_LATELOG`'s record of where a late moment came from. An app names the steps of its sound with `dx_mark` and a lock it waited for with `dx_waited` | brickio |
| `aring.c/h` | The input's ring between two callbacks (two interfaces): a small cushion, clock drift followed by resampling, bit-exact when one interface does both | TrimFX |
| `midi.c/h` | USB MIDI: every port of every raw MIDI device (each cable of a multi-port interface), found the moment it's plugged in, a reader thread, messages stamped on arrival, output that never waits behind input and never sends half a message, clock out on an absolute timetable, a **raw tap** for an app that keeps its own parser, a SysEx hook | TrimFX |
| `link.c/h` | The **clock link** between Bricks over USB (the follower's bottom port as a USB device; any number follow one) | Conduit, Columbia Street, HI5, Jaffedrone, RadioScan (one copy, same bytes) |
| `blink.c/h`, `blinkio.c/h` | **The Brick link's data channel:** audio and MIDI both ways between Bricks, over the receiver's bottom port beside the clock link, with named ports ([docs/brick-audio.md](docs/brick-audio.md)). Built and tested on the host; not yet in an app | new in 0.2 |
| `blinkauto.c/h` | **The data channel, managed:** a leader opens a session with every receiving Brick on its hub (found and dropped as they come and go), a follower with its leader; the audio thread sends to all of them (`bla_send`) and takes the leader's (`bla_pull`), with the music's position, while sessions come and go under it | new |
| `linkpos.c/h` | The link's position message, `F0 7D 'T' 'L' …` (the apps' `midi_link_pos`) | the same |
| `mclock.c/h` | **The musical clock:** MIDI clock and the USB link, in and out, on one timeline (the sound as heard). Clock in: tempo from a line through four beats of arrival times, phase held by trimming the app's speed; START / CONTINUE / STOP; a leading Brick's link position wins. Clock out and the link position stepped from the heard sound. No I/O: driven by the MIDI thread, talking to the app through a `ClockHost` of callbacks | Columbia Street, HI5, Jaffedrone, RadioScan's `midi.c` (decoupled), plus the MIDI 1.0 downbeat and one-beat tempo changes |
| `mclockio.c/h` | **The musical clock, wired:** `mclock` connected to the MIDI ports and the Bricks on the link, both ways at once. The clock's bytes go to it on the reader's thread as they arrive (never through a queue); a real-time thread steps the clock out every millisecond; the app's lock held around every change. With `mclock_set_relay`, an app following a clock passes it on, from its own heard sound, to every port but the one it came in on | new |
| `sync.c/h` | **HI5S**, the Wi-Fi sync: tempo, bar phase and transport over UDP, one unit leading | RadioScan's (the others' copies, decoupled) |
| `aclock.c/h` | The audio clock: where the music is at the speaker, at any moment | HI5, Jaffedrone, Columbia Street, RadioScan (identical) |
| `perflog.c/h` | The performance log: SYS, STAT, PROC, JUMP, HINT, END, with the false-dropout fix | the apps, fixed in TrimFX |
| `uaclock.h` | **An interface's clock source**, header only: the clock selector a USB Audio 2.0 interface with more than one clock has (the MCHStreamer: its own, or its ADAT input's), read and set through ALSA's controls, and whether the source in use is locked. `usbaudio.c` sets the one chosen for the interface before opening it, and the pop-up's CLOCK row chooses | new in 0.7.2 |
| `uaout2.h` | **Up to three more USB outputs, joined to the first as one device**, header only: the audio pop-up's OUTPUT 2, 3 and 4 rows, for an app with `process_mc`. Their channels come after the first's (four stereo ones: 1-2, 3-4, 5-6, 7-8), for ROUTING to send lanes to; each clock's drift is followed, and all are kept in time with each other |
| `uain2.h` | **Up to three more USB inputs, joined to the first as one device**, header only: the pop-up's INPUT 2, 3 and 4 rows, for an app with `process_mc` that takes an input. Their channels come after the first's, for ROUTING or the app to pick; each clock's drift is followed |
| `uaipad.h` | **An iPad on the bottom port**, header only: the audio pop-up's IPAD USB row. RECORD sends a copy of the app's output to the iPad, SAMPLE makes the iPad the app's input (either one stereo, or 4 or 8 channels), MIDI both ways in either; the gadget modules load from the app's folder ([docs/ipad.md](docs/ipad.md)) | new in 0.7.5 |
| `uadev.h` | **What an interface offers**, header only: every setting of every stream (format, channels and rates together, each PCM device), its USB identity (`0926:0206`, what `audio.txt` keys its settings by), its USB configurations and the channels each offers. So `usbaudio.c` opens the most channels the rate allows on an interface it has never seen, can run the interface's own rate, and can move one to a configuration with more channels | new in 0.7 |
| `pwfree.h` | **PipeWire letting go of an interface**, header only: MustardOS's PipeWire can keep a USB interface open as the system's sound (a MixPre-6 II), and the direct path then can't open it. `usbaudio.c` asks it to let go (`wpctl`: the device's profile off) before opening, and gives it back when the app ends, after a crash too (a giver process) and after a freeze (`pipewire-off.txt`, at the next start). `<APP>_PIPEWIRE=keep` leaves it to PipeWire | new in 0.7 |
| `blocktime.h` | The time each audio block stands for, header only: with `ua_block_time` and `midi_poll_block`, every MIDI note on its own frame, a fixed time after it was played | new in 0.6 |
| `boundcall.h` | A call that may never come back, waited for so long and no longer, header only: `usbaudio.c` closes a stream with it, so an interface that has stopped answering can't freeze the app | new in 0.9.10 |
| `rtsys.h` | The system around the audio, header only: memory locked, the cores out of deep idle, USB autosuspend off, the USB interrupt on an audio core | new |
| `tune.c/h` | **The audio mode** (on by default from 0.4): the processor at full speed, every interrupt but USB's kept off the audio cores, Wi-Fi off once the app is done with the network (unless it syncs over Wi-Fi), the audio threads above PipeWire. All put back when the app ends, a crash included, by a keeper process | new |
| `kdrv.c/h` | **The newer USB audio driver, for the app** (on by default from 0.4): `kmod/snd-usb-audio-bk` loaded from the app's folder and every USB audio interface moved to it, at start and after a hot-plug; refused, the built-in driver as before. A run with it that doesn't end cleanly turns it off for that app (`driver-off.txt`) | new |
| `padnav.c/h` | **The control scheme every app shares** (from 0.7.5): the D-pad moves, X / B change (held, they repeat, speed up and take bigger steps), hold L2 for fine steps, a lone L2 or START tap is the app's, A presses, Y rolls the dice; the page and the row on each page kept for the next start. The app passes its buttons in and gets back MOVE, CHANGE, PRESS, DICE, TAP; it decides what a page is. No drawing, no allocation | RadioScan, TrimFX and Jaffedrone (each had its own copy); [docs/controls.md](docs/controls.md) |
| `stepseq.c/h` | **Steps set by hand**: a lane of up to 32 steps, each with its own locks (chance, pitch ...: the app's) and a condition (1:2, FIRST ...); even patterns, dice, a line of text for the save. Plain memory, safe on the audio thread | HI5's and Columbia Street's, made general in 0.10 |
| `stepedit.c/h` | **The step editor**: a pop-up with every lane on one page. The first step changed takes over from the Euclidean pattern, the beat as it was; steps tapped in and erased as it plays, locks copied and pasted ([docs/steps.md](docs/steps.md)) | the same |
| `uapanel.c/h` | **The audio pop-up every app shares** (from 0.5): hold MENU over any page for the output and input, channels, buffer (and A: keep the one that works), latency test, audio mode, driver and Wi-Fi, with the app's own rows; drawn with the app's own font and colours; every choice kept for the next start | new |
| `namepop.c/h` | **The name pop-up**: name a sample on an on-screen keyboard (A-Z, 0-9, '-') and choose the folder it goes in, or name a new one; drawn like the audio pop-up, with the app's font and colours. The app does the renaming and moving with the answer (Columbia Street's recordings, Conduit's takes) | new in 0.7.3 |
| `uaroute.c/h` | **The routing page**: what each of the app's lanes (modules, voices, tracks) hears and where it goes on a multichannel interface, with presets, a row for the audio pop-up and `routing.txt`; the plan and copies for the audio thread. TrimFX's ROUTING page, made general | new in 0.7.4 |
| `samplefs.c/h` | **Sample files**: one way for every app to name, file and list the samples it records and loads (`NAME_tail.wav`, folders one deep, + NEW as SAMPLES1, SAMPLES2 ..., a taken name as NAME-2, moves that never overwrite), and the name pop-up's folders for a root ([docs/samples.md](docs/samples.md)) | new in 0.7.3 |
| `plat.h` | **The firmware**, header only: MustardOS, NextUI or TrimUI OS (`plat_get`), its Wi-Fi script (`plat_netscript`: what the audio mode stops and starts) and its board (`plat_board`, `plat_is_pro`) | new in 0.7.5 |
| `safefile.h` | **Files saved whole or not at all**, header only: written to a `.tmp`, every write checked, then put in the old one's place, so a full or failing SD card never costs the settings that were there; `flush` for a song (a power cut leaves the old one or the new) | new in 0.7.6 |
| `appupdate.c/h` | **An app's own update** from its GitHub releases: the check, the download, and the package unpacked over the app's folder so that a failed one changes nothing. The app says which files are the player's. Needs `https.c` | TrimFX's (one copy for the six near-identical ones) |
| `https.c/h` | **HTTP and HTTPS** (Mbed TLS, one pinned version for every app: `tools/app/mbedtls.mk`): the server's certificate always checked, unless a radio station's stream asks otherwise; redirects, chunked bodies, connections kept open, reads that can be called off | RadioScan's |
| `wavrec.c/h` | **What the app plays, recorded to the card**: 16-bit stereo WAV from a bar line to the frame, written by a thread of its own, playable if the battery gives out, never over another file; up to 8 lanes as mono files beside the mix | HI5 |
| `undo.c/h` | **Undo and redo**: the app gives its state before and after each press; a control turned is one change, only what the hand changed is put back, and each change can carry the page it was made on | TrimFX (HI5 had its own) |
| `gfx.c/h`, `gfx_font.h` | **Drawing**, for an app that draws its own 640 x 480 framebuffer: fills, discs, rings, lines (round or flat ends), filled shapes and text in two sizes, all clipped to the screen. No SDL. The font is Noto Sans Mono Bold (SIL OFL 1.1), made into `gfx_font.h` by `tools/mkfont.py` | Jaffedrone's (HI5, Columbia Street and Jaffedrone each had a copy) |
| `brickio.h` | One include for all of it, and `BRICKIO_VERSION` | |

## Why an app would take it

| | Today (SDL's default, 16-bit, through PipeWire) | With brickio's direct path |
|---|---|---|
| Output delay, synth at 512 frames | ~29 ms (512 + PipeWire's 256 × 3 + 128) | 512 × 2 = 21 ms; **2.7 ms at 64 frames** |
| Round trip, an effect on one interface | ~60-90 ms | **~4 ms at 64 frames** (+ the interface) |
| Resolution | 16-bit | float, then the interface's 24 / 32 bits |
| Sync between apps | latency estimated as one buffer: off by PipeWire's ~18 ms | the real figure (`ua_status`), or measured (`ua_latency_test`) |
| Audio threads | anywhere, with the screen | real-time, on cores of their own |
| Shared code | five drifting copies | one, tested |

How low an interface goes depends on the interface and the load: test each at 128, then 64.

## Taking it into an app

1. Copy it in: from the app's repository, `path/to/brickio/tools/brickio-sync.sh v0.1.0 lib/brickio`
   (or `main`). It copies `src/` into `lib/brickio` and writes `lib/brickio/BRICKIO_VERSION`.
2. Compile the modules the app uses, with `-Ilib/brickio`, and link `-lpthread -ldl -lm`. `usbaudio.c`
   needs `aring.c`, `duplex.c`, `tune.c` and `kdrv.c` beside it (the last two since 0.3.0); the pop-up is
   `uapanel.c` (0.5.0).
3. Keep the app's old path as the default, behind a setting (`<APP>_AUDIO_PATH=brickio`), until a
   hardware test has passed; then flip the default.

`tools/app/` comes along as `lib/brickio/tools/`: Mbed TLS's makefile, a stand-in for GitHub to test an app's update
against, and the SDL stub the Brick build links to.

[docs/integrating.md](docs/integrating.md) goes through it module by module, for each kind of app (a
synth that only plays, an effect, a looper, a stream player) and for an app with MIDI code of its own.

### The audio, in short

```c
#include "usbaudio.h"

static void process(const float *in, float *out, int frames, int have_input, void *ud)
{
    /* the audio thread: stereo interleaved float at UaConfig.rate; in is silence with no input */
}

/* or every channel the interface has (0.7): .process_mc = process_mc instead of .process */
static void process_mc(const float *in, int in_ch, float *out, int out_ch, int frames, int have_input, void *ud)
{
    /* in: in_ch interleaved (0: no input), out: out_ch interleaved, zeroed; the counts can change with the interface */
}

int main(void)
{
    ua_pin("JD");                         /* first thing: before any thread starts */
    SDL_Init(SDL_INIT_AUDIO | SDL_INIT_VIDEO);
    UaConfig ac = {.app = "JD", .process = process, .settings = "audio.txt",
                   .no_input = 1,         /* a synth: playback only */
                   .rate = 48000};        /* or any rate; or UA_RATE_DEVICE, the interface's own (.rate_changed says which) */
    ua_start(&ac);
    for (;;) { /* each SDL event: ua_event(&e); each frame: ua_tick(); */ }
}
```

## Settings (in `launch.sh`, with the app's prefix)

| | |
|---|---|
| `<APP>_BUFFER` | 32-2048 frames (a power of two, or whole USB packets: 48, 96, 192 ...), for every interface (otherwise chosen in the app, per interface; AUTO starts at 64 on the direct path and remembers what each interface needed). 32 and 48 on the direct path only: 64 elsewhere |
| `<APP>_AUDIO`, `<APP>_INPUT` | part of a device's name, or `internal` (for the input: none) |
| `<APP>_DIRECT=0` | the shared path (PipeWire) instead of `plughw` |
| `<APP>_DUPLEX=0` | two SDL streams instead of the direct thread |
| `<APP>_PERIODS=3` | a period more queued on the direct path, for an interface that drops out at 2 |
| `<APP>_PIN=0`, `<APP>_CORES=out,in` | the audio threads' cores: off, or chosen (3,2 by default on four cores) |
| `<APP>_LINK=0` | leave the bottom USB port alone (no clock link) |
| `<APP>_MLOCK=0` | don't lock the process's memory (on by default: locked as touched, so nothing the audio uses is evicted; `2`: new mappings too) |
| `<APP>_NOIDLE=0` | let the cores into deep idle while audio runs (they're kept out by default: less jitter, a little more power) |
| `<APP>_USBPM=0` | leave the USB interface's autosuspend as it is (off by default) |
| `<APP>_IRQ=0` | leave the USB controller's interrupt where it is (by default it goes to the input thread's core while audio runs) |
| `<APP>_RESAMPLE=0` | an interface that can't run the rate uses two streams, as before (by default ALSA converts it on the direct path) |
| `<APP>_RIDE=0` | DUPLEX: an output that runs dry stops and both directions are started again, as before 0.9.3 (by default it runs on in silence until the app has caught up, and is kept from running dry on an interface that takes more than it sends) |
| `<APP>_LATELOG=1` | DUPLEX: a record of each late moment in `late.txt`, beside `audio.txt` (the last run's in `late-prev.txt`): whether the input came late, the audio thread was woken late, or the app's work took too long or was held up, with the periods around it (`src/dxlog.h`) |
| `<APP>_NATIVE=0` | the direct path through `plughw`'s conversion (by default it opens `hw:` in the interface's own integer format, converted by brickio, and uses `plughw` only when the interface won't) |
| `<APP>_TUNE=0` | no audio mode (`tune.c`, on by default from 0.4): the CPU at full speed, interrupts but USB's off the audio cores, the audio threads above PipeWire's priority (MustardOS runs it at 88), Wi-Fi off once the app calls `ua_wifi(0)` |
| `<APP>_WIFI=1` | Wi-Fi never touched by the audio mode: for an app syncing over Wi-Fi (Columbia Street, Jaffedrone set it); `<APP>_WIFI=0`: off from the start, not after the update check |
| `<APP>_RATE` | with `UaConfig.rate = UA_RATE_DEVICE` (an app that runs at any rate): a rate to run instead of the interface's own |
| `<APP>_USBCONFIG=more` | an interface with a USB configuration offering more channels (the MixPre-6 II's USB Audio 2.0 one: 8 in / 4 out) is moved to it as the app starts, and when plugged in; `keep`: never moved. For one interface: `usbconfig@<vendor:product>=<n>` in `audio.txt` (the Probe writes it) |
| `<APP>_DRIVER=builtin` | the kernel's own USB audio driver, not Linux 5.15's (`kmod/snd-usb-audio-bk`, shipped with the app, on by default from 0.4); `<APP>_DRIVER_KO` names its file (else `snd-usb-audio-bk.ko` in the working folder). A run with it that doesn't end cleanly (a crash, a freeze; a quit by SIGTERM counts as clean when the app has no SIGTERM handler of its own) writes `driver-off.txt` and the built-in driver is used until that file is deleted; `<APP>_DRIVER=bk` uses the newer one regardless. From 0.7.2 an interface whose packets come more often than every millisecond (a high-speed one's: the MCHStreamer, the MixPre-6 II's USB 2 mode) stays on the built-in driver until the newer one has run with such an interface on a Brick: `driver@<vendor:product>=new` in `audio.txt` moves it anyway |
| `clock@<vendor:product>=<source>` (in `audio.txt`) | the clock source of an interface that has more than one (the MCHStreamer: `internal` or `adat`, a word of the source's name), set before its streams open and after a hot-plug, and checked once open (the log, and `UA_NOTE_CLOCK`, say when it isn't locked). The pop-up's CLOCK row chooses it. New in 0.7.2 |

## A newer USB audio driver, for the Brick's kernel

`kmod/snd-usb-audio-bk` is Linux 5.15's USB audio driver as a module for TrimUI's 4.9 kernel, loaded beside
the one built in, with a script that moves an interface between the two: low-latency playback for brickio's
direct path, newer implicit feedback and quirks. Built; not yet run on a Brick. See
[its README](kmod/snd-usb-audio-bk/README.md).

## A Brick on an iPad

`kmod/usb-gadget-bk` makes the bottom port a class-compliant USB audio (UAC2) and MIDI device for an iPad,
an iPhone or a computer: the iPad records the Brick, or the Brick samples the iPad (audio one way at a time,
the port's limit), with MIDI both ways beside it. Works on a Brick Pro with an iPad (MustardOS); the Brick still to run. See
[docs/ipad.md](docs/ipad.md), which has the test.

## BrickIO Probe: testing an interface

**For players: [the Probe's guide](docs/probe.md)**, also a PDF in each release after 0.8.0. What follows is how it works.

`probe/` is an app for MustardOS (`BrickIO-Probe.muxapp`, in each release) and NextUI
(`BrickIO-Probe-nextui.zip`: unzip it at the card's root for `Tools/tg5040/BrickIO Probe.pak`) that tests the USB audio interface
plugged in and finds the settings that run it best with brickio's apps. It runs the same audio path the apps
do (`duplex.c`), each test in its own process, with a journal so that a setting that froze the Brick is known
and skipped next time.

- **What the interface is:** its USB descriptors decoded (UAC 1 or 2, its clock, the output's sync and
  feedback, terminals, controls, MIDI jacks), its USB speed, which driver has it, what ALSA accepts each way
  (formats, channels, rates, period and buffer sizes), its mixer controls, MIDI ports; and the Brick around it
  (kernel, processor, idle states, real-time limits, PipeWire, the USB controllers' interrupts).
- **What runs:** each way of opening it (`hw:` and `plughw`, linked or not), buffers of 512 down to 32 frames
  with 2 and 3 periods, 44.1 / 48 / 96 kHz, and the same on the other driver. Each run counts xruns, missed
  periods and late callbacks, and the kernel's messages during it are kept. A `hw:` way that won't start is
  run again with the newer driver's debug messages on, so the report says why.
- **Latency:** a cable from output 1 to input 1 and it's measured, with clicks, as an app passing its input
  through would have it (converters included); without one it's estimated from what the streams hold.
- **The choice:** the least latency that ran clean, confirmed by a long run, and a safer one beside it. On
  the screen, A writes it into every app's `audio.txt`, by the interface's USB identity
  (`auto@<vendor:product>=<frames>`; older `auto@<card>` lines are moved to it). When the probe ran both
  drivers, the better one for that interface alone (`driver@<vendor:product>=new` or `=builtin`); when it ran in
  a configuration with more channels, that too (`usbconfig@<vendor:product>=<n>`).
- **More channels** (a setting; `--more-channels`): an interface whose other USB configuration offers more
  channels is moved to it for the test, and put back after.
- **Risky settings** (32 frames on a USB 1.1 interface, which froze the Brick with the bluebox) are off by
  default; allowed, they run last, after the report is written.
- **Firmware test** (for tuning an interface's firmware): a fixed set of runs, the same each time, labelled
  with `firmware.txt` in the app's folder. Each run adds the interface's feedback (mean, spread), its clock
  against the Brick's (ppm), a timeline of stalls (and their period, if regular), usbmon's view of the packets
  and the USB controller's schedule (where the kernel has them), and the fixed delay (latency less the host's
  buffers). A summary (`<card>-fwsum-<date>.csv`) is compared with the previous one.

**The tools** (0.9.7; `probe/pr_tools.h`), for any interface, each in a process of its own like the runs: input meters for
every interface at once, test tones (the channel's number in beeps, sine, pink noise, sweep), a loopback check (which output
comes back on which input, level, polarity, round trip, noise and distortion), a clock check and a long run (dropouts,
clicks and slips with their times, the clock's rate and lock), a recorder of every input, a MIDI monitor. An iPad on the
bottom port (`uaipad.h`) can be given tones, or metered and recorded, one direction at a time. The bluebox's own tests, the
clock source, the other USB configuration and the MIDI settings show only while an interface that has them is plugged in.
Over SSH: `./brickio-probe --tool meters|tone|loop|watch|record|midi` (`--help`).

The report goes to `reports/<card>-<date>.txt` (and a `.csv` of the runs) in the app's folder. Over SSH:
`./brickio-probe --cli` (`--full`, `--firmware`, `--risky`, `--quiet`, `--card <id>`, `--inventory`; see `probe/probe.c`).
`make app` builds the `.muxapp`; `make probe` runs it on the host against ALSA's null device.

## The bluebox, from its side

[docs/bluebox.md](docs/bluebox.md) covers the 1010music bluebox desktop (firmware 1.5.2) as a USB
interface, read from its firmware: its descriptors and the latency it adds itself, ~9.5 ms of the round
trip. An unofficial firmware patch that brings that down to ~5.5 ms is in its own repository,
[sydilaxe/1010Bluebox-patching-dev](https://github.com/sydilaxe/1010Bluebox-patching-dev).

## Developing it

`make test` runs the host tests under ASan / UBSan: the ring against jitter, bursts, drift and stalls;
the musical clock against a simulated app (clock in with jitter at 120 and 250 BPM, a tempo change
mid-song, a clock running before START, a leading Brick's link, the clock out, the modes); the
direct path against ALSA's null device (full duplex and playback only, 48 and 96 kHz); the link's
USB descriptors and position message against the apps' own bytes; MIDI through a FIFO (running status,
real-time bytes mid-message, the raw tap, the SysEx hook); HI5S's packet layout, older units and the
election; and the Brick link's data channel between two sessions (two audio clocks 100 ppm apart, audio
both ways, MIDI, a side going away). `make check` compiles every module for the host and for the Brick (aarch64, glibc 2.28) with
warnings as errors, and the device tools (`make tools`: `blink-test`, `probe-iso`). CI runs both.

A change to a shared protocol needs a new golden file and a note in [CHANGELOG.md](CHANGELOG.md) on how
old and new apps get along. Versions are tags (`v0.1.0`); `VERSION`, `src/brickio.h` and the changelog
move together.
Merging a new `VERSION` into `main` releases it (and a push that fixes a failed release releases it then): `.github/workflows/release.yml` runs the tests and the
Brick build on that commit, then tags it and publishes a GitHub release with the changelog's section as notes,
plus the source, the driver module, its script and the Brick tools. A version released late is made from
Actions > release > Run workflow, with its commit.
