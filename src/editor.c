/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: the slice editor (design doc, "Editor"). A full screen drawn
 * over stock's while it is open, laid out like the SAMPLING menu's trim
 * screen: four encoder labels at the top, the waveform with the slice grid,
 * two hint rows at the bottom. It takes every key and encoder while open.
 *
 *   A TEMPO       1 BPM a step; FUNC held: 0.1 BPM; 30.0..300.0
 *   B DIV         1/1..1/64, straight and triplet (default 1/1)
 *   C STRT        where slice 1 starts: by 1/128 of the sample; FUNC held,
 *                 by one slice; never past END
 *   D END         where playback stops: by 1/128 of the sample; FUNC held,
 *                 slice boundaries from STRT; never before STRT; default
 *                 the sample's end (Trim End, decided 2026-12-07; DETECT's
 *                 peaks are no snap points, decided 2026-12-11)
 *   E             DETECT's list by tempo; without one, as A. Pushed with a
 *                 list: TEMPO to its top pick (as UP)
 *   F             ALIGN: the whole-bar tempos of STRT..END
 *   YES           SAVE (the slot's entry: TEMPO, DIV, STRT and END; the
 *                 editor stays open), or PRINT
 *                 once the entry is saved (slices to steps, print.c); with
 *                 no whole slice, NO WHOLE / SLICES
 *   FUNC + YES    audition the selected slice while held (audition.c)
 *   LEFT, RIGHT   the previous or next slice (silent)
 *   PAGE          the next page of 16 slices (wrapping), at its first slice
 *   NO            close; SAVE CHANGES? if anything is unsaved
 *   FUNC + NO     discard and close
 *   UP            DETECT on the whole sample, with a PLEASE WAIT box (NO
 *                 cancels); once it has a list, TEMPO to its top pick
 *
 * The screen follows SAMPLING's trim screen (sampling-menu-trace.md,
 * section 2): stock's small font, labels with their values under them, the
 * framed box with the kept region (STRT..END) inverted, the slice starts as ticks above the box and the selected
 * slice as a line joining its two ticks, the hints in two rows.
 *
 * Used with the pattern stopped: opening while it plays shows a message.
 * The work (the overview, DETECT) runs in steps at ev_tick, reading the
 * slot's audio afresh each step (core_sample_slot_audio).
 */
#include <stdint.h>
#include "analog-rytm-mk2/samples.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/machines.h"
#include "analog-rytm-mk2/screen.h"
#include "analog-rytm-mk2/seq.h"
#include "analog-rytm-mk2/moments.h"
#include "analog-rytm-mk2/smpl.h"
#include "analog-rytm-mk2/pads.h"
#include "temposlice.h"
#include "detect.h"
#include "euclid.h"

/* core-ar2's draw helpers (std.c), rows from the top */
void core_px(void *fb, int x, int y, int on);
void core_fill(void *fb, int x, int y, int w, int h, int on);
int core_text(void *fb, int x, int y, unsigned style, const char *str);
#define TEXT_SMALL 0x000u
#define TEXT_CENTRE 0x01u
#define TEXT_LEFT 0x00u
#define TEXT_INVERT 0x10u
/* the editor's text: SAMPLING's small font (core's CORE_FONT_LIST), glass
 * row y the text's top. The font's glyphs sit one row below the top its
 * height gives (GS07 in the emulator: asked for row 4, drawn from row 5). */
#define LIST_FONT_LEAD 1
static void txt(void *fb, int x, int y, int align, const char *s)
{
    core_text_draw(fb, CORE_FONT_LIST, x, 64 - core_font_height(CORE_FONT_LIST) - (y - LIST_FONT_LEAD), align, s);
}

/* panel codes (sampling-menu-trace.md, section 3; RIGHT inferred) */
#define K_YES 0x44
#define K_NO 0x45
#define K_LEFT 0x40
#define K_RIGHT 0x41
#define K_UP 0x42                       /* stock's lists: 0x42 steps back, 0x43 on (0x400743ac) */
#define K_DOWN 0x43
#define K_FUNC 0x80
#define K_PAGE 0x84                     /* stock's grid view: page + 1 on its release (0x4003cc94) */
#define K_REC 0x50                      /* the transport keys (stock's handler 0x40041734): */
#define K_STOP 0x52                     /* REC 0x50, PLAY 0x51, STOP 0x52 */
#define K_TRIG1 0x00                    /* trig keys 0x00..0x0f (stock's pattern keys, 0x4003cc94) */
#define K_PUSH_E 0x74                   /* knob pushes are 0x70..0x77, A..H (core-ar2 pages.h) */
#define F_PRESS 0x01
#define F_FUNC 0x02
#define F_REPEAT 0x08                   /* a held key's repeat (0x40071fa0: a press is bit 0 without bit 3) */
#define F_RELEASE 0x10
#define EV_KEY(ev) (*(const int32_t *)((const uint8_t *)(ev) + 12))
#define EV_FLAGS(ev) (*(const uint32_t *)((const uint8_t *)(ev) + 16))
#define EV_DELTA(ev) (*(const int32_t *)((const uint8_t *)(ev) + 16))
#define CTRL_DIRTY 0x20

/* stock's key state: nonzero while key code k is down (core-ar2's pads.c
 * reads FUNC the same way). FUNC is asked, not tracked from ev_key: its
 * release after a FUNC combo (FUNC + MUTE opens the sound menu) doesn't
 * always reach ev_key, and a tracked state then stays on. */
extern uint32_t KEY_HELD(int32_t key);
static int func_held(void)
{
    return KEY_HELD(K_FUNC) != 0;
}

#define W 128
#define COLS 126                        /* the box's inner columns, x 1..126 */
#define LABEL_Y 4                       /* the layout: SAMPLING's trim screen */
#define VALUE_Y 12
#define TICK_Y 19                       /* slice ticks: rows 19..21 */
#define SEL_Y 20                        /* the selected slice's line */
#define BOX_TOP 23                      /* frame rows 23 and 47 */
#define BOX_BOT 47
#define WAVE_MID 35                     /* inner rows 24..46 */
#define WAVE_HALF 11
#define HINT1_Y 51
#define HINT2_Y 59
#define HINT_GAP 6                      /* between the Y and N hints */
#define MSG_TICKS 30                    /* 1.5 s */

enum { IDLE, OPEN, CONFIRM, DETECTING, PRINT_ASK, TEMPO_ASK, MACHINE_ASK, EUC_ASK };

/* SLICE SAMPLE?, offered when an unsliced sample is picked for a TEMPO SLC
 * sound in the sample list, or a sound with one switches to TEMPO SLC
 * (design doc, "No slice data") */
static int prompt;
static void *ask_win;                   /* a question's stock window (ask_tick) */
static void *ask_under;
static int rec_closed;                  /* gs_rec_close ran as the editor opened */
static int trig_aud = -1;               /* the trig key whose preview plays, -1 none */                 /* the view on top when it was pushed */
static int ask_up(void);
/* STOP THE PATTERN / TO SLICE?, asked when the editor is to open while the
 * pattern plays (batch after GS70, replaces the refusal): the slot + 1 and
 * the position it asked for; then the editor opens once stopped */
static int stop_ask, stop_open;
#define SEQ_STOP ((void (*)(int, int))0x4009c43a)   /* (0, 0): the UI's stop (0x400419aa) */
static int dirty;                       /* a key or turn changed the screen: redraw at the next tick */

static struct {
    int state;
    int slot;
    int track;                          /* the track whose sound opened the editor */
    uint32_t tempo;
    int div;
    uint32_t trim;                      /* STRT, frames */
    uint32_t end;                       /* END, frames; past the sample = its end */
    int sel;                            /* the selected slice */
    uint32_t printed;                   /* the slot's entry when opened or saved; 0 none */
    uint32_t p_strt, p_end;             /* its STRT and END */
    int func;                           /* FUNC held at the last tick */
    uint32_t fit_bars;                  /* the last FIT's bars; 0 after anything else */
    uint32_t flip;                      /* while DETECT's list is kept, 1 + the candidate UP
                                         * last gave; 0 none (batch 18) */
    int progress;                       /* stock's progress box, -1 none */
    /* the overview: the peak of each column of the whole sample */
    uint8_t peak[W];
    int cols_done;
    /* a message over the screen */
    const char *msg1, *msg2;
    int msg_ticks;
} ed = {IDLE, 0, -1, 0, 0, 0, 0xffffffffu, 0, 0, 0, 0, 0, 0, 0, -1, {0}, 0, 0, 0, 0};

static struct gs_detect det;
/* the slot DETECT's list in det belongs to, 0 none */
static int det_slot;
static int det_keep_tempo;              /* this DETECT builds the list only: TEMPO stays */

/* DETECT's lists, one per sample slot, kept with the project in a core
 * cold blob (core-ar2 0.29: on the eMMC only, read when the editor opens
 * on the slot, written when a DETECT ends; decided 2026-12-09, replacing
 * 32 lists in RAM). A list holds the frame count it was found for and is
 * ignored when the slot's differs; a new file in the slot or a failed
 * DETECT clears it. 88 bytes a slot: the frame count, the tempo and UP's
 * list; DETECT's peaks are not kept (decided 2026-12-11, they were snap
 * points for STRT/END). DET_MAGIC tells this layout from the older one
 * with peaks, which reads as no list. */
STORE_FIELD(gs_detect);
#define DET_MAGIC 0x54534432u         /* "TSD2" */
static struct det_rec {
    uint32_t magic, frames, tempo, nseq;    /* frames 0: no list */
    uint32_t seq[GS_SEQ];
} rec;
_Static_assert(sizeof(struct det_rec) * 127 == 11176, "gs_detect's bytes in mod.json");
#define DET_AT(slot) ((unsigned)((slot) - 1) * sizeof(struct det_rec))
#define DET_HEAD (4 * sizeof(uint32_t))

/* det's finished list kept for slot */
static void det_keep(int slot)
{
    uint32_t i;
    rec.magic = DET_MAGIC;
    rec.frames = det.frames;
    rec.tempo = det.tempo;
    rec.nseq = det.nseq < GS_SEQ ? det.nseq : GS_SEQ;
    for (i = 0; i < GS_SEQ; i++)
        rec.seq[i] = i < rec.nseq ? det.seq[i] : 0;
    if (slot >= 1 && slot <= 127)
        core_store_write(STORE(gs_detect), 0, 0, &rec, DET_AT(slot), sizeof rec);
    det_slot = slot;
}

