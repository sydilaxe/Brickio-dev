# The shared control scheme (`padnav`)

Every app is played from the front panel. The shoulders only modify.

| Button | Does |
|---|---|
| D-pad | moves: a row, a column, a pedal, a ring. Held, it walks at a steady pace (110 ms) |
| X / B | change the selected thing up / down. Held, they repeat (70 ms), go faster after 1.5 s (30 ms), and take bigger steps after 12 repeats |
| hold L2 | X / B take fine steps and never speed up |
| L2 tapped alone | the app's (RadioScan: grab, TrimFX: the algorithm back) |
| A | the app's press: a footswitch, on / off, open |
| Y | the app's dice: roll the selected thing or its section |
| START tapped alone | the app's (play / stop). Held, it's a modifier for the app's combos |
| MENU | brickio's audio pop-up (`uapanel`), as before |

The page you were on, and the row and column on every page, come back at the next start.

The step editor (`stepedit`, [steps.md](steps.md)) keeps to the same scheme.

## In an app

```c
#include "padnav.h"

static PadNav nav;
static PnPlace place;

/* start */
pn_init(&nav);
pn_place_init(&place);
/* read place.* lines from the app's settings file with pn_place_line, then: */
pn_place_clamp(&place, NPAGES, rows_on, cols_on);

static void act(const PnAction *a)
{
    if (a->mods & PN_BIT(PN_R2)) { /* the app's own R2 combos */ return; }
    switch (a->kind) {
    case PN_MOVE: move(a->dx, a->dy); break;
    case PN_CHANGE: set(sel, pn_step_float(get(sel), a, step_of(sel), lo, hi)); break;
    case PN_PRESS: press(); break;
    case PN_DICE: if (!a->repeat) dice(); break;
    case PN_TAP: if (a->button == PN_START) play_stop(); else grab(); break;
    case PN_BUTTON: other(a->button); break; /* L1 / R1 pages, SELECT ... */
    }
}

/* a button from SDL or evdev, mapped to PN_* (MENU and F1 / F2 stay the app's) */
PnAction a;
if (pn_button(&nav, b, down, SDL_GetTicks(), &a)) act(&a);

/* every frame */
PnAction r[8];
int n = pn_tick(&nav, SDL_GetTicks(), r, 8);
for (int i = 0; i < n; i++) act(&r[i]);
```

- An app that doesn't want a repeat somewhere (RadioScan's station list, TrimFX's preset slot) skips actions with `a->repeat > 0` there.
- `pn_use(&nav, PN_L2)` when the app uses L2 in a combo that `padnav` can't see. Any button pressed while L2 or START is held already counts.
- While the audio pop-up is open, give it the buttons and call `pn_release_all` when it closes.
- `p.repeats`, `p.tap_mods` and the timings can be changed after `pn_init`.

## The apps

| App | Today | Taking it |
|---|---|---|
| RadioScan | the scheme by hand (main, from PR 23) | swap the hand-made repeat and L2 code for `padnav`; nothing changes for the player |
| TrimFX | the scheme by hand (PR 29); Y is the sticks' HOLD | the same swap; Y stays HOLD unless chosen otherwise |
| Jaffedrone | X / B pulses and Y dice on PLAY's rings (PR 29); the other pages turn with X up and Y down | `padnav` on PLAY; the other pages move to X up / B down, freeing Y for the dice |
| HI5, Conduit, Columbia Street | each its own scheme, written before this one | each page moved to the scheme, with a hint line, in its own PR |
