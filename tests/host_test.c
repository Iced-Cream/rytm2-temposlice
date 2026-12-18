/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host tests for TempoSlice's arithmetic and DETECT: cc -I src tests/host_test.c src/slice.c src/detect.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "slice.h"
#include "euclid.h"
#include "detect.h"
#include "tempo_weights.h"
#include <math.h>

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void test_entry(void)
{
    uint32_t e = GS_ENTRY(127, 36000, 13);
    CHECK(GS_ENTRY_SLOT(e) == 127 && GS_ENTRY_TEMPO(e) == 36000 && GS_ENTRY_DIV(e) == 13);
    CHECK(e < (1u << 26));
    e = GS_ENTRY(1, 3600, 0);
    CHECK(GS_ENTRY_SLOT(e) == 1 && GS_ENTRY_TEMPO(e) == 3600 && GS_ENTRY_DIV(e) == 0);
    CHECK(gs_tempo_clamp(100) == 3600 && gs_tempo_clamp(99999) == 36000);
}

static void test_text(void)
{
    char b[8];
    gs_tempo_text(b, 14400, 0); CHECK(!strcmp(b, "120.0"));
    gs_tempo_text(b, 14401, 1); CHECK(!strcmp(b, "120.01"));
    gs_tempo_text(b, 14519, 0); CHECK(!strcmp(b, "121.0"));
    gs_tempo_text(b, 3600, 0); CHECK(!strcmp(b, "30.0"));
    CHECK(gs_tempo_step(20874) == 20880 && gs_tempo_step(20873) == 20868 && gs_tempo_step(14400) == 14400);
    gs_div_text(b, 4); CHECK(!strcmp(b, "1/16"));
    gs_div_text(b, 10); CHECK(!strcmp(b, "1/8T"));
    gs_div_text(b, 14); CHECK(!strcmp(b, "--"));
}

static void test_print(void)
{
    uint8_t st[128];
    int8_t mi[128];
    int n, i, ok;
    n = gs_print_steps(4, 2, 16, 16, st, mi);          /* 1/16 at 1x: steps 0..15 */
    for (i = 0, ok = 1; i < n; i++) ok &= st[i] == i && mi[i] == 0;
    CHECK(n == 16 && ok);
    n = gs_print_steps(3, 2, 16, 16, st, mi);          /* 1/8 at 1x: every second step, 8 fit */
    CHECK(n == 8 && st[1] == 2 && st[7] == 14);
    n = gs_print_steps(4, 2, 20, 16, st, mi);          /* 20 slices, 16 steps: 16 printed */
    CHECK(n == 16);
    CHECK(gs_print_steps(5, 2, 8, 16, st, mi) == -1);  /* 1/32 at 1x: finer than a step */
    CHECK(gs_div_pulses(3, 2, 16) == 8);                /* 1/8 at 1x, 16 steps: 8 pulses */
    CHECK(gs_div_steps(4, 2, 1) == 1);                  /* 1/16 at 1x: the next step */
    CHECK(gs_div_steps(3, 2, 1) == 2);                  /* 1/8 at 1x: two steps on */
    CHECK(gs_div_steps(3, 2, 3) == 6);                  /* LEN +3 */
    CHECK(gs_div_steps(4, 0, 1) == 2);                  /* 1/16 at 2x */
    CHECK(gs_div_steps(11, 2, 1) == -1);                /* 1/16T at 1x: not on a step */
    CHECK(gs_div_steps(11, 2, 3) == 2);                 /* three 1/16T: two steps */
    CHECK(gs_div_steps(4, 2, 0) == -1);
    CHECK(gs_div_pulses(4, 2, 16) == 16);               /* 1/16: one a step */
    CHECK(gs_div_pulses(0, 2, 16) == 1);                /* 1/1: 16 steps per slice */
    CHECK(gs_div_pulses(0, 2, 4) == 1);                 /* rounded down to 0: 1 */
    CHECK(gs_div_pulses(5, 2, 16) == 16);               /* finer than a step: at most the length */
    CHECK(gs_div_pulses(10, 2, 16) == 12);              /* 1/8T at 1x: 4/3 step each */
    CHECK(gs_print_steps(5, 0, 8, 16, st, mi) == 8);   /* 1/32 at 2x: a step each */
    CHECK(gs_print_steps(4, 0, 8, 64, st, mi) == 8 && st[1] == 2);
    n = gs_print_steps(11, 2, 6, 16, st, mi);          /* 1/16T at 1x: 2/3 step apart */
    CHECK(n == -1);
    n = gs_print_steps(10, 2, 6, 16, st, mi);          /* 1/8T at 1x: 4/3 step apart */
    CHECK(n == 6 && st[0] == 0 && mi[0] == 0 && st[1] == 1 && mi[1] == 8 && st[2] == 3 && mi[2] == -8 && st[3] == 4 && mi[3] == 0);
    n = gs_print_steps(11, 1, 6, 16, st, mi);          /* 1/16T at 3/2x: exact steps */
    for (i = 0, ok = 1; i < n; i++) ok &= st[i] == i && mi[i] == 0;
    CHECK(n == 6 && ok);
    n = gs_print_steps(4, 1, 4, 16, st, mi);           /* 1/16 at 3/2x: 1.5 steps apart */
    CHECK(n == 4 && st[1] == 2 && mi[1] == -12 && st[2] == 3 && mi[2] == 0);
    CHECK(gs_print_steps(0, 6, 3, 4, st, mi) == 2 && st[1] == 2);   /* 1/1 at 1/8x: every second step */
    CHECK(gs_print_steps(14, 2, 4, 16, st, mi) == -1 && gs_print_steps(4, 7, 4, 16, st, mi) == -1);
}