/* slot's kept list back into det: 1, or 0 none */
static int det_bring(int slot)
{
    struct core_sample_audio a;
    uint32_t i;
    if (slot < 1 || slot > 127 || core_sample_slot_audio(slot, &a) != 1 ||
        core_store_read(STORE(gs_detect), 0, 0, &rec, DET_AT(slot), DET_HEAD) != (int)DET_HEAD ||
        rec.magic != DET_MAGIC || !rec.frames || rec.frames != a.frames || rec.nseq > GS_SEQ ||
        core_store_read(STORE(gs_detect), 0, 0, &rec, DET_AT(slot), sizeof rec) != (int)sizeof rec)
        return 0;
    det.state = 4;
    det.frames = rec.frames;
    det.tempo = rec.tempo;
    det.npeaks = 0;                     /* not kept */
    det.nseq = rec.nseq;
    for (i = 0; i < rec.nseq; i++)
        det.seq[i] = rec.seq[i];
    det_slot = slot;
    return 1;
}

/* slot's list gone, kept and in RAM */
static void det_drop(int slot)
{
    static const uint32_t none[4];
    if (slot >= 1 && slot <= 127)
        core_store_write(STORE(gs_detect), 0, 0, none, DET_AT(slot), DET_HEAD);
    if (slot == det_slot)
        det_slot = 0;
}

/* slot's list dropped (its file changed); 0, a project load: the RAM copy
 * only, the loaded project's lists come from its own blob */
void gs_detect_forget(int slot)
{
    if (slot) {
        det_drop(slot);
        return;
    }
    det_slot = 0;
}

static void message(const char *a, const char *b)
{
    ed.msg1 = a;
    ed.msg2 = b;
    ed.msg_ticks = MSG_TICKS;
}

static int audio(struct core_sample_audio *a)
{
    return ed.slot && core_sample_slot_audio(ed.slot, a) == 1;
}

static uint32_t current_entry(void)
{
    return GS_ENTRY(ed.slot, ed.tempo, ed.div);
}

/* END in frames: the sample's end when it is past it */
static uint32_t end_of(const struct core_sample_audio *a)
{
    return ed.end < a->frames ? ed.end : a->frames;
}

/* the frames STRT..END */
static uint32_t span_of(const struct core_sample_audio *a)
{
    uint32_t e = end_of(a);
    return ed.trim < e ? e - ed.trim : 0;
}

/* the grid's whole slices from STRT before END (gs_grid_count, at most
 * 64, 2% slack), 0 none; *g set when it is not 0. What is left before
 * END is not there (Trim End 5a, decided 2026-12-07). */
static uint32_t grid_full(const struct core_sample_audio *a, struct gs_grid *g)
{
    if (!span_of(a) || gs_grid_make(g, ed.tempo, ed.div, a->rate) != 0)
        return 0;
    return gs_grid_count(g, span_of(a));
}

/* TEMPO, DIV, STRT or END differ from the slot's saved entry (STRT and
 * END are saved from 2026-12-08; TRIM dropped) */
static int unsaved(void)
{
    struct core_sample_audio a;
    if (ed.printed != current_entry())
        return 1;
    return !audio(&a) || ed.trim != ed.p_strt || end_of(&a) != ed.p_end;
}

/* YES PRINTs only when TEMPO, DIV, STRT and END match the slot's saved
 * entry (design doc, "Printing slices to steps") */
static int saved(void)
{
    return ed.printed != 0 && !unsaved();
}

/* the slot's sample has a tempo in smpl_tempo (a saved entry's, or one
 * another mod set, 1.1). With no entry the editor opens on that TEMPO
 * (sample tempo store design, Proposal 5); either way AUTO-DETECT does not
 * run (decided 2026-12-21) */
static int known_tempo;

static void load_slot(int slot)
{
    uint32_t e = gs_table_find(slot), t = gs_table_tempo(slot);
    ed.slot = slot;
    known_tempo = t != 0;
    ed.tempo = e ? GS_ENTRY_TEMPO(e) : t ? gs_tempo_clamp((int32_t)t) : GS_TEMPO_DEFAULT;
    ed.div = e ? gs_div_near(GS_ENTRY_DIV(e)) : GS_DIV_DEFAULT;   /* a dropped division: the nearest kept */
    ed.printed = e;
    if (!e || !gs_table_range(slot, &ed.p_strt, &ed.p_end))
        ed.p_strt = ed.p_end = 0;
    ed.trim = e ? ed.p_strt : 0;
    ed.end = e ? ed.p_end : 0xffffffffu;   /* none: the sample's end */
    ed.sel = 0;
    ed.fit_bars = 0;
    ed.flip = 0;
    ed.cols_done = 0;
    {
        int c;
        for (c = 0; c < W; c++)
            ed.peak[c] = 0;             /* no last view's columns from another slot */
    }
    if ((slot == det_slot && det.state == 4 && det.nseq) || (det_bring(slot) && det.nseq)) {
        ed.flip = 1;                    /* the list kept for the slot */
        return;
    }
    det_slot = 0;                       /* other slots' lists stay kept (gs_detect) */
    det.state = 0;
    det.npeaks = 0;
}

/* FUNC + a push of C's PRINT, run without the editor's screen (late batch
 * 2026-12-07): the editor's state machine with only its boxes drawn, over
 * the SMPL page; it closes once nothing is asked or shown */
static int quick;

int gs_editor_is_open(void)
{
    return ed.state != IDLE && !quick;
}

static void *base_view;             /* the top stock view when the editor opened (covered) */

static void detect(void);
static int top_pick(void);

void gs_editor_open(void)
{
    gs_editor_open_at(gs_current_slot());
}

/* the editor on slot. With AUTO-DETECT ticked, DETECT runs as it opens
 * only when smpl_tempo has no tempo for the slot and the slot has no kept
 * list, and sets TEMPO to the top pick (decided 2026-12-21; replaces
 * "on a saved one only builds the list", batch after GS67). A sample with
 * no tempo whose list is kept opens on its top pick, as the DETECT would
 * have set; one with a tempo keeps it and shows a kept list as it is. */
void gs_editor_open_at(int slot)
{
    struct core_sample_audio a;
    dirty = 1;
    if (ed.state != IDLE)
        return;
    if (!slot || core_sample_slot_audio(slot, &a) != 1) {
        message("NO SAMPLE", "LOADED TO SOUND");
        return;
    }
    if (core_transport()) {
        stop_ask = slot + 1;
        prompt = 0;
        return;
    }
    load_slot(slot);
    ed.track = core_current_track();
    ed.state = OPEN;
    gs_rec_close();                     /* GRID/STEP RECORDING off while open (batch 2026-12-09) */
    rec_closed = 1;
    base_view = core_top_view();
    gs_table_hold_edited(1);            /* the modified mark waits for the close (SAVE flash) */
    if (!gs_auto_detect())
        return;
    if (ed.flip) {
        if (!known_tempo)
            top_pick();
        return;
    }
    if (known_tempo)
        return;                         /* a tempo in smpl_tempo: no AUTO-DETECT */
    det_keep_tempo = 0;
    detect();
}

/* Stock's own screens over the editor (batch 14, decided 2026-12-06): the
 * top stock view when the editor opened is its base; while stock has pushed
 * another view or window above it (OS upgrade's UPGRADE OS NOW? and its
 * RECEIVING screen, pushed over any open menu), that view draws on top and
 * gets the keys, and the editor stays open beneath it, back when it goes.
 * Not while the editor's own stock screen is up (PLEASE WAIT). */
static int ask_pushing;                 /* inside ask_tick's push of stock's window */

static int covered(void)
{
    /* while stock's window is being pushed (its tick and a draw run inside
     * the push) ask_win is not set yet, so the window on top looked like a
     * stock screen over the editor: the page beneath showed for a frame
     * before PRINT SLICES / TO PULSES? (Connor's unit check 2026-12-08) */
    if (ask_pushing)
        return 0;
    switch (ed.state) {
    case OPEN: case CONFIRM: case PRINT_ASK: case TEMPO_ASK: case MACHINE_ASK: case EUC_ASK:
        return base_view && core_top_view() != base_view && !ask_up();
    default:
        return 0;
    }
}

static void close_box(void)
{
    if (ed.progress >= 0) {
        core_progress_close(ed.progress);
        ed.progress = -1;
    }
}

static void editor_close(void)
{
    if (rec_closed) {
        rec_closed = 0;
        gs_rec_restore();               /* back as it was when the editor opened */
    }
    trig_aud = -1;
    gs_audition_stop();
    close_box();
    ed.state = IDLE;
    quick = 0;
    base_view = 0;
    ed.flip = 0;                        /* the list itself stays kept for the slot (det_slot) */
    gs_table_hold_edited(0);            /* a SAVE's modified mark, now */
}

/* SAVE: the slot's entry, STRT and END with it; the editor stays open and
 * YES turns to PRINT (decided 2026-12-06; one entry per slot, so it always
 * fits, 2026-12-08) */
static int save(void)
{
    struct core_sample_audio a;
    if (!audio(&a) || gs_table_print(ed.slot, ed.tempo, ed.div, ed.trim, end_of(&a)) != 0) {
        message("SAVE FAILED", 0);
        return -1;
    }
    ed.printed = current_entry();
    gs_table_range(ed.slot, &ed.p_strt, &ed.p_end);
    return 0;
}

/* after PRINT: the editor closes back to where it was opened from (the
 * SOUND menu, or the page under SLICE SAMPLE?), PRINTED briefly over it
 * (decided 2026-12-06) */
static int close_after_msg;             /* PRINT: close as PRINTED clears (decided 2026-12-06) */

static char *num(char *p, int v);

static void print_close(void)
{
    ed.state = OPEN;                    /* PRINTED over the editor */
    message("PRINTED", 0);
    close_after_msg = 1;
}

/* PRINT: slices to steps on the current track (design doc, "Printing slices
 * to steps"; print.c). The checks first, each leaving the pattern as it
 * is; then PRINT SLICES TO STEPS? (n OF m SLICES when not
 * all fit), then CHANGE TEMPO? when the tempo in use differs. */
static struct {
    int track, n, m, clear;
    int notelen;                        /* the TRIG page LEN DIV gives (gs_print_len_value) */
    int skip;                           /* FUNC + G: the track already printed, nothing written */
    uint8_t step[128];
    int8_t micro[128];
} pr;
static char pr_text[] = "(nnn OF nnn SLICES)";

#define GS_SLC_INDEX 21                 /* STA's sound index: SLC */

static void normal_print(int t, int len, int scale);
static void euclid_print(void);
static int euclid_locks(int t);
static void tempo_or_close(void);

