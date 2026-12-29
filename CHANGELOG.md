# Changes

## 0.13.0

**Taking it into an app:** nothing to change for an app with `process_mc` that takes an input: `in_ch` counts the added channels. New: `ua_inn`, `ua_cycle_inn`, `ua_inn_channels`; `uain2.h` (header only, used by `usbaudio.c`, beside `uaout2.h`).

- **Up to four USB interfaces' inputs as one device**, as 0.12.0 does for outputs: the pop-up's MORE page has **INPUT 2**, **INPUT 3** and **INPUT 4**. Four stereo ones are inputs 1-2, 3-4, 5-6 and 7-8. IN CH steps through them all. Kept in `audio.txt` as `in2=`, `in3=`, `in4=`; off until chosen.
- Each runs on its own clock, the drift followed. ALSA converts one that can't run at the app's rate.
- One pulled out is silence and keeps its channels.
- The inputs are not lined up with each other: each comes in as soon as it can, so two may differ by a few ms.
- Tests: `test_out2` with four simulated inputs on clocks up to 200 ppm apart: each on its own channels and unbroken, one pulled out and put back, one with room for 16 bits only. **Not run on a Brick yet.**

## 0.12.0

**Taking it into an app:** nothing to change for an app with `process_mc`. 0.11.0's `ua_out2`, `ua_cycle_out2` and `ua_out2_channels` are now `ua_outn(n)`, `ua_cycle_outn(n, dir)` and `ua_outn_channels(n, ...)`, n 2 to 4 (no app called them, and 0.11.0 had no tag). New: `ua_out_missing`.

- **Up to four USB interfaces as one device**: the pop-up's MORE page has **OUTPUT 3** and **OUTPUT 4** too, each shown once the row before it is chosen and there is an interface left. Four stereo ones are outputs 1-2, 3-4, 5-6 and 7-8, for ROUTING. Kept in `audio.txt` as `out2=`, `out3=`, `out4=`.
- Each runs on its own clock, the drift followed, and all are held back to the one heard last, so a beat split over them stays one beat.
- One pulled out from between the others keeps its outputs: its lanes play in the main mix until it's back, and the ones after it don't move. (With 0.11.0's rule the channels would have closed up, and every later interface got another one's part.)
- Several of the same interface: one that plays stays on its own unit when a neighbour is pulled out.
- A USB bus with no room for one more in 24 bits: that one is opened in 16 bits. If that fails too, the log says why.
- Tests: `test_out2` with four of the same on a stand-in for ALSA: within 2 ms of each other, one pulled out and put back, one with room for 16 bits only. **Not run on a Brick yet**, nor with real interfaces on one hub.

## 0.11.0

**Taking it into an app:** nothing to change for an app with `process_mc`: the pop-up's OUTPUT 2 row is there when a second USB output is, and `UaStatus.out_ch` counts both. A stereo app (`process`) doesn't have it. New: `ua_out2`, `ua_cycle_out2`, `ua_out2_channels`; `uaout2.h` (header only, used by `usbaudio.c`).

- **Two USB interfaces as one device**, as macOS's aggregate device: with two stereo ones on a hub, the app has outputs 1-2 on the first and 3-4 on the second, and ROUTING sends each lane to either. Chosen on the pop-up, MORE, **OUTPUT 2**; kept in `audio.txt` (`out2=<vendor:product>`). Off until it's chosen.
- The second runs on its own clock, the drift followed. Whichever of the two would be heard first is held back by the difference, measured as it plays, so a beat split over them stays one beat. That adds to the latency (in the test 6 ms), and `latency_ms` counts it.
- The second pulled out: its lanes go back into the main mix, the first plays on, and it comes back when it's plugged in again.
- Two of the same interface are told apart: SDL's `<name> (2)` was taken for the first one.
- A routing names outputs 1 to 8, so a second interface after one with 8 or more outputs can't be reached from it.
- Tests: `test_out2`, new, on a stand-in for ALSA: the two within 1.5 ms of each other. **Not run on a Brick yet**, nor with two real interfaces on one hub.

## 0.10.2

**Taking it into an app:** nothing to change. An app that counted on the system's default input with no interface plugged in now gets none: `have_input` is 0 and `in_name` empty.

- **An app no longer hears itself when no interface is plugged in.** With no USB input, brickio opened the system's default one. On MustardOS, PipeWire can make that the monitor of its own output, so an app that plays its input fed back into itself (Columbia Street 0.13.0 on a Brick Pro, a channel's IN on). The default input is now never opened: not with no interface, not in place of a chosen one that has gone, not in place of one that won't open.
- The input is a USB interface's, or one chosen by name on the pop-up or with `<APP>_INPUT`. The log says `in: none` when there is neither.
- Tests: `test_input`, new. **Not run on a Brick yet.**

## 0.10.1

**Taking it into an app:** nothing to change. An app that uses the step editor with buttons of its own can now name them in its hints; the others see the hints they had.

- **The step editor's hints can use an app's own button names.** `StepEdit` has `down`, `hold` and `dice`, for an app whose buttons follow another grammar. Columbia Street, where Y changes a value down, B is the shift and B + SELECT is the dice, uses them. See [docs/steps.md](docs/steps.md).
- Tests: `test_stepedit` checks the hints with and without them. **Not run on a Brick yet.**

## 0.10.0

**Taking it into an app:** nothing to change. To give an app the step editor, compile `stepseq.c` and `stepedit.c` and follow [docs/steps.md](docs/steps.md).

- **A step editor every app can share** (`stepedit.c/h`, new), from the step pop-ups HI5 and Columbia Street each have. Every lane is on one page, and the buttons are `padnav`'s: the D-pad moves, X / B change, Y is the dice, hold L2 for what's done to a whole lane.
- **No EUCLID / STEPS switch to find first.** A lane shows the pattern it plays; the first step changed makes its steps the player's and leaves the rest of the beat alone. L2 + A makes it even again.
- The step picked shows all its locks at once, under the lanes.
- `stepseq.c/h`, new: the lane itself, for the engine and the save. A lane of zeros is the app as it was, so old saves load as they were.
- Tests: `test_stepedit`. RadioScan is the first app to take it. HI5 and Columbia Street keep their own for now. **Not run on a Brick yet.**

## 0.9.11

**Taking it into an app:** nothing to change. `uap_set_title` and `uap_set_rows` with the same words give a thin line in place of the heading; `UAP_ROW_GAP` is new, to group the app's rows. An app whose help says where LATENCY, AUDIO MODE, DRIVER, WI-FI, USB MIDI, IPAD USB or BRICK AUDIO are should say "under MORE".

- **The audio pop-up is one page.** It had grown to more rows than the screen holds, and the app's own were below the fold. The first page is now the devices, channels, clock and buffer, the app's rows, and one line that says how it runs (OK or CHECK, the delay, the rate, the dropouts). The rows set once and left are on the page **MORE** opens, with the status in full; B goes back.
- The rows are drawn a little closer when that makes them all fit; it still scrolls when nothing else helps.
- Tests: `test_uapanel` finds its rows by name, and checks that everything that can show fits HI5's screen. **Not run on a Brick yet.**

## 0.9.10

**Taking it into an app:** nothing to change. `boundcall.h` is new (header only, used by `usbaudio.c`).

From a Roland E-4's first session (Conduit 1.7 on a Brick Pro: silent, then frozen until it was unplugged) and its Probe report:

- **The E-4 goes to the newer driver by itself.** Its output takes its clock from its input, Roland's way, with 125 us packets. On the built-in driver neither starts: the output waits for the input, the input for the output, and the kernel says `Unable to change format on ep #8e: already in use`. 0.7.2's rule for packets under a millisecond kept it there. Now a Roland interface whose USB descriptors say this (`uadev.h`: `uad_roland_clock`) is moved, unless `driver@0582:02a4=builtin` says otherwise. The Probe ran it clean there at every size from 48 x 2 to 128 x 3, the 48 x 2 for 30 s (8.3 ms, estimated, at its own 44.1 kHz). Other interfaces with such packets (the MCHStreamer, the MixPre-6 II's USB 2 mode) stay where they were.
- **An interface that stops answering no longer freezes the app.** Closing its stream waited for it for ever. The close is now waited for a second; then the interface is taken off the USB bus and put back, which ends the wait as unplugging it does. One that never played at all is then left alone, and the sound goes to the default device, until a device is chosen on the pop-up. The log has an ISSUE for it.
- The Probe says when the driver an interface is on is what's in the way ("It didn't start on the built-in driver, the one it's on; it ran on the newer one"), not that it can't run as one stream.
- Tests: `test_boundcall`; the E-4's descriptors in `test_uadev`; 48 kHz on a 44.1 kHz interface in `test_duplex`. On a Brick Pro (Conduit 1.7, with `driver@0582:02a4=new` in `audio.txt`) the E-4 worked as the input alone, with the sound out of the Brick. **Not run on a Brick yet**: the move to the newer driver by itself, the USB reset, and both directions at once under an app at 48 kHz (ALSA converts, 160 frames a period).

## 0.9.9

**Taking it into an app:** where `perf_audio_output` gets the sound before the routing's dip (`uar_follow`'s g0 .. g1), call `perf_audio_gain(g0, g1, frames)` before it. The rest needs no change.

From logs of the apps on a Brick Pro, with a bluebox and an MCHStreamer:

- **AUTO's buffer no longer grows because an interface was unplugged.** The dropouts of one pulled out and put back counted as the buffer's: an MCHStreamer went from 64 to 128 frames, and that was kept for the next start. The count now starts over 3 s after an output opens. An `auto@` line in `audio.txt` that came from this stays until it's deleted.
- **DUPLEX keeps more in hand where the interface's clock drifts and its sound goes 1 ms at a time** (the built-in driver at 32 and 64 frames). The quarter of a period that was kept is less than one such transfer, so the output could go dry in one step. Where the hold has been seen to fall, 1 ms is kept. An interface that holds steady gets no more latency.
- **The log names the driver the interface is really on.** One kept on the built-in driver was logged as on `snd-usb-audio-bk` if that was loaded.
- **A change of routing is no longer logged as a click** (`perf_audio_gain`, new): the check was made on the sound before the fade that hides the change.
- New: `kd_card_driver`. Tests: `test_dxride` with 1 ms transfers and a slow drift, `test_uabrick` with an interface pulled out and put back, `test_perflog` with a cut in and out of a fade. **The drift fix has only run against the stand-in for ALSA**, not on an MCHStreamer.

## 0.9.8

**Taking it into an app:** nothing to change: the code is 0.9.7's. An app on 0.9.7 can stay on it.

- **The Probe's guide shows the Probe as it is**: its pictures of a test and of the result were still 0.8.0's.
- `make probe-shots` takes the guide's four pictures again, from the Probe itself. They carry no version number, so a release
  doesn't make them old.

## 0.9.7

**Taking it into an app:** nothing to change: only the Probe is new.