static void test_grid(void)
{
    struct gs_grid g;
    CHECK(gs_grid_make(&g, 14400, 4, 48000) == 0);            /* 1/16 at 120: 125 ms */
    CHECK(gs_grid_start(&g, 1) == 6000 && gs_grid_start(&g, 16) == 96000);
    CHECK(gs_grid_count(&g, 96000) == 16 && gs_grid_count(&g, 95999) == 16);
    CHECK(gs_grid_count(&g, 95880) == 16 && gs_grid_count(&g, 95879) == 15);  /* slack: 6000 / 50 */
    CHECK(gs_grid_end(&g, 16, 95950) == 95950 && gs_grid_end(&g, 15, 95950) == 90000);
    {   /* the last slice that overruns plays to the sample's end */
        uint32_t a, b;
        CHECK(gs_span(&g, 16, 95950, 15, 1, &a, &b) == 0 && a == 90000 && b == 95950);
        CHECK(gs_span(&g, 16, 95950, 15, -1, &a, &b) == 0 && a == 95950 && b == 90000);
    }
    {   /* DETECT a hair slow: 8 bars at 120 (768000 frames) read at 119.95 keep 8 */
        struct gs_grid h;
        CHECK(gs_grid_make(&h, 14394, 0, 48000) == 0 && gs_grid_count(&h, 768000) == 8);
    }
    {   /* ALIGN's tempo at DIV 1/1 gives SLICES == its bars, any length */
        uint32_t seed = 3, bad = 0, k;
        for (k = 0; k < 2000; k++) {
            struct gs_grid h;
            uint32_t frames, bars = 0, t;
            seed = seed * 1103515245 + 12345;
            frames = 96000 + (seed >> 8) % 1500000;
            t = gs_fit_near(frames, 48000, 14400, &bars);
            if (t && (gs_grid_make(&h, t, 0, 48000) != 0 || gs_grid_count(&h, frames) != bars))
                bad++;
        }
        CHECK(bad == 0);
    }
    CHECK(gs_grid_make(&g, 14400, 11, 48000) == 0);           /* 1/16T: 83.33 ms */
    CHECK(gs_grid_start(&g, 3) == 12000 && gs_grid_start(&g, 1) == 4000);
    CHECK(gs_grid_make(&g, 14520, 4, 44100) == 0);            /* 121 BPM 1/16 at 44.1k: 5466.94 frames */
    CHECK(gs_grid_start(&g, 60) == 328016u);                  /* exact, no drift */
    CHECK(gs_grid_count(&g, 10000000) == 64);                 /* at most 64 slices (2026-12-08) */
    CHECK(gs_grid_make(&g, 3600, 0, 48000) == 0 && gs_grid_start(&g, 1) == 384000); /* 30 BPM 1/1: 8 s */
    CHECK(gs_grid_make(&g, 14400, 14, 48000) < 0 && gs_grid_make(&g, 100, 4, 48000) < 0);
    CHECK(gs_slice_pick(20, 16) == -1 && gs_slice_pick(16, 16) == -1);
    CHECK(gs_slice_pick(3, 16) == 3 && gs_slice_pick(15, 16) == 15 && gs_slice_pick(0, 0) == -1);
    {   /* LEN: 120 BPM 1/16 at 48 kHz is 6000 frames a slice; 16 slices in 100000 frames */
        struct gs_grid g;
        uint32_t a, b;
        CHECK(gs_grid_make(&g, 14400, 4, 48000) == 0 && gs_grid_count(&g, 100000) == 16);
        CHECK(gs_span(&g, 16, 100000, 3, 1, &a, &b) == 0 && a == 18000 && b == 24000);
        CHECK(gs_span(&g, 16, 100000, 3, 2, &a, &b) == 0 && a == 18000 && b == 30000);
        CHECK(gs_span(&g, 16, 100000, 3, -1, &a, &b) == 0 && a == 24000 && b == 18000);
        CHECK(gs_span(&g, 16, 100000, 3, -3, &a, &b) == 0 && a == 24000 && b == 6000);
        CHECK(gs_span(&g, 16, 100000, 3, -63, &a, &b) == 0 && a == 24000 && b == 0);
        CHECK(gs_span(&g, 16, 100000, 15, 1, &a, &b) == 0 && a == 90000 && b == 96000);
        CHECK(gs_span(&g, 16, 100000, 15, 2, &a, &b) == 0 && a == 90000 && b == 100000);
        CHECK(gs_span(&g, 16, 100000, 3, 0, &a, &b) == -1);
        CHECK(gs_span(0, 0, 50000, 0, 1, &a, &b) == 0 && a == 0 && b == 50000);
        CHECK(gs_span(0, 0, 50000, 0, -1, &a, &b) == 0 && a == 50000 && b == 0);
        CHECK(gs_span(0, 0, 50000, 0, 5, &a, &b) == 0 && a == 0 && b == 50000);
    }
}