static void print_steps(void)
{
    int t = core_current_track(), len, scale, e;
    if (t < 0 || t >= GS_TRACKS)
        return;
    if (smpl_track_machine(t) != &gs_machine) {
        /* SET SMPL MACHINE / TO TEMPO SLC? (batch after GS70, replaces the
         * SMPL NOT / TEMPO SLC refusal): YES switches it and PRINT carries on */
        pr.track = t;
        ed.state = MACHINE_ASK;
        return;
    }
    e = gs_print_track(t, &len, &scale);
    if (e < 0)
        return;
    pr.track = t;
    pr.skip = 0;
    if (e == 1) {
        /* a euclidean track: PRINT SLICES / TO PULSES? Y/N, YES prints
         * (batch after GS84, decided 2026-12-08); FUNC + G on a track
         * already printed skips the question */
        if (gs_eu_hits(t) == 0) {
            /* no trig event sounds (both PLs at 0, or OP AND with a
             * generator at 0, say): nothing to print to, nothing changed;
             * TempoSlice never changes PL (batch after GS90, replaces the
             * PL1-from-DIV default). GS90 printed nothing and showed
             * PRINTED. */
            message("NO TRIG EVENTS TO", "PRINT LOCKS ONTO");
            return;                     /* the shortcut's editor closes as the box clears */
        }
        if (quick && gs_print_euclid_matches(t, pr.step, euclid_locks(t))) {
            pr.skip = 1;
            tempo_or_close();
            return;
        }
        ed.state = EUC_ASK;
        return;
    }
    normal_print(t, len, scale);
}

/* PRINT SLICES TO STEPS?: one trig with its SLC lock per slice, from step 1 */
static void normal_print(int t, int len, int scale)
{
    struct core_sample_audio a;
    struct gs_grid g;
    char *p;
    pr.m = audio(&a) ? (int)grid_full(&a, &g) : 0;
    if (pr.m <= 0)
        return;
    /* up to step 64 whatever the track's length (batch 9): stock keeps trigs
     * and locks past it; the clear runs to the later of the length and the
     * last step written */
    pr.n = gs_print_steps(ed.div, scale, (uint32_t)pr.m, 64, pr.step, pr.micro);
    if (pr.n < 0) {
        message("DIV FINER", "THAN SCALE");
        return;
    }
    pr.clear = pr.n && pr.step[pr.n - 1] + 1 > len ? pr.step[pr.n - 1] + 1 : len;
    if (!gs_print_room(t, pr.clear)) {
        message("LOCKS FULL", 0);
        return;
    }
    pr.notelen = gs_print_len_value(ed.div, scale);
    /* FUNC + push of G on a track already printed (its TRIG LEN too,
     * assumed 2026-12-08): no PRINT SLICES TO STEPS?, only CHANGE TEMPO?
     * if the tempo differs, else nothing (feedback after GS80, 2026-12-08) */
    if (quick && gs_print_matches(t, pr.step, pr.micro, pr.n, pr.clear) &&
        (pr.notelen < 0 || gs_print_len_get(t) == pr.notelen)) {
        pr.skip = 1;
        tempo_or_close();
        return;
    }
    p = pr_text;
    *p++ = '(';                         /* in parentheses (late batch 2026-12-07) */
    p = num(p, pr.n);
    *p++ = ' '; *p++ = 'O'; *p++ = 'F'; *p++ = ' ';
    p = num(p, pr.m);
    *p++ = ' '; *p++ = 'S'; *p++ = 'L'; *p++ = 'I'; *p++ = 'C'; *p++ = 'E'; *p++ = 'S';
    *p++ = ')';
    *p = 0;
    ed.state = PRINT_ASK;
}

/* CHANGE TEMPO? when the tempo in use differs, never under an external
 * clock (batch after GS67, decided 2026-12-07), else PRINTED */
static void tempo_or_close(void)
{
    if (!gs_ext_sync() && gs_tempo_in_use() != gs_tempo_step(ed.tempo)) {
        ed.state = TEMPO_ASK;
        return;
    }
    if (pr.skip)
        editor_close();                 /* already printed, tempo as saved: nothing to do */
    else
        print_close();
}

/* a euclidean track's SLC lock values for steps 1..64 in pr.step (0 no
 * lock): each sounding event's segment (cut index + 1, as AUTO plays it at
 * that event's step) on the step whose data stock's map says the event
 * reads (core_euclid_data_step), so the print sounds as AUTO by
 * construction (batch after GS93; replaces "lock n on step n"). Muted cuts
 * (OP AND, XOR, SUB) stay silent. The number of locks. */
static int euclid_locks(int t)
{
    struct gs_eu eu;
    int s, k, c, n = 0;
    for (s = 0; s < 64; s++)
        pr.step[s] = 0;
    if (!gs_eu_cuts(core_pattern_now(), t, &eu, 0))
        return 0;
    for (s = 0; s < eu.length && s < 64; s++) {
        if ((k = core_euclid_data_step(t, s)) < 0 || k >= 64 || (c = gs_eu_cut_at(&eu, s)) < 0)
            continue;
        if (!pr.step[k])
            n++;
        pr.step[k] = (uint8_t)(c + 1);
    }
    return n;
}

/* PRINT on a euclidean track (EUCLIDEAN SEQ on), after YES to PRINT
 * SLICES / TO PULSES? (batch after GS87, decided 2026-12-08; replaces
 * SLC to AUTO; PL is never changed, batch after GS90): SLC lock n on step n for each hit, none on the later steps up to 64,
 * trigs and other locks untouched, the sound's SLC as it was; then CHANGE
 * TEMPO? and PRINTED as on any track. Locks keep their numbers when PL,
 * RO or the length change later (accepted). */
static void euclid_print(void)
{
    int t = pr.track;
    if (core_current_track() != t) {    /* the lock calls work on the current track */
        ed.state = OPEN;
        return;
    }
    if (!gs_print_room(t, 0)) {
        ed.state = OPEN;
        message("LOCKS FULL", 0);
        return;
    }
    euclid_locks(t);
    gs_print_euclid(t, pr.step);
    gs_vsp_redraw();
    tempo_or_close();
}

/* the steps written: TRIG LEN, then CHANGE TEMPO? or PRINTED */
static void print_written(void)
{
    if (pr.notelen >= 0)
        gs_print_len_set(pr.track, pr.notelen);    /* TRIG LEN = DIV (2026-12-08) */
    tempo_or_close();
}

static void print_answer(int yes)
{
    if (ed.state == MACHINE_ASK) {
        int t = pr.track;
        ed.state = OPEN;
        if (!yes || core_current_track() != t)
            return;
        smpl_choose(t, &gs_machine);
        if (smpl_track_machine(t) == &gs_machine)
            print_steps();
        return;
    }
    if (ed.state == PRINT_ASK) {
        if (!yes) {
            ed.state = OPEN;
            return;
        }
        if (core_current_track() != pr.track) {     /* the lock calls work on the current track */
            ed.state = OPEN;
            return;
        }
        /* one write, playing or not (core_track_edit; smooth live PRINT,
         * decided 2026-12-08) */
        gs_print_write(pr.track, pr.step, pr.micro, pr.n, pr.clear);
        print_written();
        return;
    }
    if (yes)
        gs_tempo_set_in_use(gs_tempo_step(ed.tempo));
    if (pr.skip)
        editor_close();                 /* only the tempo asked: no PRINTED */
    else
        print_close();
}

/* FUNC + a push of C on the SMPL page (pages 1 and 2, TEMPO SLC sounds):
 * the editor's saved-state PRINT from the slot's saved TEMPO and DIV, with
 * the same questions and PRINTED, without opening the editor and while the
 * pattern plays too; no saved entry: NO SAVED SLICE / TO PRINT (late batch,
 * decided 2026-12-07) */
static void quick_print(void)
{
    struct core_sample_audio a;
    int slot = gs_current_slot();
    if (ed.state != IDLE)
        return;
    dirty = 1;
    if (!slot || core_sample_slot_audio(slot, &a) != 1) {
        message("NO SAMPLE", "LOADED TO SOUND");
        return;
    }
    if (!gs_table_find(slot)) {
        message("NO SAVED SLICE", "TO PRINT");
        return;
    }
    load_slot(slot);
    ed.track = core_current_track();
    ed.state = OPEN;
    quick = 1;
    base_view = core_top_view();
    print_steps();
}

/* ---- audition: the selected slice, as the grid stands now ---- */

static void audition(void)
{
    struct core_sample_audio a;
    struct gs_grid g;
    uint32_t n;
    if (!audio(&a) || !(n = grid_full(&a, &g)) || (uint32_t)ed.sel >= n)
        return;                         /* no whole slice: nothing (Trim End 7) */
    if (gs_audition(a.data, ed.trim + gs_grid_start(&g, (uint32_t)ed.sel),
                    ed.trim + gs_grid_end(&g, (uint32_t)ed.sel + 1, span_of(&a)), a.rate, 0) != 0)
        message("NO TRACK", 0);
}

/* ---- DETECT and FIT ---- */

/* DETECT analyses the whole sample (its first 41 s), STRT and END aside;
 * its list and PEAKS are kept for the slot with the project (gs_detect)
 * until the slot gets another file, and STRT and END moves never touch them
 * (Trim End 5c, decided 2026-12-07). While a list is kept, UP (hidden;
 * the hint stays "(E)") and a push of E set TEMPO to the list's top pick,
 * which E's turns then step on from (decided 2026-12-07 after GS53;
 * replaces "UP DETECTs once, then nothing"). The order: each candidate
 * best first, then its half and double, the bar re-rank's pick moved to
 * the front (detect.h). */
static int top_pick(void)
{
    if (!ed.flip || !det.nseq)
        return 0;
    ed.tempo = det.seq[0];
    ed.flip = 1;                        /* the list's current pick: index 0 */
    ed.fit_bars = 0;
    return 1;
}

static void detect(void)
{
    struct core_sample_audio a;
    if (top_pick())
        return;
    if (ed.slot == det_slot)
        det_slot = 0;                   /* the list is being replaced (kept until it is) */
    if (!audio(&a) || gs_detect_start(&det, a.frames, a.rate) < 0) {
        det_keep_tempo = 0;
        message("TOO SHORT", "TO DETECT");
        return;
    }
    ed.state = DETECTING;
    ed.progress = core_progress_open("DETECTING TEMPO");     /* decided 2026-12-07 */
}

