/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: the SMPL page's second page (design doc, "Pattern view").
 * TEMPO SLC keeps SMPL_WAVEFORM, so page 2 is stock's waveform of the sample
 * SMP names, with stock's three XORed lines: through core_sample_marks the
 * dotted STA line goes where the span SLICE and LEN make starts and the
 * dotted END line where it ends (none for LEN 0), and stock's solid
 * playhead follows the voice through the span while it plays. This draws
 * the bars at the top and bottom between the two lines (no slice lines).
 * A slot with a saved entry shows only STRT..END across the waveform
 * (core_sample_ranges), lines, bars and playhead placed within it.
 *
 * Where: the SAMPLE view's waveform widget (the view +0x190, set up by its
 * constructor 0x400d239e as 0x4006c9c0(w, 2, 0x10, 0x7b, 0x20) and drawn by
 * 0x4006cb16): x 2.., 124 columns, rows 0x10..0x2f from the bottom, so
 * glass rows 16..47 from the top.
 * When: page 5's knobs are drawn through page_info, which asks
 * core_page_fns for page 5 on every draw of that page; this mod's entry
 * (before smpl-machines') notes it and passes. ev_draw then draws the grid
 * over that frame and clears the note. */
#include <stdint.h>
#include "analog-rytm-mk2/pages.h"
#include "analog-rytm-mk2/moments.h"
#include "analog-rytm-mk2/screen.h"
#include "analog-rytm-mk2/samples.h"
#include "analog-rytm-mk2/smpl.h"
#include "temposlice.h"
#include "euclid.h"

void core_px(void *fb, int x, int y, int on);
void core_fill(void *fb, int x, int y, int w, int h, int on);

#define PAGE_SAMPLE2 5
#define WAVE_X 2
#define WAVE_SCALE 123                  /* the widget's scale: stock's column = frame x 123 / frames */
#define WAVE_TOP 16
#define WAVE_H 32
#define SLICE_INDEX 21                  /* STA's word: SLICE */
#define LEN_INDEX 22                    /* END's word: LEN */
#define LEN_ZERO 64

extern volatile int16_t gs_shown_slice, gs_shown_len;   /* machine.c: the knobs' text */
extern volatile uint8_t gs_shown_age;

static volatile uint8_t page2_drawn;

/* No loaded check: the lines and bars draw as soon as the slot's audio is
 * there, before stock's waveform shows, as stock draws its STA/END markers
 * before its waveform (decided 2026-12-07 after GS53; replaces batch 19's
 * wait for stock's waveform-ready word, and with it the GS51 freeze's
 * reads). */

static const struct core_page *page2_info(int32_t page)
{
    if (page == PAGE_SAMPLE2)
        page2_drawn = 1;
    return 0;                           /* pass: smpl-machines answers */
}

const struct core_page_fn gs_page2_fn = {PAGE_SAMPLE2, page2_info};

/* the span the current TEMPO SLC sound's SLICE and LEN make, in frames of
 * its slot: 1 a span, 0 LEN 0 (from: the slice's start, to == from), -2
 * SLC on AUTO (*frames set: the waveform and playhead only, 2026-12-08),
 * -1 none (another machine, no sliced sample, no audio, SLC past the last
 * slice) */
static int page2_span(uint32_t *from, uint32_t *to, uint32_t *frames)
{
    const unsigned char *s;
    struct core_sample_audio a;
    struct gs_grid g;
    uint32_t count;
    int t, slot, sl, ln;
    int32_t pick, len;
    if (gs_editor_is_open())
        return -1;
    t = core_current_track();
    s = core_current_sound_item();
    if (!s || t < 0 || t >= GS_TRACKS || smpl_track_machine(t) != &gs_machine)
        return -1;
    slot = (GS_SOUND_WORD(s, GS_SMP_INDEX) >> 8) & 0xff;
    if (slot < 1 || slot > 127 || gs_slot_grid(slot, &g, &a) != 0)
        return -1;
    count = gs_grid_count(&g, a.frames);
    sl = (GS_SOUND_WORD(s, SLICE_INDEX) >> 8) & 0x7f;
    ln = (GS_SOUND_WORD(s, LEN_INDEX) >> 8) & 0x7f;
    if (gs_shown_age <= 2) {            /* the values the knobs' text shows, this draw */
        if (gs_shown_slice >= 0)
            sl = gs_shown_slice;
        if (gs_shown_len >= 0)
            ln = gs_shown_len;
    }
    {
        struct core_sample_audio whole;     /* the waveform is the whole sample's */
        *frames = core_sample_slot_audio(slot, &whole) == 1 ? whole.frames : a.frames;
    }
    if (!sl && !core_euclid_on(core_pattern_now(), t))
        sl = 1;                         /* a TRIG track: 0 plays slice 1 (2026-12-18) */
    if (!sl)
        return -2;                      /* AUTO: no lines, no bars */
    len = ln - LEN_ZERO;
    {
        /* EUCLIDEAN SEQ on: SLC n is hit segment n (batch after GS84) */
        struct gs_eu eu;
        struct gs_grid eg;
        if (count && gs_eu_track(t, slot, a.rate, &eu, &eg)) {
            if (sl > eu.n)
                return -1;              /* past the last cut: nothing plays */
            if (gs_eu_span(&eu, &eg, a.frames, sl - 1, len, 0, 0, from, to) != 0) {
                *from = *to = gs_eu_bound(&eu, &eg, a.frames, sl - 1);
                return 0;
            }
            return 1;
        }
    }
    pick = gs_slice_pick(sl - 1, count);     /* stored n: slice n */
    if (pick < 0)
        return -1;                      /* past the last slice: nothing plays */
    if (gs_span(&g, count, a.frames, (uint32_t)pick, len, from, to) != 0) {
        *from = *to = gs_grid_start(&g, (uint32_t)pick);
        return 0;
    }
    return 1;
}

/* core_sample_ranges: a TEMPO SLC sound's saved slot shows only STRT..END
 * across page 2 (decided 2026-12-09); no valid entry, the whole sample.
 * Core keeps the columns in RAM and rescans them when they're missing. */
int32_t gs_page2_range(void *view, int32_t slot, uint32_t *start, uint32_t *end)
{
    const unsigned char *s;
    int t;
    (void)view;
    if (gs_editor_is_open())
        return 0;
    t = core_current_track();
    s = core_current_sound_item();
    if (!s || t < 0 || t >= GS_TRACKS || smpl_track_machine(t) != &gs_machine ||
        ((GS_SOUND_WORD(s, GS_SMP_INDEX) >> 8) & 0xff) != slot)
        return 0;
    return gs_table_range(slot, start, end);
}

/* core_sample_marks: stock's STA and END lines at the span's ends */
/* page 2 is redrawn when stock's own STA, END or playhead columns move,
 * and STA's follows the smoothed word in coarse steps: the lines lagged
 * SLC's text. The view the marks were last drawn on, what they were, and
 * ticks since: gs_page2_tick redraws it when SLICE or LEN move them. */
static void *marks_view;
static uint32_t marks_from, marks_to;
static int marks_age = 100;

#define VIEW_INVALIDATE ((void (*)(void *))0x40078580)

int32_t gs_page2_marks(void *view, int32_t *start, int32_t *end, int32_t *frames)
{
    uint32_t from, to, n;
    int r;
    marks_view = view;
    marks_age = 0;
    r = page2_span(&from, &to, &n);
    marks_from = r < 0 ? 0xffffffffu - (r == -2) : from;
    marks_to = r < 0 ? 0xffffffffu : to;
    if (r == -1)
        return 0;
    if (r == -2) {                      /* AUTO: stock's lines off, nothing drawn */
        *start = -1;
        *end = -1;
        *frames = (int32_t)n;
        return 1;
    }
    /* stock's STA and END lines off: the widget redraws them on its own
     * cue, a step behind the knobs; gs_page2_draw draws the same dotted
     * XOR lines with the bars, in the same draw (decided 2026-12-06) */
    *start = -1;
    *end = -1;
    *frames = (int32_t)n;
    return 1;
}

/* stock's dotted vertical line (0x4006ff4a: every other pixel; mode -1 XOR),
 * called with the waveform widget's own rows (y + 1 .. y + h - 2) */
#define DOTTED_LINE ((void (*)(void *, int32_t, int32_t, int32_t, int32_t))0x4006ff4a)

/* stock's column for a frame (core_sample_marks' scale: 123 across) */
static int page2_col(uint32_t frame, uint32_t frames)
{
    return WAVE_X + (int)((frame >> 4) * WAVE_SCALE / ((frames >> 4) + 1));
}

/* core_sample_overdraw: inside the SAMPLE view's own page 2 draw, so the
 * lines and bars sit under popups and overlays (TEMPO, menus) as stock's
 * page content does (decided 2026-12-06) */
/* a frame's column, in the part core shows (rs..re) when it shows one */
static int part_col(uint32_t f, uint32_t n, int ranged, uint32_t rs, uint32_t re)
{
    if (!ranged)
        return page2_col(f, n);
    f = f < rs ? rs : f > re ? re : f;
    return page2_col(f - rs, re - rs);
}

void gs_page2_draw(void *view, void *bmp)
{
    uint32_t from, to, n, rs = 0, re = 0;
    int x0, x1, x, r, ranged;
    if ((r = page2_span(&from, &to, &n)) < 0)
        return;
    ranged = core_sample_wave_range(view, &rs, &re) == 1;
    x0 = part_col(from, n, ranged, rs, re);
    x1 = part_col(to, n, ranged, rs, re);
    DOTTED_LINE(bmp, x0, WAVE_TOP + 1, WAVE_TOP + WAVE_H - 2, -1);     /* where the span starts */
    if (r != 1)
        return;                         /* LEN 0: no END line, no bars */
    if (x1 != x0)
        DOTTED_LINE(bmp, x1, WAVE_TOP + 1, WAVE_TOP + WAVE_H - 2, -1); /* where it ends */
    if (x1 < x0) {
        x = x0;
        x0 = x1;
        x1 = x;
    }
    /* the bars, one row in from the waveform's edges, clear of the knob text */
    core_fill(bmp, x0, WAVE_TOP + 1, x1 - x0 + 1, 1, 1);
    core_fill(bmp, x0, WAVE_TOP + WAVE_H - 2, x1 - x0 + 1, 1, 1);
}

/* ev_tick (from gs_machine_tick): while page 2 is being drawn (the marks
 * asked in the last few ticks), redraw it as soon as its lines move */
void gs_page2_tick(void)
{
    uint32_t from, to, n;
    int r;
    if (!marks_view || marks_age > 4 || core_stock_overlay())
        goto age;
    r = page2_span(&from, &to, &n);
    if (r < 0) {
        from = 0xffffffffu - (r == -2);
        to = 0xffffffffu;
    }
    if (from != marks_from || to != marks_to)
        VIEW_INVALIDATE(marks_view);    /* the draw asks the marks again and updates them */
age:
    if (marks_age < 100)
        marks_age++;
    if (gs_shown_age < 0xff)
        gs_shown_age++;
}