- **The Probe has tools for any interface**, beside its test. Its first screen is now a list of what it can do:
  - **Input meters**: every input of every interface at once, with peaks, clipping, and the rate each really runs at.
  - **Test tones**: to one output, each in turn or all: the output's number in beeps, a sine, pink noise or a sweep. They start at -40 dB, and never go over -6.
  - **Loopback check**: each output in turn, listened for on every input: where it's patched, swapped pairs, level, polarity, round trip, noise and distortion. Saved in `reports/`.
  - **Clock check** (minutes) and **Long run** (30 or 60): dropouts, clicks and slipped samples with their times, the clock's rate and drift against the Brick's, and whether its source stays locked. The report is written as it goes. The buffer can be an app's own.
  - **Record the inputs**: all of them in one 24-bit WAV, in `recordings/`.
  - **MIDI monitor**: every port's messages in words and its clock's tempo; a test note and a clock out.
  - **Interface info**: the channels at each rate, formats and clock sources in short, then everything the Brick reads.
- **An iPad on the bottom port** can be given the tones, or metered and recorded, with 2, 4 or 8 channels. One direction at a time, as the port allows, so there is no loopback or clock check for it. The port is given back after; one that an app's clock link has is left alone.
- **What only some interfaces have shows only with one plugged in**: the bluebox's tests, More channels, the clock source, the MIDI settings, Risky settings (USB 1.1). An interface plugged in or pulled out on the first screen is seen by itself.
- Tests: `test_tone` (the signals, the loopback and clock sums against made-up patches, slips and clicks) and `test_tools.sh` (each tool whole, on the stand-in for ALSA with cables between its outputs and inputs). **Not run on a Brick yet**, nor with an iPad.

## 0.9.6

**Taking it into an app:** nothing to change. HI5 takes this one, not 0.9.5, and its `gfx_line` calls become `gfx_stroke`; its picture is then the same to the pixel.

- **A line with flat ends** (`gfx.h`: `gfx_stroke`), HI5's own. 0.9.5 said HI5's lines would only be shaded a little differently; in fact its stems, a dim glow under a bright wire drawn in short pieces, came out dotted, as each piece's round ends lay over the one before. `gfx_line` is as it was.
- Tests: `test_gfx` draws a wire over its glow in short pieces, which must not break up, and compares `gfx_stroke` with a plain version.

## 0.9.5

**Taking it into an app:** nothing to change. `gfx.c` is new: compile it to use it; it isn't in `brickio.h`. An app that has its own `src/gfx.c`, `src/gfx.h` and `src/font_data.h` (HI5, Columbia Street, Jaffedrone) can delete them and compile this one: the functions are the same, and so is the picture, except HI5's slanted lines, whose edges are shaded a little differently.

- **The drawing three apps each had a copy of** (`gfx.c/h`, `gfx_font.h`, new), from Jaffedrone, which had every function and the fastest of each: fills, discs, rings, lines, shapes and text into a 640 x 480 buffer.
- **A slanted line costs its length, not its box.** Only the pixels near the line are worked out: a line across the screen takes 32 us on a computer, where Jaffedrone's took 1,060, for the same picture.
- Tests: `test_gfx` compares every shape with a plain version that works out every pixel, on random input on and off the screen, and checks that nothing is written outside the buffer.

## 0.9.4

**Taking it into an app:** nothing to change. New and optional: `dx_added`. An app shouldn't take 0.9.3: on a bluebox its fix makes the sound buzz before each restart.