/* DETECT and the overview: GS107's fixed budgets a UI tick (2 x 24000
 * frames, 48000). GS108's ~2 ms time cap made DETECT take ~13 s instead of
 * ~3 s with the same result and no stall ever seen by hand, so it went
 * (decided 2026-12-10); a cap comes back only if a stall shows on the unit. */
static void detect_tick(void)
{
    struct core_sample_audio a;
    uint32_t done, total;
    int r;
    if (!audio(&a) || a.frames != det.frames) {
        r = -1;
    } else {
        r = gs_detect_step(&det, a.data, 24000);
        if (r == 0)
            r = gs_detect_step(&det, a.data, 24000);
    }
    gs_detect_progress(&det, &done, &total);
    if (ed.progress >= 0)
        core_progress_set(ed.progress, (int)done, (int)total);
    if (r == 0)
        return;
    close_box();
    ed.state = OPEN;
    {
        int keep = det_keep_tempo;
        det_keep_tempo = 0;
        if (r > 0 && keep) {
            ed.flip = 1;
            det_keep(ed.slot);
            return;
        }
    }
    if (r > 0) {
        ed.tempo = det.tempo;
        ed.fit_bars = 0;
        ed.flip = 1;
        det_keep(ed.slot);
    } else {
        det.npeaks = 0;
        det_drop(ed.slot);
        message("NO TEMPO FOUND", 0);
    }
}

/* ---- the overview ---- */

static void overview_tick(void)
{
    struct core_sample_audio a;
    uint32_t budget = 48000;
    uint32_t v;
    if (!audio(&a))
        return;
    v = a.frames;
    while (ed.cols_done < COLS && budget) {
        uint32_t from = v / COLS * (uint32_t)ed.cols_done;
        uint32_t to = ed.cols_done == COLS - 1 ? v : from + v / COLS, i, m = 0;
        const int16_t *p = a.data;
        for (i = from; i < to; i++) {
            int32_t x = p[i];
            uint32_t v = (uint32_t)(x < 0 ? -x : x);
            if (v > m)
                m = v;
        }
        ed.peak[ed.cols_done++] = (uint8_t)(m >> 10);   /* 0..31 */
        budget = to - from >= budget ? 0 : budget - (to - from);
    }
}

/* ---- events ---- */

/* The sample list: turning SMP opens it and a pick there changes the
 * sound's SMP word while a stock view is stacked over the page (manual
 * 10.8). A change seen with such a view up this tick or the last, on the
 * same kit and track, is a pick; one without (a lock, the LFO, MIDI, a kit
 * or pattern change) is not. A switch to TEMPO SLC on the same sound is the
 * other way in. */
static struct {
    int kit, track, slot, running, view;
} was = {-1, -1, -1, 0, 0};
static int picked;

static void prompt_tick(void)
{
    const unsigned char *s = core_current_sound_item();
    int kit = core_current_kit(), t = core_current_track(), view = core_stock_overlay() != 0;
    int slot = s ? (GS_SOUND_WORD(s, GS_SMP_INDEX) >> 8) & 0xff : 0;
    /* the UI's sound, not the audio side's: a SMPL MACH change reached the
     * audio side's copy only when stock pushed the sound again, so a switch
     * could be seen late, outside the menu or while playing, and never asked
     * (batch 03 item 1, 2026-12-12) */
    int running = t >= 0 && t < GS_TRACKS && s && smpl_sound_machine(s) == &gs_machine;
    if (kit != was.kit || t != was.track)
        picked = 0;
    else if ((slot != was.slot || (running && !was.running)) && (view || was.view))
        picked = 1;                     /* picked in the list, or switched to TEMPO SLC in a
                                         * menu: asked once the menu is closed */
    if (kit == was.kit && t == was.track && running && !view && slot >= 1 && slot <= 127 &&
        !gs_table_find(slot) && ed.state == IDLE && !core_transport() && (picked || !was.running))
        prompt = 1;
    if (!view)
        picked = 0;
    if (prompt && (!running || view || kit != was.kit || t != was.track))
        prompt = 0;
    was.kit = kit;
    was.track = t;
    was.slot = slot;
    was.running = running;
    was.view = view;
}

/* The questions in stock's confirm window (two lines; Y/N at the end of
 * the last line, CONFIRM Y/N under a one-line question when several things
 * change; decided 2026-12-07): the editor's states and the page's flags
 * say what is asked, the tick pushes the window, its answer comes back
 * through ask_done and is acted on at the tick once the window has gone.
 * PRINT SLICES TO STEPS? stays the editor's own box (three lines). */
enum { Q_NONE, Q_SAVE, Q_TEMPO, Q_MACHINE, Q_STOP, Q_SLICE, Q_EUC };
static int ask_q;                       /* the question up, Q_NONE when none */
static int ask_reply;                   /* 0 none yet, 1 NO, 2 YES */

static void ask_done(int yes)
{
    ask_reply = yes ? 2 : 1;
}

static int ask_up(void)
{
    return ask_win && core_top_view() == ask_win;
}

static int ask_wanted(void)
{
    switch (ed.state) {
    case CONFIRM: return Q_SAVE;
    case TEMPO_ASK: return Q_TEMPO;
    case MACHINE_ASK: return Q_MACHINE;
    case EUC_ASK: return Q_EUC;
    case IDLE:
        return stop_ask ? Q_STOP : prompt ? Q_SLICE : Q_NONE;
    default:
        return Q_NONE;
    }
}

static void ask_answer(int q, int yes);

/* set while ask_tick pushes stock's confirm window: stock's push runs the
 * view controller's update, whose ev_tick came back into gs_editor_tick
 * and pushed again until the stack ran out (GS78 exception AR0176, found
 * in the emulator); that tick now does nothing */

/* YES or NO held down as ask_tick pushes a question (PRINT's YES before
 * CHANGE TEMPO?): its release is not the window's answer, so
 * gs_editor_key takes it */
static int ask_held = -1;

/* the last key event, a template for the NO a stale SLICE SAMPLE? gets
 * (core_stock_key wants a whole KeyEvent) */
static uint8_t key_tmpl[CORE_KEY_EVENT_SIZE];
static int key_tmpl_ok;
static struct { int kit, track, slot; } slice_asked;

/* SLICE SAMPLE? still fits: the same kit, track and slot, still TEMPO SLC,
 * still no entry, the pattern stopped. GS104's emulator check: the slot
 * turned back to a sliced one under the window and it stayed up */
static int slice_ask_fits(void)
{
    const unsigned char *s = core_current_sound_item();
    int t = core_current_track();
    int slot = s ? (GS_SOUND_WORD(s, GS_SMP_INDEX) >> 8) & 0xff : 0;
    return core_current_kit() == slice_asked.kit && t == slice_asked.track && slot == slice_asked.slot &&
           t >= 0 && t < GS_TRACKS && s && smpl_sound_machine(s) == &gs_machine && !gs_table_find(slot) &&
           !core_transport();
}

/* the window answered NO through stock's own key path, press and release */
static void ask_dismiss(void)
{
    uint8_t ev[CORE_KEY_EVENT_SIZE];
    unsigned i;
    if (!key_tmpl_ok)
        return;
    for (i = 0; i < sizeof ev; i++)
        ev[i] = key_tmpl[i];
    *(int32_t *)(ev + 12) = K_NO;
    *(uint32_t *)(ev + 16) = F_PRESS;
    core_stock_key(ev);
    *(uint32_t *)(ev + 16) = F_PRESS | F_RELEASE;
    core_stock_key(ev);
}

static void ask_tick(void *ctrl)
{
    int q;
    if (ask_win) {
        if (ask_up()) {
            if (ask_q == Q_SLICE && !slice_ask_fits()) {
                prompt = 0;
                ask_dismiss();          /* stale: closed as NO */
            }
            return;                     /* still asking */
        }
        if (!ask_reply && core_top_view() != ask_under)
            return;                     /* covered (a list over it, GS105's emulator check):
                                         * still there, unanswered; asked again on top */
        q = ask_q;
        ask_win = 0;
        ask_q = Q_NONE;
        if (q == ask_wanted())          /* still the question asked */
            ask_answer(q, ask_reply == 2);
        ask_reply = 0;
        dirty = 1;
        return;                         /* the next question, if any, from the next tick */
    }
    q = ask_wanted();
    if (q == Q_NONE || !ctrl)
        return;
    ask_reply = 0;
    ask_held = KEY_HELD(K_YES) ? K_YES : KEY_HELD(K_NO) ? K_NO : -1;
    ask_pushing = 1;
    ask_under = core_top_view();
    switch (q) {
    case Q_SAVE: ask_win = gs_confirm(ctrl, "SAVE CHANGES?", "Y/N", ask_done); break;
    case Q_TEMPO: ask_win = gs_confirm(ctrl, "CHANGE TEMPO?", "Y/N", ask_done); break;
    case Q_MACHINE: ask_win = gs_confirm(ctrl, "SET SMPL MACHINE", "TO TEMPO SLC? Y/N", ask_done); break;
    case Q_STOP: ask_win = gs_confirm(ctrl, "STOP THE PATTERN", "AND EDIT SLICE? Y/N", ask_done); break;
    case Q_SLICE:
        slice_asked.kit = core_current_kit();
        slice_asked.track = core_current_track();
        slice_asked.slot = gs_current_slot();
        ask_win = gs_confirm(ctrl, "SLICE SAMPLE?", "Y/N", ask_done);
        break;
    case Q_EUC: ask_win = gs_confirm(ctrl, "PRINT SLICES", "TO PULSES? Y/N", ask_done); break;
    default: break;
    }
    ask_pushing = 0;
    if (ask_win)
        ask_q = q;
}

static void ask_answer(int q, int yes)
{
    switch (q) {
    case Q_SAVE:
        if (!yes)
            editor_close();
        else if (save() == 0)
            editor_close();
        else
            ed.state = OPEN;            /* SAVE FAILED over the editor */
        break;
    case Q_TEMPO: case Q_MACHINE:
        print_answer(yes);
        break;
    case Q_EUC:
        ed.state = OPEN;                /* NO: nothing changed */
        if (yes)
            euclid_print();
        break;
    case Q_STOP:
        if (yes) {
            SEQ_STOP(0, 0);
            stop_open = stop_ask;       /* opens at the tick once stopped */
        }
        stop_ask = 0;
        break;
    case Q_SLICE:
        prompt = 0;
        if (yes)
            gs_editor_open();
        break;
    default:
        break;
    }
}

