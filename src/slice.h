/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: the slice grid's arithmetic. No firmware calls, so the host
 * tests (tests/host_test.c) build it with the host compiler too. 32-bit
 * integer only: the mod links no libgcc (no 64-bit division, no float).
 *
 * An entry as the table gives it (table.c keeps STRT, END and the frame
 * count beside it):
 *   bits 25..19  slot      project sample slot 1..127, 0 = no entry
 *   bits 18..4   tempo     stock's tempo units (1/120 BPM) less 3600
 *                          (30.0 BPM): 0..32399 is 30.0..300.0 BPM
 *   bits 3..0    division  0..6 straight 1/1..1/64, 7..13 triplet
 *                          1/1T..1/64T, 14 and 15 spare
 */
#ifndef TEMPOSLICE_SLICE_H
#define TEMPOSLICE_SLICE_H

#include <stdint.h>

#define GS_TEMPO_BASE 3600u             /* 30.0 BPM in 1/120 BPM */
#define GS_TEMPO_MAX 36000u             /* 300.0 BPM */
#define GS_TEMPO_DEFAULT 14400u         /* 120.0 BPM */
#define GS_DIVS 14                      /* codes 0..13 */
#define GS_DIV_DEFAULT 0                /* 1/1 */
#define GS_FIT_MIN 3600u                /* ALIGN: 30.0 BPM (60.0 until GS93; DETECT keeps
                                         * its own 60-200, detect.c) */
#define GS_FIT_MAX 36000u               /* 300.0 BPM (200.0 until GS93) */

#define GS_ENTRY(slot, tempo, div) \
    (((uint32_t)(slot) & 0x7f) << 19 | (((uint32_t)(tempo) - GS_TEMPO_BASE) & 0x7fff) << 4 | ((uint32_t)(div) & 15))
#define GS_ENTRY_SLOT(e) ((int)((e) >> 19 & 0x7f))
#define GS_ENTRY_TEMPO(e) (((uint32_t)(e) >> 4 & 0x7fff) + GS_TEMPO_BASE)   /* 1/120 BPM */
#define GS_ENTRY_DIV(e) ((int)((e) & 15))

/* a tempo (1/120 BPM) clamped to 30.0..300.0 */
uint32_t gs_tempo_clamp(int32_t tempo);
/* the tempo rounded to stock's 0.1 BPM step (12 units), for the pattern or
 * global tempo: DETECT and FIT keep 1/120 BPM inside, which stock's main
 * screen shows wrongly (173.99 reads "173.10") */
uint32_t gs_tempo_step(uint32_t tempo);

/* the division's text ("1/16", "1/8T") into buf (6 bytes); "--" for a spare code */
void gs_div_text(char *buf, int div);

/* the tempo's text, "120.0" or with fine "120.00" (fine: 1/120 shown to
 * 2 places, rounded), into buf (8 bytes) */
void gs_tempo_text(char *buf, uint32_t tempo, int fine);

/* The grid: slice k starts at k x 60 s / BPM x 4 x division, worked out
 * exactly for each k (no drift over 64 slices), at rate Hz. */
struct gs_grid {
    uint32_t q, r, d;                   /* frames a slice: q + r/d */
    uint32_t o;                         /* slice 0's first frame (the entry's STRT) */
};
/* 0 and *g set, its origin 0; -1 for a bad tempo, division or rate */
int gs_grid_make(struct gs_grid *g, uint32_t tempo, int div, uint32_t rate);
/* slice k's first frame, k 0..64, from the origin (frames below are the
 * sample's, the origin and END included) */
uint32_t gs_grid_start(const struct gs_grid *g, uint32_t k);
/* the whole slices in frames (a shorter tail is unused), at most 64; a
 * last slice that overruns frames by under 2% of a slice still counts, and
 * ends at frames (batch 16: a tempo a hair slow, as DETECT's or ALIGN's
 * rounding gives, dropped it) */
#define GS_SLICE_SLACK 50               /* the overrun allowed: a slice / 50 */
uint32_t gs_grid_count(const struct gs_grid *g, uint32_t frames);
/* slice k's end (slice k-1's last frame + 1), clamped to frames */
uint32_t gs_grid_end(const struct gs_grid *g, uint32_t k, uint32_t frames);

/* gs_span from the grid's starts worked out ahead (st[k] = gs_grid_start
 * for k 0..count; the trig path, comparison G3): no division */