- **An interface that takes more than it sends no longer runs the output dry** (`duplex.c`). The first record from a Brick Pro (0.9.3's `late.txt`, a 1010music bluebox at 96 frames x 3) showed the app on time throughout, and the output's hold going down frame by frame until nothing was left. The bluebox asks for more frames than it sends, and DUPLEX writes a period for each one read. 0.9.3 took that for a late app and waited for it to catch up: a hole in every period for a quarter of a second, then the restart after all. Now what the output holds is watched, and when it's low every two periods are played one frame longer, evenly (half a percent slower at 96 frames, for a second or so), until it's half a period again. On the newer driver what it has already taken into its transfers counts too (4 to 6 ms at 96 frames): 2.5 ms are kept there. A run of 11.9 minutes on a Brick Pro without that count had no dropouts, and about 3 ms of latency it didn't need. When it goes all at once it's put back in one go, a gap of a millisecond or two. A late app is ridden out as in 0.9.3. (The first build of this took an app's own late start for drift and added 7 ms: corrected, with a test of that start as recorded.) What each read leaves waiting is allowed for, so periods that aren't a whole number of USB packets (64 frames, from packets of 48) are topped up in time too. The log says how many frames were put in.
- `late.txt` has a cause for it, **DRAINED**.
- Tests: `test_dxride` runs the stand-in's output 0.1% and 0.3% fast, and has it take 150 frames at once: no holes and no restart in the first two, one gap of 1 ms in the third. On 0.9.3 the same runs give 74 to 353 holes and a gap of 51 ms. A driver that takes frames ahead, and one whose count is wrong, are in it too. On a Brick Pro with a bluebox: 9.4 minutes without a dropout at 8.0 to 9.6 ms, and an earlier build 11.9 minutes on a firmware that drifts more.

## 0.9.3

**Taking it into an app:** nothing to change, but take the driver module with it (the sync does). New and optional: `DxConfig.stop_dry`, `DxConfig.late_log`, `dx_rides`, `dx_rides_out`, `dx_mark`, `dx_waited`.

- **An app a few milliseconds late no longer costs 55 to 80 ms of sound** (`duplex.c`). When the output ran dry, ALSA stopped it and brickio stopped and started both directions, and starting a USB interface's streams takes tens of ms. Now the output runs on in silence, the app catches up, and the gap is about as long as the app was late, with the latency as it was. It's still counted as a dropout, and the log says how late the app was. An app that hasn't caught up in a quarter of a second gets the restart as before. This is for any USB interface on DUPLEX, on either driver; not where ALSA converts the rate. `<APP>_RIDE=0` turns it off.
- **The newer driver plays along** (`kmod/snd-usb-audio-bk`, `ride_out`): it stopped the stream itself when it ran dry, and left its low-latency playback for a program that asked it not to. An older module still loaded is seen, and the restart kept, until the Brick restarts.
- **A USB transfer that never comes back no longer freezes the app as it closes or changes buffer** (`stuck_urbs`). 0.7.5 stopped waiting for it in one place, but setting the interface up again waited in the kernel all the same. The interface needs a restart of the Brick after it. The cause of the lost transfer isn't known.
- **A record of where a late moment came from** (`dxlog.h`, with `<APP>_LATELOG=1`; off otherwise): `late.txt` says for each whether the input came late, the audio thread was woken late, the app's work took too long, or it was held up, and gives the periods around it, whether the audio's core and the USB interrupt's were awake, and the newer driver's transfers. The audio thread only takes a few clock readings a period; another thread writes the file. An app can name its steps (`dx_mark`) and a lock it waited for (`dx_waited`). `tests/test_dxlog.c` checks each cause it can bring about on the stand-in for ALSA.
- The input's buffer is 16 periods, not 8, so it doesn't overrun first (no more latency: each period is read as it comes).
- Tests: `test_dxride` (an app 8 ms late, on a stand-in for ALSA with a clock: 6 ms of silence, where a restart gives 60) and `test_bkride`. Both drivers were run in an emulated 4.9 kernel with a USB playback device: no restart with the app up to 22 ms late. **Not run on a Brick yet**; the emulated device has no input, and the lost transfer couldn't be made to happen there.

## 0.9.2

**Taking it into an app:** nothing to change. `undo.c` is new: compile it to use it; it isn't in `brickio.h`. An app that records with `wavrec.c` gets the same files as before unless it calls `wr_tracks`.

- **Undo and redo** (`undo.c/h`, new), from TrimFX, with what HI5's had: the app gives its state before and after each press; a control turned is one change, and each change can carry the page it was made on. Coming from TrimFX's: `undo_note` takes a tag, and `undo_step` gives -1, not 0, when there is nothing.
- **Undo leaves a followed tempo alone in the middle of a turn too.** In TrimFX's and HI5's own copies, turning a control while the tempo moved by itself made the tempo part of the change, so undoing it put the old tempo back. Now only what the hand changed is kept, at every step of the turn.
- **The recorder can keep an app's lanes** (`wavrec.h`: `wr_tracks`, `wr_push_tracks`): up to 8, each a mono file beside the mix (`APP_001_KICK.wav`), begun on the same frame and as long, so they line up in a DAW.

## 0.9.1

**Taking it into an app:** nothing has to change. New and optional: `UaConfig.brick_name`, `SyncClock.stay_stopped` / `lock` / `unlock`, `McioConfig.own`. Structs filled in by field name are unaffected.

- **Another Brick from the audio pop-up** (**BRICK AUDIO**: OFF / SEND / LISTEN): SEND plays the app into every Brick listening on the hub in its top port, LISTEN makes the sending Brick the app's input. An app gets the row by giving its name (`brick_name`) and compiling the `blink` files. The app's own interface and the clock link carry on. A Brick at another sample rate is named on the row and not played. `tests/test_uabrick.c` is new. **Not run on two Bricks yet.**
- **The Wi-Fi sync can do what HI5's did** (`sync.h`): stay stopped when the leader goes away, and hold the app's lock while it reads or moves the position.
- **MIDI and link wiring for an engine with its own clock** (`mclockio.h`, `own`): Conduit's loops follow a clock inside the audio block, so it can take everything but `mclock`.
- **The performance log doesn't count dropouts in the first half second** after a device opens (`perflog.c`), from TrimFX: the device is starting, and nothing was lost.

## 0.9.0

**Taking it into an app:** nothing to change. An app with `process_mc` gets the new steps by itself; `ua_ipad_channels` and `ua_set_ipad_channels` are there for one that draws its own row.

- **4 or 8 channels from or to the iPad.** The pop-up's IPAD USB row has **RECORD 4 CH** and **8 CH**, and **SAMPLE 4 CH** and **8 CH**, in the apps that take every channel. SAMPLE: the iPad's channels are the app's inputs 1-4 or 1-8, so its routing page gives each lane its own. They take the place of the interface's channels of the same numbers; those past them stay. 4 channels are 24-bit; 8 are 16-bit, which is what fits the port's packet at 44.1 and 48 kHz, and at 88.2 and 96 kHz there are 4 at most (16-bit). RECORD: the iPad gets the app's outputs 1-4 or 1-8, which the app makes even when the interface has only 2 (it plays those); so a lane routed only to 3-4 is heard on the iPad and not on a stereo interface, unless the lane is kept in the mix. The modules are the same. **Not run on a Brick with an iPad yet:** the test is in `docs/ipad.md`.
- **An iPad on SAMPLE but not playing no longer silences the interface's other inputs.** An app that takes every channel was told there was no input at all until the iPad played.

## 0.8.1

**Taking it into an app:** nothing to change; no code an app compiles is different.

- **The Probe no longer costs an app its audio settings on a full or failing SD card.** A (or `--apply`) rewrote each app's `audio.txt` without checking that it was written, and said it had been. Each is now saved whole or left as it was, and the Probe names the apps it couldn't save for and why. An `audio.txt` it can't read all of is left alone too.
- **A report that couldn't be saved is said to be**, where the Probe gave the path of a file that wasn't there or was cut short.
- **A guide to the Probe for players** (`docs/probe.md`, new): installing it, running a test, reading and using the result, every setting, and what to do when the Brick freezes. `make probe-guide` makes it a PDF, attached to each release as `BrickIO-Probe-guide.pdf`; `make check` fails when a setting on the Probe's screen isn't explained in it.

## 0.8.0

**Taking it into an app:** nothing to change. `appupdate.c`, `https.c` and `wavrec.c` are new: compile them to use them (`https.c` needs Mbed TLS, `tools/app/mbedtls.mk`). They aren't in `brickio.h`.

- **One updater for every app** (`appupdate.c/h`, new). Six apps carried the same 1,100 lines, differing in names and in which files are the player's; those are now what the app passes in. Tested with packages cut short and damaged in 1,500 ways: none changes the folder.
- **One HTTPS client** (`https.c/h`, new): RadioScan's, which does all the others' did and streams too. The certificate check is what you get unless `opt.lenient` is set; in RadioScan it was the other way round. The updater now also refuses a download link that isn't https.
- **A recorder** (`wavrec.c/h`, new), from HI5: the mix to the card from a bar line, to the frame, or at once for an app with no bars.
- From the review of these three: a recording the card couldn't keep no longer says SAVED; an answer that breaks off isn't taken for a whole one (a station's still is, as far as it came); a server that stops taking data is given up after 10 s, where the TLS code tried for ever.
- **The pop-up's words for players** (`docs/popup-rows.md`): the sync brings them into an app's README, between the marks it has.
- **`tools/app/`** (new, copied to `lib/brickio/tools/` by the sync): `mbedtls.mk` (3.6.7, pinned, for every app), `fake_github.py` and `mksdlstub.py`.

## 0.7.7

**Taking it into an app:** nothing to change.

- **Closing an app with the iPad on no longer sets the clock link up again.** `ua_stop` turned the iPad off as the pop-up does, which gives the bottom port back to the clock link. An app that had already stopped its link (Columbia Street, Hi5, Jaffedrone and RadioScan do so first) was left with a new one while it closed, reading into the app as it went, and the link's USB gadget stayed on the port until an app with a link next started. Now `ua_stop` lets go of the port and leaves the link off, whichever the app stops first. Turning the iPad off in the pop-up gives the port back to the link, as before. `tests/test_ipadlink.c` is new (both ways of closing, and the pop-up's on and off, on a stand-in for the port). Not run on a Brick.

## 0.7.6

**Taking it into an app:** nothing to change. `safefile.h` is new (header only, nothing to compile).

- **A full or failing SD card no longer costs the settings.** `routing.txt` (`uar_save`) was written over in place, and `audio.txt` was replaced without looking whether its new contents had been written: with no room on the card, either could end up empty. Both now go to a `.tmp` first, every write is checked, and only a complete file takes the old one's place. `uar_save` returns 0 when it couldn't save, and a failed `audio.txt` is in the log, with why. They still don't wait for the card (a routing is saved on every step of a held button, on the thread that reads MIDI), so a power cut in the seconds after a change can lose the file, as before.
- **`safefile.h`** (new): that way of saving, for the apps' own files too; `flush` waits until the card has it, for a song.

## 0.7.5

**Taking it into an app:** nothing to change; ship `kmod/usb_f_uac2_bk.ko` and `kmod/usb_f_midi_bk.ko` beside the program (as `snd-usb-audio-bk.ko`) for the pop-up's IPAD USB row. `padnav.c` is new: compile it to take the shared controls. `plat.h` is new (header only, nothing to compile).

- **The iPad from inside the app** (`uaipad.h`, new, header only; the audio pop-up's **IPAD USB** row): OFF / RECORD / SAMPLE, no launcher or SSH. RECORD copies the app's output to the iPad (the interface keeps playing), SAMPLE makes the iPad the app's input; MIDI both ways in either (the "Brick" port midi.c opens). The iPad is a tap, never the app's device: an ARing between the app's audio thread and the iPad's own follows the two clocks, so an iPad that stops listening never stalls the app. The modules load from the working folder (`tools/brickio-sync.sh` copies them into the app's `kmod/`); without them the row isn't shown. The clock link is lent to the iPad and given back (`link_follow_resume`, new in `link.h`); ua_stop turns it off. The iPad's card is passed over in OUTPUT / INPUT. `tests/test_uaipad.c` is new (the gadget in each mode on a stand-in configfs, both taps through the ring). Not yet run on a Brick.
- **A Brick on an iPad** (`kmod/usb-gadget-bk`, new; `docs/ipad.md`): the bottom port as a class-compliant USB audio (UAC2) and MIDI device for an iPad, an iPhone or a computer, no driver on their side. TrimUI's kernel has no audio or MIDI gadget, so Linux 5.15's `f_uac2`, `u_audio` and `f_midi` come as two modules built for its 4.9 kernel (`usb_f_uac2_bk.ko`, `usb_f_midi_bk.ko`), and `brick-usb-device.sh up record|sample|midi` sets the port up: **record**, the iPad records the Brick; **sample**, the Brick samples the iPad; MIDI both ways in either, at the same time. Audio goes one way at a time: the port's controller driver, built into the kernel, has a single isochronous endpoint. 48 kHz by default, other rates, up to 8 channels as the 1024-byte packet allows. On the Brick the audio is the ALSA card `USBHost` and the MIDI the card `Brick` (brickio's MIDI opens it by itself). The Probe's folder carries the modules and the script; `make ipad-sd` (and each release) makes `BrickIO-iPad-USB.zip`, four launchers for the SD card (iPad USB Record, Sample, MIDI, Off, as MustardOS apps and NextUI paks) that set the port up and test it with `tools/ipad-test.c` (a tone to the iPad, 30 s from the iPad into a WAV, MIDI notes both ways, all logged), so it can be tested with only an iPad. Works on a Brick Pro (MustardOS) with an iPad over USB-C, bottom port: record, sample and MIDI both ways, no dropouts; the Brick still to run (`docs/ipad.md` has the test).
- **The Probe's bluebox tuning test** (`--bluebox-tune`, or Bluebox tuning on the home screen): for a 1010music bluebox with the metrics add-on, the numbers its firmware's latency settings are chosen by. Six stream starts at 64 x 3 (25 s each, 40 in full mode), a long hold at 64 x 3 (3 minutes, 10 in full mode, or `--secs`) and the host's buffer at 64 x 2, 128 x 2 and 256 x 3, on the driver it's on, the way the apps run it. Each run keeps the bluebox's 1.6 s feedback windows (its playback ring's low and high, its integrator, its feedback) and `pr_tune_analyze` says where the loop holds the ring, how a start reaches it (the first window, when it settles, how far it overshoots), how low and high it runs once settled, whether the loop hunts and whether the integrator sits at its limit (±40, ±300), and the bluebox's clock in ppm. The report's finding turns that into what each setting could be: PREFILL (where a start fills the ring against where it's held), GAIN (overshoot or slow settling), TARGET (how far it could come down and keep a packet above empty, or must go up), INTEGRATOR (at its limit), with the capture ring, the trims and the engine's load and busiest block (the room the routing firmware has). Files: `reports/<card>-tune-<date>.txt`, `<card>-tunesum-<date>.csv` (the runs, one a line) and `<card>-windows-<date>-<n>.csv` (each run's windows, beside its timeline). `tests/test_probe.c` checks the analysis on a settling start and on a loop that hunts. Not yet run on a bluebox.
- **USB MIDI off for one interface** (`midi@<vendor:product>=off` in audio.txt, or the audio pop-up's new USB MIDI row, shown for an output interface with MIDI of its own): brickio lets go of that interface's MIDI ports and leaves them closed (`midi_ignore` in `midi.h`), while other MIDI interfaces keep working. For the bluebox on the Brick: with its MIDI port open (even with nothing coming in) the Brick's audio stalls 60-80 ms, through either hub and connected directly (Probe reports, 2026-12-16); its audio alone runs clean. `tests/test_midi.c` and `tests/test_uapanel.c` check it.
- **The newer driver: a stop that never ends, and low-latency off** (`kmod`): a stop whose transfer the Brick's EHCI never gave back (a bluebox's feedback endpoint, behind a hub) froze the process in the kernel (`usb_kill_urb` waits forever). Now, after a second, that transfer is left to the controller, the endpoint refuses to start until set up again, and the start fails instead. `lowlatency` is writable at run time, and the Probe's new **Low latency** row (`--no-lowlatency`) runs the newer driver without it: the transfer records showed the gaps there were the driver's own output queue running dry (1 to 2 ms deep in low-latency mode) and the ~62 ms restart after, not the USB. `prebuilt/` rebuilt.
- **The newer driver's record of its transfers** (`kmod`, `trace`, `src/bktrace.c`): when each audio and MIDI transfer was sent and came back, for any interface on the newer driver. The Brick's kernel has no usbmon, so the Probe turns it on for each run on the newer driver and reports, per endpoint, the longest wait for a transfer to come back, and for each audio gap which endpoint went quiet first (`<card>-urbs-*.txt` holds every transfer around each gap). `prebuilt/` rebuilt.
- **The newer driver's MIDI input transfers** (`kmod`, `midi_in_urbs`, 1 to 7, writable at run time): how many it keeps queued on a MIDI IN endpoint while a port is open (Linux 5.15 queues 7). BrickIO now loads it with 1: on a Brick with a bluebox sending MIDI clock, 7 stalled the audio for ~65 ms at a time at small buffers (hw: linked 96 x 2, 64 x 2, 64 x 3), and 1 ran those clean (64 x 3 clean over 30 s, 11.8 ms round trip). The Probe sets it for its runs (`--midi-urbs`, MIDI in URBs on the home screen; "as it is" now means the driver's own 7, written each time it loads). `prebuilt/` rebuilt.
- **What a stall is, in the Probe** (with MIDI clock on): two threads above the audio's priority wake every millisecond, on the audio's core and on the USB interrupt's, and the report says how late they came, with when; and the interface's USB transfers (usbmon) from 0.3 s before each audio gap to its end are written to `<card>-stalls-<date>-<n>.txt`. On time through a gap: the cores were free and the USB transfers came back late; late with it: a core was held.
- **MIDI clock beside the Probe's runs** (`--midi-clock read|send|both`, or MIDI clock on the home screen): on the interface's own MIDI port (its raw device, `/dev/snd/midiC<n>D0`), each run reads the clock it sends (counted, its tempo and longest gap) and/or sends clock at 120 BPM (START first, STOP last), as an app synced both ways would. The report says so for each run, the bluebox timeline has the clocks so far on each read, and the tuning summary has them per run: a test of whether MIDI clock on the same USB device makes the audio drop.
- The bluebox timeline keeps the raw words too: the playback ring's write and read pointers, its alt setting and running flag, the window's silent blocks and drops, the integrator; and starts at 0.1 s, not 0.5 s, so a stream's start is in it.
- **NextUI, beside MustardOS** (`plat.h`, new): which firmware the app runs on (MustardOS by `/opt/muos`; NextUI by the `IS_NEXT=yes` its MinUI.pak exports, or that pak on the card; else TrimUI OS), its Wi-Fi script and its board. The audio mode (`tune.c`) stops and starts Wi-Fi through the firmware's own script: MustardOS's network script as before, or on NextUI (and TrimUI OS) the stock `/etc/wifi/wifi_init.sh`, as NextUI does itself; without one, Wi-Fi is left on and the note says so. The log's SYS line names the firmware (`NextUI`) and the board (NextUI's `DEVICE`: brick, brickpro, smartpro), and the wrong-build HINT works there too. PipeWire's let-go (`pwfree.h`) does nothing on NextUI, which has no PipeWire (no `wpctl`), as before on TrimUI OS. `tests/test_plat.c` is new and `tests/test_tune.c` runs the audio mode as on NextUI. Not yet run on a Brick under NextUI.
- **BrickIO Probe as a NextUI pak:** `make app-nextui` makes `build/BrickIO-Probe-nextui.zip` (`Tools/tg5040/BrickIO Probe.pak`, with `launch.sh`: unzip it at the card's root); each release carries it beside the `.muxapp`. With no game-controller mapping for the pad (NextUI has none for the Brick's), the Probe reads the raw buttons as the firmware numbers them (NextUI: B 0, A 1, Y 2, MENU 8; MustardOS's muOS-Keys: B 4, A 5, Y 7, MENU 14, a Brick Pro's one higher) and the D-pad's hat.

- **The routing page: a lane that is always in the mix** (`UAR_LANE_MIXED`). Where the app makes the mix itself and copies a lane out of it (RadioScan's voices and morph, Hi5's and Jaffedrone's stems), the lane can't leave the mix: on an output of its own it stays in it, and the page doesn't show IN MAIN MIX.
- **One control scheme for every app** (`padnav.c/h`, new). RadioScan, TrimFX and Jaffedrone each grew the same front-panel controls by hand: the D-pad moves, X / B change the selected thing (held, they repeat, speed up after 1.5 s and take bigger steps after 12 repeats), hold L2 for fine steps (a lone L2 tap stays the app's), A presses, Y rolls the dice. `padnav` is that scheme once: the app passes its buttons with the time and gets back MOVE, CHANGE (with its speed: FINE, NORMAL, COARSE), PRESS, DICE, TAP (L2 or START let go with nothing pressed under it) or BUTTON, each with the modifiers held, so the app's own combos (START + up, R2 + X) stay its own. `pn_step_int` / `pn_step_float` turn a CHANGE into a value the same way everywhere (an int's coarse step is a 32nd of a range over 30; a float's fine step a fifth, coarse five times). `pn_list_move` walks a list past its headers. `PnPlace` keeps the page and the row and column on each page for the next start, in the app's own settings file (`place.` lines) or one of its own. `PN_HINT` is the footer line.
- **The built-in driver, when it's chosen, really is the one in use.** The newer driver keeps the interfaces it took until they're unplugged or the Brick restarts, and nothing handed them back: an app set to `driver=builtin` (or `driver@<vendor:product>=builtin`, `<APP>_DRIVER=builtin`, or turned off by `driver-off.txt`) after a run with the newer driver said "the built-in one" in its log but ran on `snd-usb-audio-bk` (found on NextUI: Conduit's log showed `card 1 on snd-usb-audio-bk` under `driver=builtin`). Now those interfaces go back to `snd-usb-audio` first (`kd_give_back`, which now follows the per-interface choice too), and the log says so. `tests/test_kdrv.c`: an interface wanted on the newer driver stays; one set to the built-in driver goes back.
- **Fixes from a code review** (2026-12-23): a Brick link (`blinkio.c`) whose reader thread couldn't start no longer closes its transport twice (blinkauto closed it again: a double free) or waits 3 s for threads that never ran; `bla_peers` can't read a session the manager is freeing (it's counted as a reader, like the audio thread); a relayed MIDI clock no longer skips the wrong port after another port is unplugged (`midi_ports_gen`, new in `midi.h`: port numbers move when a port goes, and this says when); with the iPad on, an interface at another rate (UA_RATE_DEVICE) now restarts the iPad's gadget and stream at that rate too, where they stayed at the old one (constant dropouts).
- **Simpler and lighter** (2026-12-23, nothing to change in an app; `monotime.h` is new, header only): DUPLEX's own sample conversions (hw:, the default way) run one loop per format and round inline, where every sample of every channel made a library call (`lrintf`) on the Brick; the input ring copies straight through when it's in step on a whole frame (exact mode) instead of interpolating; the MIDI reader no longer asks the card about ports it already has open every two seconds; the clock thread takes the app's lock every 50 ms while following, not every millisecond; the audio pop-up reads the status once a frame (not once a row) and asks the card's files about USB MIDI once a second; an iPad stream whose gadget rate doesn't change follows a new rate without re-plugging; one monotonic clock, one `<APP>_*` lookup, `bl_stop` safe for a part-started session.

## 0.7.4

**Taking it into an app:** nothing to change. `samplefs.c` is new: compile it for the shared sample files. `uaroute.c` is new: compile it to use the routing page. An effect app that wants the clock's beat (not only its tempo) adds `mcbeat.c` to its build.

- **The routing page (`uaroute`): one routing for every app.** TrimFX's ROUTING page, made general. The app names its lanes (modules, voices, tracks, breaks, strings) and what each can do; for each lane the page sets IN (off, from the lane before, the main input, a pair or one channel), MONO IN (MISO or mono out), OUT (on to the next, the main mix, a pair or one channel) and whether a lane on its own output stays in the main mix. It has presets (chain, parallel, mix only, pairs, stems, or the app's own) shown as CUSTOM when none match, a row for the audio pop-up that shows the preset and opens the page, and `routing.txt`, one line a lane. For the audio thread, `uar_resolve` makes the plan for the interface of the moment: an input not there is silence, an output not there goes into the mix, half a pair is one channel, and nothing is written past `out_ch`. `uar_take` / `uar_put` do the copies, and `UarBox` / `UarFollow` hand a change over without locks, dipping the sound for 10 ms around it. Nothing changes for an app that doesn't call it. See `uaroute.h` and integrating.md, 4e.
- **Sample files, the same in every app** (`samplefs.c/h`, [docs/samples.md](docs/samples.md)): a sample is `<NAME><tail>.wav`, the name A-Z, 0-9 and '-' and the tail what the app keeps after it (`_2BAR`, `_t1`, `_mix`); folders sit one deep under the app's samples folder and are named the same way, + NEW starting at SAMPLES1; a name taken there becomes NAME-2, and a move never overwrites. `sfs_list_wavs` lists the WAVs in a root and its folders (by name or newest first), and `sfs_pick_scan` / `sfs_pick_open` / `sfs_pick_result` open the name pop-up on a root's folders and give back the name and the folder's path, making a new one. Columbia Street's breaks and recordings and Conduit's takes use it.
- **`mcbeat`: a beat position for the musical clock to follow, for an app with no sequencer of its own** (an effect: TrimFX). `mclock` already held every sequencer app's phase to a clock and put it back on the downbeat at START; an effect only took the tempo, so its tempo-synced LFOs, delays and repeats ran at the right speed but anywhere in the bar. `mcb_host()` is a `ClockHost` made of atomics (no lock to share with the audio thread); `mcb_block(frames, rate)` gives the audio thread the position at each block's start in 16th notes, or -1 while no clock leads (the app's LFOs then run free, as before), and `mcb_phase(pos, sixteenths)` where a cycle is. The clock's START puts it on the downbeat as heard; STOP and a clock gone quiet let it go. `tests/test_mcbeat.c`: within a 128-frame block of the leader's beat (mean under 1 ms) at 120 BPM with 1 ms of USB jitter, and through a tempo change.
- `docs/integrating.md` says what the apps share for the clock and the transport: one START button, MIDI START / STOP followed (or not, by a setting), the clock's START on the downbeat.

## 0.7.3

**Taking it into an app:** nothing to change. `UapRow` has a sixth field, `flags`: rows written with five fields still mean what they did (0), though `-Wextra` without `-Wno-missing-field-initializers` now warns about them. `namepop.c` is new: compile it to use the name pop-up.

- **The audio pop-up folds the app's detail rows under a one-press preset.** An app's own rows had grown to eight or twelve (Columbia Street's outputs, HI5's voices), so the pop-up scrolled. A row flagged `UAP_ROW_FOLD` (MULTICHANNEL, say) now heads the `UAP_ROW_DETAIL` rows after it: they're hidden until A on it opens them, and A folds them away again. Its value says "(A: show 6)" or "(A: hide)"; the detail rows are set in by two characters. `uap_preset_value` and `uap_preset_adjust` make the fold row a preset: left / right step through a list (OFF, STEMS, MIX ONLY ...), each applied at once, and the row shows CUSTOM when the detail rows match none. See `uapanel.h` and integrating.md, 4d.
- **The name pop-up** (`namepop.c/h`): name a sample and choose its folder, the same in every app. NAME opens an on-screen keyboard (A-Z, 0-9 and '-', so the name is always a safe file name; L1 / R1 move the cursor, B and Y delete, START is done), FOLDER steps through the folders the app offers and + NEW FOLDER (named on the same keyboard), then SAVE or CANCEL. Drawn through the same `UapDraw` as the audio pop-up. It touches no files: the app renames and moves with `np_result`. `np_fit` makes any name fit.
- **The Probe writes only buffers the apps take.** At 44.1 kHz (an interface without 48 kHz) it tried 45 and 90 frames, a packet and two, and A wrote the period the interface gave, whatever it was. The apps take powers of two and whole 48 kHz packets (48, 96, 192 ...), so they left those `auto@` and `periods3@` lines out without a word, and the next save deleted them. The Probe now rounds a packet's frames up to the next buffer the apps take (48 and 96 at 44.1 kHz), and A writes the period the interface gave only where the apps take it, else the one asked. The rule is one function now, `uad_valid_buffer` in `uadev.h`, for both.
- The apps log an `auto@` or `periods3@` line they leave out of `audio.txt`.
- `driver=built-in` and `driver@<vendor:product>=built-in` are read as `builtin`. Before, the general `driver=built-in` chose the newer driver. The Probe's report now names the line A writes: `driver@<vendor:product>=builtin` or `=new`.
- `BRICKIO_VERSION_NUM` says 703. It stayed at 700 through 0.7.1 and 0.7.2.
- The log no longer says "the built-in one (chosen on the audio pop-up)" right after saying interfaces moved to the newer driver.

## 0.7.2

**Taking it into an app:** nothing to change.

From both rounds of Probe reports, in the apps:

- **Known interfaces start where their reports found them:** AUTO on the direct path starts at the buffer that ran clean long, and 3 periods are queued where 2 ran dry. The MCHStreamer ADAT gets 64 frames, with 3 periods up to 256. The MixPre-6 II gets 64 frames, 3 periods up to 64. The bluebox gets 128 x 2. The OP-Z gets 128 x 3. What `audio.txt` keeps for an interface (`auto@`, `buffer@`, `periods3@`) and `<APP>_BUFFER` / `<APP>_PERIODS` still win, and AUTO still grows from there. Any other interface starts at 64 x 2, as before.
- **Interfaces with sub-millisecond packets stay on the built-in driver for now.** These are high-speed interfaces whose packets come more often than every millisecond, such as the MCHStreamer and the MixPre-6 II's USB 2 mode. The newer driver couldn't open them before this release, and its fix hasn't run on a Brick yet. The log says so; `driver@<vendor:product>=new` moves one anyway. The OP-Z, the bluebox and the MixPre's USB 1 mode use 1 ms packets and stay on the newer driver.
- **The clock source** (`uaclock.h`, header only): an interface with more than one clock runs on the source chosen for it. That is `clock@<vendor:product>=<source>` in `audio.txt`, or the pop-up's new CLOCK row, shown for such an interface; for the MCHStreamer, `internal` or `adat`. It's set before the streams open and after a hot-plug, and checked once they're open: a source that isn't locked (an ADAT clock with nothing on the ADAT input) is logged as an ISSUE and shown (`UA_NOTE_CLOCK`, and NOT LOCKED on the CLOCK row). `ua_clock` and `ua_cycle_clock` are new. Apps that loop over the notes up to `UA_NOTE_REOPEN` miss this one: loop up to the new `UA_NOTE_LAST` instead.

From the first Probe reports (a bluebox through a hub and directly, a MixPre-6 II, an OP-Z):

- The apps take buffers of whole USB packets: 48, 96, 192 frames (and 1.5 times any larger power of two), set by the Probe, in `audio.txt` or on the pop-up's BUFFER row (which now steps AUTO, 32, 48, 64, 96, 128 ...). A USB interface's position moves a packet (48 frames at 48 kHz) at a time: the MixPre-6 II ran 48 x 2 clean for 30 s twice, where 64 x 2 failed both long runs. AUTO grown from a buffer of whole packets stays one (48 -> 96 -> 192). AUTO still starts where it did.
- PipeWire is asked again, for up to 3 s, when an interface just plugged in isn't in its device list yet (the MixPre-6 II's first probe ran nothing for that).
- The Probe:
  - tries 48 x 2, 48 x 3, 96 x 2 and 96 x 3 (at 48 kHz; a packet's frames at other rates) in place of 32, which never started on a high-speed interface (an I/O error after 10 s on the MixPre-6 II; the OP-Z stopped answering and was killed). 32, and 48 on a full-speed interface, only with risky runs allowed;
  - says the period the interface gave where it isn't the one asked ("32 frames" was 48), and A writes that one;
  - runs the other driver's best long, the way the apps would run it there, and makes that the choice when it ran clean with at least half a millisecond less (the OP-Z: 19.3 ms on the newer driver against 39.2 on the built-in), A then setting `driver=` for the interface;
  - "won't start on the newer driver" only when a way never started there, not when one size failed on both drivers;
  - a run where the bluebox lost packets (its metrics add-on) isn't clean, whatever the Brick saw;
  - the firmware test names its BEST (either driver), and A can apply it;
  - says how each interface is connected (directly, or through a hub, which, on which controller; a full-speed interface on a high-speed hub goes through the hub's translator), and keeps it in each run's key: a firmware test is compared only with one connected the same way, and the journal's keys say it too. The bluebox did much better through a hub (the high-speed controller) than directly (the full-speed one);
  - the host controller's schedule says when the high-speed controller's isn't there, so the full-speed one's isn't taken for it
- A debug diagnosis run (2 s) and the cable check are never a choice
- The newer driver (`kmod/snd-usb-audio-bk`, rebuilt), from the second round of reports (the MCHStreamer ADAT, the MixPre-6 II in More channels mode, the bluebox):
  - opens high-speed interfaces' streams: every open of one failed with `Invalid argument` (a rule of 5.15's that 4.9's ALSA core refused, with no message), so the MCHStreamer and the MixPre-6 II's USB 2 mode only ever ran on the built-in driver. Full-speed interfaces (the bluebox, the OP-Z, the MixPre's USB 1 mode) weren't affected;
  - a stop whose USB transfers don't come back within a second (the bluebox through a hub, after its stream had stalled) no longer faults the kernel when the stream starts again: those transfers are cancelled first.
  An app or Probe that already loaded the older module this boot keeps using it: restart the Brick once after updating. The Probe still skips the newer driver for an interface it got stuck on before (the bluebox): Y on the home screen, or `--forget`, tries it again
- The Probe doesn't count xruns in a run's first half second, the streams settling (the gaps there already weren't): the high-speed interfaces' first start often has one or two and then runs on clean. They're shown ("1 xrun at the start: not counted"; `xruns_start` in the CSV). The MCHStreamer's 48 x 3 and the MixPre-6 II's 48 x 2 (USB 2 mode) failed their long runs on those alone
- The Probe's "won't start on the newer driver" says the kernel said nothing when it didn't, rather than pointing to messages the report hasn't
- The bluebox's playback packets it counts as missed are reported as packets the Brick didn't send (the Brick's driver, not the bluebox), and those away from any dropout are counted: each is about 1 ms of silence, a click no xrun shows (`bb_out_missed_alone` in the firmware test's CSV)

## 0.7.1

**Taking it into an app:** nothing to change.

- The Probe on a multichannel interface:
  - each run uses the channels the interface carries at that run's rate (an ADAT interface: 8 at 44.1 / 48 kHz, 4 at 88.2 / 96), where it used the most at any rate, and its runs at 96 kHz failed;
  - each way on the ALSA PCM device with the most channels (uadev.h, as the apps do), not always the first;
  - the inventory shows each way's channels by rate when they differ, and each run in the report says its channels (and PCM devices, past the first)

## 0.7.0

**Taking it into an app:** nothing to change.

- From the review before release: an interface plugged in at another rate (UA_RATE_DEVICE) gets its own buffer; PipeWire is asked to let go of an interface whichever of its PCM devices it holds; every-channel input through SDL keeps room for 4096-frame buffers (8 channels: 16384 frames); a Probe run that didn't compare the drivers keeps the driver chosen for the interface before; an older setting under a name many interfaces share ("Device", "Audio") isn't given to another interface; after a USB configuration change, every USB card is waited for; a PipeWire device with a ':' in its name no longer ends wpctl's list
- From a review of the rest of the library:
  - DUPLEX never waits on the interface for more than a tenth of a second at a time: an interface that stops answering no longer holds the app's main thread for ALSA's ten seconds when the audio is reopened, and is taken as gone after two seconds of nothing;
  - a quit by SIGTERM (MustardOS ending the app) no longer counts as a crash for the newer driver's safety net (`driver-off.txt`), when the app has no SIGTERM handler of its own;
  - AUTO grows to the next of the buffers (from a buffer matched to an odd period, a step that the next start accepts), never past the largest;
  - stereo output never passes a NaN to the interface (silence, as the multichannel and native paths already did);
  - the USB interrupts moved to the audio core are always put back (past the fourth, they are left where they were);
  - the low-latency note looks at every stream file of the interface for implicit feedback;
  - the cable test's frame count in the log is right at high rates
- The Probe app no longer quits at once when opened from the MustardOS menu: the menu passes the launcher its own arguments, which the launcher handed on and the probe refused. The launcher keeps them for the log only, and the probe ignores arguments it doesn't know. `probe.log` now says how far startup got, and names the step if the probe crashes.
- The Probe, after its first runs on the Brick (a bluebox and an RK006):
  - each interface's runs are its own: the best setting for one interface is no longer tried on the next;
  - an interface without both audio input and output (MIDI only, say) is described, and not run;
  - risky runs (below one USB packet) always come last, after the report, even when allowed;
  - after a run gets stuck in the kernel, the probe no longer changes the driver (that waited on the stuck device and froze the Brick): it writes the report and stops;
  - on the newer driver, when hw: linked won't start, the debug re-run now happens when that driver is the one compared too, and the buffer sizes of hw: unlinked (the low-latency candidate) are run when it starts.
  - the best clean size of the newer driver's hw: unlinked gets a run as long as the confirmation;
  - the kernel's messages in the report leave out the Wi-Fi going down, and keep whole lines only.
  - the debug re-run of a hw: way that won't start on the newer driver now happens (it was taken for the run it repeats, and skipped); the finding says when hw: unlinked runs with low-latency playback while hw: linked won't start.
- **Interfaces it was never tested with** (`src/uadev.h`, new, header only: nothing to add to an app's build):
  - **each setting read as it is:** the channels and rates of every alternate setting of every PCM device, together (an
    interface may run 8 channels at 48 kHz but 4 at 96, or have its inputs on a second PCM device), where before only the
    first stream's most channels and first rates were read. The direct path opens the most channels the rate allows, on the
    PCM device that has them (`DxConfig.dev_out` / `dev_in`, `DEV=n`);
  - **settings by the interface's USB identity:** `audio.txt` keeps an interface's buffer, AUTO's size and its third period
    under `vendor:product` (`auto@0926:0206=64`), not ALSA's card name, which many interfaces share ("Device", "Audio").
    Older lines by card name are still read, and moved to the new key at the next save. `UaStatus.key_out` gives it;
  - **any rate:** `UaConfig.rate` takes 8 to 384 kHz (it took 44.1, 48, 88.2 and 96), or `UA_RATE_DEVICE`, the
    interface's own (48 kHz if it runs it, else the one it runs nearest), for an app that runs at any rate: told by
    `UaConfig.rate_changed`, before audio starts at it (also when a hot-plug changes it); `<APP>_RATE` chooses one then.
    The buffers scale with the rate (AUTO starts at 128 frames at 96 kHz, the same time as 64 at 48; up to 4096);
  - **every channel to the app:** `UaConfig.process_mc` gets all the input's channels and makes all the output's (up to
    32 each way on the direct path, 8 through SDL), instead of `process`'s one stereo pair. The ring between two streams
    (`aring.c`) holds up to 8 channels in the same memory (`ARing.ch`, `AR_ALL`);
  - **a USB configuration with more channels:** the MixPre-6 II starts in its USB Audio 1.0 configuration (2 in / 2 out);
    its 2.0 one has 8 in / 4 out. `usbconfig@<vendor:product>=<n>` in `audio.txt`, or `<APP>_USBCONFIG=more` for any
    interface, moves it there as the app starts (and when it's plugged in). Off unless asked: the Probe tests it first;
  - **the driver for one interface:** `driver@<vendor:product>=new` or `=builtin` in `audio.txt`, over the general
    choice: the newer driver can stay on for one interface and off for another (`kd_filter`).
- The Probe writes what it found by the interface's USB identity, with the better driver for it when it ran both (or the
  built-in one, when the newer one froze the Brick with it), and the configuration it ran in. Its **More channels**
  setting (`--more-channels`) moves an interface to its configuration with more channels for the test, and back after;
  the home screen and the report say when an interface has one.
- **PipeWire letting go of an interface, for the apps** (`src/pwfree.h`, header only: nothing to add to an app's build): when MustardOS's PipeWire has a USB interface open as the system's sound (a MixPre-6 II did), the direct path couldn't open it and the app fell back to the shared path, ~18 ms more, saying only `DIRECT failed`. Now `usbaudio.c` asks PipeWire to let go before DIRECT or DUPLEX opens it (WirePlumber's `wpctl`: the device's profile off, the one it had written to `pipewire-off.txt` first), logs it (`AUDIO PipeWire had card 1: asked to let go ...`), and gives it back when the app ends: by `ua_stop` or at exit, by a small giver process if the app crashes or is killed, and from `pipewire-off.txt` at the next start if the Brick froze. `<APP>_PIPEWIRE=keep` leaves it to PipeWire. The Probe uses the same code.
- The Probe reports the microSD's activity during each run (reads, writes, how long it was busy, from `/sys/block/mmcblk0/stat`), and keeps the microSD's kernel messages (mmc0) that the Wi-Fi filter used to drop with the Wi-Fi's (mmc1).
- The Probe's finding now keeps what its runs had to say (a driver it didn't try because it froze the Brick before, an interface it couldn't test and why): writing the report wiped those lines before.
- The Probe, with an interface MustardOS's PipeWire keeps open as the system's sound (the MixPre-6 II): it asks PipeWire to let go of it for the test (WirePlumber's `wpctl`: the device's profile off, the one it had noted in `pipewire-off.txt` first) and gives it back when the probe ends, or at its next start if it never ended. `--keep-pipewire` leaves it alone. The device is found by its ALSA card number (`wpctl inspect` of each device `wpctl status` lists, then `pw-dump`), not by its name: on the Brick, `wpctl status` didn't list the MixPre under its own name, and nothing was let go. When none is found, the report says what wpctl listed.
- The Probe, with an interface another program has open (a MixPre-6 II whose output PipeWire held): it waits up to 8 s for it to be let go, then names the program holding it, on the home screen and in the report, and says why nothing ran (it said nothing before). A 3-byte feedback endpoint whose usage bits say "data" (common in UAC 1) is no longer taken for implicit feedback.
- The Probe no longer loads the driver it compares (the newer one) for an interface it froze the Brick with before: a run on it that never ended, or got stuck in the kernel, keeps the whole driver out until Y (or `--forget`) clears the journal (a freeze at a risky size below one USB packet still skips only that run). With a custom bluebox firmware, the newer driver froze the Brick three times in a row, on a different run each time.
- The Probe's **firmware test** (a setting on the home screen, `--firmware` on the command line), for tuning an interface's firmware: a fixed set of runs on both drivers (30 s each, or 90 s in full mode), labelled with `firmware.txt` in the app's folder. Each run adds the interface's feedback as ALSA sees it (mean, spread, range), its clock against the Brick's (ppm), every stall and xrun with its time (and their period when regular), usbmon's count of the packets, their sizes and errors each way, and the USB controller's periodic schedule (each where the kernel has it). The report gives the fixed delay (the round trip less the host's buffers) per driver, and `<card>-fwsum-<date>.csv` sums the test up and is compared with the previous one. The runs' CSV gains the feedback, ppm and stall columns.

- **BrickIO Probe** (`probe/`, new; `BrickIO-Probe.muxapp` in the release): a MustardOS app (and a command
  line, `brickio-probe --cli`) that tests the USB audio interface plugged in and finds its best settings:
  - **the inventory:** the interface's USB descriptors decoded (UAC 1 / 2, clock sources, the output's sync
    type and feedback or implicit feedback, terminals, feature units, MIDI jacks), its speed, the driver on
    each interface, ALSA's stream files, what ALSA accepts each way (formats, access, channels, rates, period,
    buffer and periods ranges, flags), its mixer controls with their values, its MIDI ports; and the Brick
    (kernel, processor and governor, idle states, memory, real-time limits, sound servers, the USB controllers'
    interrupts and cores, the newer driver's parameters, every USB device and its interfaces' drivers)
  - **a cable check**, then **the matrix**: the four ways of opening it, 512 to 32 frames with 2 and 3 periods,
    44.1 / 48 / 96 kHz, the same on the other driver, and the best run long to confirm it. Each run in its own
    process (a hang or crash takes only that run: killed when it stops answering; stuck in the kernel, the rest
    of the card's runs are skipped), with xruns, periods missed, late callbacks, the longest gap, how long
    opening and closing took, whether 5.15's low-latency playback was on, the kernel's messages during it, and
    the round trip: measured by clicks through a loop cable, or estimated
  - **why `hw:` won't start:** a native way that fails on the newer driver is run again with its debug
    messages on (dynamic debug), and what the kernel said goes in the report
  - **a journal**, written before and after each run (to the card, synced): a run that froze the Brick is
    known at the next start, skipped, and named; **risky settings** (below a full-speed interface's packet)
    are off by default, and run last when allowed
  - **the report** (`reports/<card>-<date>.txt` and `.csv`), the finding on the screen, and A writes the choice
    into every app's `audio.txt` (`auto@<card>=`, `buffer@<card>=` where there is one, `periods3@<card>=`)
  - `tests/test_probe.c` (new): the descriptor decoder on a bluebox-like interface and implicit feedback, the
    click's round trip found to the frame at 32-256 frames and with noise, the pick and the safer pick, the
    journal, `audio.txt`. `make probe`: the whole probe against ALSA's null device (CI runs it)
- `DxConfig.way` and `.any_period` (new, at the end: 0 as before): one way of opening only, and a period below a
  full-speed interface's packet when asked for (the probe's); `dx_linked`, `dx_way`, `dx_way_name`.
- `kd_give_back` (new): the interfaces from the newer driver back to the built-in one.

## 0.6.2

**Taking it into an app:** nothing to change.

- **Full-speed interfaces never run below one USB packet.** A USB 1.1 interface (the 1010music bluebox, the
  RK006: "full speed" in `/proc/asound/cards`) sends one packet a millisecond, 48 frames at 48 kHz. At 32
  frames (0.67 ms) a period is shorter than a packet: the bluebox stopped the sound and froze the Brick as it
  opened. DUPLEX now runs such an interface at a packet's worth at least, as a power of two (64 frames at
  44.1 / 48 kHz, 128 at 96 kHz), and logs it (`DUPLEX: desktop is a full-speed USB interface (a packet a
  millisecond): 64 frames a period, not 32`). A high-speed interface keeps 32. (`dx_full_speed_in`,
  `dx_packet_frames`, new; `test_duplex`.)
- **`hw:` isn't tried again on a card that wouldn't start on it.** The bluebox refuses the native way at its
  start every time (`hw: start: Broken pipe`), and each reopen (a new buffer) tried it again: one more open and
  start of the interface on the newer driver's low-latency path, which had never run on a Brick. Once it has
  failed at the start on a card, the rest of the run goes straight to `plughw` (`DUPLEX: hw: not tried on
  desktop again`). A failure in the setup (a format the interface lacks) doesn't count.

## 0.6.1

**Taking it into an app:** an app that passes brickio's latency to the audio clock while the sound runs
(Columbia Street's `bio_latency`) calls `aclock_set_latency` for every change after the first, not
`aclock_init` ([docs/integrating.md](docs/integrating.md), section 3). Nothing else to change.

- **DUPLEX starts on more interfaces.** `dx_start` tries native (`hw:`), then `plughw`, each with the two
  streams linked and then not, and keeps the first that starts. Before, a refusal at the start (the
  1010music bluebox at 48 kHz: "could not start the streams") went straight to two streams. Each way that
  failed is logged with the step and ALSA's own error (`DUPLEX: before this way, hw: start: ...`), and so is
  the whole list when none starts.
- **A converted rate on whole periods.** When ALSA converts the rate (H3000's 44.1 kHz on a 48 kHz
  interface), the period is one that is whole frames at both rates: 147 frames (160 at 48 kHz), 294...
  128 frames were 139.3 at the interface, rounded to 140: ALSA refused the period ("input: Invalid
  argument") and the two streams that followed ticked at different rates (343 calls a second of 128 frames
  where 344.5 were needed: a dropout counted every 2-3 s). An interface that won't take the buffer's size
  is asked for the number of periods instead.
- **A steady latency figure.** With two streams `ua_status` reported the input cushion's level at that
  instant, a saw-tooth a capture buffer deep: the figure jumped by a buffer several times a second, the log
  had a LATENCY line for each (8,700 in 12 minutes), and an app timing its clock out by it restarted its
  audio clock as often. It now reports the level the ring holds (`ARing.target`). DUPLEX's measurement
  (`dx_held`) is averaged. `UaStatus.in_ms` / `out_ms` (new) give the two parts.
- **`aclock_set_latency`** (new): a new latency taken gradually (1/64 of the time going by), the heard
  position never jumping or stalling. `test_aclock` (new): the old way (`aclock_init` on each change) moved
  the position unevenly, steps of 0.04 to 0.13 where 0.043 is even; this way within 5 %.
- **Whether 5.15's low-latency playback is on** (`kd_lowlat`, new). Once the playback has started, an
  AUDIO line says so, or why not: `driver: card 1 on snd-usb-audio-bk, low-latency playback ON (written with
  writei, RW_INTERLEAVED)`, or OFF with the reason: the built-in driver, the module's `lowlatency=0`, implicit
  feedback, or the card written by mmap (`MMAP_INTERLEAVED`; ALSA's plug layer does that when it converts the
  format, which an interface that takes only S24_3LE, like the bluebox, needs). Read from the card's
  `hw_params`, `stream0`, its driver in `/sys` and the module's parameter. `test_kdrv` checks each case.
- **The log:** LATENCY as the path opens or changes, then only when it has moved by a period, at most every
  10 s; with an input it says the two parts (`round trip ~12.3 ms estimated: in 6.9 + out 5.3`). SUMMARY
  adds the run's range. The path line names the period DUPLEX runs (147, not the 128 asked).

## 0.6.0

**Taking it into an app:** nothing to change; `blocktime.h` is header only. A synth or sampler moves its MIDI
to the audio thread to have every note on its own frame (`ua_block_time` + `midi_poll_block`,
[docs/integrating.md](docs/integrating.md), "Notes on their own frame").

- **MIDI on its own frame** (`midi_poll_block`, `ua_block_time`, `blocktime.h`, new). Each audio block stands
  for the stretch of time that has just ended (on the direct thread, as the input's period came in), steadied
  across callbacks so the scheduler's and SDL's jitter don't move it, while it follows the interface's clock.
  The audio thread takes the messages that arrived in that stretch, each with the frame it falls on, so every
  note is heard a fixed time after it was played: a block plus the output's latency. Taken at the start of
  whichever block comes next, as before, a note moved by up to a block (and a screen frame more from the main
  thread). Simulated at 64 frames with 0.3 ms of wake jitter: the note-to-sound time varies by 0.7 ms, 1.9 ms
  before. `tests/test_blocktime.c`; `test_midi` takes a note through the real reader.
- **A quit without `ua_stop` is no longer taken for a crash.** `ua_pin` registers an exit hook (this process
  only, not a child it forks): a normal exit, a return from `main` or `exit()` from a menu, puts back what
  `ua_stop` does and marks the newer driver's run clean. Before, such a quit left `driver.run` and the next start
  wrote `driver-off.txt` and turned the newer driver off. A crash or a kill still never reaches it, so the
  safety net still catches those.
- **After a crash, the USB settings are put back too.** The audio mode's keeper put back what it changed itself,
  but the USB controller's interrupt and the interface's autosuspend (`rtsys.h`, set as the interface opens)
  were put back only by `ua_stop`. Now `usbaudio` tells the keeper about them (`tune_remember`, new), so they're
  put back however the app ends. The autosuspend setting is put back by `ua_stop` too (it wasn't before).
  `test_tune`: an app that moves them, then crashes.
- **Under the audio mode, the MIDI and clock threads above PipeWire.** The audio threads went to 90-92, above
  MustardOS's PipeWire (88), but the MIDI and link readers (70) and the clock threads (45-60) stayed below it.
  Under the audio mode they now run at 89 (`rts_prio`, through a weak reference to `tune_on`, so a module built
  without `tune.c` still links and keeps its own priorities). A priority of 0 (off) stays off.

## 0.5.0

**Taking it into an app:** compile `uapanel.c` beside `usbaudio.c` and give it two drawing functions (fill a
rectangle, a line of text in the app's own font) and its colours. Pass MENU's presses and releases to
`uap_menu_press` / `uap_menu_release` and call `uap_menu_tick` each frame: a hold opens the pop-up, a tap is
the app's (quit, now on release). While `uap_is_open()`, buttons go to `uap_button` and the page is drawn
under `uap_draw`. Call `ua_settings(path)` before `ua_pin` if the app keeps `audio.txt` somewhere other than
its working folder. Show `UAP_HINT` in the footer.

- **The audio pop-up** (`uapanel.c/h`), the same in every app, its rows named and its buttons as HI5's own AUDIO
  pop-up (left / right or Y / X change a row; `uap_toggle` for an app's own combo, as HI5's R2 + SELECT): output and input (AUTO or by name), the
  channel pair of a multichannel interface, the buffer, the latency test, the audio mode, the driver, Wi-Fi
  (where the audio mode manages it), and the app's own rows under its heading (`uap_set_rows`). Below them,
  what runs: the path, the hardware's format and period, the latency, dropouts, underruns, real-time.
- **Kept for the next start:** every choice goes to `audio.txt` as it's made. New in it: `tune=` and
  `driver=` (the audio mode and the driver; `<APP>_TUNE` and `<APP>_DRIVER` still win). The buffer, as
  before, for each interface; A on BUFFER (`ua_keep_buffer`) keeps the one running now, as AUTO grew it
  after dropouts, so the next start begins with a buffer that works.
- The audio mode turned off in the pop-up stops at once (Wi-Fi, the governor and the interrupts put back);
  turned on, from the next start. The driver from the next start; choosing NEW again after a crash deletes
  `driver-off.txt`.
- `usbaudio.h`: `ua_settings`, `ua_tune_state/next/forced`, `ua_set_tune`, `ua_driver_state/next/forced/
  blocked`, `ua_set_driver`, `ua_wifi_state`, `ua_no_input`, `ua_keep_buffer`. `tune.h`: `tune_wifi_state`.
  `kdrv.h`: `kd_blocked`, `kd_forget`.
- Tests: `test_uapanel` (MENU's hold, tap and combos; the rows of a synth and an effect; the app's rows; the
  box inside its area at 640x480 and 1024x768, and scrolled in a short one).

## 0.4.0

**Taking it into an app:** the audio mode and the newer driver are now on by default. Call `ua_wifi(0)` once
the app is done with the network (its update check has answered, or it doesn't check), so the audio mode can
turn Wi-Fi off, and `ua_wifi(1)` if it needs it back; an app that syncs over Wi-Fi sets `<APP>_WIFI=1`. Ship
`kmod/snd-usb-audio-bk.ko` beside the app (`tools/brickio-sync.sh` copies it) and call `ua_stop` on the way
out, which the driver's safety net counts on.

- **The audio mode, on by default** (`<APP>_TUNE=0` turns it off). Wi-Fi goes off when the app calls
  `ua_wifi(0)`, not at the start, so the update check still works; `ua_wifi(1)` brings it back. Until the first
  `ua_wifi(0)` it stays as it is. `<APP>_WIFI=0` has it off from the start, as 0.3's `_TUNE=1` did. `tune.h`:
  `TuneConfig.wifi_later`, `tune_wifi`.
- **The newer USB audio driver, on by default** (`<APP>_DRIVER=builtin` turns it off), with a safety net:
  `kd_guard` writes `driver.run` in the working folder before loading it, and `ua_stop` removes it. Found at the
  next start, that run didn't end cleanly: `driver-off.txt` is written (saying whether the Brick restarted,
  from the boot id) and the built-in driver is used from then on, until the file is deleted or
  `<APP>_DRIVER=bk` is set.
- **The log: issues and latency, for every app the same** (through `UaConfig.log`). `LATENCY` each time it
  changes: round trip or output, estimated or measured, the path, buffer, periods and driver. A cable loop's
  result (`ua_latency_test`) is logged too. `ISSUE` for each 10 s with anything wrong in it: output dropouts,
  input underruns and skips, clips, reopens, clock slips, with the buffer and latency at the time. Nothing
  while all is well. `SUMMARY` at `ua_stop`: the run's totals in one line.
- Tests: `test_tune` (Wi-Fi later, on again, never asked), `test_kdrv` (the safety net: a crash, a restart,
  forced, deleted).

## 0.3.0

**Taking it into an app:** `usbaudio.c` now needs `tune.c` and `kdrv.c` compiled beside it (with `aring.c` and
`duplex.c`, as before). An app that sets nothing gets `rtsys.h`'s system steps, the direct path's rate
conversion and native format, AUTO from 64 and the real-time MIDI readers (each with a setting that turns it
off, below); the audio mode, 32 frames and the newer driver are opt-in.

- **`kdrv`: the newer USB audio driver, for the app** (new, opt-in: `<APP>_DRIVER=bk`). `ua_pin` loads
  `kmod/snd-usb-audio-bk` from the file the app ships (`<APP>_DRIVER_KO`, else `snd-usb-audio-bk.ko` in the
  working folder) and moves every USB audio interface to it, before SDL lists the devices; `ua_event` moves one
  plugged in later. An interface the new driver won't take goes back to the built-in one, never left with
  none; the kernel refusing the module (not TrimUI's 4.9.191) leaves everything as before. The log's
  `driver:` line says which. `tests/test_kdrv.c` on a stand-in `/sys`. `bk-usb-audio.sh` gives an interface
  back the same way.
- **`midi`: every port of a multi-port interface.** An interface with several MIDI cables is one ALSA device
  with a port (subdevice) per cable, and opening `/dev/snd/midiC*D*` gave only the first. Each port is now
  opened on its own (asked for on the card's control file, as libasound does: still no libasound), up to 16
  ports in all; a port with more cables one way is opened that way only. `midi_port_name` names each
  ("UM-ONE", "MIDISPORT 2"). Port 0 is opened exactly as before, so a one-port device is unchanged.
- **`midi`: output never waits behind input.** The reader held the one lock while it read and ran the hooks,
  and every send (the clock out's ticks among them) waited for it. Now the reader takes the table's lock only
  to add, drop or flush a port; the hooks have a lock of their own.
- **`midi`: output the port can't take at once waits, in order, whole.** Ports are written without blocking,
  and a write that went in part was dropped: on a busy 5-pin port, the end of a message went, and the next
  message read wrong. Now what a port can't take waits for it (4 KB a port) and the reader writes it as the
  port frees up; a message is taken whole or not at all (`midi_dropped` counts those), and a real-time byte
  (clock, start, stop) goes ahead of anything waiting, as MIDI allows. `midi_send_to`: to one port.
- **`midi`: a port plugged in is opened at once.** The port directory is watched (inotify); the two-second look
  stays for what the watch misses. A USB MIDI device's autosuspend is turned off.
- **`rtsys.h` (new, header only): the system around the audio**, used by `usbaudio` and on by default, each
  step best effort and logged, each off by a setting: the process's memory locked as touched
  (`mlockall(MCL_CURRENT | MCL_ONFAULT)`: nothing the audio thread touched is evicted and read back from the
  SD card mid-period, and nothing untouched is made resident; `<APP>_MLOCK=0`, or 2 for new mappings too);
  the cores kept out of deep idle while audio runs (`/dev/cpu_dma_latency`; `<APP>_NOIDLE=0`); the USB
  interface's autosuspend off (`<APP>_USBPM=0`); its USB controller's interrupt moved to the input thread's
  core (spare under DUPLEX, the one the interrupt wakes with two streams), off the core the screen and every
  other interrupt share, and put back by `ua_stop` (`<APP>_IRQ=0`).
- **`duplex`, `usbaudio`: an interface that can't run the rate stays on the direct path.** ALSA's rate plugin
  converts it there (`DxConfig.resample`), where before DUPLEX failed and two streams converted it with the
  same plugin plus the input's cushion. `<APP>_RESAMPLE=0` keeps the old way. The log says so, and
  `UaStatus.resampling`.
- **`duplex`, `usbaudio`: native format, on by default** (`DxConfig.native`; `<APP>_NATIVE=0` off): `hw:` in
  the interface's own integer format (S32, S24_3, S24, S16), converted by brickio with one full scale both
  ways, no plug layer; `plughw` as before when the interface won't (the rate, or a different period each way)
  (`UaStatus.native`). `tests/test_dxconv.c`.
- **Least latency by default:**
  - `usbaudio`: AUTO on the direct path (DUPLEX / PLAYBACK) starts at **64 frames** (it was 256). An
    interface that can't keep up grows a step as before, and where it settled is kept for that card
    (`auto@<card>=` in `audio.txt`), so the next start begins there without the dropouts; choosing AUTO again
    in SETUP forgets it. Two streams (the SDL path) start at 256 as before.
  - `midi`, `link`: the readers at **real-time priority 70** by default (below the audio threads' 80-82), so a
    note is read and stamped the moment it arrives; `midi_set_priority(0)` / `link_follow_priority(0)` as
    before. Refused (no permission), they run as other threads do. An app that sets a priority keeps it.
- **`usbaudio`: up to 32 channels on the direct path** (16 pairs; it was 8 everywhere). SDL's path stays at 8.
- An app that takes this version and sets nothing gets the system steps, the direct-path conversion, the native
  format, AUTO from 64 and the real-time readers; the rest is opt-in, and every setting above turns its step off.
- **`tune`: the audio mode** (new, opt-in: `<APP>_TUNE=1`). While the app runs: every cpufreq policy at
  `performance` (MustardOS runs `ondemand`); every interrupt but the USB controllers' (`rtsys` places those) off
  both audio cores, new ones too (MustardOS's `irq.sh` spreads them over cores 1-3); Wi-Fi off through MustardOS's own network script, unless `<APP>_WIFI=1` (HI5S); and
  the audio threads at 90 / 92, above MustardOS's PipeWire (88). What it changes is read first and put back
  by a keeper process when the app ends, however it ends (the pipe to it closes on a crash too).
  `tests/test_tune.c` on a stand-in `/sys` and `/proc`, a crash included.
- **32-frame buffers** (0.67 ms at 48 kHz) on the direct thread (DUPLEX): `<APP>_BUFFER=32`, or in SETUP. The
  SDL paths keep 64 at least. For a high-speed (USB 2.0) interface; a full-speed one (the bluebox) moves its
  audio in 1 ms packets, and is unlikely to keep up.
- **`kmod/snd-usb-audio-bk`: Linux 5.15's USB audio driver for the Brick's 4.9 kernel** (new, built, not yet run
  on a Brick). A module that loads beside the driver built into TrimUI's kernel; `bk-usb-audio.sh take` moves an
  interface over to it, `give` back. Brings 5.15's low-latency playback (for `snd_pcm_writei`, as brickio's direct
  path writes), the reworked implicit feedback and newer quirks. brickio finds its cards unchanged. See
  [kmod/snd-usb-audio-bk/README.md](kmod/snd-usb-audio-bk/README.md).
- **`mclockio`: the musical clock, wired** (new). `mcio_init` / `mcio_start` connect `mclock` to brickio's
  MIDI ports and to the Bricks on the USB clock link, both ways: clock bytes, song position and the link
  position go to `mclock` on the reader's thread as they arrive; a real-time thread steps the clock out every
  millisecond to every port and every following Brick (found and dropped as they come and go); every change
  to the app is made holding the app's lock. An app that took `mclock` and did its own I/O can keep doing so.
- **`mclock`: relay** (`mclock_set_relay`, off by default). Following a clock or a leading Brick, the clock goes
  on too, stepped from this app's heard sound, with START and STOP, so gear further down lines up with what
  this app plays. `mclockio` leaves out the port the clock comes in on, so it never goes back to its source.
- **`blinkauto`: the Brick link's data channel, managed** (new). `bla_lead_start` finds the receiving Bricks
  on the hub every second and opens a session with each (dropping one that goes); `bla_follow_start` opens
  the follower's, after `link_follow_data(1)`. The audio thread sends a block to every session with
  `bla_send` (lock-free, with the music's position of its first frame) and takes the leader's with
  `bla_pull`; a session is stopped only once the audio thread can't be using it. First used by Jaffedrone
  (its sound to every Brick on its hub) and Columbia Street (sampling it). `tests/test_blinkauto.c`.
- **`mclock`: the phase lock settles, at any tempo** (checked in Columbia Street's and Jaffedrone's harnesses
  as well as brickio's). After START the tempo isn't known for the first ticks, so the app could start a
  good part of a tick out; that wound the phase lock's integral up to its limit (0.4 %) and it rang for
  seconds, and more at fast tempos, as it added the same amount per tick (twice as much a second at 240
  BPM as at 120). Now:
  - the tick after the settling ticks places the app exactly, as after CONTINUE (Columbia Street's
    harness: the phase after START within 0.000 of a 16th, was 0.025);
  - the integral's gain is per second, and its limit 0.1 % (the tempo fit leaves far less than that);
  - when the tempo is set, the trim the integral was carrying for the old one is handed over, so the
    speed doesn't change at that moment;
  - when four beats of ticks are in, the tempo is set from them once more, finely, so an early fit's
    error isn't left for the integral to carry.
  At 250 BPM with up to 2 ms of jitter: Columbia Street within 0.071 ms of steady (0.078 with its own
  code), Jaffedrone 0.113 (0.120). brickio's: a clock running before START within 0.54 ms (0.90).
- **`mclock`: ratios and START OUT** (`mclock_set_ratio`, `mclock_set_start_out`; 1:1 and on by default),
  Jaffedrone's IN DIV / OUT DIV and START OUT, so it can move onto `mclock` keeping them: a clock followed at
  a ratio of the app's tempo (0.5: half time) and one sent at another (2: double time), and the clock sent
  without START and STOP. The phase lock and the tempo's threshold work in the clock's own 16ths, so a ratio
  follows as closely as 1:1: a 140 BPM clock followed at half time, 70.00 BPM, within 0.7 ms with 1 ms of
  jitter (`tests/test_mclock.c`). The tempo is set to a thousandth of a BPM (it was a hundredth). The link
  is followed at the leader's own tempo, whatever the ratio.
- **`mclock`: song position** (`mclock_song_position`): the next tick marks that 16th; while playing, the app
  moves there. `midi.c`'s parser now reads F2 (it dropped it, and F1 / F3's data bytes were read as nothing,
  as now, but without the song position).
- **`mclock`: CONTINUE lands on the tick.** CONTINUE placed the app as though the next tick came a tick
  later; with a clock that runs all the time it comes anywhere between two, which left the app up to a tick
  out (10 ms at 120 BPM) for the seconds the phase lock took. Now the first tick after CONTINUE places the
  app exactly: within 0.3 ms from that tick on, wherever CONTINUE fell (`tests/test_mclock.c`).
- **`mclock`: lost ticks counted.** A tick lost on the way (a busy hub) made the count one short, and the
  phase lock then held the app a whole tick out for good, and pulled the tempo down. A gap of 2-4 ticks'
  length (within a third of one) while the tempo is settled is now counted as the ticks it was: one in 40
  lost, the sound stays within 0.9 ms of the leader at the right tempo.
- **`mclock`: led from START.** An app on AUTO that got START before the ticks had given a tempo sent a
  START and a tick of its own back for a moment; an outside START or CONTINUE now makes it a follower at once
  (`mclock_watch` lets go if no clock follows).
- **`midi`, `link`: the readers at real-time priority, opt-in** (`midi_set_priority`, `link_follow_priority`).
  A message's time is taken when its reader wakes; at normal priority the screen's work can delay that by
  milliseconds, and a follower's tempo and phase come from those times. Refused (no permission), the threads
  run as before. `midi_set_clock`: the clock's bytes on the reader thread as they arrive (what `mclockio`
  uses); `midi_send_except`: to every port but one.
- Every addition is opt-in: an app that takes this version and calls nothing new behaves as before, but for
  the three `mclock` fixes above (CONTINUE, lost ticks, START), which only change what was wrong.

- **`usbaudio`: a reopen's own missed periods no longer count toward a period more.** The 10 s count
  starts 3 s after DUPLEX opens. Before, changing the buffer to 256 on the bluebox missed 9 periods in
  the reopen's first second, which switched 256 to 3 queued (and saved it) though it runs clean with 2.
  An `audio.txt` with `periods3@<card>=256` from that keeps it until the line is deleted.

- **`duplex`: a missed period no longer turns into an endless string of restarts.** After a start or
  restart, while the input is slow to come in, the output is topped up with silence whenever it falls
  below half a period. A USB interface's input can take longer than the output's buffer to start (the
  1010music bluebox does), and before, the output ran dry waiting for it, which restarted both, again
  and again: at 64 and 128 frames on the bluebox, 10-13 restarts a second, gaps of 80-800 ms. A start
  whose input comes in time runs exactly as before. (A first version started the output a period
  lower; on the bluebox at 128 frames the audio kept reopening, most likely as that left the driver short, so the
  output starts full again, as it always did.)
- **`usbaudio`: DUPLEX keeps a period more by itself when 2 keep missing.** With `<APP>_PERIODS` unset,
  6 missed periods in 10 s with 2 queued reopen DUPLEX with 3 queued, for that card at that buffer and
  below, and `audio.txt` keeps it (`periods3@<card>=<frames>`) so the next start begins with 3. On the
  bluebox: 64 frames with 3 queued ran with no missed period at all, 19.6 ms round trip (34 ms at 256
  with 2). `<APP>_PERIODS=2` keeps 2.
- **`duplex`, `usbaudio`: the latency as measured.** `dx_held` gives what each direction really holds,
  the kernel driver's own queue included (snd_pcm_delay). Three seconds after DUPLEX starts the log says
  so, in frames, ms and periods, and `UaStats.latency_ms` uses it from then on.

## 0.2.0

- **The Brick link's data channel** (`blink`, `blinkio`; [docs/brick-audio.md](docs/brick-audio.md)):
  audio and MIDI both ways between Bricks over the receiver's bottom port, beside the clock link, with
  named ports. Not used by any app yet; `tools/blink-test` tests it on two Bricks.
- **`link`:** `link_follow_data(1)` adds the data channel as a second interface. Off by default. The
  clock link's interface 0 and its bytes are unchanged (`tests/golden_link.h`), so every app links to
  every other as before: an older leader finds the clock link and passes over the data interface, and a
  newer leader sees no data channel on an older follower. If the port won't take both, the clock link
  is set up alone.
- **`link`:** paths too long for its buffers are passed over rather than cut short (no change on a Brick).
- **Nothing breaks for TrimFX:** `midi_close` is back (another name for `midi_stop`, which TrimFX
  calls), and `DxConfig.rate` (new in 0.1) moved to the end, so initialisers written before it still
  line up (0: 48 kHz). `tests/test_duplex` runs one round set up the old way. Checked by building TrimFX
  with brickio's files ([docs/integrating.md](docs/integrating.md), "TrimFX").
- `make tools` builds `blink-test` and `probe-iso` for the Brick; `make check` builds them too.

## 0.1.0

The first version: the apps' shared code in one place.

- **From TrimFX:** `usbaudio`, `duplex`, `aring`, `midi`, and its `perflog`, whose dropout count is the
  apps' fixed one (the same code as HI5's, RadioScan's and brick-resources' copies after their fix):
  exact buffer times, a device clock up to 0.1 % slow followed, bursts of callbacks (PipeWire) banking
  at most two buffers of credit, a real stall still counted (`tests/test_perflog.c`).
- **New:** playback only (`UaConfig.no_input`: a synth's USB output straight through ALSA from one
  real-time thread); the rate (`UaConfig.rate`: 44.1, 48, 88.2 or 96 kHz); `ua_cores` and
  `<APP>_CORES` for apps with threads of their own to place; `midi_set_raw` (the bytes for an app's
  own parser) and `midi_set_sysex`.
- **From the apps, one copy:** `link` (wire-identical to all five apps' copies; `link_follow_start`
  now takes the app's prefix and callbacks, and `link_open` / `link_send` do the leader's side),
  `linkpos` (the apps' `midi_link_pos` and its decoding), `sync` (RadioScan's decoupled HI5S, the same
  packets as HI5, Jaffedrone and Columbia Street), `aclock` (identical).
- **The musical clock** (`mclock`): the apps' clock in / out and link following, decoupled (a
  `ClockHost`). Two differences, for gear other than the apps: the first tick after START is the
  downbeat (MIDI 1.0; a clock running before START left the apps a tick ahead), and a tempo change is
  taken in one beat rather than four. Measured against a simulated app with 0-1 ms of jitter: locked
  within 0.6 ms (the jitter itself), within 0.9 ms after a 10 % tempo change, the link exact, clock
  out within 0.9 ms of the heard sound.
- **Compatibility:** the link's USB descriptors and strings and its position message are checked
  against bytes generated from HI5's code (`tests/golden_*.h`); HI5S packets against the documented
  layout, older 32-byte packets included.