static int tempo_ask;                   /* FUNC + push of F, to do at the next tick */
static int32_t held_knob = -1;          /* the B or C push held (its key), -1 none */
static void *held_view;                 /* its page */
static int knob_released;               /* its release came */
static int print_on_release, print_go;  /* FUNC + G: PRINT once released */
static void held_header_tick(void);
static int print_ask;                   /* FUNC + push of G, to do at the next tick */
static void *print_view;                /* its page */
static void *tempo_view;                /* its page */
static int tempo_hdr;                   /* FUNC + push of F under the TEMPO popup: its header */
static void header_title(void *view, const char *text);

static void *last_ctrl;                 /* the view controller, from ev_tick */

void gs_editor_tick(void *ctrl)
{
    int redraw, had, f;
    if (ask_pushing)
        return;                         /* the tick stock runs inside ask_tick's push */
    redraw = dirty;
    had = prompt + 4 * (stop_ask != 0);
    f = func_held();
    dirty = 0;
    if (!ask_win)
        prompt_tick();                  /* not under the question: it decides */
    if (prompt + 4 * (stop_ask != 0) != had)
        redraw = 1;
    if (ed.state != IDLE && f != ed.func)
        redraw = 1;
    ed.func = f;
    if (ed.msg_ticks) {
        ed.msg_ticks--;
        redraw = 1;
    }
    last_ctrl = ctrl;
    ask_tick(ctrl);
    if (tempo_ask) {
        void *top = core_top_view();
        tempo_ask = 0;
        /* TEMPO ALIGNED in the header (batch after GS85; replaces TEMPO
         * RESET; 13 characters, where stock's header shows parameter names
         * of 15), as a page change shows its title; not while the TEMPO
         * popup (TempoMenuView, vtable 0x401d588c) covers the page */
        (void)top;
        if (gs_tempo_key())
            header_title(tempo_view, "TEMPO ALIGNED");
    }
    if (tempo_hdr) {
        /* under the TEMPO popup too: its window leaves the header bar
         * showing (batch after GS89, replaces GS73's none under the popup) */
        tempo_hdr = 0;
        header_title(tempo_view, "TEMPO ALIGNED");
    }

    if (print_ask) {
        void *top = core_top_view();
        print_ask = 0;
        /* PRINT SLICES in the header on every press (feedback after GS80,
         * 2026-12-08); not under the TEMPO popup. Its prompts come on the
         * push's release (batch after GS85) */
        if (!(top && *(const unsigned *)top == 0x401d588cu))
            header_title(print_view, "PRINT SLICES");
        print_on_release = 1;
    }
    held_header_tick();
    if (print_go) {
        print_go = 0;
        quick_print();
        redraw = 1;
    }
    if (stop_open && ed.state == IDLE && !core_transport()) {
        int slot = stop_open - 1;
        stop_open = 0;
        gs_editor_open_at(slot);
        redraw = 1;
    }
    if (quick && ed.state == OPEN && !ed.msg_ticks && !close_after_msg && !ask_win) {
        editor_close();                 /* the shortcut's PRINT: nothing left to ask or show */
        redraw = 1;
    }
    if (close_after_msg && (!ed.msg_ticks || ed.state != OPEN)) {
        close_after_msg = 0;
        if (ed.state == OPEN || ed.state == CONFIRM)
            editor_close();             /* back to where it was opened from, with PRINTED gone */
    }
    if (ed.state == OPEN && ed.cols_done < COLS) {
        overview_tick();
        redraw = 1;
    }
    if (ed.state == DETECTING) {
        detect_tick();
        redraw = 1;
    }
    {
        /* the preview's playhead moves: redrawn while it plays, and once
         * as it ends */
        static int was_playing;
        struct core_sample_audio a;
        uint32_t pf;
        int p = ed.state != IDLE && audio(&a) && gs_audition_pos(a.data, &pf);
        if (p || was_playing)
            redraw = 1;
        was_playing = p;
    }
    /* PLAY never reaches stock while the editor is open (ev_key takes every
     * key but STOP and REC, PLAY 0x51 included), so only a MIDI start can
     * start the pattern */
    if (ed.state != IDLE && !quick && core_transport()) {
        message("PATTERN STARTED", "EDITOR CLOSED");
        editor_close();
        redraw = 1;
    }
    if (redraw && ctrl)
        *((volatile uint8_t *)ctrl + CTRL_DIRTY) = 1;
}

/* LEFT and RIGHT: the previous or next slice, silently (FUNC + YES plays it) */
static void step_slice(int d)
{
    struct core_sample_audio a;
    struct gs_grid g;
    uint32_t n = audio(&a) ? grid_full(&a, &g) : 0;
    int s = ed.sel + d;
    if (!n)
        return;
    ed.sel = s < 0 ? 0 : (uint32_t)s >= n ? (int)n - 1 : s;
}

/* any whole slice between STRT and END */
static int whole_slices(void)
{
    struct core_sample_audio a;
    struct gs_grid g;
    return audio(&a) && grid_full(&a, &g) != 0;
}

static int key_inner(void *brain, void *ev);


/* The key whose press closed the editor: the rest of that key (its repeats
 * and release) is taken too, or it reaches the view under the editor (the
 * SOUND menu, its cursor still on SLICE EDITOR, opened the editor again on
 * YES's release; GS09 in the emulator). */
static int closing_key = -1;

/* whether a view with vtable vt is on the controller's list below the
 * topmost one (the SMPL page under a window) */
static void *view_below_top(unsigned vt)
{
    const uint8_t *c = last_ctrl;
    const uint32_t *n;
    void *top = core_top_view();
    int k;
    if (!c)
        return 0;
    n = *(const uint32_t *const *)(c + 28);
    for (k = 0; k < 32 && n && (const uint8_t *)n != c + 20; k++) {
        if (n[2] && (void *)n[2] != top && *(const unsigned *)n[2] == vt)
            return (void *)n[2];
        n = (const uint32_t *)n[0];
    }
    return 0;
}

#define K_KNOB_F 0x75                   /* knob F's push (keys 0x70..0x77, A..H) */
#define VT_TEMPO_VIEW 0x401d588cu       /* TempoMenuView, stock's TEMPO popup */
#define VT_SAMPLE_VIEW 0x401e3420u      /* the SMPL page */

/* FUNC + push of F with the TEMPO popup open over the SMPL page: the popup
 * takes knob pushes (its key handler 0x4006ada4 keeps 0x70..0x77), so
 * stock's knob handler, and ev_knob_key, never see it (GS73 feedback):
 * done here, ahead of the popup; 1 taken */
static int tempo_popup_key(int key, uint32_t fl)
{
    static int held = -1;
    const uint32_t *top;
    int t;
    void *page;
    if (key == held) {
        if (fl & F_RELEASE) {
            held = -1;
            if (key == held_knob)
                knob_released = 1;
        }
        return 1;
    }
    if (key != K_KNOB_F || !(fl & F_PRESS) || (fl & (F_RELEASE | F_REPEAT)) || !func_held())
        return 0;
    top = (const uint32_t *)core_top_view();
    if (!top || *top != VT_TEMPO_VIEW || !(page = view_below_top(VT_SAMPLE_VIEW)))
        return 0;
    t = core_current_track();
    if (t < 0 || t >= GS_TRACKS || smpl_track_machine(t) != &gs_machine)
        return 0;
    held = key;
    if (!gs_tempo_key())                /* the popup's BPM follows (print.c) */
        return 1;
    tempo_view = page;                  /* TEMPO ALIGNED from the next tick, held as without it */
    tempo_hdr = 1;
    held_knob = key;
    held_view = page;
    knob_released = 0;
    return 1;
}

/* a key of 0x00..0x8f other than but down in stock's key state */
static int other_key_held(int but)
{
    int k;
    for (k = 0; k < 0x90; k++)
        if (k != but && KEY_HELD(k))
            return 1;
    return 0;
}

int gs_editor_key(void *brain, void *ev)
{
    int key = EV_KEY(ev), was = ed.state, r;
    uint32_t fl = EV_FLAGS(ev);
    static int covered_key = -1;        /* a press stock's screen took: its release too */
    {
        unsigned i;
        for (i = 0; i < CORE_KEY_EVENT_SIZE; i++)
            key_tmpl[i] = ((const uint8_t *)ev)[i];
        key_tmpl_ok = 1;
    }
    if (ed.state == IDLE && tempo_popup_key(key, fl))
        return 1;
    if (ed.state != IDLE && key == K_REC)
        return 1;                       /* REC locked like PLAY (batch 2026-12-09; replaces
                                         * the GS85 batch's pass-through) */
    if (ed.state != IDLE && key == K_STOP) {
        /* STOP is stock's (a double tap cuts stray sounds), but only with no
         * other key down: held trig + STOP pastes trigs, FUNC + STOP a
         * pattern or track, PAGE + STOP a page (manual 11.12.9). Any key of
         * 0x00..0x8f held (the trigs, arrows, YES/NO, transport, knob
         * pushes, FUNC and the keys beside it, PAGE among them) keeps it;
         * the pads may be down. Its repeats and release follow the press. */
        static int stop_kept;
        if ((fl & F_PRESS) && !(fl & (F_RELEASE | F_REPEAT)))
            stop_kept = other_key_held(K_STOP);
        return stop_kept;
    }
    if (ask_held >= 0) {
        if (key == ask_held) {
            if (fl & F_RELEASE)
                ask_held = -1;
            return 1;
        }
        if ((fl & F_PRESS) && !(fl & (F_RELEASE | F_REPEAT)))
            ask_held = -1;
    }
    if (ask_win)
        return 0;                       /* the question's window takes them */
    if (covered()) {
        if ((fl & F_PRESS) && !(fl & (F_RELEASE | F_REPEAT)))
            covered_key = key;
        return 0;                       /* stock's screen over the editor takes them */
    }
    if (key == covered_key) {           /* its screen went on the press (NO): the rest is
                                         * neither the editor's nor the menu's below */
        if (fl & F_RELEASE)
            covered_key = -1;
        return 1;
    }
    covered_key = -1;
    if (closing_key >= 0 && ed.state == IDLE) {
        if (key == closing_key) {
            if (fl & F_RELEASE) {
                closing_key = -1;
            }
            return 1;
        }
        closing_key = -1;               /* another key: that release went missing */
    }
    r = key_inner(brain, ev);
    if (r && was != IDLE && ed.state == IDLE && (fl & F_PRESS) && !(fl & (F_RELEASE | F_REPEAT)))
        closing_key = key;              /* not a key passed on as an info box closed it */
    return r;
}

