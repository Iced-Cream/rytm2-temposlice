/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: DETECT (detect.h). */
#include "detect.h"
#include "tempo_weights.h"

int gs_detect_start(struct gs_detect *d, uint32_t frames, uint32_t rate)
{
    uint32_t i;
    d->state = -1;
    d->tempo = 0;
    d->npeaks = 0;
    d->ncand = 0;
    d->nseq = 0;
    if (rate < 8000 || rate > 149000u)
        return -1;
    d->rate = rate;
    d->win = rate / GS_DET_RATE;
    d->frames = frames;
    if (frames / d->win < 2 * GS_DET_LAG_MAX)
        return -1;
    d->pos = 0;
    d->nwin = 0;
    {
        static const uint32_t edge[GS_BANDS - 1] = {150, 600, 3000};
        for (i = 0; i < GS_BANDS - 1; i++) {
            uint32_t num = 6283u * edge[i], den = 1000u * rate + num;
            d->coef[i] = (int32_t)(num / (den >> 12));
            d->lp[i] = 0;
        }
        for (i = 0; i < GS_BANDS; i++)
            d->lprev[i] = 0;
    }
    for (i = 0; i < GS_DET_LAG_MAX + 2; i++)
        d->acf[i] = 0;
    d->state = 1;
    return 0;
}

static uint32_t windows_for(const struct gs_detect *d)
{
    uint32_t n = d->frames / d->win;
    return n > GS_DET_WINDOWS ? GS_DET_WINDOWS : n;
}

/* log2(v) in Q8, v >= 1 */
static uint32_t log2q8(uint32_t v)
{
    uint32_t e = 31 - (uint32_t)__builtin_clz(v);
    uint32_t m = e >= 8 ? (v >> (e - 8)) & 0xff : (v << (8 - e)) & 0xff;
    return e << 8 | m;
}

/* 1: envelope and onsets, budget frames a step: four bands (one-pole
 * splits at 150, 600 and 3000 Hz), each window's mean |x| per band,
 * log-compressed; the onset is the sum of the bands' rises */
static void envelope(struct gs_detect *d, const int16_t *data, uint32_t budget)
{
    uint32_t total = windows_for(d);
    while (budget >= d->win && d->nwin < total) {
        const int16_t *p = data + d->nwin * d->win;
        uint32_t i, k, sum[GS_BANDS] = {0, 0, 0, 0}, on = 0;
        int32_t l0 = d->lp[0], l1 = d->lp[1], l2 = d->lp[2];
        const int32_t c0 = d->coef[0], c1 = d->coef[1], c2 = d->coef[2];
        for (i = 0; i < d->win; i++) {
            int32_t x = (int32_t)p[i] << 3, b;
            l0 += ((x - l0) * c0) >> 12;
            l1 += ((x - l1) * c1) >> 12;
            l2 += ((x - l2) * c2) >> 12;
            b = l0; sum[0] += (uint32_t)(b < 0 ? -b : b) >> 3;
            b = l1 - l0; sum[1] += (uint32_t)(b < 0 ? -b : b) >> 3;
            b = l2 - l1; sum[2] += (uint32_t)(b < 0 ? -b : b) >> 3;
            b = x - l2; sum[3] += (uint32_t)(b < 0 ? -b : b) >> 3;
        }
        d->lp[0] = l0; d->lp[1] = l1; d->lp[2] = l2;
        for (k = 0; k < GS_BANDS; k++) {
            uint32_t l = log2q8(sum[k] / d->win + GS_FLOOR);
            if (l > d->lprev[k])
                on += l - d->lprev[k];
            d->lprev[k] = l;
        }
        d->onset[d->nwin] = (uint16_t)(on > 0xffff ? 0xffff : on);
        d->nwin++;
        budget -= d->win;
    }
    if (d->nwin >= total)
        d->state = 2;
}