static void test_fit(void)
{
    uint32_t bars = 0;
    CHECK(gs_fit(192000, 48000, &bars) == 14400 && bars == 2);  /* 4.000 s: 2 bars at 120 */
    CHECK(gs_fit(96000, 48000, &bars) == 14400 && bars == 1);   /* 2 s: 1 bar at 120 */
    CHECK(gs_fit(48000 * 8, 48000, &bars) == 14400 && bars == 4);
    CHECK(gs_fit(1000, 48000, &bars) == 0);                     /* 1 bar > 300 BPM */
    {   /* 3 bars of 100 BPM at 44.1 kHz: 7.2 s */
        uint32_t t = gs_fit(317520, 44100, &bars);
        CHECK(bars == 4 && t == 16000);                         /* nearest 120: 133.3 */
        CHECK(gs_fit_bars(317520, 44100, 3) == 12000);          /* one LEFT press on: 3 bars at 100 */
        CHECK(gs_fit_bars(317520, 44100, 1) == 4000);           /* 33.3 BPM: in ALIGN's 30-300 (GS94) */
        CHECK(gs_fit_bars(635040, 44100, 1) == 0);              /* 16.7 BPM: out of range */
        CHECK(gs_fit_near(317520, 44100, 12000, &bars) == 12000 && bars == 3);   /* TEMPO an exact fit: kept */
        CHECK(gs_fit_near(317520, 44100, 9000, &bars) == 8000 && bars == 2);     /* 75: 2 bars at 66.7 */
    }
}

/* clicks at bpm, with a soft accent pattern and a little noise */
static int clicks_accent = 4;           /* every nth click loud; 2 for a strong half-tempo pulse */