static int key_inner(void *brain, void *ev)
{
    int key = EV_KEY(ev);
    uint32_t fl = EV_FLAGS(ev);
    (void)brain;
    int func = func_held() || (fl & F_FUNC);
    if (ed.state == IDLE && (stop_ask || prompt))
        return 0;                       /* asked in stock's window (ask_tick) */
    if (ed.state == IDLE)
        return 0;
    if (ed.msg_ticks && (fl & F_PRESS) && !(fl & (F_RELEASE | F_REPEAT))) {
        /* a press while an info box (SAVED, PRINTED, ...) is
         * up clears it and acts (batch after GS84, decided 2026-12-08):
         * YES for PRINT over SAVED asks PRINT at once. Where the box was
         * the last thing (PRINTED, the shortcut's boxes over the SMPL
         * page) the editor closes with it and the key goes on to the page
         * beneath. */
        ed.msg_ticks = 0;
        dirty = 1;
        if (ed.state == OPEN && (close_after_msg || quick)) {
            close_after_msg = 0;
            editor_close();
            return 0;
        }
    }
    if (close_after_msg)
        return 1;                       /* PRINTED is up; the editor closes with it */
    dirty = 1;
    if (key == K_YES && (fl & F_RELEASE))
        gs_audition_stop();             /* the audition plays while YES is held */
    if (key >= K_TRIG1 && key < K_TRIG1 + 16 && ed.state == OPEN) {
        /* trig key k: slice k of the selection's page of 16 (slices 17-64 on
         * the pages LEFT/RIGHT reach), selected and played while held, as
         * FUNC + YES; another trig cuts it and plays its own (batch
         * 2026-12-09). Past the last slice: nothing. */
        if ((fl & F_PRESS) && !(fl & (F_RELEASE | F_REPEAT))) {
            struct core_sample_audio a;
            struct gs_grid g;
            uint32_t n = audio(&a) ? grid_full(&a, &g) : 0;
            int s = ed.sel / 16 * 16 + (key - K_TRIG1);
            if ((uint32_t)s < n) {
                ed.sel = s;
                trig_aud = key;
                audition();
            }
        } else if ((fl & F_RELEASE) && key == trig_aud) {
            trig_aud = -1;
            gs_audition_release();      /* the playhead runs on while it plays */
        }
        return 1;
    }
    if (key == K_PAGE && ed.state == OPEN) {
        /* the next page of 16 slices, wrapping after the last, at its
         * first slice; trig keys and PAGE LEDs follow ed.sel; the
         * pattern's page stays (batch 02, decided 2026-12-12) */
        if ((fl & F_PRESS) && !(fl & (F_RELEASE | F_REPEAT))) {
            struct core_sample_audio a;
            struct gs_grid g;
            uint32_t n = audio(&a) ? grid_full(&a, &g) : 0;
            int pages = n ? (int)(n + 15) / 16 : 1;
            ed.sel = (ed.sel / 16 + 1) % pages * 16;
        }
        return 1;
    }
    if ((key == K_LEFT || key == K_RIGHT) && ed.state == OPEN) {
        /* held, they scroll: one step for the press and each repeat (bit 3;
         * the GS24 emulator check showed a press-only test steps once per
         * hold, while stock's SMP list repeats), clamped at the first and
         * last slice */
        if ((fl & (F_PRESS | F_REPEAT)) && !(fl & F_RELEASE))
            step_slice(key == K_RIGHT ? 1 : -1);
        return 1;
    }
    if (!(fl & F_PRESS) || (fl & (F_RELEASE | F_REPEAT)))
        return 1;                       /* releases and repeats: taken, nothing to do (a
                                         * held FUNC+YES plays its slice out, once) */
    switch (ed.state) {
    case DETECTING:
        if (key == K_NO) {
            det.state = 0;
            det.npeaks = 0;             /* cancelled: no snap points either */
            det_keep_tempo = 0;
            close_box();
            ed.state = OPEN;
        }
        return 1;
    case PRINT_ASK:                     /* PRINT SLICES TO STEPS?: the editor's own box */
        if (key == K_YES || key == K_NO)
            print_answer(key == K_YES);
        return 1;
    case TEMPO_ASK: case MACHINE_ASK: case CONFIRM: case EUC_ASK:
        return 1;                       /* asked in stock's window (ask_tick) */
    default:
        break;
    }
    if (key != K_FUNC)
        ed.fit_bars = 0;
    switch (key) {
    case K_YES:
        if (func)
            audition();
        else if (!whole_slices())
            message("NO WHOLE", "SLICES");      /* Trim End 7 */
        else if (saved() && ed.slot != gs_current_slot())
            gs_load_slot(ed.slot);      /* the sound doesn't play it: LOAD, then PRINT
                                         * (decided 2026-12-07) */
        else if (saved())
            print_steps();
        else if (save() == 0)
            message("SAVED", 0);        /* as PRINTED; the editor stays open (batch after GS69) */
        break;
    case K_NO:
        if (func)
            editor_close();
        else if (unsaved())
            ed.state = CONFIRM;
        else
            editor_close();
        break;
    case K_UP:
        detect();
        break;
    case K_PUSH_E:
        if (func) {
            /* FUNC + push of E closes, mirroring the SMPL page's FUNC + push
             * of SLC that opens it (Connor 2026-12-08): as NO, SAVE
             * CHANGES? first when unsaved */
            if (unsaved())
                ed.state = CONFIRM;
            else
                editor_close();
        } else
            detect();                   /* as UP: DETECT, or with a list its top pick
                                         * (GS56 feedback 3, decided 2026-12-07) */
        break;
    case K_LEFT:
    case K_RIGHT:
        step_slice(key == K_RIGHT ? 1 : -1);
        break;
    default:
        break;
    }
    return 1;
}

/* STRT (which 0) or END (1) one step on (delta 1) or back (-1).
 *   plain   1/128 of the sample, before and after DETECT (decided
 *           2026-12-11: DETECT's peaks are no snap points)
 *   FUNC    slice points, before and after DETECT, each step changing the
 *           whole-slice count by one (decided 2026-12-07 after GS53;
 *           replaces FUNC's free 1/4096): END to the next slice boundary
 *           counted from STRT at TEMPO/DIV (back from a leftover: the last
 *           whole slice's end), on to at most the sample's end; STRT by one
 *           slice's length, back to at most the sample's start
 * STRT stays at least 1/4096 of the sample before END and END as far after
 * STRT; neither pushes the other (Trim End 5, 7, 9; decided 2026-12-07). */
static void trim_step(int which, int delta, int func)
{
    struct core_sample_audio a;
    uint32_t gap, lo, hi, cur, i;
    if (!audio(&a) || !a.frames)
        return;
    gap = a.frames / 4096 ? a.frames / 4096 : 1;
    if (which) {                        /* END: STRT + gap .. the sample's end */
        cur = end_of(&a);
        hi = a.frames;
        lo = ed.trim + gap < hi ? ed.trim + gap : hi;
    } else {                            /* STRT: 0 .. END - gap */
        cur = ed.trim;
        lo = 0;
        hi = end_of(&a) > gap ? end_of(&a) - gap : 0;
    }
    if (func) {
        struct gs_grid g;
        if (gs_grid_make(&g, ed.tempo, ed.div, a.rate) != 0)
            return;
        if (which) {                    /* the boundaries STRT + slice k's start, k 1..64 */
            uint32_t best = 0, found = 0;
            for (i = 1; i <= 64; i++) {
                uint32_t p = ed.trim + gs_grid_start(&g, i);
                if (p > hi)
                    p = hi;             /* past the sample: its end */
                if (p < lo)
                    continue;
                if (delta > 0 ? (p > cur && (!found || p < best)) : (p < cur && (!found || p > best)))
                    best = p, found = 1;
                if (p >= hi)
                    break;
            }
            if (!found)
                return;
            cur = best;
        } else {                        /* one slice's length */
            uint32_t len = gs_grid_start(&g, 1);
            if (delta > 0)
                cur = cur + len < hi ? cur + len : hi;
            else
                cur = cur > len ? cur - len : 0;
        }
    } else {
        uint32_t step = a.frames / 128;
        if (!step)
            step = 1;
        if (delta > 0)
            cur = cur + step < hi ? cur + step : hi;
        else
            cur = cur > lo + step ? cur - step : lo;
    }
    if (cur < lo)
        cur = lo;
    if (cur > hi)
        cur = hi;
    if (which)
        ed.end = cur;
    else
        ed.trim = cur;
}

#define DIV_COUNTS 3                    /* stock MUL's turn profile (0x417e37e4): 3 counts a step */

/* stock MUL's profile: the steps a turn of delta counts makes (a turn back
 * starts afresh; a fast turn counts double) */
static int mul_steps(int *acc, int delta)
{
    int d;
    if ((*acc > 0 && delta < 0) || (*acc < 0 && delta > 0))
        *acc = 0;
    *acc += delta >= 4 || delta <= -4 ? delta * 2 : delta;
    d = *acc / DIV_COUNTS;
    *acc -= d * DIV_COUNTS;
    return d;
}

/* E: the candidate nearest above (up) or below TEMPO; it becomes the one UP
 * last gave, so UP steps on from it. 0 at the end of the list. */
static int candidate_by_tempo(int up)
{
    uint32_t i, best = 0;
    int found = -1;
    for (i = 0; i < det.nseq; i++) {
        uint32_t t = det.seq[i];
        if (up ? t > ed.tempo && (found < 0 || t < best) : t < ed.tempo && (found < 0 || t > best)) {
            best = t;
            found = (int)i;
        }
    }
    if (found < 0)
        return 0;
    ed.tempo = best;
    ed.flip = (uint32_t)found + 1;
    ed.fit_bars = 0;
    return 1;
}

/* F: the whole-bar tempo nearest above (up) or below TEMPO (1-64 bars in
 * 30-300, as ALIGN), with ALIGN's bar count, so DOWN steps on from it.
 * 0 at the end. */
static int align_by_tempo(int up)
{
    struct core_sample_audio a;
    uint32_t n, t, best = 0, bars = 0;
    if (!audio(&a) || !span_of(&a))
        return 0;
    for (n = 1; n <= 64; n++) {                 /* STRT..END (Trim End 5) */
        if (!(t = gs_fit_bars(span_of(&a), a.rate, n)))
            continue;
        if (up ? t > ed.tempo && (!bars || t < best) : t < ed.tempo && (!bars || t > best)) {
            best = t;
            bars = n;
        }
    }
    if (!bars)
        return 0;
    ed.tempo = best;
    ed.fit_bars = bars;
    return 1;
}

