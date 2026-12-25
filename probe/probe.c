/* SPDX-License-Identifier: GPL-3.0-or-later */
/* BrickIO Probe: what a USB audio interface is, and how to run it best on the Brick (pr_engine.h).
 *
 *   brickio-probe                 the app: its own screen and buttons (SDL, loaded at run time)
 *   brickio-probe --cli [...]     the same on the command line (over SSH: no screen needed)
 *       --full         the full matrix (longer runs, more sizes), not the quick one
 *       --risky        also what may freeze the Brick (32 frames on a full-speed interface), last
 *       --no-drivers   don't compare the built-in and the newer driver
 *       --quiet        no clicks out (no cable check: latencies estimated, not measured)
 *       --firmware     the firmware test: 8 runs that matter on both drivers (30 s each, 90 with --full), with
 *                      the interface's feedback, clock, stalls, USB schedule and packets; named from
 *                      firmware.txt, compared with the last firmware test
 *       --bluebox-tune the bluebox tuning test (a bluebox with the metrics add-on): 6 stream starts, a long hold
 *                      (3 min, 10 with --full, or --secs) and 3 host buffer sizes, read through its 1.6 s windows;
 *                      the report says what each firmware setting it measures could be
 *       --midi-clock read|send|both   MIDI clock on the interface's MIDI port during each run: read what it
 *                      sends, send clock at 120 BPM, or both
 *       --card <id>    only this card (its ALSA id: "desktop")
 *       --secs <n>     each run's length
 *       --dir <path>   where the reports and the journal go (default: here)
 *       --forget       clear the journal of runs a probe before never ended
 *       --apply        write the choice into every app's audio.txt
 *       --inventory    only what's there, no runs
 *       --tool <what>  one of the app's tools (pr_tools.h), for --secs seconds: meters, tone, loop, watch, record, midi;
 *                      with --card, --rate <Hz>, --level <dB below full scale>, --out <n|all|walk>,
 *                      --signal <id|sine|pink|sweep>, --hz <n>, --ipad <2|4|8> (tone, meters, record: the bottom port)
 *   brickio-probe --run <file>, --tool-run <file>    one run, one tool (the probe starts these itself)
 *
 * The app: the first screen lists the interfaces and what can be done with them (find the best settings: the test
 * above; and the tools). What only one interface has (the bluebox's tests, a clock source, another USB
 * configuration) shows only while it's plugged in. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <SDL2/SDL.h>

#include "font5x7.h"
#include "pr_engine.h"
#include "pr_tools.h"
#include "../src/duplex.h"
#include "../src/plat.h"

#ifndef PR_VERSION
#define PR_VERSION "dev"
#endif

static const char *const APPDIRS[] = {"/mnt/mmc/MUOS/application", "/mnt/sdcard/MUOS/application", ".."};

/* ---------------------------------------------------------------- where it got to (probe.log: the launcher sends our output there) */
static volatile const char *stage = "starting";
static void step(const char *s)
{
    stage = s;
    fprintf(stderr, "probe: %s\n", s);
}
static void crashed(int sig)
{
    char m[200];
    const char *st = (const char *)stage;
    int n = snprintf(m, sizeof m, "probe: CRASHED (signal %d, %s) while: %s\n", sig, strsignal(sig), st);
    if (n > 0) (void)!write(2, m, (size_t)n);
    signal(sig, SIG_DFL);
    raise(sig);
}

/* ---------------------------------------------------------------- the command line */
static void run_short(char *o, size_t n, const PrRun *r)
{
    char lat[48];
    if (r->phase == PR_PHASE_CABLE && r->state == PR_DONE) {
        if (r->found) snprintf(o, n, "cable check: a loop, %.1f ms round trip (%d of %d clicks back)", r->lat_med, r->found, r->sent);
        else snprintf(o, n, "cable check: no loop (no click came back): latencies will be estimates");
        return;
    }
    if (r->state != PR_DONE) snprintf(lat, sizeof lat, "%s", pr_state_name(r->state));
    else if (r->loop && r->found) snprintf(lat, sizeof lat, "%.1f ms measured", r->lat_med);
    else snprintf(lat, sizeof lat, "~%.1f ms held", r->est_ms);
    snprintf(o, n, "%-8s %-13s %6d %4dx%d  %-20s xr %-3u late %-4u %s", r->driver ? "newer" : "built-in", dx_way_name(r->way), r->rate, r->frames,
             r->periods, lat, r->xruns, r->late, r->state != PR_DONE ? "" : pr_clean(r) ? "clean" : "NOT clean");
}