/* 2: scale the onsets to 0..255, and pick the peaks */
static int scale(struct gs_detect *d)
{
    uint32_t i, j, max = 0;
    d->onset[0] = 0;                    /* the first window's rise is the region's start, not an onset */
    for (i = 0; i < d->nwin; i++)
        if (d->onset[i] > max)
            max = d->onset[i];
    if (!max)
        return -1;
    for (i = 0; i < d->nwin; i++)
        d->onset[i] = (uint16_t)(d->onset[i] * 255u / max);
    /* the peaks (decided 2026-12-07, Trim End 9): every onset of at least
     * 32 that is the strongest within 10 windows (50 ms), in time order, up
     * to GS_PEAKS; with more, the first and the last GS_PEAKS / 2. Past the
     * first half the slots are a ring of the latest, put in order at the end. */
    {
        uint32_t seen = 0, half = GS_PEAKS / 2;
        for (i = 1; i < d->nwin; i++) {
            uint32_t v = d->onset[i], k, ok = v >= 32;
            for (k = i > 10 ? i - 10 : 0; ok && k <= i + 10 && k < d->nwin; k++)
                if (k != i && (d->onset[k] > v || (d->onset[k] == v && k < i)))
                    ok = 0;
            if (!ok)
                continue;
            if (seen < GS_PEAKS)
                d->peaks[seen] = i * d->win;
            else
                d->peaks[half + (seen - half) % half] = i * d->win;
            seen++;
        }
        if (seen > GS_PEAKS) {          /* the ring's oldest is at half + (seen - half) % half */
            uint32_t tmp[GS_PEAKS / 2], r = (seen - half) % half;
            for (j = 0; j < half; j++)
                tmp[j] = d->peaks[half + (r + j) % half];
            for (j = 0; j < half; j++)
                d->peaks[half + j] = tmp[j];
        }
        d->npeaks = seen < GS_PEAKS ? seen : GS_PEAKS;
    }
    d->pos = GS_DET_LAG_MIN - 1;        /* one lag either side, for the parabola */
    return 0;
}

/* 3: the autocorrelation, budget multiply-adds a step (at least one lag) */
static void correlate(struct gs_detect *d, uint32_t budget)
{
    while (d->pos <= GS_DET_LAG_MAX + 1) {
        uint32_t lag = d->pos, i, sum = 0, n = d->nwin - lag;
        for (i = 0; i < n; i++)
            sum += (uint32_t)d->onset[i] * d->onset[i + lag];      /* < 8192 x 65025 < 2^30 */
        d->acf[lag] = sum;
        d->pos++;
        if (budget <= n)
            return;
        budget -= n;
    }
    d->state = 4;
}

/* acf x W(lag) / 65536, W in Q15 (Ellis 2007's tempo prior, tempo_weights.h);
 * split so no product passes 32 bits */
static uint32_t weigh(uint32_t acf, uint32_t lag)
{
    uint32_t w = gs_tempo_weight[lag - GS_TW_LAG0];
    return (acf >> 16) * w + (((acf & 0xffffu) * w) >> 16);
}

/* the tempo at a lag, refined by a parabola through it and its weighted
 * neighbours: offset = (a - c) / (2 (a - 2b + c)), in 1/256 lag */
static uint32_t refine(const struct gs_detect *d, uint32_t lag)
{
    int32_t a, b, c, den, off = 0, lag256;
    uint32_t t;
    /* scaled down so the sums below stay in 31 bits */
    a = (int32_t)(d->acf[lag - 1] >> 2);
    b = (int32_t)(d->acf[lag] >> 2);
    c = (int32_t)(d->acf[lag + 1] >> 2);
    den = a - 2 * b + c;
    if (den < 0) {
        int32_t numr = a - c;
        /* numr x 128 / den: scale both down until numr x 128 fits */
        while (numr > 0x00ffffff || numr < -0x00ffffff) {
            numr /= 2;
            den /= 2;
        }
        if (den)
            off = numr * 128 / den;
        if (off > 128)
            off = 128;
        if (off < -128)
            off = -128;
    }
    lag256 = (int32_t)lag * 256 + off;
    /* BPM = 60 x 200 / lag, in 1/120 BPM: 1,440,000 x 256 / lag256 */
    t = 368640000u / (uint32_t)lag256;
    return t < 7200u ? 7200u : t > 24000u ? 24000u : t;
}

/* adds a candidate unless it is outside 60..200 BPM or within 2% of one
 * already there; when full, it replaces the weakest of those after the
 * first keep (the pick) if stronger */
static void add_cand(struct gs_detect *d, uint32_t t, uint32_t score, uint32_t keep)
{
    uint32_t i, weak = 0;
    if (t < 7200u || t > 24000u)
        return;
    for (i = 0; i < d->ncand; i++) {
        uint32_t e = d->cand[i], diff = t > e ? t - e : e - t;
        if (diff * 50 <= e)
            return;
    }
    if (d->ncand < GS_CANDS) {
        d->cand[d->ncand] = t;
        d->cscore[d->ncand++] = score;
        return;
    }
    for (i = keep; i < d->ncand; i++)
        if (!weak || d->cscore[i] < d->cscore[weak])
            weak = i;
    if (weak && score > d->cscore[weak]) {
        d->cand[weak] = t;
        d->cscore[weak] = score;
    }
}

/* appends a tempo to UP's order unless outside 60..200 BPM or within 2%
 * of one already there */