static int16_t *clicks(uint32_t frames, uint32_t rate, double bpm, uint32_t offset)
{
    int16_t *x = calloc(frames, 2);
    double period = rate * 60.0 / bpm;
    uint32_t seed = 1;
    for (uint32_t i = 0; i < frames; i++) {
        seed = seed * 1103515245 + 12345;
        x[i] = (int16_t)((int)(seed >> 16 & 0xff) - 128);
    }
    for (int k = 0;; k++) {
        uint32_t s = offset + (uint32_t)(k * period + 0.5);
        if (s >= frames)
            break;
        int amp = k % clicks_accent == 0 ? 30000 : 16000;
        for (uint32_t i = 0; i < 2000 && s + i < frames; i++)
            x[s + i] = (int16_t)(amp * (1.0 - i / 2000.0) * ((i / 20) % 2 ? 1 : -1));
    }
    return x;
}

/* candidates: the pick first, in range, distinct by over 2%; UP's order
 * starts with the pick, distinct, and has the pick's half and double where
 * in range (as themselves or one within 2%) */
static int has_in(const uint32_t *v, uint32_t n, double bpm, double tol)
{
    for (uint32_t i = 0; i < n; i++)
        if (fabs(v[i] / 120.0 - bpm) <= tol)
            return 1;
    return 0;
}

static int has_cand(const struct gs_detect *d, double bpm, double tol)
{
    return has_in(d->seq, d->nseq, bpm, tol);
}

static void distinct(const uint32_t *v, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        CHECK(v[i] >= 7200 && v[i] <= 24000);
        for (uint32_t j = 0; j < i; j++)
            CHECK((v[i] > v[j] ? v[i] - v[j] : v[j] - v[i]) * 50 > v[j]);
    }
}

static void check_cands(const struct gs_detect *d)
{
    CHECK(d->ncand >= 1 && d->ncand <= GS_CANDS);
    CHECK(d->nseq >= 1 && d->nseq <= GS_SEQ && d->seq[0] == d->tempo);
    distinct(d->cand, d->ncand);
    distinct(d->seq, d->nseq);
    if (d->cand[0] / 2 >= 7200)
        CHECK(has_cand(d, d->cand[0] / 240.0, d->cand[0] / 240.0 * 0.021));
    if (d->cand[0] * 2 <= 24000)
        CHECK(has_cand(d, d->cand[0] / 60.0, d->cand[0] / 60.0 * 0.021));
    if (d->seq[0] == d->cand[0] && d->nseq > 1 && d->tempo / 2 >= 7200)
        CHECK(d->seq[1] == d->tempo / 2);                      /* the half right after the pick */
    if (getenv("VERBOSE")) {
        printf("  order:");
        for (uint32_t i = 0; i < d->nseq; i++)
            printf(" %.2f", d->seq[i] / 120.0);
        printf("\n");
    }
}

/* dotted eighths over a beat at bpm: loud hits every 3 sixteenths from each
 * bar's start (0 3 6 9 12), soft hits on each beat; the dotted pulse is 4/3
 * of the beat's tempo (batch 13: 80.3 detected as 106.4) */
static int16_t *dotted(uint32_t frames, uint32_t rate, double bpm)
{
    int16_t *x = calloc(frames, 2);
    double six = rate * 15.0 / bpm;
    uint32_t seed = 7;
    for (uint32_t i = 0; i < frames; i++) {
        seed = seed * 1103515245 + 12345;
        x[i] = (int16_t)((int)(seed >> 16 & 0xff) - 128);
    }
    for (int k = 0;; k++) {
        uint32_t s = (uint32_t)(rate / 10 + k * six + 0.5);
        int pos = k % 16, amp = pos % 3 == 0 && pos <= 12 ? 30000 : pos % 4 == 0 ? 12000 : 0;
        if (s >= frames)
            break;
        for (uint32_t i = 0; amp && i < 2000 && s + i < frames; i++)
            x[s + i] = (int16_t)(amp * (1.0 - i / 2000.0) * ((i / 20) % 2 ? 1 : -1));
    }
    return x;
}