static int cli(PrOptions *o, int inventory_only, int forget, int apply)
{
    PrEngine *e = pr_new(o);
    if (!e) return 1;
    if (forget) pr_forget(e);
    printf("BrickIO Probe %s\n", PR_VERSION);
    int n = pr_inventory(e);
    fputs(pr_inventory_text(e), stdout);
    char unf[32][160];
    int nu = pr_unfinished(e, unf, 32);
    for (int i = 0; i < nu; i++) printf("NOTE: a probe before this one started '%s' and never ended it (or it got stuck): skipped (--forget to try again)\n", unf[i]);
    if (!n) { printf("\nNo USB audio interface found.\n"); pr_free_engine(e); return 1; }
    if (inventory_only) { pr_free_engine(e); return 0; }
    printf("\n");
    pr_start(e);
    int seen = 0;
    char last_phase[200] = "";
    while (pr_step(e)) {
        int nr;
        const PrRun *r = pr_runs(e, &nr);
        for (; seen < nr; seen++) {
            if (r[seen].state == PR_WAIT || r[seen].state == PR_RUNNING) break;
            char l[200];
            run_short(l, sizeof l, r + seen);
            printf("  %s%s%s\n", l, *r[seen].err && r[seen].state != PR_DONE ? "\n      " : "", r[seen].state != PR_DONE ? r[seen].err : "");
            fflush(stdout);
        }
        if (strcmp(last_phase, pr_phase(e))) snprintf(last_phase, sizeof last_phase, "%s", pr_phase(e)), printf("== %s\n", last_phase);
        usleep(50000);
    }
    printf("\n%s\nThe report: %s\n", pr_summary(e), pr_report_path(e));
    if (apply) {
        char note[600];
        int k = pr_apply(e, APPDIRS, 3, note, sizeof note);
        printf("Applied to %d app%s%s%s\n", k, k == 1 ? "" : "s", *note ? ": " : "", note);
    }
    pr_free_engine(e);
    return 0;
}

/* one tool, until --secs or Ctrl-C */
static volatile sig_atomic_t int_now;
static void interrupted(int sig) { (void)sig; int_now = 1; }