static void seq_add(struct gs_detect *d, uint32_t t)
{
    uint32_t i;
    if (t < 7200u || t > 24000u || d->nseq >= GS_SEQ)
        return;
    for (i = 0; i < d->nseq; i++) {
        uint32_t e = d->seq[i], diff = t > e ? t - e : e - t;
        if (diff * 50 <= e)
            return;
    }
    d->seq[d->nseq++] = t;
}

/* 1 when the region (frames: the whole sample) at tempo t is
 * within GS_BAR_SLACK of a bar of a whole 1, 2, 4, 8, 16 or 32 bars of 4/4:
 * a bar is rate x 28800 / t frames (t in 1/120 BPM; rate x 28800 < 2^32
 * for rates to 149 kHz) */
static int whole_bars(const struct gs_detect *d, uint32_t t)
{
    uint32_t num = d->rate * 28800u, q = num / t, r = num % t, n;
    for (n = 1; n <= 32; n *= 2) {
        uint32_t e = n * q + n * r / t;
        uint32_t diff = d->frames > e ? d->frames - e : e - d->frames;
        if (diff <= q / GS_BAR_SLACK)
            return 1;
    }
    return 0;
}

/* 4: weight every lag by the tempo prior, then the strongest lag in
 * 60..200, refined; then the candidates and UP's order (detect.h, step 5) */
static void pick(struct gs_detect *d)
{
    uint32_t lag, best = GS_DET_LAG_MIN, i, j;
    for (lag = GS_DET_LAG_MIN - 1; lag <= GS_DET_LAG_MAX + 1; lag++)
        d->acf[lag] = weigh(d->acf[lag], lag);
    for (lag = GS_DET_LAG_MIN; lag <= GS_DET_LAG_MAX; lag++)
        if (d->acf[lag] > d->acf[best])
            best = lag;
    if (!d->acf[best]) {
        d->state = -1;
        return;
    }
    d->tempo = refine(d, best);
    d->ncand = 0;
    add_cand(d, d->tempo, d->acf[best], 0);
    for (lag = GS_DET_LAG_MIN; lag <= GS_DET_LAG_MAX; lag++)
        if (lag != best && d->acf[lag] >= d->acf[best] / 4 &&
            d->acf[lag] >= d->acf[lag - 1] && d->acf[lag] > d->acf[lag + 1])
            add_cand(d, refine(d, lag), d->acf[lag], 1);
    /* the pick first, the rest by strength */
    for (i = 2; i < d->ncand; i++)
        for (j = i; j > 1 && d->cscore[j] > d->cscore[j - 1]; j--) {
            uint32_t t = d->cand[j], c = d->cscore[j];
            d->cand[j] = d->cand[j - 1];
            d->cscore[j] = d->cscore[j - 1];
            d->cand[j - 1] = t;
            d->cscore[j - 1] = c;
        }
    /* UP's order: each candidate, then its half and its double, those in
     * 60..200 BPM and not within 2% of one already in it (batch 16) */
    d->nseq = 0;
    for (i = 0; i < d->ncand; i++) {
        seq_add(d, d->cand[i]);
        seq_add(d, d->cand[i] / 2);
        seq_add(d, d->cand[i] * 2);
    }
    /* the first in that order that makes the region whole bars goes first
     * (batch 18 bar re-rank, decided 2026-12-06); none: as it is */
    for (i = 0; i < d->nseq && !whole_bars(d, d->seq[i]); i++)
        ;
    if (i < d->nseq && i > 0) {
        uint32_t t = d->seq[i];
        for (j = i; j > 0; j--)
            d->seq[j] = d->seq[j - 1];
        d->seq[0] = t;
    }
    d->tempo = d->seq[0];
}

int gs_detect_step(struct gs_detect *d, const int16_t *data, uint32_t budget)
{
    switch (d->state) {
    case 1:
        if (!data)
            return d->state = -1;
        envelope(d, data, budget / 2);  /* the bands cost about twice the old envelope */
        return 0;
    case 2:
        if (scale(d) < 0)
            return d->state = -1;
        d->state = 3;
        return 0;
    case 3:
        correlate(d, budget);
        if (d->state != 4)
            return 0;
        pick(d);
        return d->state == 4 ? 1 : -1;
    case 4:
        return 1;
    default:
        return -1;
    }
}

void gs_detect_progress(const struct gs_detect *d, uint32_t *done, uint32_t *total)
{
    uint32_t w = d->state >= 1 ? windows_for(d) : 0, lags = GS_DET_LAG_MAX - GS_DET_LAG_MIN + 3;
    *total = w + lags;
    switch (d->state) {
    case 1: *done = d->nwin; break;
    case 2: *done = w; break;
    case 3: *done = w + (d->pos - (GS_DET_LAG_MIN - 1)); break;
    case 4: *done = *total; break;
    default: *done = 0; *total = d->state == -1 ? 1 : 0; break;
    }
}