static void test_detect_one(double bpm, uint32_t rate, uint32_t seconds)
{
    static struct gs_detect d;
    uint32_t frames = rate * seconds, done, total, steps = 0;
    int16_t *x = clicks(frames, rate, bpm, rate / 10);
    int r;
    CHECK(gs_detect_start(&d, frames, rate) == 0);
    while ((r = gs_detect_step(&d, x, 20000)) == 0)
        steps++;
    gs_detect_progress(&d, &done, &total);
    CHECK(r == 1 && done == total);
    {
        double got = d.tempo / 120.0;
        int ok = got > bpm - 0.6 && got < bpm + 0.6;
        CHECK(ok);
        if (!ok || getenv("VERBOSE"))
            printf("  detect %.2f BPM @%u Hz %us: got %.2f in %u steps, %u peaks, first at %u\n",
                   bpm, rate, seconds, got, steps, d.npeaks, d.npeaks ? d.peaks[0] : 0);
    }
    CHECK(d.npeaks > 0 && d.peaks[0] % (uint32_t)1 == 0);
    check_cands(&d);
    free(x);
}

/* smaller steps (4800 frames, as GS108's time cap used) give exactly what the
 * old 24000-frame steps gave: same tempo, candidates and peaks */
static void test_detect_chunks(void)
{
    static struct gs_detect a, b;
    uint32_t rate = 48000, frames = rate * 12, i;
    int16_t *x = clicks(frames, rate, 93.5, rate / 10);
    int ra, rb;
    CHECK(gs_detect_start(&a, frames, rate) == 0 && gs_detect_start(&b, frames, rate) == 0);
    while ((ra = gs_detect_step(&a, x, 24000)) == 0)
        ;
    while ((rb = gs_detect_step(&b, x, 4800)) == 0)
        ;
    CHECK(ra == 1 && rb == 1 && a.tempo == b.tempo && a.nseq == b.nseq && a.npeaks == b.npeaks);
    for (i = 0; i < a.nseq; i++)
        CHECK(a.seq[i] == b.seq[i]);
    for (i = 0; i < a.npeaks; i++)
        CHECK(a.peaks[i] == b.peaks[i]);
    free(x);
}

/* the table is Ellis's prior: exp(-0.5 (log2(lag / 100) / 1.4)^2), Q15 */
static void test_weights(void)
{
    int bad = 0;
    for (int i = 0; i < GS_TW_COUNT; i++) {
        double lag = GS_TW_LAG0 + i;
        double w = 32768 * exp(-0.5 * pow(log2(lag / 100.0) / 1.4, 2));
        if (fabs(w - gs_tempo_weight[i]) > 0.51)
            bad++;
    }
    CHECK(bad == 0);
    CHECK(GS_TW_LAG0 == GS_DET_LAG_MIN - 1 && GS_TW_LAG0 + GS_TW_COUNT - 1 == GS_DET_LAG_MAX + 1);
    CHECK(gs_tempo_weight[100 - GS_TW_LAG0] == 32768);         /* 120 BPM */
}

static void test_detect(void)
{
    test_detect_chunks();
    static struct gs_detect d;
    int16_t *z = calloc(48000 * 4, 2);
    test_detect_one(120.0, 48000, 8);
    test_detect_one(93.5, 48000, 12);
    test_detect_one(174.0, 44100, 10);
    test_detect_one(64.0, 48000, 16);
    test_detect_one(140.0, 48000, 33);
    /* loud and soft clicks alternating at 120: unweighted, lag 200 (60 BPM)
     * correlates more than lag 100; the prior keeps 120 */
    clicks_accent = 2;
    test_detect_one(120.0, 48000, 12);
    clicks_accent = 4;
    {
        uint32_t frames = 48000 * 16;
        int16_t *x = dotted(frames, 48000, 80.3);
        CHECK(gs_detect_start(&d, frames, 48000) == 0);
        while (gs_detect_step(&d, x, 20000) == 0)
            ;
        check_cands(&d);
        CHECK(has_cand(&d, 80.3, 0.6));                        /* the beat is a candidate */
        if (getenv("VERBOSE"))
            printf("  dotted 80.3: pick %.2f\n", d.tempo / 120.0);
        free(x);
    }
    CHECK(gs_detect_start(&d, 48000 * 4, 48000) == 0);
    {
        int r;
        while ((r = gs_detect_step(&d, z, 50000)) == 0)
            ;
        CHECK(r == -1);                                        /* silence */
    }
    CHECK(gs_detect_start(&d, 1000, 48000) == -1);              /* too short */
    free(z);
}

