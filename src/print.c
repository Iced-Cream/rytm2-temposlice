/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: PRINT's pattern writes (design doc, "Printing slices to
 * steps"), through stock's own routines on the current pattern and track.
 * Every address is OS 1.74's (ARMKII\work\ar2-slicer\print-steps-trace.md,
 * 2026-12-06; track-swap-trace.md, 2026-12-08). UI task; the pattern may
 * play (the write goes through core_track_edit).
 *
 * rec: the pattern's track object, 0x400ab29e(pattern, track); its vtable
 * +0x28 answers the track data D (trig words at +2 * step, micro timing at
 * +0x140 + step), +0x2c is the pattern's lock store object. The pattern
 * objects sit at odd addresses: D is read and written as bytes.
 */

#include <stdint.h>
#include "analog-rytm-mk2/lock.h"
#include "analog-rytm-mk2/track.h"
#include "analog-rytm-mk2/screen.h"
#include "slice.h"
#include "temposlice.h"

#define APP ((unsigned (*)(void))0x4017fa0a)
#define CURRENT_PATTERN ((unsigned (*)(unsigned))0x400af0ac)
#define TRACK_REC ((unsigned (*)(unsigned, int))0x400ab29e)
#define TRACK_LENGTH ((int (*)(unsigned))0x400c0524)
#define TRACK_SCALE ((int (*)(unsigned))0x400c0c24)     /* 0..6: 2x, 3/2x, 1x, 3/4x, 1/2x, 1/4x, 1/8x */
#define EUCLID ((unsigned char (*)(unsigned))0x400c0e6e)        /* 1: euclidean mode */
#define PL1_SET ((void (*)(unsigned, int))0x400c0f2a)   /* (rec, pulses): clamped to the length */
#define PL1 ((unsigned char (*)(unsigned))0x400c0efa)
/* the track's euclidean map made again from its settings: stock's
 * parameter set (0x400a9d5a) calls it after PL1, PL2, EUC and the other
 * euclidean setters; the setters alone leave the map as it was (late batch
 * item 5, 2026-12-07) */
#define EU_REGEN ((void (*)(unsigned, int))0x400c1a04)
#define PL2 ((unsigned char (*)(unsigned))0x400c0f98)
#define STA_ID 0x2b                     /* STA's parameter record: SLC */
#define LOCK_CODE ((int (*)(int))0x40006ea8)    /* a record's lock code (STA's: SLC's) */
#define TRIG_ON 0x01                    /* the trig word's low byte */
#define TRACK_LOCKS 0x162a
#define STEP_LOCKS 0x58
#define CODES 42

/* tempo: the project settings (app + 0x30) and the pattern settings
 * (pattern + 0x2c), each with its data at vtable +0x28 */
