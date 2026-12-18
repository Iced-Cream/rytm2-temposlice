/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: the TEMPO SLC SMPL machine (design doc, "Playback").
 *
 * Stock's sample layer plays (SMPL_STOCK_PLAY); on each trig the engine
 * sets the track's span to the slice SLICE picks, frame-exact, through
 * core's span service. Knobs are stock's records 39..46:
 *   A TUN, B FIN, D BR, G LOP, H LEV   stock
 *   C SMP   stock's word; its text adds a * to a sliced slot
 *   E (STA's record)  SLC: n slice n (1..64); 0 AUTO on a track with
 *                     EUCLIDEAN MODE on, slice 1 on any other; default 0
 *   F (END's record)  LEN -63..+63 slices (64 = 0), default +1: +n plays
 *                     n slices on from SLC's, -n n slices backwards
 *                     ending at SLC's start, 0 nothing
 * AUTO (decided 2026-12-08; only on EUCLIDEAN MODE tracks, decided
 * 2026-12-18): on a track with EUCLIDEAN SEQ on, the hit's segment to the
 * next cut (LEN counts segments), and SLC n segment n (its label EUC
 * there). On any other track SLC runs 1..64 and a stored 0 (EUC turned
 * off, FREEZE, a copied sound) plays and shows slice 1 (slc_eff). A trig
 * with no step (a pad) on AUTO plays slice 1.
 * A slot with no table entry plays whole, as one slice (SLC ignored).
 * SLC past the last slice drops the trig (smpl_trig_drop), so it is
 * silent; nothing wraps (decided 2026-12-06). */
#include <stdint.h>
#include "analog-rytm-mk2/machines.h"
#include "analog-rytm-mk2/smpl.h"
#include "analog-rytm-mk2/samples.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/moments.h"
#include "analog-rytm-mk2/seq.h"
#include "analog-rytm-mk2/pages.h"
#include "temposlice.h"
#include "euclid.h"

SMPL_MACHINES;

#define W_SMP 2                         /* words[k]: sound index 17 + k */
#define W_SLICE 4
#define W_LEN 5
#define W_LOP 6
#define LEN_ZERO 64                     /* LEN's word: 64 is 0, as stock's bipolar knobs */

/* each track's state, in one record (trig path R7: one base, not an
 * array each) */
static struct trk {
    /* the plan's key, checked at every trig, on one 16-byte cache line
     * (the unit's cost at a trig is the lines it touches, T669) */
    uint32_t pl_key;                    /* core_step_delay_key of the step, rechecked at the trig (R9d) */
    uint16_t pl_serial;
    uint8_t pl_state;                   /* 0 none, 1 wanted, 2 ready, 3 none this time */
    uint8_t pl_slot, pl_lop, pl_slc;    /* pl_slc 0: an AUTO plan; else SLC's (R9b) */
    int8_t pl_len;
    int8_t pl_pat, pl_step, pl_speed;
    /* R9: the last AUTO trig's step, and what a trig sets */
    int8_t lt_pat, lt_step;
    int8_t lt_speed;
    volatile uint8_t span_on;           /* a span of ours is set on the track */
    uint8_t live_slot;
    int8_t live_len;
    int8_t live_flip;                   /* a LEN of the other sign, for the loop point; 0 none */
    volatile uint8_t live_eu;           /* the span is AUTO's: no live changes */
    uint8_t tail_on;                    /* the span runs past tail_end: a trig is due */
    uint8_t tail_in;
    uint8_t span_fwd;
    uint8_t trig_slot;
    uint8_t slept;                      /* a timed quiet is in (R1) */
    uint8_t ramp_hold;                  /* the span's end is held for stock's restart ramp (GS141) */
    uint16_t tail_wait;
    int16_t live_pick, live_want;
    int32_t tail_start, tail_end;       /* the span the slices give */
    int32_t span_s, span_e;             /* the span as set */
    uint32_t span_frames;
    uint32_t vsp_seen;                  /* gs_vsp_serial as the engine last applied it */
    uint32_t slept_at;
} __attribute__((aligned(16))) tk[GS_TRACKS];

/* the SLICE and LEN values the knobs' text last showed (page2.c draws its
 * lines from them, so they move in the same draw as the numbers) */
volatile int16_t gs_shown_slice = -1, gs_shown_len = -1;
volatile uint8_t gs_shown_age = 0xff;

/* SLC: stored 0 AUTO, n slice n (2026-12-08); 0 is slice 1 on a track
 * with EUCLIDEAN MODE off (2026-12-18) */
static inline int eu_on(int pattern, int track);
static inline int slc_eff(int raw, int track)
{
    return raw || eu_on(core_pattern_now(), track) ? raw : 1;
}

static void slc_text(char *buf, int32_t value)
{
    int v = (value >> 8) & 0x7f, k = 0, t;
    char tmp[4];
    if (!v && ((t = core_current_track()) < 0 || t >= GS_TRACKS || !core_euclid_on(core_pattern_now(), t)))
        v = 1;                          /* a TRIG track: no AUTO, slice 1 */
    gs_shown_slice = (int16_t)v;
    gs_shown_age = 0;
    if (!v) {
        buf[0] = 'A'; buf[1] = 'U'; buf[2] = 'T'; buf[3] = 'O'; buf[4] = 0;
        return;
    }
    do {
        tmp[k++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (k)
        *buf++ = tmp[--k];
    *buf = 0;
}

static void len_text(char *buf, int32_t value)
{
    int v = ((value >> 8) & 0x7f) - LEN_ZERO;
    gs_shown_len = (int16_t)((value >> 8) & 0x7f);
    gs_shown_age = 0;
    if (v > 0)
        *buf++ = '+';
    else if (v < 0) {
        *buf++ = '-';
        v = -v;
    }
    if (v >= 10)
        *buf++ = (char)('0' + v / 10);
    *buf++ = (char)('0' + v % 10);
    *buf = 0;
}

/* knob D (SMPL_STOCK_ORDER), SMP: the slot as a number (OFF for none) */
static void smp_text(char *buf, int32_t value)
{
    int slot = (value >> 8) & 0xff, k = 0;
    char tmp[4];
    if (!slot) {
        buf[0] = 'O'; buf[1] = 'F'; buf[2] = 'F'; buf[3] = 0;
        return;
    }
    do {
        tmp[k++] = (char)('0' + slot % 10);
        slot /= 10;
    } while (slot);
    while (k)
        *buf++ = tmp[--k];
    *buf = 0;
}


/* what the track's span was made from, for live changes (audio interrupt
 * only): the slot, the slice playing, the slice armed for the next loop
 * point, and LEN */

/* the span of slice pick, len slices, on the track's slot: 0 and *start,
 * *end; -1 none (LEN 0, a slice past the last) */
static int slot_span(int slot, int32_t pick, int32_t len, uint32_t *start, uint32_t *end)
{
    struct core_sample_audio a;
    struct gs_grid g;
    uint32_t count, e;
    const uint32_t *st;
    if (!slot || slot > 127 || !gs_slot_audio(slot, &a))
        return -1;
    if (!gs_slot_lookup(slot, &a, &g, &count, &e, &st))
        return gs_span(0, 0, a.frames, 0, len, start, end);     /* unsliced: whole, SLICE ignored */
    if (gs_slice_pick(pick, count) < 0)
        return -1;
    if (st)
        return gs_span_table(st, count, a.frames, (uint32_t)pick, len, start, end);
    return gs_span(&g, count, a.frames, (uint32_t)pick, len, start, end);
}

/* Joins (printed slices played in order): stock's sample layer fades a
 * voice out over the last ~125 frames before its span's end (its fetch
 * looks that far ahead), and on a trig ramps a playing voice to 0 and
 * starts it again at full gain, so slices played back to back dipped about
 * 2.6 ms to -40 dB at every join (GS70 emulator capture, 2026-12-07; heard
 * at 1/16, masked by the loop's own hits at 1/8). So, with LOP off and a
 * forward span:
 *   - at a trig whose next trig is due where its span ends (the step its
 *     slices end on has a note trig), the span runs JOIN_EXT frames past
 *     its end, so stock's fade doesn't start before that trig comes;
 *   - at that trig, a span that starts where the last one ended, with the
 *     voice within JOIN_TOL of it, joins (smpl_trig_join): the sample plays
 *     on, no fade, no restart, and the span starts at the position if that
 *     is still before the new start, so no frame is skipped. The audio is
 *     the sample's own, unbroken;
 *   - a span that starts inside the playing one (LEN above 1 and a trig
 *     before its end), with the voice within JOIN_TOL of that start, joins
 *     the same way (GS140);
 *   - no trig by the time the voice reaches the end (a failed condition, a
 *     mute, another tempo): the span is cut back to its end at once, and
 *     stock ends the voice as before.
 * Audio interrupt only. */
#define JOIN_EXT 512                    /* frames: past the fetch's look-ahead at 4x */
#define JOIN_TOL 256                    /* frames the position may be off the new start */

/* A restart (a trig that doesn't join): stock ramps the playing note to 0
 * over one block and starts the new one at the next. The span is read for
 * the old note during that ramp too, so a new span that ends before the
 * old note's position (the wrap from the last slice to the first, a
 * p-locked or printed slice earlier in the sample, a Euclid print going
 * back) stopped it dead and the ramp ran on nothing: a hard cut, a click
 * (GS140 slice clicks, test-plans/gs140-slice-clicks; decided 2026-12-15).
 * So, forward and LOP off, when the position is within RAMP_HOLD frames of
 * the new end or past it, the trig sets the new start with an end past the
 * position (the old note fades on its own audio), and the next block sets
 * the span's own end. */
#define RAMP_HOLD 512                   /* frames: more than a block at the 4x step cap */

/* the voice is inside this trig's span: after a restart (no join) stock
 * ramps the old note out first, and for those few ms the position is
 * still the old span's, which tail_check read as "past the end" and cut
 * the extension: the pop at the join of trig 1 into trig 2, every loop
 * (late batch item 3, 2026-12-07) */
/* blocks before the voice could reach tail_end: the span from where it
 * starts, at 32 frames a block and the 4x step cap, less 2; tail_check
 * reads no position until then (CPU: one position read a block per track
 * was ~0.65 points on back-to-back 16ths) */

/* the trig block's work that can wait (fix 6, decided 2026-12-10): whether
 * the next trig is due at the span's end (next_due), AUTO's end moved to
 * that trig's swing and micro timing, and the join's extension, a block or
 * two after the trig, staggered by track, well before the span's end. The
 * trig block sets the span and joins. kind 0 none, 1 a slice, 2 AUTO. */
/* a trig's AUTO span as worked out (auto_work below), or an SLC plan's
 * (R9b). What a trig's apply reads comes first, on one cache line; the
 * rest is the late work's (later_run reads it here: no copy at the trig). */
struct auto_plan {
    int32_t s, t;
    int k, silent;
    int div;
    int32_t len, n, o;
    uint32_t tempo, rate, u, du, lim;
    int32_t d0;
    int32_t pick;                       /* an SLC plan's slice (R9b) */
    struct gs_grid sg;
} __attribute__((aligned(16)));
/* each track's: the next trig's plan (prearm), or the one the trig just
 * worked out. prearm writes it only once the late work is done. */
static struct auto_plan plan[GS_TRACKS];

static struct {
    uint8_t wait, kind, elapsed;
    int8_t div;
    int8_t len;
} later[GS_TRACKS];

static void tail_wait_set(int32_t track, uint32_t s, uint32_t end, uint32_t gone)
{
    uint32_t w = end > s ? (end - s) / 128 : 0;
    w = w > 2 + gone ? w - 2 - gone : 0;
    tk[track].tail_wait = (uint16_t)(w > 0xffff ? 0xffff : w);
}

/* blocks the track's late work waits, 0 at once: a span too short for it
 * at the 4x step cap */
static int later_blocks(int32_t track, uint32_t s, uint32_t end)
{
    int k = 1 + (int)(track & 3);
    uint32_t b = end > s ? (end - s) / 128 : 0;
    return b >= (uint32_t)(2 * k + 4) ? k : 0;
}

/* the next note trig is due on the step len slices of div end on (its
 * pattern and step in *np, *ns when not 0) */
static int next_due(int32_t track, int div, int32_t len, int *np, int *ns)
{
    struct core_trig_step ts = {0, 0, 0, 0};
    int m, n, l, p;
    if (len <= 0 || !core_trig_step(track, &ts) || !ts.known)
        return 0;
    m = gs_div_steps(div, ts.speed, len);
    l = core_track_length(track);
    if (m < 1 || l < 1)
        return 0;
    n = ts.step + m;
    p = ts.pattern;
    if (n >= l) {                       /* past the track's end: the next pattern's (or this one) */
        n %= l;
        p = core_pattern_next();
    }
    if (np)
        *np = p;
    if (ns)
        *ns = n;
    return p >= 0 && core_step_trig(p, track, n) == CORE_STEP_NOTE;
}

/* a trig's span on slot (frames long), joined to the playing one where it
 * continues it; due: the next trig is due at its end. 0 set, -1 refused. */
/* inlined at each caller (trig path R8b) */
#ifdef GS_MEASURE
/* a timing twin (never a release build): DMA timer 0's count (132 a
 * microsecond, 88,010 an audio block) as calls, the largest, the sum and
 * the largest of the last window, for a host to read from RAM at gs_cost. Rows: 0 a pre-arm that did work,
 * 1 a trig the plan answered, 2 a trig down the full path; inside row 1:
 * 3 VSP at the trig, 4 the plan's check, 5 the plan applied, and inside
 * that (and the full path) 6 core_sample_span_set. Then two counts: the
 * pre-arms put off for a block with a trig, and for another track's. */
#define DTCN0 (*(volatile uint32_t *)0xfc07000cu)
struct gs_cost_row {
    uint32_t n, max, sum_hi, sum_lo, wmax, wcur;
};
volatile struct {
    uint32_t magic;
    struct gs_cost_row r[7];
    uint32_t off_trig, off_other;
} gs_cost = {0x47534351u, {{0, 0, 0, 0, 0, 0}}, 0, 0};
static uint8_t cost_hit;
static uint32_t cost_win;
/* wmax: the largest in the last whole window of 32768 blocks (21.8 s) */
static void cost_add(int i, uint32_t d)
{
    volatile struct gs_cost_row *r;
    uint32_t lo, w = smpl_blocks() >> 15;
    if (w != cost_win) {
        int j;
        cost_win = w;
        for (j = 0; j < 7; j++) {
            gs_cost.r[j].wmax = gs_cost.r[j].wcur;
            gs_cost.r[j].wcur = 0;
        }
    }
    r = &gs_cost.r[i];
    lo = r->sum_lo + d;
    if (lo < d)
        r->sum_hi++;
    r->sum_lo = lo;
    if (d > r->max)
        r->max = d;
    if (d > r->wcur)
        r->wcur = d;
    r->n++;
}
#define GS_T(x) uint32_t x = DTCN0
#define GS_ADD(i, x) cost_add((i), DTCN0 - (x))
#define GS_COUNT(f) (gs_cost.f++)
#else
#define GS_T(x)
#define GS_ADD(i, x)
#define GS_COUNT(f)
#endif

static inline __attribute__((always_inline)) int span_play(int32_t voice, int32_t track, int slot, uint32_t frames, int lop,
                     uint32_t start, uint32_t end, int due)
{
    uint32_t pos, s = start, e = end;
    int fwd = end > start && !lop;
    tk[track].tail_in = 0;
    /* joins where the last span ended (its tail), or inside a forward span
     * still playing (a LEN above 1 with a trig before its end: GS140,
     * decided 2026-12-14; the same start again is a retrig and restarts) */
    if (fwd && tk[track].span_on && tk[track].live_slot == slot &&
        ((tk[track].tail_on && (uint32_t)tk[track].tail_end == start) ||
         (tk[track].span_fwd && start > (uint32_t)tk[track].tail_start && start < (uint32_t)tk[track].tail_end)) &&
        core_sample_voice_pos(track, &pos) == 1 &&
        pos + JOIN_TOL >= start && pos <= start + JOIN_TOL) {
        smpl_trig_join(voice);
        tk[track].tail_in = 1;             /* plays on: already inside */
        if (pos < start)
            s = pos;                    /* the old slice's last frames still to play */
    }
    tk[track].tail_on = 0;
    if (fwd && due) {
        e = end + JOIN_EXT > frames ? frames : end + JOIN_EXT;
        tk[track].tail_on = e > end;
    }
    {
        uint32_t he = e;
        tk[track].ramp_hold = 0;
        if (fwd && !tk[track].tail_in && core_sample_voice_pos(track, &pos) == 1 && pos + RAMP_HOLD > e) {
            he = pos + RAMP_HOLD > frames ? frames : pos + RAMP_HOLD;
            tk[track].ramp_hold = he > e;
        }
        tk[track].tail_start = (int32_t)start;
        tk[track].tail_end = (int32_t)end;
        tail_wait_set(track, s, end, 0);
        tk[track].span_s = (int32_t)s;
        tk[track].span_e = (int32_t)e;
        tk[track].span_frames = frames;
        tk[track].span_fwd = (uint8_t)fwd;
        {
            GS_T(t_set);
            int r = core_sample_span_set(track, (int32_t)s, (int32_t)he);
            GS_ADD(6, t_set);
            return r;
        }
    }
}

/* the late work: due, and AUTO's end at the next trig's real time, as the
 * trig block worked them out before fix 6 */
static void later_run(int32_t track)
{
    int np = -1, ns = 0, due;
    uint32_t end = (uint32_t)tk[track].tail_end, e;
    if (later[track].kind == 1) {
        due = next_due(track, later[track].div, later[track].len, 0, 0);
    } else {
        due = next_due(track, later[track].div, later[track].len, &np, &ns);
        if (due) {
            const struct auto_plan *p = &plan[track];   /* kind 2: the trig's own plan, still held */
            int32_t t = p->o + (int32_t)gs_unit_frame(p->tempo, p->rate, p->u + (uint32_t)p->n * p->du) +
                        gs_eu_delay_frames(&p->sg, core_step_delay(np, track, ns));
            if (t > (int32_t)p->lim)
                t = (int32_t)p->lim;
            if (t > (int32_t)tk[track].tail_start && t > tk[track].span_s)
                end = (uint32_t)t;
        }
    }
    later[track].kind = 0;
    e = end;
    if (tk[track].span_fwd && due) {
        e = end + JOIN_EXT > tk[track].span_frames ? tk[track].span_frames : end + JOIN_EXT;
        tk[track].tail_on = e > end;
    }
    tk[track].tail_end = (int32_t)end;
    tail_wait_set(track, (uint32_t)tk[track].span_s, end, later[track].elapsed);
    if ((int32_t)e != tk[track].span_e) {
        tk[track].span_e = (int32_t)e;
        core_sample_span_set(track, tk[track].span_s, (int32_t)e);
    }
}

/* each block without a trig: the voice reached the end with no trig come */
static void tail_check(int32_t track)
{
    uint32_t pos;
    if (!tk[track].tail_on)
        return;
    if (tk[track].tail_wait) {
        tk[track].tail_wait--;
        return;
    }
    if (core_sample_voice_pos(track, &pos) != 1) {
        if (tk[track].tail_in)
            tk[track].tail_on = 0;         /* stopped (not a restart still coming through) */
    } else if (!tk[track].tail_in) {
        if (pos + JOIN_TOL >= (uint32_t)tk[track].tail_start && pos < (uint32_t)tk[track].tail_end)
            tk[track].tail_in = 1;         /* the restart has come through */
    } else if (pos >= (uint32_t)tk[track].tail_end) {
        core_sample_span_set(track, tk[track].tail_start, tk[track].tail_end);
        tk[track].span_s = tk[track].tail_start;
        tk[track].span_e = tk[track].tail_end;
        tk[track].tail_on = 0;
    }
}

/* LOP on, mid-note (decided 2026-12-06): a new SLICE takes over at the next
 * loop point; a new LEN of the same sign moves the loop's end at once, and
 * a position past it loops at once (core_sample_span_next,
 * core_sample_span_set); a LEN of the other sign waits for the loop point
 * too, then the sample starts again over the new span, the other way
 * round (smpl_sample_restart). LEN 0, a SLICE past the last slice and
 * another SMP wait for the next trig. LOP off: nothing mid-note. */

static void live(int32_t voice, int32_t track, const int16_t *words)
{
    int slot = (words[W_SMP] >> 8) & 0xff;
    int32_t pick = slc_eff((words[W_SLICE] >> 8) & 0x7f, track) - 1;    /* AUTO: -1, no slice */
    int32_t len = ((words[W_LEN] >> 8) & 0x7f) - LEN_ZERO;
    uint32_t start, end;
    if (!((words[W_LOP] >> 8) & 0xff) || slot != tk[track].live_slot || tk[track].live_eu)
        return;
    if (!core_sample_span_pending(track)) {
        tk[track].live_pick = tk[track].live_want;    /* the armed slice took over */
        if (tk[track].live_flip) {                 /* the loop point: turn round */
            if (slot_span(slot, tk[track].live_pick, tk[track].live_flip, &start, &end) == 0) {
                core_sample_span_set(track, (int32_t)start, (int32_t)end);
                smpl_sample_restart(voice);
                tk[track].live_len = tk[track].live_flip;
            }
            tk[track].live_flip = 0;
        }
    }
    if (len && (len > 0) != (tk[track].live_len > 0)) {
        if (len != tk[track].live_flip) {
            tk[track].live_flip = (int8_t)len;
            /* the loop point comes through an armed span: the slice wanted,
             * still this way round */
            if (slot_span(slot, tk[track].live_want, tk[track].live_len, &start, &end) == 0)
                core_sample_span_next(track, (int32_t)start, (int32_t)end);
        }
    } else if (len) {
        tk[track].live_flip = 0;                   /* back to this sign: no turn */
        if (len != tk[track].live_len && slot_span(slot, tk[track].live_pick, len, &start, &end) == 0) {
            core_sample_span_set(track, (int32_t)start, (int32_t)end);  /* drops what is armed */
            tk[track].live_len = (int8_t)len;
            if (tk[track].live_want != tk[track].live_pick)
                tk[track].live_want = -1;          /* armed again below */
        }
    }
    if (pick != tk[track].live_want && slot_span(slot, pick, tk[track].live_len, &start, &end) == 0) {
        if (pick == tk[track].live_pick && !tk[track].live_flip)
            core_sample_span_set(track, (int32_t)start, (int32_t)end);  /* back: nothing armed */
        else
            core_sample_span_next(track, (int32_t)start, (int32_t)end);
        tk[track].live_want = (int16_t)pick;
    }
}

/* AUTO on a euclidean track (EUCLIDEAN SEQ on), at a trig with a step:
 * the hit's segment, from the cut at its step to the next (LEN segments),
 * the generators' cuts worked out again now. 1 handled (a span set or the
 * trig dropped), 0 EUC off or a slot with no saved TEMPO. */
static int eu_engine(int32_t voice, int32_t track, const int16_t *words, int slot,
                     const struct core_sample_audio *a, const struct core_trig_step *ts)
{
    struct gs_eu eu;
    struct gs_grid g;
    uint32_t e, start, end;
    int speed, pick, at, due;
    int32_t len, delay, end_delay = 0;
    if (!gs_eu_cuts(ts->pattern, track, &eu, &speed) || !(e = gs_table_find(slot)))
        return 0;
    speed = ts->speed;
    if (gs_grid_make(&g, GS_ENTRY_TEMPO(e), gs_eu_div(speed), a->rate) != 0)
        return 0;
    g.o = gs_slot_origin(slot);         /* the segments from STRT */
    len = ((words[W_LEN] >> 8) & 0x7f) - LEN_ZERO;
    pick = gs_eu_cut_at(&eu, ts->step);
    /* the trig's real time (swing, micro timing) moves the start; the end
     * goes to the next boundary's real time if a hit is there */
    delay = core_step_delay(ts->pattern, track, ts->step);
    at = len > 0 ? pick + len : -1;
    if (at >= 0 && at < eu.n && eu.sounds[at])
        end_delay = core_step_delay(ts->pattern, track, eu.step[at]);
    if (gs_eu_span(&eu, &g, a->frames, pick, len, delay, end_delay, &start, &end) != 0) {
        smpl_trig_drop(voice);          /* LEN 0, past the cuts, past the sample's end */
        tk[track].tail_on = 0;
        return 1;
    }
    /* the next hit is due at the span's end: the hit at boundary pick + len */
    due = len > 0 && pick + len < eu.n && eu.sounds[pick + len];
    if (span_play(voice, track, slot, a->frames, (words[W_LOP] >> 8) & 0xff, start, end, due) == 0) {
        tk[track].span_on = 1;
        tk[track].live_eu = 1;
        tk[track].live_slot = (uint8_t)slot;
    }
    return 1;
}

/* SLC n on a euclidean track (EUCLIDEAN SEQ on; batch after GS84, decided
 * 2026-12-08): hit segment n, the cuts AUTO uses, from its cut for LEN
 * segments, whatever step the trig is on; past the last cut silent. Its
 * start is the cut's own point, as a locked slice's (the trig's swing and
 * micro timing move when it plays, not where). 1 handled, 0 EUC off or no
 * saved entry (DIV slice n, as on any track). */
static int eu_slc(int32_t voice, int32_t track, const int16_t *words, int slot,
                  const struct core_sample_audio *a, int slc)
{
    struct gs_eu eu;
    struct gs_grid g;
    struct core_trig_step ts = {0, 0, 0, 0};
    uint32_t start, end;
    int pick = slc - 1, due = 0, n;
    int32_t len;
    if (!gs_eu_track(track, slot, a->rate, &eu, &g))
        return 0;
    len = ((words[W_LEN] >> 8) & 0x7f) - LEN_ZERO;
    if (gs_eu_span(&eu, &g, a->frames, pick, len, 0, 0, &start, &end) != 0) {
        smpl_trig_drop(voice);          /* LEN 0, past the last cut, past the sample's end */
        tk[track].tail_on = 0;
        return 1;
    }
    /* the next hit due where the segments end: the step that many steps on */
    if (len > 0 && core_trig_step(track, &ts) && ts.known && eu.length > 0) {
        int b = pick + len < eu.n ? eu.step[pick + len] : eu.length;
        int at = (ts.step + b - eu.step[pick]) % eu.length;
        n = gs_eu_cut_at(&eu, at);
        due = n >= 0 && eu.step[n] == at && eu.sounds[n];
    }
    if (span_play(voice, track, slot, a->frames, (words[W_LOP] >> 8) & 0xff, start, end, due) == 0) {
        tk[track].span_on = 1;
        tk[track].live_eu = 1;             /* no live SLC/LEN changes: the next trig */
        tk[track].live_slot = (uint8_t)slot;
    }
    return 1;
}

/* AUTO on any other track, at a trig with a step (decided 2026-12-08):
 * from the step's time in the sample (step 1 at STRT, the saved TEMPO, the
 * track's speed) for LEN x DIV, moved by the trig's swing and micro
 * timing; -n plays the n DIVs before the step's time backwards, ending on
 * it. Every point is gs_unit_frame's, so a span ending where the next trig
 * starts ends on its very frame (the join). Past slice 64's end (or the
 * last whole slice's) nothing plays: the span stops there. */
/* AUTO's span for a trig on ts's step, worked out without the next trig
 * (trig path R9): 1 *p decided (silent, or a span with due 0: a long one,
 * whose late work finds due, or a reversed one); 0 it needs due now (a
 * short forward span: *p holds what auto_due finishes with) */

static int auto_work(int32_t track, int32_t len, const struct core_sample_audio *a, const struct gs_grid *g,
                     uint32_t count, uint32_t e, const struct core_trig_step *ts, struct auto_plan *p)
{
    uint32_t su;
    int32_t s, t, o = (int32_t)g->o;    /* AUTO's time 0 is STRT */
    p->tempo = GS_ENTRY_TEMPO(e);
    p->div = GS_ENTRY_DIV(e);
    p->rate = a->rate;
    p->len = len;
    p->o = o;
    p->k = 0;
    p->silent = 1;
    su = (uint32_t)gs_step_units(ts->speed);
    p->du = (uint32_t)gs_div_units(p->div);
    p->lim = gs_grid_end(g, count, a->frames);
    if (!len || !su || !p->du || gs_grid_make(&p->sg, p->tempo, gs_eu_div(ts->speed), a->rate) != 0)
        return 1;
    p->u = (uint32_t)ts->step * su;
    p->d0 = gs_eu_delay_frames(&p->sg, core_step_delay(ts->pattern, track, ts->step));
    p->n = len > 0 ? len : -len;
    /* the span with the trig's own timing at its end; a long one's end
     * moves to the next trig's later (later_run) */
    if (len > 0) {
        s = o + (int32_t)gs_unit_frame(p->tempo, a->rate, p->u) + p->d0;
        t = o + (int32_t)gs_unit_frame(p->tempo, a->rate, p->u + (uint32_t)p->n * p->du) + p->d0;
        if (s < o)
            s = o;
        if (t > (int32_t)p->lim)
            t = (int32_t)p->lim;
        p->k = t > s ? later_blocks(track, (uint32_t)s, (uint32_t)t) : 0;
        if (!p->k)
            return 0;                   /* due now: auto_due */
        if ((uint32_t)s >= p->lim || t <= s)
            return 1;
    } else {
        s = o + (int32_t)gs_unit_frame(p->tempo, a->rate, p->u + (uint32_t)p->n * p->du) + p->d0;
        t = o + (int32_t)gs_unit_frame(p->tempo, a->rate, p->u) + p->d0;
        if (t < o)
            t = o;
        if (s > (int32_t)p->lim)
            s = (int32_t)p->lim;
        if ((uint32_t)t >= p->lim || s <= t)
            return 1;
    }
    p->s = s;
    p->t = t;
    p->silent = 0;
    return 1;
}

/* a short forward span: the next trig due now, and the span's end at its
 * swing and micro timing */
static int auto_due(int32_t track, struct auto_plan *p)
{
    int np = -1, ns = 0, due;
    int32_t s, t, d1;
    due = next_due(track, p->div, p->len, &np, &ns);
    d1 = due ? gs_eu_delay_frames(&p->sg, core_step_delay(np, track, ns)) : p->d0;
    s = p->o + (int32_t)gs_unit_frame(p->tempo, p->rate, p->u) + p->d0;
    t = p->o + (int32_t)gs_unit_frame(p->tempo, p->rate, p->u + (uint32_t)p->n * p->du) + d1;
    if (s < p->o)
        s = p->o;
    if (t > (int32_t)p->lim)
        t = (int32_t)p->lim;
    p->silent = (uint32_t)s >= p->lim || t <= s;
    p->s = s;
    p->t = t;
    return due;
}

static void auto_apply(int32_t voice, int32_t track, int slot, uint32_t frames, int lop,
                       const struct auto_plan *p, int due)
{
    if (p->silent) {
        smpl_trig_drop(voice);
        tk[track].tail_on = 0;
        return;
    }
    if (span_play(voice, track, slot, frames, lop, (uint32_t)p->s, (uint32_t)p->t, due) == 0) {
        tk[track].span_on = 1;
        tk[track].live_eu = 1;
        tk[track].live_slot = (uint8_t)slot;
        if (p->k) {
            later[track].kind = 2;
            later[track].wait = (uint8_t)p->k;
            later[track].elapsed = (uint8_t)p->k;
            later[track].div = (int8_t)p->div;
            later[track].len = (int8_t)p->len;  /* the rest stays in plan[track] */
        }
    }
}

static void auto_engine(int32_t voice, int32_t track, const int16_t *words, int slot,
                        const struct core_sample_audio *a, const struct gs_grid *g, uint32_t count,
                        uint32_t e, const struct core_trig_step *ts)
{
    /* worked out into the track's plan record, which no plan holds here
     * (the trig cleared pl_state) and the late work reads */
    struct auto_plan *p = &plan[track];
    int32_t len = ((words[W_LEN] >> 8) & 0x7f) - LEN_ZERO;
    int due = 0;
    if (!auto_work(track, len, a, g, count, e, ts, p))
        due = auto_due(track, p);
    auto_apply(voice, track, slot, a->frames, (words[W_LOP] >> 8) & 0xff, p, due);
}

/* R9: each track's plan for its next AUTO trig, worked out in an ordinary
 * block (prearm) and used at the trig when everything it was worked out
 * from still holds; otherwise the trig takes the full path. Audio side. */
static uint32_t prearm_blk = 0xffffffffu;   /* one plan a block, over all tracks */

#define PLAN_SEARCH 16                  /* steps looked ahead for the next note trig */

#ifdef GS_MEASURE
static void prearm_run(int32_t track, const int16_t *words);
static void prearm(int32_t track, const int16_t *words)
{
    uint32_t t0 = DTCN0;
    prearm_run(track, words);
    cost_add(0, DTCN0 - t0);
}
#define prearm prearm_run
#endif

static void prearm(int32_t track, const int16_t *words)
{
    struct trk *k = &tk[track];
    struct gs_slot_cache *c;
    struct core_sample_audio a;
    struct core_trig_step ts;
    int slot, slc, len, l, i, n, p;
    uint16_t serial;
    uint32_t key;
    k->pl_state = 3;
    slot = (smpl_engine_word(track, W_SMP) >> 8) & 0xff;
    slc = slc_eff((smpl_engine_word(track, W_SLICE) >> 8) & 0x7f, track);
    if (!slot || slot > 127)
        return;
    c = &gs_cache[slot];
    if (!c->ready || !c->sliced)
        return;
    __asm__ volatile("" ::: "memory");
    serial = c->serial;
    len = ((smpl_engine_word(track, W_LEN) >> 8) & 0x7f) - LEN_ZERO;
    if (slc) {                          /* R9b: an SLC pick, no step in it */
        struct auto_plan *q = &plan[track];
        int lop = (words[W_LOP] >> 8) & 0xff;
        uint32_t start, end;
        q->len = len;
        q->div = GS_ENTRY_DIV(c->e);
        q->pick = gs_slice_pick(slc - 1, c->count);
        q->k = 0;
        q->silent = q->pick < 0 ||
                    gs_span_table(c->start, c->count, c->end, (uint32_t)q->pick, len, &start, &end) != 0;
        if (!q->silent) {
            q->s = (int32_t)start;
            q->t = (int32_t)end;
            q->k = len > 0 && end > start && !lop ? later_blocks(track, start, end) : 0;
            if (!q->k && len > 0)
                return;                 /* due is the trig's to find */
        }
        k->pl_slc = (uint8_t)slc;
        k->pl_slot = (uint8_t)slot;
        k->pl_len = (int8_t)len;
        k->pl_lop = (uint8_t)lop;
        k->pl_serial = serial;
        __asm__ volatile("" ::: "memory");
        if (c->ready && c->serial == serial)
            k->pl_state = 2;
        return;
    }
    l = core_track_length(track);
    if (l < 1)
        return;
    p = k->lt_pat;
    n = k->lt_step;
    for (i = 0; i < PLAN_SEARCH; i++) {
        if (++n >= l) {                 /* past the track's end: the next pattern's (or this one) */
            n = 0;
            p = core_pattern_next();
            if (p < 0)
                return;
        }
        if (core_step_trig(p, track, n) == CORE_STEP_NOTE)
            break;
    }
    if (i == PLAN_SEARCH || eu_on(p, track))
        return;
    ts.pattern = (int8_t)p;
    ts.step = (int8_t)n;
    ts.speed = k->lt_speed;
    ts.known = 1;
    a.data = 0;
    a.frames = c->end;
    a.rate = c->rate;
    key = core_step_delay_key(p, track, n);
    if (!auto_work(track, len, &a, &c->g, c->count, c->e, &ts, &plan[track]))
        return;                         /* a short span: due is the trig's to find */
    if (core_step_delay_key(p, track, n) != key)
        return;                         /* edited while it was worked out */
    k->pl_key = key;
    k->pl_slc = 0;
    k->pl_slot = (uint8_t)slot;
    k->pl_len = (int8_t)len;
    k->pl_lop = (uint8_t)((words[W_LOP] >> 8) & 0xff);
    k->pl_pat = (int8_t)p;
    k->pl_step = (int8_t)n;
    k->pl_speed = ts.speed;
    k->pl_serial = serial;
    __asm__ volatile("" ::: "memory");
    if (c->ready && c->serial == serial)
        k->pl_state = 2;
}

#ifdef GS_MEASURE
#undef prearm
#endif

/* the trig's plan, when it was worked out from what the trig has: the
 * slot, LEN, LOP, the step, EUCLIDEAN SEQ off, the slot's cache as it was,
 * and the bytes the step's delay comes from unchanged (an edit since is caught) */
static int plan_hits(int32_t track, int slot, const int16_t *words, struct core_trig_step *ts)
{
    struct trk *k = &tk[track];
    struct gs_slot_cache *c;
    if (slot != k->pl_slot || slc_eff((words[W_SLICE] >> 8) & 0x7f, track) != k->pl_slc ||
        ((words[W_LEN] >> 8) & 0x7f) - LEN_ZERO != k->pl_len || ((words[W_LOP] >> 8) & 0xff) != k->pl_lop)
        return 0;
    c = &gs_cache[slot];
    if (!c->ready || c->serial != k->pl_serial)
        return 0;
    if (k->pl_slc)                      /* SLC: no step, EUCLIDEAN SEQ as the trig path asks it */
        return !eu_on(core_pattern_now(), track);
    if (!core_trig_step(track, ts) || !ts->known || ts->pattern != k->pl_pat || ts->step != k->pl_step ||
        ts->speed != k->pl_speed)
        return 0;
    return !eu_on(ts->pattern, track) && core_step_delay_key(ts->pattern, track, ts->step) == k->pl_key;
}

/* an SLC plan at its trig: as the trig path below sets it, due 0 */
static void slc_apply(int32_t voice, int32_t track, int slot, uint32_t frames, int lop, const struct auto_plan *p)
{
    if (p->silent) {
        smpl_trig_drop(voice);
        tk[track].tail_on = 0;
        return;
    }
    if (span_play(voice, track, slot, frames, lop, (uint32_t)p->s, (uint32_t)p->t, 0) == 0) {
        if (p->k) {
            later[track].kind = 1;
            later[track].wait = (uint8_t)p->k;
            later[track].elapsed = (uint8_t)p->k;
            later[track].div = (int8_t)p->div;
            later[track].len = (int8_t)p->len;
        }
        tk[track].span_on = 1;
        tk[track].live_slot = (uint8_t)slot;
        tk[track].live_pick = tk[track].live_want = (int16_t)p->pick;
        tk[track].live_len = (int8_t)p->len;
        tk[track].live_flip = 0;
        tk[track].live_eu = 0;
    }
}

/* the slot the track's last trig played, for VSP between trigs */

/* EUCLIDEAN SEQ per track for the pattern playing and the next, kept by the
 * UI tick (trig path R4); another pattern, or while the tick writes, asks
 * core. A toggle reaches trigs within a tick. */
static volatile int16_t eu_pat[2] = {-1, -1};
static volatile uint16_t eu_mask[2];
static volatile uint8_t eu_ok;

static inline int eu_on(int pattern, int track)
{
    if (eu_ok) {
        if (pattern == eu_pat[0])
            return eu_mask[0] >> track & 1;
        if (pattern == eu_pat[1])
            return eu_mask[1] >> track & 1;
    }
    return core_euclid_on(pattern, track);
}

static void eu_tick(void)
{
    int p[2], i, t;
    uint16_t m[2] = {0, 0};
    p[0] = core_pattern_now();
    p[1] = core_pattern_next();
    for (i = 0; i < 2; i++)
        for (t = 0; t < GS_TRACKS; t++)
            if (p[i] >= 0 && core_euclid_on(p[i], t))
                m[i] |= 1u << t;
    eu_ok = 0;
    eu_pat[0] = (int16_t)p[0];
    eu_mask[0] = m[0];
    eu_pat[1] = (int16_t)p[1];
    eu_mask[1] = m[1];
    eu_ok = 1;
}

/* audio interrupt: the span for this trig, or a live change. TEMPO SLC is
 * SMPL_TRIG_WORDS: between trigs words are stock's as they stand, and SMP,
 * SLC and LEN as a trig gives them are asked only with LOP on */
#ifdef GS_MEASURE
static void engine_run(int32_t voice, int32_t track, const int16_t *words, int32_t trig);
static void engine(int32_t voice, int32_t track, const int16_t *words, int32_t trig)
{
    uint32_t t0 = DTCN0;
    cost_hit = 0;
    engine_run(voice, track, words, trig);
    if (trig)
        cost_add(cost_hit ? 1 : 2, DTCN0 - t0);
}
#define engine engine_run
#endif

static void engine(int32_t voice, int32_t track, const int16_t *words, int32_t trig)
{
    int slot;
    struct core_sample_audio a;
    struct gs_grid g;
    uint32_t start, end, count, e = 0;
    int32_t pick, len;
    int due, slc, k, sliced;
    const uint32_t *st = 0;
    const struct gs_grid *gp = &g;
    if ((uint32_t)track >= GS_TRACKS)
        return;
    if (!trig) {
        if (tk[track].ramp_hold) {             /* the restart's ramp is over: the span's own end */
            tk[track].ramp_hold = 0;
            if (tk[track].span_on)
                core_sample_span_set(track, tk[track].span_s, tk[track].span_e);
        }
        if (tk[track].slept) {             /* the calls a timed quiet skipped count as blocks gone */
            uint32_t d = smpl_blocks() - tk[track].slept_at - 1;
            tk[track].slept = 0;
            if (later[track].kind)
                later[track].wait = (uint8_t)(later[track].wait > d ? later[track].wait - d : 1);
            if (tk[track].tail_on)
                tk[track].tail_wait = (uint16_t)(tk[track].tail_wait > d ? tk[track].tail_wait - d : 0);
        }
        if (tk[track].vsp_seen != gs_vsp_serial) {        /* pitch lock: the rate, when it moved (R3) */
            tk[track].vsp_seen = gs_vsp_serial;
            gs_vsp_engine(track, tk[track].trig_slot);
        }
        if (later[track].kind && !--later[track].wait) {
            if (tk[track].span_on)
                later_run(track);
            later[track].kind = 0;
        }
        if (tk[track].span_on) {
            tail_check(track);
            if ((words[W_LOP] >> 8) & 0xff && !tk[track].live_eu) {
                int16_t w[8];
                int k;
                for (k = 0; k < 8; k++)
                    w[k] = words[k];
                w[W_SMP] = smpl_engine_word(track, W_SMP);
                w[W_SLICE] = smpl_engine_word(track, W_SLICE);
                w[W_LEN] = smpl_engine_word(track, W_LEN);
                live(voice, track, w);
            }
        }
        /* R9: the next trig's plan, once the late work is done and the
         * tail isn't reading positions, one track a block */
        if (tk[track].pl_state == 1 && !later[track].kind && !(tk[track].tail_on && !tk[track].tail_wait)) {
            /* another track's this block, or a block that carries a trig
             * (the unit's peak is the trig's block, T651): stay awake */
#ifdef GS_MEASURE
            if (smpl_block_trigs()) {
                GS_COUNT(off_trig);
                return;
            }
            if (prearm_blk == smpl_blocks()) {
                GS_COUNT(off_other);
                return;
            }
#else
            if (prearm_blk == smpl_blocks() || smpl_block_trigs())
                return;
#endif
            prearm_blk = smpl_blocks();
            prearm(track, words);
        }
        /* quiet until the next trig, or until the late work or the join's
         * tail needs blocks again (R1): never with LOP on (live changes)
         * or a tail reading positions (tail_wait 0) */
        if (!(tk[track].span_on && (words[W_LOP] >> 8) & 0xff && !tk[track].live_eu) &&
            !(tk[track].tail_on && !tk[track].tail_wait)) {
            uint32_t n = 0xffff;
            if (later[track].kind)
                n = later[track].wait - 1u;     /* the call that brings wait to 0 runs it */
            if (tk[track].tail_on && tk[track].tail_wait < n)
                n = tk[track].tail_wait;
            if (n == 0xffff) {
                smpl_quiet(voice, 0);           /* nothing pending: the next trig */
            } else if (n >= 2) {
                tk[track].slept = 1;
                tk[track].slept_at = smpl_blocks();
                smpl_quiet(voice, (int32_t)n);
            }
        }
        return;
    }
    later[track].kind = 0;
    tk[track].slept = 0;
    slot = (words[W_SMP] >> 8) & 0xff;   /* 0x82: the editor's audition, played whole */
    tk[track].trig_slot = (uint8_t)slot;
    tk[track].vsp_seen = gs_vsp_serial;
    {
        GS_T(t_vsp);
        gs_vsp_engine(track, slot);
        GS_ADD(3, t_vsp);
    }
    if (tk[track].pl_state == 2) {      /* R9: the plan, when it still holds */
        struct core_trig_step ts = {0, 0, 0, 0};
        int hit;
        tk[track].pl_state = 0;
        {
            GS_T(t_hit);
            hit = plan_hits(track, slot, words, &ts);
            GS_ADD(4, t_hit);
        }
        if (hit) {
            GS_T(t_app);
            if (tk[track].pl_slc) {
                slc_apply(voice, track, slot, gs_cache[slot].end, (words[W_LOP] >> 8) & 0xff, &plan[track]);
            } else {
                tk[track].lt_pat = ts.pattern;
                tk[track].lt_step = ts.step;
                tk[track].lt_speed = ts.speed;
                auto_apply(voice, track, slot, gs_cache[slot].end, (words[W_LOP] >> 8) & 0xff, &plan[track], 0);
            }
            tk[track].pl_state = 1;
            GS_ADD(5, t_app);
#ifdef GS_MEASURE
            cost_hit = 1;
#endif
            return;
        }
    }
    tk[track].pl_state = 0;
    if (!slot || slot > 127 || (sliced = gs_slot_trig(slot, &a, &g, &gp, &count, &e, &st)) < 0)
        goto whole_or_none;
    len = ((words[W_LEN] >> 8) & 0x7f) - LEN_ZERO;
    slc = slc_eff((words[W_SLICE] >> 8) & 0x7f, track);
    if (!sliced) {
        pick = 0;                       /* unsliced: the whole sample, one slice */
        count = 0;
    } else if (!slc) {                  /* AUTO */
        struct core_trig_step ts = {0, 0, 0, 0};
        if (core_trig_step(track, &ts) && ts.known) {
            /* EUCLIDEAN SEQ off: no euclidean work at all (comparison F4) */
            if (!eu_on(ts.pattern, track)) {
                tk[track].lt_pat = ts.pattern;  /* R9: plan the next one */
                tk[track].lt_step = ts.step;
                tk[track].lt_speed = ts.speed;
                tk[track].pl_state = 1;
                auto_engine(voice, track, words, slot, &a, gp, count, e, &ts);
            } else if (!eu_engine(voice, track, words, slot, &a, &ts)) {
                auto_engine(voice, track, words, slot, &a, gp, count, e, &ts);
            }
            return;
        }
        pick = 0;                       /* a pad or trig key: slice 1 */
    } else {
        if (eu_on(core_pattern_now(), track)) {
            if (eu_slc(voice, track, words, slot, &a, slc))
                return;
        } else {
            tk[track].pl_state = 1;     /* R9b: plan the next one */
        }
        pick = gs_slice_pick(slc - 1, count);
        if (pick < 0) {                 /* past the last slice: silence */
            smpl_trig_drop(voice);
            tk[track].tail_on = 0;
            return;
        }
    }
    if ((st && count ? gs_span_table(st, count, a.frames, (uint32_t)pick, len, &start, &end)
                     : gs_span(count ? gp : 0, count, a.frames, (uint32_t)pick, len, &start, &end)) != 0) {
        smpl_trig_drop(voice);          /* LEN 0: nothing */
        tk[track].tail_on = 0;
        return;
    }
    k = count && len > 0 && end > start && !((words[W_LOP] >> 8) & 0xff) ? later_blocks(track, start, end) : 0;
    due = !k && count && next_due(track, GS_ENTRY_DIV(e), len, 0, 0);
    if (span_play(voice, track, slot, a.frames, (words[W_LOP] >> 8) & 0xff, start, end, due) == 0) {
        if (k) {
            later[track].kind = 1;
            later[track].wait = (uint8_t)k;
            later[track].elapsed = (uint8_t)k;
            later[track].div = (int8_t)GS_ENTRY_DIV(e);
            later[track].len = (int8_t)len;
        }
        tk[track].span_on = 1;
        tk[track].live_slot = (uint8_t)slot;
        tk[track].live_pick = tk[track].live_want = (int16_t)pick;
        tk[track].live_len = (int8_t)len;
        tk[track].live_flip = 0;
        tk[track].live_eu = 0;
    }
    return;
whole_or_none:
    tk[track].tail_on = 0;
    if (tk[track].span_on) {
        core_sample_span_clear(track);
        tk[track].span_on = 0;
    }
}
#ifdef GS_MEASURE
#undef engine
#endif

/* LEN's range for the sound's slot: -n..+n, n its slices (a stored value
 * past it plays as +-n: the span stops at the sample's ends anyway).
 * SLC's range for the sound's slot: 1 to its last slice (1..64), from AUTO
 * (0) only on a track with EUCLIDEAN SEQ on, where n is the cut count; a
 * slot with none printed AUTO..1 (it plays whole either way); a stored
 * value above it stays, silent, until a turn snaps it (smpl.h, range) */
static int knob_range(int32_t knob, const void *sound, int32_t *min, int32_t *max)
{
    struct core_sample_audio a;
    struct gs_grid g;
    uint32_t count = 0;
    int slot;
    if (knob != W_SLICE && knob != W_LEN)
        return 0;
    slot = (GS_SOUND_WORD((const unsigned char *)sound, GS_SMP_INDEX) >> 8) & 0xff;
    if (slot >= 1 && slot <= 127 && gs_slot_grid(slot, &g, &a) == 0) {
        struct gs_eu eu;
        count = gs_grid_count(&g, a.frames);
        /* EUCLIDEAN SEQ on: SLC AUTO..the cut count, LEN in segments */
        if (count && gs_eu_track(gs_sound_track(sound), slot, a.rate, &eu, &g))
            count = (uint32_t)eu.n ? (uint32_t)eu.n : 1;
    }
    if (knob == W_LEN) {                /* -n..+n slices, n the slot's count (decided 2026-12-06) */
        int32_t n = count ? (int32_t)count : 1;
        if (n > LEN_ZERO - 1)
            n = LEN_ZERO - 1;
        *min = (LEN_ZERO - n) << 8;
        *max = (LEN_ZERO + n) << 8;
        return 1;
    }
    {                                   /* AUTO..the last slice (2026-12-08), AUTO only with EUC on (2026-12-18) */
        int t = gs_sound_track(sound);
        *min = t >= 0 && t < GS_TRACKS && core_euclid_on(core_pattern_now(), t) ? 0 : 1 << 8;
    }
    *max = (int32_t)(count ? count : 1) << 8;
    return 1;
}

/* the SLICE group's icon in the machine list (TRK + SMPL): a cleaver,
 * 13 x 12, a word a column, bit 31 the bottom row (smpl.h, struct smpl_art) */
static const uint32_t slice_art_cols[13] = {
    0x60000000, 0x90000000, 0x48000000, 0x24000000, 0x12000000, 0x0B000000, 0x07800000,
    0x0FC00000, 0x0FE00000, 0x07B00000, 0x03E00000, 0x01C00000, 0x00800000,
};
static const struct smpl_art slice_art = {13, 12, slice_art_cols};
const struct smpl_group gs_group = {"SLICE", &slice_art};

/* SLC and LEN turn as stock's MUL (record 65): 3 counts a step */
static const uint16_t gs_turns[8] = {0, 0, 0, 0, 65, 65, 0, 0};

const struct smpl_machine gs_machine = {
    SMPL_MACHINE(0), "TEMPO SLC", "TSLC", 0xff, SMPL_FREE,
    SMPL_STOCK_PLAY | SMPL_WAVEFORM | SMPL_STOCK_ORDER | SMPL_TRIG_WORDS, 0, engine,
    {{"TUN", 0, 0, 0, 0, 0, 0},
     {"FIN", 0, 0, 0, 0, 0, 0},
     {"SMP", 0, 0, 0, 0, 0, smp_text},
     {"BR", 0, 0, 0, 0, 0, 0},
     /* SLC is a number (AUTO for 0), drawn as SMP's (look 41, no dial)
      * (core's number looks); its range follows the slot (knob_range) */
     {"SLC", "Slice", 41, 0, 127 << 8, 0, slc_text},    /* default 0: AUTO with EUC on, else slice 1 (2026-12-18) */
     {"LEN", "Length", 40, 1 << 8, 127 << 8, (LEN_ZERO + 1) << 8, len_text},   /* FIN's bipolar look */
     {"LOP", 0, 0, 0, 0, 0, 0},
     {"LEV", 0, 0, 0, 0, 0, 0}},
    "SLICE", knob_range, gs_turns,
    (1 << W_SMP) | (1 << W_SLICE) | (1 << W_LEN),    /* SMP, SLC, LEN pick: no smoothing lag */
    (1 << W_SMP) | (1 << W_SLICE) | (1 << W_LEN) | (1 << W_LOP)};    /* the words a trig reads */

/* SLC on a track with EUCLIDEAN SEQ on: label EUC, long name Euclidean
 * Slice (15 characters, as stock's longest, Transient Decay); the rest of
 * smpl-machines' face (look, range) as it is (batch after GS84, decided
 * 2026-12-08). LEN keeps LEN / Length. */
#define STA_REC 0x2b
extern const struct core_knob_face *smpl_face(int32_t id, void *sound);

static const struct core_knob_face *eu_face_of(int32_t id, void *sound)
{
    static struct core_knob_face f;
    const struct core_knob_face *sf;
    struct core_euclid ce;
    int t = sound ? gs_sound_track(sound) : core_current_track();
    if (id != STA_REC || t < 0 || t >= GS_TRACKS || smpl_track_machine(t) != &gs_machine ||
        !core_euclid(core_pattern_now(), t, &ce) || !(sf = smpl_face(id, sound)))
        return 0;
    f = *sf;
    f.label = "EUC";
    f.name = "Euclidean Slice";
    return &f;
}

const struct core_knob_faces gs_eu_faces = {STA_REC, STA_REC, eu_face_of};

int gs_current_slot(void)
{
    const unsigned char *s = core_current_sound_item();
    return s ? (GS_SOUND_WORD(s, GS_SMP_INDEX) >> 8) & 0x7f : 0;
}

/* ev_tick: spans of tracks that stopped running the machine cleared */
void gs_page2_tick(void);

#define STOCK_WORDS(t) ((const volatile int16_t *)(0x8000f7a8 + 0x54 * (t) + 2 * 17))  /* the engine's words */

void gs_machine_tick(void)
{
    static uint16_t lop_was;
    uint16_t lop = 0;
    int t;
    gs_page2_tick();
    gs_table_cache_tick();
    gs_vsp_machine_tick();
    gs_fw_tick();
    eu_tick();
    for (t = 0; t < GS_TRACKS; t++)     /* LOP turned on mid-note: live changes need the engine (R1) */
        if (tk[t].span_on && (STOCK_WORDS(t)[W_LOP] >> 8) & 0xff)
            lop |= 1u << t;
    if (lop & ~lop_was)
        smpl_wake();
    lop_was = lop;
    for (t = 0; t < GS_TRACKS; t++) {
        if (tk[t].span_on && smpl_track_machine(t) != &gs_machine) {
            core_sample_span_clear(t);
            tk[t].span_on = 0;
        }
    }
}
