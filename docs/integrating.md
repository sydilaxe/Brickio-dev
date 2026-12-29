# Taking brickio into an app

The rule: **nothing changes for a user until a hardware test says it should.** Bring brickio in, keep
the app's old path as the default behind a setting, test on a Brick, then flip the default. Each module
can be taken on its own; the order below goes from no risk to the most gain.

## TrimFX: already on brickio's audio and MIDI

TrimFX's `lib/brickio` holds the first versions of `usbaudio`, `duplex`, `aring` and `midi`. brickio's
copies are a superset: with TrimFX's settings as they are (no `rate`, no `no_input`), they open the same
devices at 48 kHz, pin the same cores, and run the same paths. Checked by building TrimFX with them
(Brick and desktop builds, no new warnings), its engine tests, and its own older ring and duplex tests
run unchanged against brickio's code (98 and 12 checks, all pass).

1. `tools/brickio-sync.sh <tag>` from TrimFX's repository. It also copies the modules TrimFX doesn't
   compile yet (`link`, `mclock`, `perflog`, ...): harmless, as the Makefile names the four it builds.
2. **Delete `src/perflog.c/h`** and compile brickio's: from 0.9.1 it leaves out the first 0.5 s after opening too,
   which was the reason to keep TrimFX's.
3. Take brickio's `tests/test_aring.c` and `tests/test_duplex.c` into `lib/brickio/tests/`, with
   `#include "../src/` changed to `#include "../`. TrimFX's older ones still pass, but warn under
   `-Wextra` about the new fields they don't set.
4. `midi_close()` stays (another name for `midi_stop`), and `DxConfig`'s new field is last, so older
   initialisers still line up.
5. MIDI clock in through `mclock` and `mcbeat` (0.7.4), phase held, not just the tempo, in place of
   TrimFX's own four-beat average (below, "An effect: `mcbeat`").

## 1. Drop-in replacements (the same behaviour, one copy)

These replace files the apps already have. Copy brickio in (`tools/brickio-sync.sh`), delete the app's
copy, and adjust the few calls noted.

| App's file | brickio | What changes in the app |
|---|---|---|
| `aclock.c/h` | `aclock` | nothing (identical) |
| `perflog.c/h` | `perflog` | nothing to call differently; the false dropouts stop. `perf_set_level` is new |
| `link.c/h` | `link` | `link_follow_start()` → `link_follow_start("JD", on_bytes, NULL, notice)`: the bytes that arrived go to `on_bytes` (where the app called `midi_feed` / `midi_feed_at`), the notice line to `notice` (where it called `midi_notice`). The leader's side can use `link_open` / `link_send` instead of its own usbfs calls. The wire is byte-identical |
| `midi_link_pos` and its SysEx decoding in `midi.c` | `linkpos` | `linkpos_encode(out, max, heard, bpm, playing)`; `linkpos_decode(sx, n, &heard, &bpm, &playing)` (takes the SysEx with or without F0 / F7). Same bytes |
| `sync.c/h` (HI5S) | `sync` | RadioScan's version, which talks to the app through a `SyncClock` of callbacks (mode, bpm, position, rate, transport) rather than the app's globals. HI5, Jaffedrone and Columbia Street fill one in from their `song` / `live` / engine calls (about ten lines), and read `SyncStatus.following` where they read `have_leader`. HI5 sets `stay_stopped` (a sequencer stopped by its leader stays stopped when the leader goes) and `lock` / `unlock` (0.9.1). Packets are unchanged |

## 1b. The app's own update

`appupdate.c` and `https.c` take the place of the app's `update.c/h` and `net.c/h`; the states, `update_status()` and
the start calls keep their names.