/* PEAKS (Trim End 9, decided 2026-12-07): every onset in time order, up to
 * 128; with more, the first 64 and the last 64 */
static void peaks_one(double bpm, uint32_t seconds, uint32_t want)
{
    static struct gs_detect d;
    uint32_t rate = 48000, frames = rate * seconds, off = rate / 10, i, bad = 0;
    double period = rate * 60.0 / bpm;
    int16_t *x = clicks(frames, rate, bpm, off);
    CHECK(gs_detect_start(&d, frames, rate) == 0);
    while (gs_detect_step(&d, x, 20000) == 0)
        ;
    CHECK(d.npeaks == want);
    for (i = 0; i < d.npeaks; i++) {
        double k = (d.peaks[i] - (double)off) / period;
        if (fabs(k - floor(k + 0.5)) * period > rate / 100.0)     /* within 10 ms of a click */
            bad++;
        if (i && d.peaks[i] <= d.peaks[i - 1])
            bad++;
    }
    CHECK(bad == 0);
    if (bad || getenv("VERBOSE"))
        printf("  peaks %.1f BPM %us: %u, first %u last %u, %u bad\n", bpm, seconds, d.npeaks,
               d.peaks[0], d.peaks[d.npeaks - 1], bad);
    if (want == GS_PEAKS) {             /* the last click is the last peak, the first the first */
        uint32_t clicks_n = (uint32_t)((frames - 1 - off) / period) + 1;
        CHECK(fabs(d.peaks[GS_PEAKS - 1] - (off + (clicks_n - 1) * period)) < rate / 100.0);
        CHECK(fabs(d.peaks[0] - (double)off) < rate / 100.0);
        CHECK(fabs(d.peaks[GS_PEAKS / 2] - (off + (clicks_n - GS_PEAKS / 2) * period)) < rate / 100.0);
    }
    free(x);
}

static void test_peaks(void)
{
    peaks_one(120.0, 20, 40);           /* 40 clicks, all kept */
    peaks_one(200.0, 40, GS_PEAKS);     /* 133 clicks: the first and last 64 */
}


/* AUTO's frames (gs_unit_frame) land on every grid's own frames, and
 * the editor's DIV turns over the 11 kept divisions */
static void test_units(void)
{
    static const uint32_t tempos[] = {14400, 14520, 10437, 20871, 7200};
    static const uint32_t rates[] = {48000, 44100, 22050};
    int ti, ri, div, bad = 0;
    uint32_t k;
    for (ti = 0; ti < 5; ti++)
        for (ri = 0; ri < 3; ri++)
            for (div = 0; div < GS_DIVS; div++) {
                struct gs_grid g;
                if (gs_grid_make(&g, tempos[ti], div, rates[ri]) != 0) {
                    bad++;
                    continue;
                }
                for (k = 0; k <= 64; k++)
                    if (gs_unit_frame(tempos[ti], rates[ri], k * (uint32_t)gs_div_units(div)) != gs_grid_start(&g, k))
                        bad++;
            }
    CHECK(bad == 0);
    CHECK(gs_div_turn(0, 1) == 1 && gs_div_turn(5, 1) == 7 && gs_div_turn(7, -1) == 5);
    CHECK(gs_div_turn(11, 1) == 11 && gs_div_turn(0, -3) == 0 && gs_div_turn(4, 100) == 11);
    CHECK(gs_div_near(6) == 5 && gs_div_near(12) == 11 && gs_div_near(13) == 11 && gs_div_near(9) == 9);
    CHECK(!gs_div_kept(6) && !gs_div_kept(12) && !gs_div_kept(13) && gs_div_kept(11));
    CHECK(gs_step_units(2) == 24 && gs_div_units(4) == 24 && gs_div_units(11) == 16);
}