int gs_editor_enc(void *brain, void *ev)
{
    int enc = EV_KEY(ev), delta = EV_DELTA(ev);
    uint32_t bars = ed.fit_bars;
    (void)brain;
    if (ask_up())
        return 1;                       /* nothing changes under a question (GS105: SMP's
                                         * list opened over SLICE SAMPLE?) */
    if (ed.state == IDLE || covered())
        return 0;
    if (ed.state != OPEN || !delta)
        return 1;
    dirty = 1;
    ed.fit_bars = 0;
    switch (enc) {
    case 0:
        ed.tempo = gs_tempo_clamp((int32_t)ed.tempo + delta * (func_held() ? 12 : 120));
        break;
    case 1: {   /* as stock's MUL turns: 3 counts a step, a fast turn a little faster */
        static int acc;
        int d = mul_steps(&acc, delta);
        if (!d)
            return 1;
        ed.div = gs_div_turn(ed.div, d);   /* the 11 kept divisions (2026-12-08) */
        break;
    }
    case 2:     /* C: STRT */
    case 3: {   /* D: END (Trim End, decided 2026-12-07); DETECT's list stays.
                 * With FUNC (slice points) they turn as MUL (3 counts a step,
                 * a fast turn double); plain, 1/128 one step a turn event,
                 * before and after DETECT (decided 2026-12-07 after GS53;
                 * no peak snapping, decided 2026-12-11) */
        static int acc[2];
        int d, f = func_held();
        if (!f) {
            acc[enc - 2] = 0;
            trim_step(enc == 3, delta > 0 ? 1 : -1, 0);
            break;
        }
        if (!(d = mul_steps(&acc[enc - 2], delta)))
            return 1;
        for (; d; d += d > 0 ? -1 : 1)
            trim_step(enc == 3, d > 0 ? 1 : -1, f);
        break;
    }
    case 4: {   /* E: DETECT's list by tempo; without one, as A (batch 19, 21) */
        static int acc;
        int d;
        if (!ed.flip || !det.nseq) {
            ed.tempo = gs_tempo_clamp((int32_t)ed.tempo + delta * (func_held() ? 12 : 120));
            break;
        }
        if (!(d = mul_steps(&acc, delta)))
            return 1;
        for (; d; d += d > 0 ? -1 : 1)
            if (!candidate_by_tempo(d > 0))
                break;                  /* the end of the list: no wrap */
        break;
    }
    case 5: {   /* F: ALIGN, the whole-bar tempos (batch 21) */
        static int acc;
        int d;
        ed.fit_bars = bars;             /* kept at the ends */
        if (!(d = mul_steps(&acc, delta)))
            return 1;
        for (; d; d += d > 0 ? -1 : 1)
            if (!align_by_tempo(d > 0))
                break;
        break;
    }
    default:
        break;
    }
    return 1;
}

/* ---- drawing ---- */

/* label centres: TEMPO, DIV, STRT, END; the slice fraction between DIV
 * and STRT (Trim End layout, decided 2026-12-07: DIV, ALIGN and their
 * rows 2 px left of batch 21's, STRT and END 27 px apart as (E)-(F)) */
static const uint8_t label_x[4] = {17, 45, 89, 116};
#define FRAC_X 67
#define FRAC_BAR_Y 10

static void label(void *fb, int col, const char *name, const char *value)
{
    txt(fb, label_x[col], LABEL_Y, CORE_ALIGN_CENTRE, name);
    txt(fb, label_x[col], VALUE_Y, CORE_ALIGN_CENTRE, value);
}

static void box(void *fb, const char *a, const char *b)
{
    core_fill(fb, 10, 20, 108, b ? 22 : 14, 0);
    core_fill(fb, 10, 20, 108, 1, 1);
    core_fill(fb, 10, b ? 41 : 33, 108, 1, 1);
    core_fill(fb, 10, 20, 1, b ? 22 : 14, 1);
    core_fill(fb, 117, 20, 1, b ? 22 : 14, 1);
    core_text(fb, 64, 24, TEXT_SMALL | TEXT_CENTRE, a);
    if (b)
        core_text(fb, 64, 32, TEXT_SMALL | TEXT_CENTRE, b);
}

/* a wider box of two or three lines (PRINT SLICES TO STEPS?) */
static void box3(void *fb, const char *a, const char *b, const char *c)
{
    int h = c ? 30 : 22;
    core_fill(fb, 4, 16, 120, h, 0);
    core_fill(fb, 4, 16, 120, 1, 1);
    core_fill(fb, 4, 16 + h - 1, 120, 1, 1);
    core_fill(fb, 4, 16, 1, h, 1);
    core_fill(fb, 123, 16, 1, h, 1);
    core_text(fb, 64, 20, TEXT_SMALL | TEXT_CENTRE, a);
    core_text(fb, 64, 28, TEXT_SMALL | TEXT_CENTRE, b);   /* font 16 has '(' and ')', 2 px wide */
    if (c)
        core_text(fb, 64, 36, TEXT_SMALL | TEXT_CENTRE, c);
}

static char *num(char *p, int v)
{
    if (v >= 100) *p++ = (char)('0' + v / 100 % 10);
    if (v >= 10) *p++ = (char)('0' + v / 10 % 10);
    *p++ = (char)('0' + v % 10);
    return p;
}

static void draw_editor(void *fb)
{
    struct core_sample_audio a;
    struct gs_grid g;
    char tb[8], db[6], nb[6], mb[6];
    uint32_t count = 0, k, per = 1;
    int c, tx = 1, has = audio(&a);
    core_fill(fb, 0, 0, W, 64, 0);
    gs_tempo_text(tb, ed.tempo, ed.tempo % 12 != 0);   /* hundredths when off a 0.1 step
                                                        * (DETECT, ALIGN; batch 15) */
    gs_div_text(db, ed.div);
    if (has)
        count = grid_full(&a, &g);
    if (count && (uint32_t)ed.sel >= count)
        ed.sel = (int)count - 1;        /* the count dropped below the selection: the new
                                         * last slice, no jump back (Trim End 8) */
    label(fb, 0, "TEMPO", tb);
    label(fb, 1, "DIV", db);
    label(fb, 2, "STRT", "(C)");        /* no values shown (Trim End, decided 2026-12-07) */
    label(fb, 3, "END", "(D)");
    {   /* the selected slice over the count, a 1 px bar between as wide as
         * the longer number + 2 (0 over 0 with no whole slice) */
        int nd, md, lw;
        num(nb, count ? ed.sel + 1 : 0)[0] = 0;
        num(mb, (int)count)[0] = 0;
        for (nd = 0; nb[nd]; nd++)
            ;
        for (md = 0; mb[md]; md++)
            ;
        lw = 4 * (nd > md ? nd : md) - 1 + 2;  /* the font's digits: 3 px and a gap */
        txt(fb, FRAC_X, LABEL_Y, CORE_ALIGN_CENTRE, nb);
        txt(fb, FRAC_X, VALUE_Y, CORE_ALIGN_CENTRE, mb);
        core_fill(fb, FRAC_X - lw / 2, FRAC_BAR_Y, lw, 1, 1);
    }
    /* the box: frame (rounded corners), the wave white on black, each
     * column's peak mirrored about the middle row */
    core_fill(fb, 1, BOX_TOP, W - 2, 1, 1);
    core_fill(fb, 1, BOX_BOT, W - 2, 1, 1);
    core_fill(fb, 0, BOX_TOP + 1, 1, BOX_BOT - BOX_TOP - 1, 1);
    core_fill(fb, W - 1, BOX_TOP + 1, 1, BOX_BOT - BOX_TOP - 1, 1);
    for (c = 0; c < ed.cols_done && c < COLS; c++) {
        int h = (ed.peak[c] * WAVE_HALF + 15) / 31;
        core_fill(fb, 1 + c, WAVE_MID - h, 1, 2 * h + 1, 1);
    }
    if (has && a.frames) {
        int y;
        uint32_t v = a.frames;
        per = v / COLS ? v / COLS : 1;
        tx = 1 + (int)(ed.trim / per);
        if (tx > COLS)
            tx = COLS;
        /* the kept region STRT..END inverted, as stock: white with the
         * wave in black; outside it plain, no END line (Trim End 6) */
        int ex = end_of(&a) >= v ? COLS : 1 + (int)((end_of(&a) - 1) / per);
        if (ex > COLS)
            ex = COLS;
        /* two fills a column (white, then the wave's span black), whole
         * bytes at a time, where single pixels cost ~2,900 calls a frame
         * (batch 01 item 3, decided 2026-12-11) */
        for (c = tx; c <= ex; c++) {
            int h = (ed.peak[c - 1] * WAVE_HALF + 15) / 31;
            core_fill(fb, c, BOX_TOP + 1, 1, BOX_BOT - BOX_TOP - 1, 1);
            core_fill(fb, c, WAVE_MID - h, 1, 2 * h + 1, 0);
        }
        /* the preview's playhead (FUNC + YES): a solid line XORed over the
         * box's column where the voice is, while it plays (batch 18) */
        {
            uint32_t pf;
            if (gs_audition_pos(a.data, &pf) && pf < v) {
                int px = 1 + (int)(pf / per);
                if (px >= 1 && px <= COLS) {
                    int h = (ed.peak[px - 1] * WAVE_HALF + 15) / 31;
                    int kept = px >= tx && px <= ex;
                    /* the column inverted: the wave's span one way, the rest the other */
                    core_fill(fb, px, BOX_TOP + 1, 1, BOX_BOT - BOX_TOP - 1, !kept);
                    core_fill(fb, px, WAVE_MID - h, 1, 2 * h + 1, kept);
                }
            }
        }
    }
    if (count) {
        /* a tick above the box at every slice start and at the last whole
         * slice's end (where any leftover starts, shown even with END on
         * it), the selected slice's edges included; a line on the middle tick row joins the selected
         * slice's ticks and ends at the slice's real end, the screen's edge
         * only when that is the sample's end (batch 14, decided 2026-12-06) */
        int x0 = tx, x1 = W;
        for (k = 0; k <= count; k++) {
            /* the grid point, also for the last slice when the 2% slack
             * ends it at END just short of it (GS56 feedback 1) */
            int x = 1 + (int)((ed.trim + gs_grid_start(&g, k)) / per);
            if (x > COLS && k < count)
                break;
            /* the last whole slice's end too, a guide for END (after GS53),
             * on the box's last column when it is the sample's end */
            core_fill(fb, x > COLS ? COLS : x, TICK_Y, 1, 3, 1);
            if (k == (uint32_t)ed.sel)
                x0 = x;
            if (k == (uint32_t)ed.sel + 1)
                x1 = x > COLS ? W : x + 1;
        }
        if ((uint32_t)ed.sel < count && x1 > x0)
            core_fill(fb, x0, SEL_Y, x1 - x0, 1, 1);
    }
    /* the hints (batch 21): DETECT and ALIGN under TEMPO and DIV, with
     * what works them below ("(E)" an encoder, "[UP]" a key); the YES and
     * NO hints on the right, N's ending at x 126, Fn+Y's under Y's */
    {
        const char *y = !saved() ? "Y: SAVE"
                        : ed.slot != gs_current_slot() ? "Y: LOAD" : "Y: PRINT";
        static const char nh[] = "N: CLOSE", fy[] = "Fn+Y: PREVIEW";
        int nx = W - 1 - core_text_width(CORE_FONT_LIST, nh);
        int yx = nx - HINT_GAP - core_text_width(CORE_FONT_LIST, y);
        int fw = core_text_width(CORE_FONT_LIST, fy);
        if (yx + fw > W - 1)
            yx = W - 1 - fw;            /* never past the edge */
        txt(fb, label_x[0], HINT1_Y, CORE_ALIGN_CENTRE, "DETECT");
        txt(fb, label_x[0], HINT2_Y, CORE_ALIGN_CENTRE, ed.flip && det.nseq ? "(E)" : "[UP]");
        txt(fb, label_x[1], HINT1_Y, CORE_ALIGN_CENTRE, "ALIGN");
        txt(fb, label_x[1], HINT2_Y, CORE_ALIGN_CENTRE, "(F)");
        txt(fb, yx, HINT1_Y, CORE_ALIGN_LEFT, y);
        txt(fb, nx, HINT1_Y, CORE_ALIGN_LEFT, nh);
        txt(fb, yx, HINT2_Y, CORE_ALIGN_LEFT, fy);
    }
    if (ed.state == PRINT_ASK)
        box3(fb, "PRINT SLICES TO STEPS?", pr.n < pr.m ? pr_text : "Y/N", pr.n < pr.m ? "Y/N" : 0);   /* no CLEARS TRACK (batch after GS70) */
}