static int cli_tool(const PrOptions *o, const char *what, const char *sig, const char *out, int rate, int level, int hz, int ipad)
{
    static const char *N[] = {"meters", "tone", "loop", "watch", "record", "midi"};
    static const char *G[] = {"id", "sine", "pink", "sweep"};
    int mode = 0, n = 0;
    while (mode < 6 && strcmp(what, N[mode])) mode++;
    if (mode == 6) { fprintf(stderr, "--tool: meters, tone, loop, watch, record or midi\n"); return 2; }
    if (ipad && (mode == PT_PATCH || mode == PT_WATCH || mode == PT_MIDI)) { fprintf(stderr, "the iPad's port carries sound one way at a time: tone, meters or record\n"); return 2; }
    PrEngine *e = pr_new(o);
    static PtShm w;
    PtTool t;
    if (!e) return 1;
    pr_inventory(e);
    const PrCard *c = pr_cards(e, &n);
    if (!n && !ipad && mode != PT_MIDI) { printf("No USB audio interface found.\n"); pr_free_engine(e); return 1; }
    if (rate <= 0) rate = 48000;
    if (ipad) w.ipad = ipad, w.rate = rate, snprintf(w.card, sizeof w.card, "iPad");
    else if (n) pt_setup(&w, mode, c, rate);
    w.mode = mode, w.level = level > 0 ? -level : level, w.hz = hz, w.on = 1, w.keep_wifi = 1, w.secs = o->secs > 0 ? o->secs : mode == PT_WATCH ? 180 : 10;
    if (w.level < PT_LEVEL_MIN) w.level = PT_LEVEL_MIN;
    if (w.level > PT_LEVEL_MAX) w.level = PT_LEVEL_MAX;
    for (int i = 0; i < PT_NSIG; i++) if (!strcmp(sig, G[i])) w.sig = i;
    w.where = !strcmp(out, "all") ? PT_ALL : atoi(out);
    if (mode == PT_WATCH) pt_file(w.file, sizeof w.file, o->dir, "reports", w.card, "clock", "txt");
    if (mode == PT_RECORD) pt_file(w.file, sizeof w.file, o->dir, "recordings", w.card, "in", "wav");
    signal(SIGINT, interrupted), signal(SIGTERM, interrupted);
    int r = 1;
    if (pt_start(&t, &w) < 0) printf("%s\n", t.s ? t.s->err : w.err);
    else {
        unsigned seen = 0;
        for (int k = 0; pt_poll(&t) && !int_now; k++) {
            usleep(100000);
            const PtShm *s = t.s;
            if (mode == PT_MIDI) for (; seen != s->nlines; seen++) printf("%s\n", s->line[seen % PT_LINES]);
            if (mode == PT_WATCH) for (; seen != s->nev; seen++) printf("%s\n", s->ev[seen % PT_EVS]);
            if ((mode == PT_METERS || mode == PT_TONE) && k % 10 == 9 && s->state == PT_GOING) {
                if (s->out_now != -2) printf("out %d  ", s->out_now);
                if (s->ipad) printf("%s  ", s->port == 2 ? "iPad connected" : "waiting for the iPad");
                for (int i = 0; i < s->ch_in; i++) printf("%d:%.0f ", i + 1, pt_db(s->in[i].peak));
                printf(" dB peak\n");
            }
            if ((mode == PT_METERS || mode == PT_TONE || mode == PT_MIDI) && k >= w.secs * 10) break;
        }
        pt_stop(&t);
        const PtShm *s = t.s;
        if (*s->note) printf("NOTE: %s\n", s->note);
        if (s->state == PT_FAILED) printf("FAILED: %s\n", s->err);
        else r = 0;
        if (mode == PT_PATCH && s->done) {
            PrBuf b = {0};
            char p[400];
            pt_patch_text(s, &b), printf("%s", b.s), pr_free(&b);
            pt_patch_save(s, o->dir, p, sizeof p), printf("%s\n", *p ? p : "THE REPORT COULDN'T BE SAVED");
        }
        if (mode == PT_WATCH) printf("dropouts %u, clicks and slips %u, %.2f Hz\n%s\n", s->xruns, s->faults, s->hz_now, s->file);
        if (mode == PT_RECORD && r == 0) printf("%.1f s in %s\n", s->elapsed, s->file);
    }
    pt_free(&t);
    pr_free_engine(e);
    return r;
}

/* ---------------------------------------------------------------- SDL, loaded at run time */
#define F(n) __typeof__(SDL_##n) *n;
static struct {
    void *lib;
    F(Init) F(Quit) F(CreateWindow) F(CreateRenderer) F(CreateTexture) F(UpdateTexture) F(RenderCopy) F(RenderPresent) F(RenderClear)
    F(PollEvent) F(GetRendererOutputSize) F(NumJoysticks) F(IsGameController) F(GameControllerOpen) F(JoystickOpen) F(Delay) F(GetTicks)
    F(DestroyTexture) F(DestroyRenderer) F(DestroyWindow) F(ShowCursor) F(GetError)
} S;
#undef F

static int sdl_load(void)
{
    static const char *names[] = {"libSDL2-2.0.so.0", "libSDL2.so"};
    for (int i = 0; i < 2 && !S.lib; i++) S.lib = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
    if (!S.lib) return -1;
#define L(n) if (!(*(void **)&S.n = dlsym(S.lib, "SDL_" #n))) return -1;
    L(Init) L(Quit) L(CreateWindow) L(CreateRenderer) L(CreateTexture) L(UpdateTexture) L(RenderCopy) L(RenderPresent) L(RenderClear)
    L(PollEvent) L(GetRendererOutputSize) L(NumJoysticks) L(IsGameController) L(GameControllerOpen) L(JoystickOpen) L(Delay) L(GetTicks)
    L(DestroyTexture) L(DestroyRenderer) L(DestroyWindow) L(ShowCursor) L(GetError)
#undef L
    return 0;
}

