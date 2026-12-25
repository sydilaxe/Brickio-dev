# The step editor (`stepseq`, `stepedit`)

A pop-up over any page where a lane's steps are set by hand. Every lane is on one page.

| Button | Does |
|---|---|
| D-pad | the lanes (up / down) and their steps (left / right) |
| A | the step on / off; a lane that's switched off is switched on first |
| X / B | the chosen lock of the step, up / down (a step that's off is set) |
| SELECT | the next lock |
| Y | the dice: new steps on the lane, about as many as it had |
| R1 | tap a step in while it plays: the one nearest to what is heard |
| hold L1 | erase the steps as they pass |
| L2 + left / right | turn the lane a step, locks and all |
| L2 + up / down | a longer / shorter lane (a shorter one keeps what's past its end) |
| L2 + A | an even (Euclidean) pattern again, with as many steps; again: steps |
| L2 + Y | clear the step's locks |
| L2 + L1, L2 + R1 | copy the step's locks, paste them; paste again on the same step: on every step of the lane |

A lane is dim while it plays the app's own even pattern. The first step changed makes it the player's, with the rest of
the beat as it was, so there is no mode to switch first.

## In an app

`stepseq` is the lane (`SqLane`): plain memory, up to 32 steps, 8 locks each. All zeros is "the app's own pattern, no
locks". The engine reads it, the song keeps it.

```c
#include "stepedit.h"

/* the locks: 0 is always "as the lane is set" */
enum { LK_CHANCE, LK_PITCH, LK_WHEN };
static void chance_text(int v, char *b, int n) { snprintf(b, n, "%d%%", 100 + 5 * v); }
static void pitch_text(int v, char *b, int n) { snprintf(b, n, "%+d", v); }
static void when_text(int v, char *b, int n) { snprintf(b, n, "%s", sq_cond_name(v)); }
static const SteLock locks[] = {{"CHANCE", LK_CHANCE, -19, 0, chance_text},
                                {"PITCH", LK_PITCH, -24, 24, pitch_text},
                                {"WHEN", LK_WHEN, 0, SQ_NCOND - 1, when_text}};
static const SteLane info[NV] = {{"KICK", 0xff6040, locks, 3}, /* ... */};
static SqLane lanes[NV]; /* what the editor works on */

static StepEdit steps = {.title = "STEPS", .close = "START+Y", .info = info, .lane = lanes, .n = NV, .max_len = 32,
                         .changed = take_lane, .now = heard_step, .say = toast, .rnd = rnd01};
```

- **Before a button or a draw**, fill `lanes` with what plays: a Euclidean lane too, its pattern in `on` and `own` 0. An
  app that keeps its steps in another shape (HI5's masks turned by a rotation) translates here and in `changed`.
- **`changed(lane, what)`**: hand the lane to the engine under the audio lock, and save. `STE_EVEN`: `own` is 0 again;
  set the app's pattern to `sq_hits` pulses. `STE_LEN`: the app's length. `STE_ON`: `off` is cleared.
- **`now(lane)`**: the place *heard*, in that lane's steps since the downbeat, or below 0 while stopped. Take the output's
  delay off (`aclock_position`), or steps tapped in land late.
- **On the audio thread**: `sq_hit(&lane, step)`, then the step's locks, and `sq_cond(lock, pass)` with
  `pass = step / len`. The app says what each lock does.
- **Buttons**: `ste_button(&steps, PN_X, mods, repeat)` with `padnav`'s buttons, `ste_tick` every frame with whether L1 is
  held. START, MENU and closing (`ste_close`) are the app's. An app whose Y changes values down and B is the shift passes its
  Y as `PN_B`, B held as `PN_L2` and another button as `PN_Y`, and says so in `down`, `hold` and `dice` for the hints.
- **Drawing**: `ste_draw` takes the audio pop-up's `UapDraw`.
- **Saving**: `sq_write` and `sq_read`, one line a lane.