void gs_editor_draw(void *bmp, void *ctrl)
{
    (void)ctrl;
    if (covered())
        return;                         /* stock's screen over the editor */
    if (quick) {                        /* the shortcut's PRINT: its box over the SMPL page */
        if (ed.state == PRINT_ASK)
            box3(bmp, "PRINT SLICES TO STEPS?", pr.n < pr.m ? pr_text : "Y/N", pr.n < pr.m ? "Y/N" : 0);
    } else if (ed.state != IDLE)
        draw_editor(bmp);
    if (ed.state == DETECTING && ed.progress >= 0)
        core_progress_draw(ed.progress, bmp);   /* PLEASE WAIT over the editor: stock drew it
                                                 * before ev_draw, under the editor's screen */
    if (ed.state != IDLE && !quick && ask_up())
        /* the question's window over the editor: stock drew it before
         * ev_draw, under the editor's screen */
        (*(void (**)(void *, void *))(*(uint8_t *const *)ask_win + 0x10))(ask_win, bmp);
    if (ed.msg_ticks && ed.msg1)
        box(bmp, ed.msg1, ed.msg2);
}

/* ev_leds: the PAGE LEDs follow the editor's slice pages (GS107 open item,
 * LED numbers traced 2026-12-10 from stock's grid view, 0x4003bec4): the
 * selection's page of 16 at stock's bright level, the other pages the
 * slices reach at its dim level / 2, as stock shows a pattern's pages, the
 * rest dark. Not while stock's own screen covers the editor, nor for the
 * shortcut's PRINT box over the SMPL page: stock's LEDs then. */
void gs_editor_leds(void)
{
    struct core_sample_audio a;
    struct gs_grid g;
    uint32_t n;
    int p, pages, cur, lit, dim;
    if (ed.state == IDLE || quick || covered())
        return;
    n = audio(&a) ? grid_full(&a, &g) : 0;
    pages = n ? (int)((n + 15) / 16) : 1;
    cur = ed.sel / 16;
    lit = core_led_level(0);
    dim = core_led_level(1) / 2;
    for (p = 0; p < 4; p++)
        core_led(CORE_LED_PAGE(p), p == cur ? lit : p < pages ? dim : 0);
}

/* FUNC + a push of the SLC knob (E, STA's record) on the SMPL page opens the
 * editor too, for a TEMPO SLC sound (batch 10, decided 2026-12-06), with the
 * SLICE EDITOR row's rules (gs_editor_open). Stock has no FUNC + push of its
 * own (a plain push); a push with a trig held is stock's lock clear, and a
 * pad held is a scene or performance: both stay stock's. The push's release
 * and repeats are taken with it (once open, the editor takes every key).
 * FUNC + a push of A (TUN) toggles the pitch lock the same way, FUNC + F
 * sets the saved TEMPO and FUNC + G PRINTs (decided 2026-12-14; B's and
 * F's before); FUNC + B and FUNC + C are stock's. */
#define STA_ID 0x2b
#define TUN_ID 0x27                     /* FUNC + push of A: pitch lock (varispeed.c) */
#define END_ID 0x2c                     /* FUNC + push of F (END's record: LEN): the saved TEMPO
                                         * (print.c; was B's until GS139, decided 2026-12-14) */
#define LOP_ID 0x2d                     /* FUNC + push of G (LOP): PRINT (was F's until GS139) */

/* the header's title for a moment, as stock's page change sets it
 * (0x40035fe8 with the view's UI object, +108) */
#define STR_FROM_CSTR ((void (*)(void *, const char *, void *))0x401bcff0)
#define STR_DTOR ((void (*)(void *))0x401bb540)
#define UI_SET_TITLE ((void (*)(void *, void *))0x40035fe8)
/* the UI object's listener dispatch: the job loop runs it ~68 ms after a
 * change; the header widget's listener 0x400370b4 copies the title into the
 * widget's own string (+0xa0), which is what the header draw shows. Run at
 * once so the redraw after a toggle never shows the earlier title for a frame
 * (GS95 emulator capture: VARISPEED ON/OFF swapped back for one frame) */
#define UI_NOTIFY ((void (*)(void *))0x40034470)

static void header_title(void *view, const char *text)
{
    char str[12];                       /* stock's string: 8 bytes, its allocator's byte after */
    if (!view)
        return;
    STR_FROM_CSTR(str, text, str + 8);
    UI_SET_TITLE(*(void **)((char *)view + 108), str);
    STR_DTOR(str);
    UI_NOTIFY(*(void **)((char *)view + 108));
}

/* The B and C headers stay while the knob is held and clear a moment
 * after its release (batch after GS85): stock's title (the UI object
 * +0x48, set by 0x40035fe8) shows for its timer at +0x4c, 0x46 view ticks,
 * counted down by 0x400360f4 (+0x46 set: titles frozen, left alone).
 * Held, the timer is put back each tick; released, it is cut to
 * HEADER_AFTER ticks (~0.5 s, the view tick taken as ~50 ms; 0.3 s
 * until GS89). */
#define TITLE_TIMER 0x4c
#define TITLE_FROZEN 0x46
#define TITLE_TICKS 0x46
#define HEADER_AFTER 10

static void held_header_tick(void)
{
    char *ui;
    if (held_knob < 0)
        return;
    ui = held_view ? *(char **)((char *)held_view + 108) : 0;
    if (!knob_released && KEY_HELD(held_knob)) {
        if (ui && !ui[TITLE_FROZEN] && *(volatile int32_t *)(ui + TITLE_TIMER) > 0)
            *(volatile int32_t *)(ui + TITLE_TIMER) = TITLE_TICKS;
        return;
    }
    if (ui && !ui[TITLE_FROZEN] && *(volatile int32_t *)(ui + TITLE_TIMER) > HEADER_AFTER)
        *(volatile int32_t *)(ui + TITLE_TIMER) = HEADER_AFTER;
    held_knob = -1;
    knob_released = 0;
    if (print_on_release) {
        print_on_release = 0;
        print_go = 1;                   /* FUNC + G's prompts on the release */
    }
}

int gs_knob_key(void *view, int32_t id, int32_t knob, int32_t key, uint32_t flags, uint32_t held)
{
    static int32_t taken = -1;
    int t;
    (void)view;
    (void)knob;
    if (ask_up() && key != taken) {     /* a knob push under a question: nothing opens */
        if ((flags & F_PRESS) && !(flags & (F_RELEASE | F_REPEAT)))
            taken = key;                /* and its release stays here too */
        return 1;
    }
    if (key == taken) {
        if ((flags & F_PRESS) && !(flags & (F_RELEASE | F_REPEAT)))
            taken = -1;                 /* a new push: its release went missing */
        else {
            if (!(flags & F_PRESS) || (flags & F_RELEASE)) {
                taken = -1;
                if (key == held_knob)
                    knob_released = 1;
            }
            return 1;
        }
    }
    if ((id != STA_ID && id != TUN_ID && id != END_ID && id != LOP_ID) || held || !func_held())
        return 0;
    if (!(flags & F_PRESS) || (flags & (F_RELEASE | F_REPEAT)))
        return 0;
    if (id == TUN_ID) {                 /* FUNC + push of A: varispeed (varispeed.c) */
        int r = gs_vsp_key();
        if (!r)
            return 0;
        taken = key;
        if (r >= 2) {                   /* VARISPEED ON / OFF in the header, held as B's
                                         * and C's (batch after GS89); set at once, not at
                                         * the next tick, so the last text never shows
                                         * first (batch after GS90) */
            header_title(view, r == 2 ? "VARISPEED ON" : "VARISPEED OFF");
            held_knob = key;
            held_view = view;
            knob_released = 0;
        }
        return 1;
    }
    t = core_current_track();
    if (t < 0 || t >= GS_TRACKS || smpl_track_machine(t) != &gs_machine)
        return 0;
    taken = key;
    if (id == END_ID) {                 /* FUNC + push of F: the tempo in use to the saved TEMPO */
        /* run from the next tick, outside stock's key dispatch (GS71:
         * froze with the TEMPO popup open) */
        tempo_view = view;
        tempo_ask = 1;
        held_knob = key;
        held_view = view;
        knob_released = 0;
        return 1;
    }
    if (id == LOP_ID) {                 /* FUNC + push of G: PRINT, from the next tick */
        print_view = view;
        print_ask = 1;
        held_knob = key;
        held_view = view;
        knob_released = 0;
        return 1;
    }
    gs_editor_open();
    return 1;
}