/* ---------------------------------------------------------------- drawing: a pixel buffer, one texture */
static uint32_t *px;
static int W, H, SC = 2, CW, CH, COLS, ROWS;
enum { C_BG = 0xff10141a, C_FG = 0xffd8dde6, C_DIM = 0xff7c8796, C_HI = 0xffffc857, C_OK = 0xff6fd08c, C_BAD = 0xffff6b6b, C_BAR = 0xff2a3442, C_SEL = 0xff24354a };

static void fill(int x, int y, int w, int h, uint32_t c)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < W; i++) px[j * W + i] = c;
}

static void glyph(int x, int y, unsigned char ch, uint32_t c)
{
    if (ch < 32 || ch > 126) ch = '?';
    const uint8_t *g = FONT5X7[ch - 32];
    for (int r = 0; r < 7; r++)
        for (int k = 0; k < 5; k++)
            if (g[r] & (0x10 >> k)) fill(x + k * SC, y + r * SC, SC, SC, c);
}

/* text at a cell (col, row), cut at the screen's edge */
static void text(int col, int row, uint32_t c, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static void text(int col, int row, uint32_t c, const char *fmt, ...)
{
    char s[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    for (int i = 0; s[i] && col + i < COLS; i++) glyph((col + i) * CW + SC, row * CH + SC * 2, (unsigned char)s[i], c);
}

/* words wrapped to width cells from row; the rows used */
static int wrapped(int col, int row, int width, uint32_t c, const char *s, int max_rows)
{
    int used = 0;
    while (*s && used < max_rows) {
        const char *nl = strchr(s, '\n');
        int len = nl ? (int)(nl - s) : (int)strlen(s);
        if (len > width) {
            int cut = width;
            while (cut > 0 && s[cut] != ' ') cut--;
            if (cut == 0) cut = width;
            len = cut;
        }
        text(col, row + used, c, "%.*s", len, s);
        used++;
        s += len;
        while (*s == ' ' || *s == '\n') s++;
    }
    return used;
}

#include "tools_ui.h"

static void draw_runs(PrEngine *e, int row, int last_row, int scroll)
{
    int n;
    const PrRun *r = pr_runs(e, &n);
    int shown = last_row - row;
    int first = n - shown - scroll;
    if (first < 0) first = 0;
    for (int i = first; i < n && row < last_row; i++, row++) {
        char l[200];
        run_short(l, sizeof l, r + i);
        uint32_t c = r[i].state == PR_RUNNING ? C_HI : r[i].state == PR_WAIT ? C_DIM : r[i].state != PR_DONE ? C_BAD : pr_clean(r + i) ? C_OK : C_BAD;
        text(1, row, c, "%s", r[i].state == PR_RUNNING ? "running..." : l);
    }
}

static void draw_run(PrEngine *e)
{
    title(pr_phase(e));
    int row = 2;
    double p = pr_progress(e);
    fill(CW, row * CH, (COLS - 2) * CW, CH - SC, C_BAR);
    fill(CW, row * CH, (int)((COLS - 2) * CW * p), CH - SC, C_HI);
    row += 2;
    const PrRun *l = pr_live(e);
    if (l) {
        text(1, row++, C_FG, "%s driver, %s, %d Hz, %d frames x %d periods%s", l->driver ? "newer" : "built-in", dx_way_name(l->way), l->rate, l->frames,
             l->periods, l->debug ? ", driver debug on" : "");
        text(1, row++, C_DIM, "%.0f of %d s   xruns %u   periods %u   clicks back %d of %d", l->elapsed, l->secs, l->xruns, l->periods_done, l->found, l->sent);
    } else row += 2;
    row++;
    draw_runs(e, row, ROWS - 1, 0);
    footer("B stop after this run (the report is still written)");
}

static void draw_done(PrEngine *e, const Ui *u)
{
    title("done");
    int row = 2;
    row += wrapped(1, row, COLS - 2, C_FG, pr_summary(e), 12);
    text(1, row++, C_DIM, "report: %s", pr_report_path(e));
    if (*u->note) row += wrapped(1, row, COLS - 2, C_HI, u->note, 2);
    row++;
    draw_runs(e, row, ROWS - 1, u->scroll);
    footer("A apply the best to the apps (audio.txt)   B back   up/down scroll");
}

static int app(PrOptions *o)
{
    step("loading SDL");
    if (sdl_load() < 0) { fprintf(stderr, "probe: SDL2 can't be loaded: %s\n", dlerror()); return -1; }
    step("starting SDL (video, controllers)");
    if (S.Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) < 0) return -1;
    step("opening the window");
    SDL_Window *win = S.CreateWindow("BrickIO Probe", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1024, 768, SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_SHOWN);
    if (!win) { S.Quit(); return -1; }
    step("making the renderer");
    SDL_Renderer *ren = S.CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) fprintf(stderr, "probe: no accelerated renderer (%s): the plain one\n", S.GetError()), ren = S.CreateRenderer(win, -1, 0);
    if (!ren) { S.DestroyWindow(win), S.Quit(); return -1; }
    S.ShowCursor(0);
    if (S.GetRendererOutputSize(ren, &W, &H) < 0 || W <= 0 || H <= 0) W = 1024, H = 768;
    fprintf(stderr, "probe: screen %dx%d\n", W, H);
    SC = H >= 600 ? 2 : 1, CW = 6 * SC, CH = 10 * SC, COLS = W / CW, ROWS = H / CH;
    step("making the texture");
    SDL_Texture *tex = S.CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H);
    px = calloc((size_t)W * (size_t)H, 4);
    if (!tex || !px) {
        fprintf(stderr, "probe: no texture (%s)\n", tex ? "no memory" : S.GetError());
        if (tex) S.DestroyTexture(tex);
        free(px), px = NULL;
        S.DestroyRenderer(ren), S.DestroyWindow(win), S.Quit();
        return -1;
    }
    step("opening the controllers");
    /* On NextUI the stock firmware's SDL maps the Brick's pad by position (the right-hand button, A on the
     * Brick, as SDL's B), so A would quit: there the raw buttons are read instead, as NextUI itself reads them */
    Plat plat = plat_get();
    int have_gc = 0;
    for (int i = 0; i < S.NumJoysticks(); i++) {
        if (plat != PLAT_NEXTUI && S.IsGameController(i)) have_gc |= S.GameControllerOpen(i) != NULL;
        else S.JoystickOpen(i);
    }
    /* the raw buttons, numbered as the firmware numbers them. NextUI (its tg5040 platform.h): B 0, A 1, Y 2,
     * MENU 8. MustardOS's "muOS-Keys", with no controller mapping: B 4, A 5, Y 7, MENU 14 (a Brick Pro's one
     * higher) */
    char board[64];
    plat_board(plat, board, sizeof board);
    int pro = plat_is_pro(board) == 1;
    int raw_a = 1, raw_b = 0, raw_y = 2, raw_menu = 8;
    if (plat == PLAT_MUSTARDOS) raw_a = 5 + pro, raw_b = 4 + pro, raw_y = 7 + pro, raw_menu = 14 + pro;
    fprintf(stderr, "probe: %s%s%s, %s\n", plat_name(plat), *board ? ", board " : "", board,
            have_gc ? "a game controller" : "raw joystick buttons");
    /* the first frame before the inventory: something on the screen at once */
    fill(0, 0, W, H, C_BG);
    text(1, 1, C_FG, "BrickIO Probe %s: looking at the USB audio interfaces...", PR_VERSION);
    S.UpdateTexture(tex, NULL, px, W * 4), S.RenderClear(ren), S.RenderCopy(ren, tex, NULL, NULL), S.RenderPresent(ren);
    step("the inventory");
    PrEngine *e = pr_new(o);
    pr_inventory(e);
    step("the home screen");
    static Ui u;
    tl_reset();
    cards_text(u.cards, sizeof u.cards);
    while (!u.quit) {
        SDL_Event ev;
        while (S.PollEvent(&ev)) {
            int b = -1; /* 0 up, 1 down, 2 left, 3 right, 4 A, 5 B, 6 Y, 7 quit */
            if (ev.type == SDL_QUIT) b = 7;
            else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                switch (ev.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_UP: b = 0; break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: b = 1; break;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: b = 2; break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: b = 3; break;
                case SDL_CONTROLLER_BUTTON_A: b = 4; break;
                case SDL_CONTROLLER_BUTTON_B: b = 5; break;
                case SDL_CONTROLLER_BUTTON_Y: b = 6; break;
                case SDL_CONTROLLER_BUTTON_GUIDE: case SDL_CONTROLLER_BUTTON_BACK: b = 7; break;
                default: break;
                }
            } else if (!have_gc && ev.type == SDL_JOYBUTTONDOWN) {
                int k = ev.jbutton.button;
                b = k == raw_a ? 4 : k == raw_b ? 5 : k == raw_y ? 6 : k == raw_menu ? 7 : -1;
            } else if (!have_gc && ev.type == SDL_JOYHATMOTION) {
                int v = ev.jhat.value;
                b = v & SDL_HAT_UP ? 0 : v & SDL_HAT_DOWN ? 1 : v & SDL_HAT_LEFT ? 2 : v & SDL_HAT_RIGHT ? 3 : -1;
            } else if (ev.type == SDL_KEYDOWN) {
                switch (ev.key.keysym.sym) {
                case SDLK_UP: b = 0; break;
                case SDLK_DOWN: b = 1; break;
                case SDLK_LEFT: b = 2; break;
                case SDLK_RIGHT: b = 3; break;
                case SDLK_RETURN: case SDLK_a: b = 4; break;
                case SDLK_BACKSPACE: case SDLK_b: b = 5; break;
                case SDLK_y: b = 6; break;
                case SDLK_ESCAPE: b = 7; break;
                default: break;
                }
            }
            if (b < 0) continue;
            if (u.screen == HOME) {
                home_key(e, o, &u, b);
                if (u.screen == SETUP && (o->bbtune != (u.what == M_BBTUNE) || o->firmware != (u.what == M_BBFW))) {
                    o->bbtune = u.what == M_BBTUNE, o->firmware = u.what == M_BBFW;
                    pr_free_engine(e), e = pr_new(o), pr_inventory(e);
                }
            }
            else if (u.screen == INFO) info_key(&u, b);
            else if (u.screen == TOOL) tool_key(e, o, &u, b);
            else if (u.screen == SETUP) {
                int row[NLAB], nr = setup_rows(e, &u, row);
                if (b == 0 && u.sel > 0) u.sel--;
                else if (b == 1 && u.sel < nr - 1) u.sel++;
                else if (b == 2 || b == 3) {
                    switch (row[u.sel]) {
                    case 0: o->quick = !o->quick; break;
                    case 1: o->drivers = !o->drivers; break;
                    case 2: o->risky = !o->risky; break;
                    case 3: o->quiet = !o->quiet; break;
                    case 4: o->more_channels = !o->more_channels; break;
                    case 5: o->midi = (o->midi + (b == 3 ? 1 : 3)) & 3; break;
                    case 6: { static const int U[] = {0, 1, 2, 4}; int k = 0; while (k < 3 && U[k] != o->midi_urbs) k++; o->midi_urbs = U[(k + (b == 3 ? 1 : 3)) % 4]; break; }
                    default: o->lowlat_off = !o->lowlat_off;
                    }
                    /* the engine takes the options as it starts: a fresh one with them */
                    pr_free_engine(e), e = pr_new(o), pr_inventory(e);
                    cards_text(u.cards, sizeof u.cards);
                    nr = setup_rows(e, &u, row);
                    if (u.sel >= nr) u.sel = nr - 1;
                } else if (b == 6) pr_forget(e);
                else if (b == 4) {
                    int n;
                    pr_cards(e, &n);
                    if (n) pr_start(e), u.screen = RUN;
                } else if (b == 5) go_home(&u);
                else if (b == 7) u.quit = 1;
            } else if (u.screen == RUN) {
                if (b == 5 || b == 7) pr_stop(e);
            } else {
                if (b == 0) u.scroll++;
                else if (b == 1 && u.scroll > 0) u.scroll--;
                else if (b == 4) {
                    char note[300];
                    int k = pr_apply(e, APPDIRS, 3, note, sizeof note);
                    if (k) snprintf(u.note, sizeof u.note, "Written to %d app%s: %s", k, k == 1 ? "" : "s", note);
                    else snprintf(u.note, sizeof u.note, "%s", *note ? note : "No app's audio.txt found to write to.");
                } else if (b == 5) { /* the first screen again, with an engine that hasn't run */
                    pr_free_engine(e), e = pr_new(o), pr_inventory(e);
                    cards_text(u.cards, sizeof u.cards), u.note[0] = 0, u.scroll = 0, go_home(&u);
                } else if (b == 7) u.quit = 1;
            }
        }
        if (u.screen == HOME && !u.quit && S.GetTicks() - u.looked > 1000) { /* plugged in or out: look again */
            char now[sizeof u.cards];
            u.looked = S.GetTicks();
            cards_text(now, sizeof now);
            if (strcmp(now, u.cards)) {
                fill(0, 0, W, H, C_BG);
                text(1, 1, C_FG, "Looking at the USB audio interfaces...");
                S.UpdateTexture(tex, NULL, px, W * 4), S.RenderClear(ren), S.RenderCopy(ren, tex, NULL, NULL), S.RenderPresent(ren);
                S.Delay(700); /* (the interface sets itself up) */
                pr_free_engine(e), e = pr_new(o), pr_inventory(e);
                cards_text(u.cards, sizeof u.cards);
                absent_off(e, o);
            }
        }
        if (u.screen == RUN) {
            stage = "running the tests";
            if (!pr_step(e)) u.screen = DONE, step("the tests are done");
        }
        if (u.screen == TOOL) tool_tick(o);
        fill(0, 0, W, H, C_BG);
        if (u.screen == HOME) draw_home(e, &u);
        else if (u.screen == SETUP) draw_setup(e, o, &u);
        else if (u.screen == INFO) draw_info(&u);
        else if (u.screen == TOOL) draw_tool(e, &u);
        else if (u.screen == RUN) draw_run(e);
        else draw_done(e, &u);
        S.UpdateTexture(tex, NULL, px, W * 4);
        S.RenderClear(ren);
        S.RenderCopy(ren, tex, NULL, NULL);
        S.RenderPresent(ren);
        S.Delay(16);
    }
    tl_stop();
    pr_free(&u.info);
    pr_free_engine(e);
    pr_usb_restore(); /* (an interface moved to another USB configuration: as it was) */
    S.DestroyTexture(tex), S.DestroyRenderer(ren), S.DestroyWindow(win);
    S.Quit();
    free(px);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--run")) return pr_child_main(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "--tool-run")) return pt_child_main(argv[2]);
    setvbuf(stdout, NULL, _IOLBF, 0), setvbuf(stderr, NULL, _IONBF, 0); /* (a crash leaves the log whole) */
    signal(SIGSEGV, crashed), signal(SIGBUS, crashed), signal(SIGILL, crashed), signal(SIGFPE, crashed), signal(SIGABRT, crashed);
    fprintf(stderr, "probe: brickio-probe %s\n", PR_VERSION);
    PrOptions o = {.quick = 1, .drivers = 1, .dir = "."};
    const char *tool = NULL, *sig = "id", *out = "walk";
    int t_rate = 0, t_level = -PT_LEVEL_START, t_hz = 1000, t_ipad = 0;
    int use_cli = 0, inv = 0, forget = 0, apply = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--cli")) use_cli = 1;
        else if (!strcmp(a, "--full")) o.quick = 0;
        else if (!strcmp(a, "--risky")) o.risky = 1;
        else if (!strcmp(a, "--no-drivers")) o.drivers = 0;
        else if (!strcmp(a, "--quiet")) o.quiet = 1;
        else if (!strcmp(a, "--firmware")) o.firmware = 1;
        else if (!strcmp(a, "--bluebox-tune")) o.bbtune = 1;
        else if (!strcmp(a, "--midi-urbs") && i + 1 < argc) o.midi_urbs = atoi(argv[++i]);
        else if (!strcmp(a, "--no-lowlatency")) o.lowlat_off = 1;
        else if (!strcmp(a, "--midi-clock") && i + 1 < argc) {
            const char *m = argv[++i];
            o.midi = !strcmp(m, "read") ? 1 : !strcmp(m, "send") ? 2 : !strcmp(m, "both") ? 3 : 0;
        }
        else if (!strcmp(a, "--forget")) forget = 1;
        else if (!strcmp(a, "--apply")) apply = 1;
        else if (!strcmp(a, "--inventory")) inv = 1, use_cli = 1;
        else if (!strcmp(a, "--card") && i + 1 < argc) o.card = argv[++i];
        else if (!strcmp(a, "--secs") && i + 1 < argc) o.secs = atoi(argv[++i]);
        else if (!strcmp(a, "--keep-pipewire")) o.keep_pipewire = 1;
        else if (!strcmp(a, "--more-channels")) o.more_channels = 1;
        else if (!strcmp(a, "--dir") && i + 1 < argc) o.dir = argv[++i];
        else if (!strcmp(a, "--tool") && i + 1 < argc) tool = argv[++i];
        else if (!strcmp(a, "--signal") && i + 1 < argc) sig = argv[++i];
        else if (!strcmp(a, "--out") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(a, "--rate") && i + 1 < argc) t_rate = atoi(argv[++i]);
        else if (!strcmp(a, "--level") && i + 1 < argc) t_level = atoi(argv[++i]);
        else if (!strcmp(a, "--hz") && i + 1 < argc) t_hz = atoi(argv[++i]);
        else if (!strcmp(a, "--ipad") && i + 1 < argc) t_ipad = atoi(argv[++i]);
        else if (!strcmp(a, "--ko") && i + 1 < argc) o.ko = argv[++i];
        else if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
            fprintf(stderr, "brickio-probe %s: [--cli] [--full] [--risky] [--no-drivers] [--quiet] [--firmware] [--bluebox-tune] [--midi-clock read|send|both] [--midi-urbs 1-7] [--no-lowlatency] [--card id] [--secs n] [--keep-pipewire] [--more-channels] [--dir path] [--forget] [--apply] [--inventory] [--tool meters|tone|loop|watch|record|midi [--rate Hz] [--level dB] [--out n|all|walk] [--signal id|sine|pink|sweep] [--hz n] [--ipad 2|4|8]]\n", PR_VERSION);
            return 2;
        } else fprintf(stderr, "probe: ignoring the argument '%s' (--help for the options)\n", a); /* (the menu may pass its own) */
    }
    if (tool) {
        o.keep_wifi = 1;
        int r = cli_tool(&o, tool, sig, out, t_rate, t_level, t_hz, t_ipad);
        pr_usb_restore();
        return r;
    }
    if (use_cli) {
        o.keep_wifi = 1; /* (over SSH: the network stays) */
        int r = cli(&o, inv, forget, apply);
        pr_usb_restore();
        return r;
    }
    if (app(&o) < 0) {
        fprintf(stderr, "probe: no screen (SDL: %s)\n", S.GetError ? S.GetError() : "not found");
        if (!isatty(0)) { /* started from the menu: no tests run blind; what's there, into the log */
            fprintf(stderr, "probe: started from the menu without a screen: only the inventory (run ./brickio-probe --cli over SSH for the tests)\n");
            int r = cli(&o, 1, 0, 0);
            pr_usb_restore();
            return r;
        }
        fprintf(stderr, "probe: on the command line instead\n");
        o.keep_wifi = 1;
        int r = cli(&o, 0, forget, apply);
        pr_usb_restore();
        return r;
    }
    return 0;
}