static void test_euclid(void)
{
    struct gs_eu_in in = {3, 2, 0, 0, 0, 0, 8};
    struct gs_eu eu;
    struct gs_grid g;
    uint8_t row[64];
    uint32_t a, b;
    gs_eu_row(3, 0, 8, row);
    CHECK(row[0] && !row[1] && !row[2] && row[3] && !row[4] && !row[5] && row[6] && !row[7]);
    gs_eu_row(3, 8 * 32 - 1, 8, row);           /* TRO +1: one step later */
    CHECK(!row[0] && row[1] && row[4] && row[7] && !row[6]);
    gs_eu_row(9, 0, 8, row);                    /* pulses past the length: every step */
    CHECK(row[0] && row[5] && row[7]);
    gs_eu_row(-1, 0, 8, row);
    CHECK(!row[0] && !row[3]);
    CHECK(gs_eu_make(&in, &eu) == 0 && eu.n == 4 && eu.length == 8);
    CHECK(eu.step[0] == 0 && eu.step[1] == 3 && eu.step[2] == 4 && eu.step[3] == 6);
    CHECK(eu.sounds[0] && eu.sounds[1] && eu.sounds[2] && eu.sounds[3]);     /* OR */
    in.op = 1;                                  /* XOR: step 0 has both */
    gs_eu_make(&in, &eu);
    CHECK(!eu.sounds[0] && eu.sounds[1] && eu.sounds[2] && eu.sounds[3]);
    in.op = 2;                                  /* AND */
    gs_eu_make(&in, &eu);
    CHECK(eu.n == 4 && eu.sounds[0] && !eu.sounds[1] && !eu.sounds[2] && !eu.sounds[3]);
    in.op = 3;                                  /* SUB: gen 1 and not gen 2 */
    gs_eu_make(&in, &eu);
    CHECK(!eu.sounds[0] && eu.sounds[1] && !eu.sounds[2] && eu.sounds[3]);
    in.ro1 = 40;                                /* clamped to length - 1 = 7: like -1 mod 8 */
    in.op = 0;
    in.pl2 = 0;
    gs_eu_make(&in, &eu);
    CHECK(eu.n == 3 && eu.step[0] == 2 && eu.step[1] == 5);
    in.length = 0;
    CHECK(gs_eu_make(&in, &eu) == -1 && eu.n == 0);
    in.length = 65;
    CHECK(gs_eu_make(&in, &eu) == -1);
    /* frames: 120 BPM, 1x (1/16) at 48 kHz: 6000 frames a step */
    in = (struct gs_eu_in){3, 2, 0, 0, 0, 0, 8};
    gs_eu_make(&in, &eu);
    CHECK(gs_eu_div(2) == 4 && gs_eu_div(0) == 5 && gs_eu_div(1) == 11 && gs_eu_div(6) == 1);
    CHECK(gs_grid_make(&g, 14400, gs_eu_div(2), 48000) == 0);
    CHECK(gs_eu_cut_at(&eu, 3) == 1 && gs_eu_cut_at(&eu, 5) == 2 && gs_eu_cut_at(&eu, 7) == 3);
    CHECK(gs_eu_bound(&eu, &g, 1000000, 0) == 0 && gs_eu_bound(&eu, &g, 1000000, 2) == 24000);
    CHECK(gs_eu_bound(&eu, &g, 1000000, 4) == 48000 && gs_eu_bound(&eu, &g, 30000, 4) == 30000);
    CHECK(gs_eu_span(&eu, &g, 1000000, 1, 1, 0, 0, &a, &b) == 0 && a == 18000 && b == 24000);
    CHECK(gs_eu_span(&eu, &g, 1000000, 3, 1, 0, 0, &a, &b) == 0 && a == 36000 && b == 48000);
    CHECK(gs_eu_span(&eu, &g, 1000000, 1, 2, 0, 0, &a, &b) == 0 && a == 18000 && b == 36000);
    CHECK(gs_eu_span(&eu, &g, 1000000, 2, -2, 0, 0, &a, &b) == 0 && a == 36000 && b == 18000);
    CHECK(gs_eu_span(&eu, &g, 1000000, 1, 0, 0, 0, &a, &b) == -1);
    CHECK(gs_eu_span(&eu, &g, 1000000, 4, 1, 0, 0, &a, &b) == -1);           /* past the cuts */
    CHECK(gs_eu_span(&eu, &g, 20000, 2, 1, 0, 0, &a, &b) == -1);             /* past the sample */
    CHECK(gs_eu_span(&eu, &g, 20000, 1, 1, 0, 0, &a, &b) == 0 && a == 18000 && b == 20000);
    /* half a step of swing on the trig, a third on the next hit */
    CHECK(gs_eu_delay_frames(&g, 32768) == 3000 && gs_eu_delay_frames(&g, -32768) == -3000);
    CHECK(gs_eu_span(&eu, &g, 1000000, 1, 1, 32768, 21845, &a, &b) == 0 && a == 21000 && b == 25999);
}