1. An `UpdateApp` with the app's repository, version, package, folder and program, and `mine()`: the old `keep_users()`,
   which now also hears whether the file exists (RadioScan's `stations.txt` is replaced only when there is none).
   `update_setup(&app)` before anything else.
2. `net_init(path)` becomes `https_init("App/" APP_VERSION " (TrimUI Brick)", path)`. Certificates compiled in (Columbia
   Street): `https_init_mem`.
3. `main_update.c` is `update_setup(&app); return update_main(argc, argv);`.
4. In the Makefile, `include lib/brickio/tools/mbedtls.mk` after the first target replaces the app's `MBED_` lines and
   `tools/mbedtls.mk`; `tools/fake_github.py` goes too (`--asset` has to be given).
5. RadioScan's streams: `opt.lenient = 1` and `opt.icy` on the connection, `opt.abort_flag` and `opt.abort_value`; its
   `strict` is gone, being what every connection is.

Keep the app's `tools/update_test.sh`: it checks the app's own list of files.

## 1c. Recording

`wr_push` in the audio thread with the 16-bit mix, `wr_start("rec", "APP", bar)` and `wr_stop` from a button, `wr_poll`
once a frame for the line to show, `wr_close` at quit. Put `rec/` in the updater's `mine()`.

An app with lanes (stems, tracks, voices) can record each as well: `wr_tracks(names, n)` before `wr_start`, and in the audio
thread `wr_push_tracks` with the lanes in float in place of `wr_push`. Each track is a mono file beside the mix, begun on the same
frame and as long. Lanes that are only made when something is routed to them have to be made while `wr_track_count()` isn't 0 too.

## 1d. Undo

`undo.c` takes the place of the app's own. The app's state is one plain struct: `undo_init(sizeof state, 32)` at the start,
`undo_note(&before, &after, key, tag, ms)` round whatever a hand may change, `undo_step(-1 or 1, &state)` for undo and redo
(-1: nothing to), `undo_reset` when another song is loaded. Hold the engine's lock while it writes the state. What
the audio thread or a leader may have changed meanwhile isn't touched, so check afterwards any setting that limits another
(HI5: a pattern's hits against its steps).

Coming from TrimFX's: `undo_note` has a new argument, the tag, and `undo_step` gives -1, not 0, when there is nothing.

## 2. The audio path

Today HI5, Jaffedrone, Columbia Street and RadioScan open SDL's default device in 16-bit: on MustardOS
that goes through PipeWire (256-frame periods × 3, plus 128 of headroom), then the app's own buffer.
brickio opens the USB interface directly instead, in float.

**A synth that only plays (Jaffedrone, HI5, Columbia Street):**

```c
ua_pin("JD");                                  /* first in main(), before any thread */
UaConfig ac = {.app = "JD", .process = render, .settings = "audio.txt", .log = perf_log,
               .no_input = 1, .rate = 48000, .opened = audio_opened};
ua_start(&ac);
```

- `render(in, out, frames, ...)` makes `frames` stereo float frames into `out` (ignore `in`). The app's
  16-bit `int16_t` render becomes float, or converts at the end (`out[i] = s16[i] / 32768.f`).
- A USB output then runs straight through ALSA from one real-time thread (`PLAYBACK` in the log): about
  2 periods out (2.7 ms at 64 frames). With no USB output, or on any failure, SDL's path as before.
- **Render-ahead (Jaffedrone's `ahead.c`):** it adds a buffer of delay for steadier timing on PipeWire's
  uneven callbacks. The direct thread is steady, so try without it; keep it as a setting. If its two
  render threads stay, place them off the audio cores: `ua_cores(&out, &in)` says which (3 and 2 on
  four cores; `<APP>_CORES` moves them).

**An effect or a looper (TrimFX, Conduit):** leave `no_input` at 0. One interface both ways runs full
duplex (`DUPLEX` in the log, ~4 ms round trip at 64 frames); two interfaces run two SDL streams with
the ring between them (drift followed). With no interface that has an input there is none (`have_input` 0, from
0.10.2): the system's default is never opened, as on MustardOS it can be the app's own output.

**A stream player (RadioScan):** the decoder needs a deeper buffer; keep 1024 (`<APP>_BUFFER`). The
gains are float, the log and the latency figure for sync.

**Whichever:** pass every SDL event to `ua_event`, call `ua_tick` once a frame (it returns notes to show),
and show `ua_status` in the app's settings (device, channels, buffer, latency, the hardware's format).
SETUP-style rows: `ua_cycle_device`, `ua_cycle_pair`, `ua_cycle_buffer`, `ua_latency_test`.

**An interface nobody has tested (0.7):** nothing to do for one that runs 48 kHz in stereo: brickio reads what
each of its settings offers (`uadev.h`) and keeps its settings by its USB identity. An app that can do more says so:

- **every channel:** `.process_mc = process_mc` instead of `.process`: `process_mc(in, in_ch, out, out_ch, frames,
  have_input, ud)` gets all the input's channels and makes all the output's (a recorder taking 8 inputs, a mixer
  sending to 4 outputs). Read `in_ch` and `out_ch` each call: another interface plugged in changes them.
- **any rate:** `.rate = 96000` (any rate from 8 to 384 kHz; one the interface can't run is converted by ALSA), or
  `.rate = UA_RATE_DEVICE` with `.rate_changed = on_rate`: the interface's own rate (48 kHz when it runs it), told
  before audio starts at it, and again if a hot-plug changes it. The app's filters, delays and tempo must follow it.
- **more channels from the interface:** some interfaces start in a USB configuration with fewer channels than
  another they have (the MixPre-6 II: 2 / 2, or 8 in / 4 out). `<APP>_USBCONFIG=more`, or the Probe's
  `usbconfig@<vendor:product>` line, moves it.

## 3. Sync is only as good as the latency it's told

The apps tell the audio clock and the MIDI clock how long the sound takes to be heard:
`aclock_init(rate, bufsz)` and `midi_set_latency(bufsz / rate)`, one buffer. Through PipeWire it is
about 18 ms more than that, so linked apps on different paths would sit that far apart. With brickio:

```c
UaStatus st;
ua_status(&st);
aclock_init(st.rate, (int)(st.latency_ms * st.rate / 1000.f)); /* once, as the audio opens */
midi_set_latency(st.latency_ms / 1000.f);
```

When the figure changes later (a reopen, the DUPLEX measurement settling after 3 s, the input's cushion
settling), pass it on with **`aclock_set_latency`**, never `aclock_init` again: `aclock_init` starts the
audio clock's loop over, and until it settles (seconds) everything timed by it, the clock out first, follows
the callbacks' raw jitter. `aclock_set_latency` takes the new figure gradually and never jumps:

```c
aclock_set_latency((int)(st.latency_ms * st.rate / 1000.f));  /* (0.6.1) */
midi_set_latency(st.latency_ms / 1000.f);
```

`ua_status` keeps the figure steady (0.6.1): it moves with the path, the buffer and the measurement, not
with each callback, and `in_ms` / `out_ms` give its two parts. For the true figure, interface included,
measure once with a cable: `ua_latency_test()`.

## 4. MIDI, when the app has MIDI code of its own

A raw MIDI port (`/dev/snd/midiC*D*`) is read by **one** opener: two readers race for the bytes. So an
app uses one MIDI reader, never both:

- **Keep the app's own `midi.c`** (the usual case: the apps' clock follow, clock out timed to the heard
  sound and link handling are richer than brickio's so far): don't call `midi_start`. Take `link`,
  `linkpos`, `sync`, `aclock` and the audio from brickio; nothing else changes.
- **Use brickio's reader, keep the app's parser:** `midi_start(NULL, wake)` then
  `midi_set_raw(feed, NULL)`, where `feed` hands the bytes to the app's parser as its own reader did
  (`midi_feed(b, n, t)`). brickio finds, opens and drops the ports; the app's logic is untouched.
- **Move to brickio's events:** `midi_poll` gives notes, CCs, program, bend, aftertouch and clock with
  their arrival times; `midi_clock_out(bpm)` sends clock from a thread of its own.

### Notes on their own frame (a synth, a sampler: anything MIDI plays)

Taking `midi_poll` on the main thread and handing the notes to the audio, or taking them at the start of each
audio block, puts every note at the start of whichever block comes next: its timing moves by up to a block,
plus a screen frame on the main thread. From 0.6, the audio thread takes them itself, each on the frame it
arrived on, so every note is heard the same time after it was played:

```c
static void process(const float *in, float *out, int frames, int have_input, void *ud)
{
    uint64_t t0;
    double npf;
    MidiEv ev[64];
    int at[64], done = 0;
    ua_block_time(&t0, &npf);                        /* what this block stands for */
    int n = midi_poll_block(ev, at, 64, t0, npf, frames);
    for (int i = 0; i < n; i++) {
        render(out + 2 * done, at[i] - done);          /* up to the note's own frame */
        done = at[i];
        apply(&ev[i]);                                 /* note on / off, CC ... */
    }
    render(out + 2 * done, frames - done);
}
```

`midi_poll_block` and `midi_poll` share one queue: take it from the audio thread or the main thread, not
both. The wake callback isn't needed for this. An app that renders in fixed sub-blocks (16 frames, say)
can apply each event at the start of its sub-block: the jitter is then a sub-block, not a block.

The plan is for brickio's MIDI to take in the apps' shared parts (clock follow with phase lock, clock
out to the heard sound, MIDI learn), so the first option can become the third over time.

## 4b. The clock, both ways: `mclockio`

For an app whose sound should follow a clock and lead one (most of them), `mclockio` does the wiring that
each app otherwise writes itself:

```c
static void lock(void) { pthread_mutex_lock(&audio_mx); }   /* the mutex the audio callback holds */
static void unlock(void) { pthread_mutex_unlock(&audio_mx); }
static const ClockHost host = {get_bpm, set_bpm, get_position, set_position, set_rate, get_playing, set_playing};

McioConfig mc = {.host = &host, .lock = lock, .unlock = unlock, .midi = 1, .links = 1, .notice = toast};
mcio_init(&mc);
midi_start(NULL, wake);                    /* the reader at real-time priority by default: each byte stamped as it arrives;
                                              notes and CCs still come through midi_poll / midi_set_raw */
link_follow_start("APP", mcio_link_bytes, NULL, toast); /* a leading Brick, on the bottom port */
mcio_start();
mclock_set_mode(MCLOCK_AUTO);              /* the app's MIDI setting, any time */
mclock_set_relay(1);                       /* following, pass the clock on (from this app's heard sound) */
```

**An engine that keeps its own musical clock** (0.9.1; Conduit, whose loops follow a clock inside the audio block)
uses the same wiring with `.own = &my_clock` in place of `.host`: a `McioClock` of six functions that take the clock's
bytes, the song position and a leading Brick's position, and give the bytes to send. `mclock` is then not used at all.

The host's functions are plain reads and writes: `mclockio` holds the app's lock around every `set_*`. Run
`aclock` in the audio callback (`aclock_request` first thing, `aclock_made` after rendering) and keep
`mclock_set_latency` and `aclock_init` (then `aclock_set_latency`) on the output's real queue (above): every Brick then times its clock
to its own heard sound, so Bricks with different interfaces (a MixPre on one, a bluebox on another) meet at
the speakers, not just at their USB ports.

### What every app does with the clock and the transport

The same for all of them, so a Brick behaves alike whichever app is open:

- **START plays and stops everything** the app plays (all its tracks, voices, rings or loops at once). Where
  START is also held for combos (START + a button), the tap acts on release, and only when no combo was used.
- **The clock follows with its phase, not only its tempo:** `mclock` through `mclockio`. The clock's START puts
  the app on the downbeat, heard (the host's `set_playing(1)` starts from the top, a latency on); STOP stops
  it; CONTINUE and song position go on from where the clock says.
- **One setting lets MIDI START / STOP through or not** (`mclock_set_transport`: FOLLOW, or IGNORE: the clock
  alone, the app started by hand and lined up to the bar).
- **Leading, the clock goes out with START and STOP** (`mclock_set_start_out`), stepped from the heard sound.
- **An app with no sequencer** (an effect) gives `mclock` a beat position to follow with `mcbeat` (below), so
  its tempo-synced LFOs and repeats sit on the beat and go back to the downbeat on the clock's START.

### An effect: `mcbeat`

```c
mcb_init(patch.bpm, latency_s);
McioConfig mc = {.host = mcb_host(), .midi = 1};  /* no lock: the host is atomics */
mcio_init(&mc);
mcio_start();
mclock_set_mode(MCLOCK_FOLLOW);

/* audio thread, each block */
double pos = mcb_block(frames, 48000);            /* 16th notes at the block's start; -1: no clock, run free */
if (pos >= 0.0) lfo_phase = mcb_phase(pos, 4.0);  /* a cycle a beat (four 16ths), on the clock's beat */

/* UI thread */
float b;
if (mcb_bpm_from_clock(&b)) patch.bpm = b;        /* the tempo the clock set, into the app's settings */
/* and when the user sets one (a knob, tap tempo): */
mcb_set_bpm(patch.bpm);
```

## 4c. Apps together: audio and clock between them

An app that records another's sound (Columbia Street sampling Jaffedrone, Conduit looping RadioScan) lines
it up by the round trip: what the other app plays reaches this app's input that much after this app's own
clock (or the link) said it should. With one interface both ways (DUPLEX), the input's own part is what
`dx_held` reports for the input, plus a period; an app that measures it with a cable (`ua_latency_test`)
has the converters too. Keep the figures with the interface (they differ from one to another), and let the
user trim what is left by ear.

## 4d. The audio pop-up: hold MENU

Every app gets the same sound settings over whatever page is showing (`uapanel.h`). MENU is shared with
quitting: a tap still quits, but on **release**, and a hold of `UAP_HOLD_MS` (0.5 s) opens the pop-up.

```c
/* once */
static const UapRow my_rows[] = {{"In Gain", gain_value, gain_adjust, NULL, NULL}};
uap_set_title("Columbia Street");
uap_set_rows("LIVE INPUT", my_rows, 1);            /* optional: the app's own rows */
ua_settings("/mnt/.../ColumbiaStreet/audio.txt");  /* optional, before ua_pin: where the choices are kept */

/* input */
if (menu_down) { uap_menu_press(now_ms); }
if (menu_up && uap_menu_release(now_ms) == UAP_MENU_QUIT) quit = 1;
if (other_button_down && uap_menu_held()) uap_menu_combo(); /* MENU + START etc. stay the app's */
if (r2_select) uap_toggle();                         /* optional: a combo of the app's own as well (HI5) */
if (uap_is_open()) { uap_button(UAP_A /* ... */); return; }  /* nothing else reaches the page */

/* each frame */
uap_menu_tick(now_ms);
draw_page();
if (uap_is_open()) uap_draw(&my_draw, 0, 0, screen_w, screen_h);
```

`UapDraw` is two functions, `fill(x, y, w, h, rgb)` and `text(x, y, s, rgb)` in the app's own font, its
character width and row height, and its colours (`shade` darkens the page behind; 0 leaves it). The box is
centred in the area it's given. **One page (0.9.11):** the devices, channels, clock and buffer, the app's rows and one
line of status; LATENCY, AUDIO MODE, DRIVER, WI-FI, USB MIDI, IPAD USB, BRICK AUDIO and the status in full are on the page
MORE opens (B: back). It draws the rows a little closer when that makes them fit, and scrolls only past that: some 14 rows
at 640 x 480 with a 22-pixel font, 6 of them brickio's at most and MORE one, so keep the app's to 7. A heading that is only
the app's name (`uap_set_title`) is a thin line instead; `UAP_ROW_GAP` puts one above a row, to group them. Put `UAP_HINT` ("hold MENU: audio") in
the footer.

**Keeping it short (0.7.3).** When the app's rows are many (an output for each voice, an input for each track),
put a one-press preset first and fold the rest under it. The preset row is flagged `UAP_ROW_FOLD`, the rows
under it `UAP_ROW_DETAIL`; they stay hidden until A on the preset row opens them. Left / right on it step
through the presets, each applied at once, and it reads CUSTOM when the rows under it match none:

```c
static void mc_off(void *ud)   { set.multichannel = 0; }
static void mc_stems(void *ud) { set.multichannel = 1; for (int v = 0; v < 5; v++) set.dest[v] = 3 + v; }
static void mc_mix(void *ud)   { set.multichannel = 1; for (int v = 0; v < 5; v++) set.dest[v] = DEST_MIX; }
static int mc_which(void *ud)  { /* 0, 1, 2: the preset the settings match now; -1: none (CUSTOM) */ }
static const UapPreset mc_list[] = {{"OFF", mc_off}, {"STEMS", mc_stems}, {"MIX ONLY", mc_mix}};
static const UapPresets mc = {mc_list, 3, mc_which, NULL};
static const UapRow rows[] = {
    {"MULTICHANNEL", uap_preset_value, uap_preset_adjust, NULL, (void *)&mc, UAP_ROW_FOLD},
    {"BREAK 1", dest_value, dest_adjust, NULL, (void *)0, UAP_ROW_DETAIL},
    /* ... */
    {"IN GAIN", gain_value, gain_adjust, NULL, NULL, 0}, /* a plain row: shown again after the folded ones */
};
```

The settings behind the preset are kept the way the app keeps them; the preset is only a shortcut to them. An
app that adds to the row's value (an interface without the channels) calls `uap_preset_value` from its own.

The rows are named as HI5's AUDIO pop-up names them (OUTPUT, INPUT, OUT CH, IN CH, BUFFER, LATENCY), and
the buttons are the same: up / down a row, left / right or Y / X change it, A presses it, B closes it.

Every choice is kept in `audio.txt` as it is made: the devices, the pairs, the buffer for each interface (A on
BUFFER keeps the one AUTO settled on), the audio mode and the driver. `<APP>_TUNE`, `<APP>_DRIVER` and
`<APP>_BUFFER` in launch.sh still win, and the pop-up says so.

**IPAD USB** (0.7.5): shown when the app ships `usb_f_uac2_bk.ko` and `usb_f_midi_bk.ko` in its working folder
(beside `snd-usb-audio-bk.ko`: `tools/brickio-sync.sh` puts them in the app's `kmod/`; the app's package copies
them next to its program, as it does the driver). OFF / RECORD / SAMPLE: the bottom port becomes a USB audio and
MIDI device for an iPad (docs/ipad.md). RECORD copies the app's output to the iPad (the interface keeps playing); with `process_mc`, RECORD 4 CH and 8 CH (0.9.0) take outputs 1-4 or 1-8, and `out_ch` is at least that;
SAMPLE makes the iPad the app's input; with `process_mc`, SAMPLE 4 CH and 8 CH (0.9.0) make it inputs 1-4 or 1-8. MIDI goes both ways in either, through the "Brick" MIDI port that midi.c
opens by itself. Nothing for the app to call: the clock link is lent to the iPad and given back, and ua_stop turns
it off (without setting the link up again: the app is closing). Not kept between runs.

**BRICK AUDIO** (0.9.1): shown when the app gives its name, `UaConfig.brick_name = "TrimFX"`. OFF / SEND / LISTEN:
SEND copies the app's output (its chosen pair) to every Brick listening on the hub in the top port; LISTEN makes the
sending Brick the app's input, in place of the interface's chosen pair (docs/brick-audio.md). Compile `blink.c`,
`blinkio.c`, `blinkauto.c` and `link.c`. Nothing else for the app to call but `ua_tick`, as now: LISTEN sets the
bottom port up again with the data channel beside the clock link, which carries on with the app's own callback, and
`ua_stop` ends it. **An app that calls `bla_*` itself** (Jaffedrone, Columbia Street, RadioScan) leaves `brick_name`
out, or moves to the row and drops its own calls: there is one set of sessions. The link's callback stops for a
moment while the port is set up again. `<APP>_BRICKAUDIO=0` leaves the row out.

**In the app's README**, put the two `brickio popup-rows` marks of [popup-rows.md](popup-rows.md) where the pop-up is
described: `tools/brickio-sync.sh` fills in the words for players about OUTPUT and INPUT 2 to 4, CLOCK, USB MIDI, IPAD USB and BRICK AUDIO between them, so
every app says the same.

## 4e. The routing page: what each lane hears and where it goes (0.7.4)

(0.12.0; two in 0.11.0) The outputs can be up to four interfaces': the pop-up's OUTPUT 2, 3 and 4 join more to the first,
their channels after it in that order (`uaout2.h`). An app that reads `UaStatus.out_ch` for the page, and `out_ch` in each
`process_mc` call, needs nothing more. One pulled out keeps its channels, so the ones after it stay where they are:
`uar_resolve` plays its lanes in the main mix until it's back (`ua_out_missing`).

(0.13.0) So can the inputs (`uain2.h`): INPUT 2, 3 and 4 put their channels after the first interface's, in
`UaStatus.in_ch` and in each `process_mc` call's `in_ch`. One not there is silence and keeps its channels. An app with
`no_input` has no such rows.

`uaroute.h` is TrimFX's ROUTING page made general, so every app with multichannel routing routes the same way
and none keeps its own routing table. The app names its **lanes** (TrimFX's modules, Hi5's voices, Conduit's
tracks, Columbia Street's breaks, Jaffedrone's strings) and says what each can do; brickio keeps the routing,
its presets and its file, draws the page, and turns it into channels for the audio thread.

For each lane: **IN** (OFF, FROM the lane before, MAIN IN, a pair, one channel), **MONO IN** (for a one-channel
input: stereo out, MISO, or mono out), **OUT** (ON TO the next, MAIN OUT, a pair, one channel) and, on an
output of its own, **IN MAIN MIX** (stay in the main mix too, or leave it). An input the interface hasn't is
silence; an output it hasn't goes into the main mix; half a pair is its one channel. The audio pop-up's IN CH
and OUT CH stay the main pairs.

```c
/* the lanes: an effect takes inputs and chains; a voice that only plays takes neither */
static UarLaneInfo lanes[5] = {{"SUB", UAR_LANE_INPUT | UAR_LANE_IN_OFF}, {"KICK", UAR_LANE_INPUT | UAR_LANE_IN_OFF}, ...};
static void mix_only(UarRouting *r, int n) { uar_fill_mix(r, n); }
static const UarPreset presets[] = {{"MIX ONLY", mix_only}, {"STEMS", uar_fill_stems}};
static UarRouting routing;        /* the main thread's */
static UarBox box;                /* handed to the audio thread */
static void changed(void *ud) { uar_box_publish(&box, &routing); uar_save(&page, path); }
static UarPage page = {"ROUTING", "HI5", lanes, 5, &routing, presets, 2, NULL, channels, changed, NULL, NULL, NULL};

/* at the start: defaults, the file, the hand-over, the pop-up's row */
uar_fill_mix(&routing, 5);
uar_load(&page, path);
uar_box_publish(&box, &routing);
static const UapRow rows[] = {{"ROUTING", uar_row_value, uar_row_adjust, uar_row_press, &page}};
uap_set_rows("HI5", rows, 1);

/* the page: its buttons while open (MENU stays the app's, for the pop-up over it), drawn over the page */
if (uar_page_is_open(&page) && uar_page_button(&page, UAP_A /* ... */)) return;
if (uar_page_is_open(&page)) uar_page_draw(&page, &my_draw, 0, 0, screen_w, screen_h);

/* the audio thread (process_mc) */
static UarFollow fol;
float g0, g1;
uar_follow(&fol, &box, frames, rate, &g0, &g1);   /* g0 .. g1: the 10 ms dip around a change */
perf_audio_gain(g0, g1, frames);                  /* with perflog, if perf_audio_output gets the sound before that dip */
UarPlan pl;
uar_resolve(&pl, &fol.cur, 5, NULL, in_ch, out_ch, in_pair, out_pair);
for (int v = 0; v < 5; v++) {
    if (!uar_take_lane(&pl, v, in, in_ch, vin[v], frames)) /* silence */;
    /* ... render voice v into st[v] ... */
    if (pl.l[v].to_mix) /* add st[v] into the mix */;
    uar_put_lane(&pl, v, out, out_ch, st[v], frames);  /* its own output, if any */
}
uar_put_main(&pl, out, out_ch, mix, frames);
```

`channels` fills `UarChannels` from `ua_status` (the interface's counts and the pop-up's pairs). `order` (NULL
above) lists the lanes in signal order where the app can reorder them (TrimFX's ORDER), and `note` adds to a
lane's name ("(OFF)"). The plan is a few comparisons a lane: resolve it every callback, since the counts change
when an interface is swapped. `routing.txt` is one line a lane by name (`KICK=in:5 out:4 keep`). The page uses
the same `UapDraw` and `UAP_*` buttons as the pop-up. The fold rows of 4d still suit settings that aren't
routing (RadioScan's IN GAIN).

## 5. Checking it on a Brick

With `<APP>_LOG=2` (a status line a second), play for a few minutes at 128 frames, then 64:

- `AUDIO`: `DUPLEX` or `PLAYBACK` on the direct path, the cores, real-time on;
- `HW`: the interface's real format and period;
- `STAT`: `dropouts 0`, `late calls` near 0, `gap max` near the buffer;
- no `ALSA lib ... overrun` / `underrun` lines;
- the system steps, one line each: `memory locked as touched`, `the cores kept out of deep idle`,
  `USB autosuspend off`, `USB interrupt (bus N) on core 2`. One that says `refused` or `not in
  /proc/interrupts` changes nothing; each can be turned off (`<APP>_MLOCK=0`, `_NOIDLE=0`, `_USBPM=0`,
  `_IRQ=0`) to compare;
- MIDI with a multi-port interface: `midi: opened ... port 2`, `port 3` ... one line each.

Then flip the app's default to brickio and say so in its changelog.