#define PROJECT ((unsigned (*)(unsigned))0x400ae492)
#define PATTERN_SETTINGS ((unsigned (*)(unsigned))0x400ab34a)
#define PATTERN_TEMPO_ON ((unsigned char (*)(unsigned))0x400b683c)   /* (project): PATTERN, not GLOBAL */
#define SEQUENCER ((unsigned (*)(void))0x40181790)
#define EXT_SYNC ((unsigned char (*)(unsigned))0x400353e4)   /* (sequencer): tempo from an external clock
                                         * (the main screen's sync icon, 0x400c82e6) */
#define PATTERN_TEMPO_SET ((void (*)(unsigned, int))0x400aae98)       /* (pattern settings, t) */
#define GLOBAL_TEMPO_SET ((void (*)(unsigned, int, int))0x400b68ba)   /* (project, t, 1) */
#define CLOCK_TEMPO ((void (*)(int))0x4011f31a)                     /* the engine's, pattern mode */
#define CLOCK_OVERRIDE ((void (*)(int))0x4011f2c8)                  /* the engine's: t fixes the playing tempo, -1 follows the pattern's */

static unsigned data_of(unsigned obj)
{
    return obj ? (*(unsigned (**)(unsigned))(*(unsigned *)obj + 0x28))(obj) : 0;
}

static unsigned rec_of(int track)
{
    unsigned pat = CURRENT_PATTERN(APP());
    return pat ? TRACK_REC(pat, track) : 0;
}

int gs_print_track(int track, int *len, int *scale)
{
    unsigned rec = (unsigned)track < 12 ? rec_of(track) : 0;
    if (!rec)
        return -1;
    *len = TRACK_LENGTH(rec);
    *scale = TRACK_SCALE(rec);
    return EUCLID(rec) == 1 ? 1 : 0;
}

int gs_print_room(int track, int len)
{
    return core_lock_room(track, STA_ID, len) >= 0;
}

/* a step of track with a stock lock on it (the live store's words) */
static int has_locks(unsigned rec, int track, int s)
{
    unsigned obj = *(unsigned *)(rec + 0x2c), L = data_of(obj);
    const volatile unsigned char *w;
    int c;
    if (!L)
        return 0;
    w = (const volatile unsigned char *)(L + TRACK_LOCKS * (unsigned)track + STEP_LOCKS * (unsigned)s);
    for (c = 0; c < CODES; c++)
        if (!(w[2 * c] & 0x80))
            return 1;
    return 0;
}

/* the step's live lock words (42 codes), 0 none */
static const volatile unsigned char *step_words(unsigned rec, int track, int s)
{
    unsigned L = data_of(*(unsigned *)(rec + 0x2c));
    return L ? (const volatile unsigned char *)(L + TRACK_LOCKS * (unsigned)track + STEP_LOCKS * (unsigned)s) : 0;
}

/* step s as PRINT leaves it: want < 0 no trig and no locks; else a trig
 * with only its SLC lock on slice want (0-based: stored want + 1, SLC's 0
 * being AUTO, 2026-12-08) and micro timing micro */
static int step_is(unsigned rec, int track, int s, int want, int micro, int code)
{
    const volatile unsigned char *d = (const volatile unsigned char *)data_of(rec), *w = step_words(rec, track, s);
    int c, on;
    if (!d || !w)
        return 0;
    on = d[2 * s + 1] & TRIG_ON;
    if (want < 0)
        return !on && !has_locks(rec, track, s);
    if (!on)
        return 0;
    for (c = 0; c < CODES; c++)
        if (c == code ? (w[2 * c] & 0x80) || w[2 * c] != want + 1 : !(w[2 * c] & 0x80))
            return 0;
    return (signed char)d[0x140 + s] == micro;     /* stored signed, -23..+23 */
}

/* the step's index in step[0..n), -1 none */
static int print_index(const uint8_t *step, int n, int s)
{
    int i;
    for (i = 0; i < n; i++)
        if (step[i] == s)
            return i;
    return -1;
}

/* the track already holds what gs_print_write would write: a trig with its
 * SLC lock (and micro timing) on each print step, nothing on the other
 * steps 1..clear (feedback after GS80, 2026-12-08) */
int gs_print_matches(int track, const uint8_t *step, const int8_t *micro, int n, int clear)
{
    unsigned rec = (unsigned)track < 12 ? rec_of(track) : 0;
    int s, i, code = LOCK_CODE(STA_ID);
    if (!rec || code < 0 || code >= CODES)
        return 0;
    if (clear > 64)
        clear = 64;
    for (s = 0; s < clear; s++) {
        i = print_index(step, n, s);
        if (!step_is(rec, track, s, i, i < 0 ? 0 : micro[i], code))
            return 0;
    }
    return 1;
}

/* PRINT's write (smooth live PRINT, decided 2026-12-08): steps 1..clear of
 * the track rewritten in core's scratch copy of it (core_track_edit,
 * modelled on stock's CLEAR TRACK) and written back with two notices, in
 * one go while the pattern plays too. Stock's per-step calls sent about
 * seven notices a step, each a job and a re-prepare of the playing trigs
 * (all 13 tracks' for tracks 7..13): the pattern stood still (GS80-GS84).
 * Steps past the length are written as any (the length stays). */
void gs_print_write(int track, const uint8_t *step, const int8_t *micro, int n, int clear)
{
    struct core_track_edit e;
    int s, i;
    if (clear > 64)
        clear = 64;
    if (core_track_edit(track, &e) != 0)
        return;
    for (s = 0; s < clear; s++) {
        core_track_edit_clear_step(&e, s);
        i = print_index(step, n, s);
        if (i >= 0) {
            core_track_edit_trig(&e, s, micro[i]);
            core_track_edit_lock(&e, s, STA_ID, (i + 1) << 8);   /* slice i + 1 (0 is AUTO) */
        }
    }
    core_track_edit_done(&e, 1);
}

/* The TRIG page's LEN (the track's default note length, record 31): stock
 * keeps an index 0..127 at track data +0x2c2 (getter 0x400bfe10, setter
 * 0x400bfe40, as the parameter set 0x400a9c84 calls it); 0x401217c0 gives
 * the index whose length is nearest a length in its units, 2700000 a 1x
 * step (index 14, traced 2026-12-08). PRINT sets it to DIV's length in
 * steps at the track's scale (2026-12-08). */
#define NOTE_LEN ((unsigned char (*)(unsigned))0x400bfe10)
#define NOTE_LEN_SET ((void (*)(unsigned, int))0x400bfe40)
#define NOTE_LEN_NEAREST ((int (*)(int))0x401217c0)
#define NOTE_LEN_STEP 2700000

int gs_print_len_value(int div, int scale)
{
    int du = gs_div_units(div), su = gs_step_units(scale);
    if (!du || !su)
        return -1;
    return NOTE_LEN_NEAREST((int)((uint32_t)du * NOTE_LEN_STEP / (uint32_t)su));
}

int gs_print_len_get(int track)
{
    unsigned rec = (unsigned)track < 12 ? rec_of(track) : 0;
    return rec ? NOTE_LEN(rec) : -1;
}

void gs_print_len_set(int track, int v)
{
    unsigned rec = (unsigned)track < 12 ? rec_of(track) : 0;
    if (rec && v >= 0 && v <= 127)
        NOTE_LEN_SET(rec, v);
}

/* PRINT on a euclidean track (batch after GS87, decided 2026-12-08;
 * replaces the AUTO print): SLC lock val[s] on step s + 1 where val[s] is
 * not 0, no SLC lock on the other steps up to 64; trigs and other locks
 * stay (core_track_edit: one write, two notices). val comes from stock's
 * map (each event's segment on the step it reads, batch after GS93). */
void gs_print_euclid(int track, const uint8_t *val)
{
    struct core_track_edit e;
    int s, code = LOCK_CODE(STA_ID);
    unsigned char *w;
    if (code < 0 || code >= CODES || core_track_edit(track, &e) != 0)
        return;
    for (s = 0; s < 64; s++) {
        if (val[s])
            core_track_edit_lock(&e, s, STA_ID, val[s] << 8);
        else {
            w = e.locks + STEP_LOCKS * s + 2 * code;
            w[0] = w[1] = 0xff;         /* none: exactly 0xffff */
        }
    }
    core_track_edit_done(&e, 1);
}

/* the track holds what gs_print_euclid would write (FUNC + G: already
 * printed); n 0 never matches (a print with none refuses) */
int gs_print_euclid_matches(int track, const uint8_t *val, int n)
{
    unsigned rec = (unsigned)track < 12 ? rec_of(track) : 0;
    const volatile unsigned char *w;
    int s, code = LOCK_CODE(STA_ID);
    if (!rec || n <= 0 || code < 0 || code >= CODES)
        return 0;
    for (s = 0; s < 64; s++) {
        if (!(w = step_words(rec, track, s)))
            return 0;
        w += 2 * code;
        if (val[s] ? (w[0] & 0x80) || w[0] != val[s] : !(w[0] & 0x80))
            return 0;
    }
    return 1;
}

/* the track's EUC on through stock's setter (0x400c0e9e: +0x2ca, then the
 * track's change notice, as the EUC knob's turn) */
#define EUC_SET ((void (*)(unsigned, int))0x400c0e9e)

void gs_print_euc_on(int track)
{
    unsigned rec = (unsigned)track < 12 ? rec_of(track) : 0;
    if (rec) {
        EUC_SET(rec, 1);
        EU_REGEN(rec, 1);
    }
}

int gs_ext_sync(void)
{
    return EXT_SYNC(SEQUENCER()) != 0;
}

/* ---- the tempo in use: the pattern's or the global one, as the TEMPO menu ---- */

static int pattern_tempo(unsigned app)
{
    return PATTERN_TEMPO_ON(PROJECT(app)) && !EXT_SYNC(SEQUENCER());
}

uint32_t gs_tempo_in_use(void)
{
    unsigned app = APP(), p;
    const volatile unsigned char *b;
    if (pattern_tempo(app)) {
        p = data_of(PATTERN_SETTINGS(CURRENT_PATTERN(app)));
        b = (const volatile unsigned char *)p;
        return p ? (uint32_t)(b[9] << 8 | b[10]) : 0;
    }
    p = data_of(PROJECT(app));
    b = (const volatile unsigned char *)p;
    return p ? (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3] : 0;
}

void gs_tempo_set_in_use(uint32_t t)
{
    unsigned app = APP();
    if (pattern_tempo(app)) {
        PATTERN_TEMPO_SET(PATTERN_SETTINGS(CURRENT_PATTERN(app)), (int)t);
        CLOCK_TEMPO((int)t);
        /* the clock only passes a pattern tempo on to the playing tempo
         * (what the main screen shows) while it follows the pattern; it
         * may have been left on a fixed tempo, so put it back on the
         * pattern's, as stock's pattern load does (-1: follow e430) */
        CLOCK_OVERRIDE(-1);
    } else {
        GLOBAL_TEMPO_SET(PROJECT(app), (int)t, 1);
        CLOCK_OVERRIDE((int)t);
    }
}

/* ---- FUNC + push of F: the tempo in use to the slot's saved TEMPO ---- */

/* SMPL page, a TEMPO SLC sound: the tempo in use (pattern or global) to
 * the sound's slot's saved TEMPO, rounded to 0.1 BPM as PRINT's CHANGE
 * TEMPO?; no entry or an external clock: nothing. No popup: the tempo at
 * the top right shows it; with stock's tempo popup (TempoMenuView) already
 * open, its value changes in place (decided 2026-12-07 after GS68,
 * replaces the popup shown for a second). The popup draws the tempo in use
 * (0x4006a61e) but shows its own +0x6c, marked PREP., while the two differ
 * (0x4006a914), so +0x6c takes the new tempo too. */
#define TEMPO_VIEW_VT 0x401d588cu
#define TEMPO_VIEW_KEPT 0x6c

int gs_tempo_key(void)
{
    uint32_t e, t;
    void *v;
    if (gs_ext_sync())
        return 0;                       /* nothing at all */
    e = gs_table_find(gs_current_slot());
    if (!e)
        return 0;
    t = gs_tempo_step(GS_ENTRY_TEMPO(e));
    gs_tempo_set_in_use(t);
    v = core_top_view();
    if (v && *(unsigned *)v == TEMPO_VIEW_VT) {
        /* the open popup: its kept tempo (FUNC's PREP.) is the new one, and
         * it redraws with the new BPM (0x40078580, as its own setter
         * 0x4006a6d8 ends) */
        *(uint32_t *)((char *)v + TEMPO_VIEW_KEPT) = t;
        ((void (*)(void *))0x40078580)(v);
    }
    return 1;
}