/* the grid from STRT (the entry's origin): slice 0 starts there, counts and
 * spans run to END in the sample's frames */
static void test_origin(void)
{
    struct gs_grid g;
    uint32_t a, b;
    CHECK(gs_grid_make(&g, 14400, 4, 48000) == 0 && g.o == 0);   /* 120 BPM 1/16: 6000 frames */
    g.o = 10000;
    CHECK(gs_grid_start(&g, 0) == 10000 && gs_grid_start(&g, 4) == 34000);
    CHECK(gs_grid_count(&g, 34000) == 4 && gs_grid_count(&g, 33999) == 4);   /* inside the 2% slack */
    CHECK(gs_grid_count(&g, 33000) == 3 && gs_grid_count(&g, 9000) == 0);
    CHECK(gs_grid_end(&g, 4, 30000) == 30000);
    CHECK(gs_span(&g, 4, 34000, 0, 1, &a, &b) == 0 && a == 10000 && b == 16000);
    CHECK(gs_span(&g, 4, 34000, 1, -2, &a, &b) == 0 && a == 22000 && b == 10000);   /* back to STRT, not 0 */
    CHECK(gs_span(&g, 4, 34000, 3, 2, &a, &b) == 0 && a == 28000 && b == 34000);    /* stops at END */
}

/* gs_span_table answers as gs_span from the starts worked out ahead
 * (comparison G3) */
static void test_kept(void)
{
    uint32_t seed = 12345, i, k, bad = 0, st[65];
    for (i = 0; i < 20000; i++) {
        struct gs_grid g;
        uint32_t frames, count, pick, a, b, c, d;
        int32_t len;
        int r1, r2;
        seed = seed * 1103515245u + 12345u;
        if (gs_grid_make(&g, 3000 + (seed >> 8) % 30000, (int)((seed >> 4) % 12), 48000 - (seed & 1) * 3900) != 0)
            continue;
        g.o = (seed >> 3) % 5000;
        seed = seed * 1103515245u + 12345u;
        frames = g.o + 1 + (seed >> 6) % 4000000;
        count = gs_grid_count(&g, frames);
        if (!count)
            continue;
        for (k = 0; k <= count; k++)
            st[k] = gs_grid_start(&g, k);
        pick = (seed >> 2) % (count + 2);
        len = (int32_t)((seed >> 12) % 130) - 64;
        r1 = gs_span(&g, count, frames, pick, len, &a, &b);
        r2 = gs_span_table(st, count, frames, pick, len, &c, &d);
        if (r1 != r2 || (r1 == 0 && (a != c || b != d)))
            bad++;
    }
    CHECK(bad == 0);
}

int main(void)
{
    test_entry();
    test_text();
    test_grid();
    test_kept();
    test_origin();
    test_print();
    test_fit();
    test_weights();
    test_detect();
    test_peaks();
    test_euclid();
    test_units();
    printf("%d passed, %d failed\n", runs - fails, fails);
    return fails != 0;
}