static inline uint32_t gs_table_bound(const uint32_t *st, uint32_t count, uint32_t frames, int32_t k)
{
    uint32_t e;
    if (k <= 0)
        return st[0];
    if ((uint32_t)k > count)
        return frames;
    e = st[k];
    return e < frames ? e : frames;
}

static inline int gs_span_table(const uint32_t *st, uint32_t count, uint32_t frames, uint32_t pick, int32_t len,
                                uint32_t *start, uint32_t *end)
{
    int32_t p = (int32_t)pick;
    if (!len || !count || pick >= count)
        return -1;
    if (len < 0)
        p++;                            /* reversed: from the slice's end back */
    *start = gs_table_bound(st, count, frames, p);
    *end = gs_table_bound(st, count, frames, p + len);
    return 0;
}

/* the slice SLICE plays: slice itself; -1 past the last slice (silent), or
 * no slices */
int32_t gs_slice_pick(int32_t slice, uint32_t count);

/* LEN (knob F, -63..+63): the span a trig plays from slice pick, in frames.
 * +n: pick's start to the boundary n slices on; -n: pick's end back to the
 * boundary n slices before it (start > end, which plays backwards). A span
 * past the last slice stops at the sample's end (frames), one before slice 0
 * at frame 0 (no wrapping, decided 2026-12-06).
 * g 0: an unsliced slot, one slice 0..frames (count 1). 0 and the span set;
 * -1 for LEN 0, which plays nothing. */
int gs_span(const struct gs_grid *g, uint32_t count, uint32_t frames, uint32_t pick,
            int32_t len, uint32_t *start, uint32_t *end);

/* FIT: the tempo (1/120 BPM) for frames at rate Hz as a loop of whole bars
 * of 4/4, the number of bars that puts it in 60..200 BPM nearest 120;
 * 0 when no whole number of bars does (bars is set when not 0) */
uint32_t gs_fit(uint32_t frames, uint32_t rate, uint32_t *bars);
/* the same, the bar count whose tempo is nearest target (1/120 BPM) instead
 * of 120 BPM: ALIGN's first press, from the current TEMPO (batch 15) */
uint32_t gs_fit_near(uint32_t frames, uint32_t rate, uint32_t target, uint32_t *bars);

/* FIT for a given number of bars: the tempo, or 0 outside 60..200 BPM */
uint32_t gs_fit_bars(uint32_t frames, uint32_t rate, uint32_t bars);

/* PRINT (design doc, "Printing slices to steps"): where slice k of m lands
 * on a track of scale (stock's 0..6: 2x, 3/2x, 1x, 3/4x, 1/2x, 1/4x, 1/8x)
 * and length len (1..64 steps). Slice k starts k divisions after step 1;
 * its step is the nearest one, and micro the rest in 1/24 step (stock's
 * micro timing, -23..+23; 0 for a division that falls on steps). Fills
 * step[] and micro[] for the slices that land before len, in order, and
 * returns how many; -1 when a division is shorter than a step (DIV FINER /
 * THAN SCALE) or an argument is bad. */
#define GS_SCALES 7
int gs_print_steps(int div, int scale, uint32_t m, int len, uint8_t *step, int8_t *micro);
/* len steps at scale over a division's steps, rounded down, 1..len: the
 * pulses a slice per pulse needs (PL1 after a NO to SET EUCLID MODE?) */
int gs_div_pulses(int div, int scale, int len);

/* the steps len slices (1..128) of div last on a track of scale: printed
 * slices played in order, the step after them is where the next trig
 * lands; -1 when they don't end on a step (triplets on a straight scale,
 * micro timing) or an argument is bad */
int gs_div_steps(int div, int scale, int32_t len);

/* a division and a step at a scale in 1/96 of a quarter note; 0 bad */
int gs_div_units(int div);
int gs_step_units(int scale);

/* the editor's 11 divisions (1/64, 1/32T, 1/64T dropped, 2026-12-08):
 * kept or not, the nearest kept one, and the one steps away (clamped) */
int gs_div_kept(int div);
int gs_div_near(int div);
int gs_div_turn(int div, int steps);

/* the first frame of units 1/96 quarter notes from the sample's start at
 * tempo (1/120 BPM) and rate: exactly the grids' frames (gs_grid_start of
 * any division lands on the same frame for the same time), units up to
 * 40000 */
uint32_t gs_unit_frame(uint32_t tempo, uint32_t rate, uint32_t units);

#endif
