# The apps' audio with brickio 0.7.2

How each app applies brickio 0.7.2. Each app's own prompt starts from here: sync the library
(`tools/brickio-sync.sh`), then apply that app's section and the common part.

## Common to every app

- **Sync to 0.7.2** from `main`. Nothing changes in the build: the sync copies every header (`uaclock.h`
  and `uadev.h` are new) and the driver module, and every app already links `-ldl`.
- **48 kHz.** Keep `.rate` at 48000 (or the app's `<APP>_RATE`); don't use `UA_RATE_DEVICE`.
- **The notices:** change the `ua_tick()` note loop from `bit <= UA_NOTE_REOPEN` to `bit <= UA_NOTE_LAST`,
  so "CLOCK … NOT LOCKED" (`UA_NOTE_CLOCK`) is shown, and any later notices too.
- **The CLOCK row** shows in the pop-up by itself for an interface with more than one clock (the
  MCHStreamer): nothing to do.
- **`launch.sh`:** a comment line on `clock@<vendor:product>=internal|adat` in `audio.txt`.
- **Multichannel:** a setting in the app, off by default, kept in the app's own settings.
  - Use `.process_mc` (with or without the setting): the app does all the routing itself.
  - Off: channels 1–2 carry the mix, as now, and the input is the pair chosen in the pop-up.
  - On: the layout below for that app. Channels are counted from 1.
  - At most 8 channels each way: 8 mono channels, or four stereo pairs (1–2, 3–4, 5–6, 7–8).
- **The pop-up stays short (brickio 0.7.3):** where the app puts its multichannel rows in the audio
  pop-up, MULTICHANNEL is a one-press preset (OFF, then the app's layouts, such as STEMS or MIX ONLY) with
  the per-channel rows folded under it (`UAP_ROW_FOLD`, `UAP_ROW_DETAIL`).
- **Fewer channels than the layout.** Read `in_ch` / `out_ch` on every callback: they change when the
  interface is plugged in or swapped.
  - A lane past the interface's channels is dropped, and its sound goes to the mix where there is one.
  - Never write past `out_ch`.
  - A chosen input past `in_ch` reads as silence, and the setting's row says "not on this interface".
- **Mono and stereo in.** A mono input channel feeds both sides of a stereo voice. A pair feeds left
  and right.

## TrimFX

- **Multichannel mode "per effect":** a setting with two values.
  - **Chain** (the default): out 1–2, the input pair chosen.
  - **Per effect:** each of the four modules is its own insert.
    - Module 1: in 1–2, out 1–2. Module 2: in 3–4, out 3–4. Module 3: in 5–6, out 5–6.
      Module 4: in 7–8, out 7–8.
    - The modules run side by side, not in a chain, so four sends and four returns.
- On an interface with fewer than 8 channels, per effect uses the pairs there are. A module without a
  pair is bypassed, and its row says so.
- The speaker guard stays on.

## ColumbiaStreet

- **Output, multichannel:** 1–2 the mix; 3–6 breaks 1–4; 7 the bass. Each is mono by default.
- **Routing option:** for each source (break 1–4, the bass), choose where it goes.
  - The choices: the mix only, a mono channel (3–8), or a pair (3–4, 5–6, 7–8), the last for a
    stereo break.
  - A source sent to its own output stays in the mix too (the default) or leaves it (an option).
- **Input:** choose a pair for the sampler to record from.
- **Wi-Fi sync:** off by default while a USB audio interface is connected. It stays on with the
  speaker / headphones, as now. `CS_WIFI=1` keeps it on; `CS_WIFI=0` keeps it off.

## Conduit

- **Output, multichannel:** a setting with two layouts.
  - **Mix + tracks:** 1–2 the mix; 3–6 tracks 1–4, each mono.
  - **Stereo tracks:** tracks 1–4 on 1–2, 3–4, 5–6, 7–8, and no mix.
- **Input:** a setting with two values.
  - **Shared:** every track records from 1–2 (or the pair chosen in the pop-up).
  - **Per track:** each track records from its own input, a mono channel (1–8) or a pair.
- `CD_SR` stays fixed at 48000.

## Hi5

- **Output, multichannel:** 1–2 the mix; 3–7 SUB, KICK, SNARE, PERC, HAT, each mono.
- **Input:** each voice chooses its own input: off, a mono channel (1–8) or a pair. This replaces one
  input for all of them, and lives in the "INPUT INTO THE FM VOICES" rows.
- `HI5_INPUT=off` still turns every input off.

## RadioScan

- **Output, multichannel:** 1–2 the mix; 3–4 voice A; 5–6 voice B; 7–8 the morph output (the
  cross-modulation: vocode, FM, ring mod, spectral morph).
- **Input:** each voice chooses its live input, a stereo pair or a mono channel, in the "LIVE INPUT"
  rows.
- `RS_RATE` stays at 48000.

## Jaffedrone

- **Output, multichannel:** 1–2 the mix; 3–7 strings 1–5, each mono.
- **Input:** none (`no_input = 1`, as now).

## The routing page in each app (brickio 0.7.4)

Each app's multichannel layout above becomes a preset on brickio's routing page (`uaroute.h`,
integrating.md 4e), so every app routes the same way and the app's own routing table (`route.c`,
`RouteTable`, `RouteBox`) goes. The pop-up keeps one row, the preset, and A on it opens the page. The
app keeps what is its own: rendering its lanes apart (stems), and anything a lane's sound does in the
engine (Columbia Street's reverb sends). MULTICHANNEL OFF is the MIX ONLY preset with every input on
MAIN IN: channels 1–2 (the pop-up's pairs) as before.

| App | Lanes (what each can do) | Presets | Replaces |
|---|---|---|---|
| TrimFX | TONE, MOD, DELAY, REVERB (input, chain) | CHAIN, PER EFFECT, PARALLEL | its own routing table (done, TrimFX branch `claude/trimfx-shared-routing`) |
| Columbia Street | BREAK 1–4, BASS, REVERB (input: the break's sampler, MAIN IN = SAME; none for BASS, REVERB) | MIX ONLY, STEMS (3, 4, 5, 6, 7, mono, in the mix) | `route.c`, `routing.txt`'s `dest`, `leave_mix` (now per lane), `rec_in` |
| Conduit | TRACK 1–4 (input: what it records; MAIN IN = SHARED) | MIX ONLY, MIX + TRACKS (3–6 mono, in the mix), STEREO TRACKS (1–2 .. 7–8, out of the mix) | `route.c`, `P_MC`, `MC_OUT_*`, `MC_IN_*`, `trk_src` |
| Hi5 | SUB, KICK, SNARE, PERC, HAT (input or off: "INPUT INTO THE FM VOICES") | MIX ONLY, STEMS (3–7 mono, in the mix) | the per-voice output and input rows |
| RadioScan | VOICE A, VOICE B (input: LIVE INPUT), MORPH (none) | MIX ONLY, STEMS (3–4, 5–6, 7–8, in the mix) | `src/route.c` on the 0.7.2 branch |
| Jaffedrone | STRING 1–5 (none) | MIX ONLY, STEMS (3–7 mono, in the mix) | the MULTICHANNEL row's own routing |

For each app:
- Sync brickio, list the lanes and presets, give the page its `UapDraw` and buttons (as the pop-up's).
- In `process_mc`: `uar_follow`, `uar_resolve`, then `uar_take_lane` / `uar_put_lane` / `uar_put_main`
  in place of the app's own copies. A lane with `to_mix` goes into the mix; `pl.any_own` says whether
  to render the lanes apart.
- Read the app's old routing file once (or its MULTICHANNEL setting) and map it to a preset, so nobody
  loses their layout; then `routing.txt` is brickio's.
- The routing tests the apps have (2, 4, 8 channels; mono and pair inputs; a lane past `out_ch`
  dropped into the mix; an input past `in_ch` silent) move to brickio's `test_uaroute`; each app keeps
  a test that its lanes come out where the plan says.
