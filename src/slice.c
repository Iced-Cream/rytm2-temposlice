/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: the slice grid's arithmetic (slice.h). */
#include "slice.h"

#define MAX_SLICES 64u                  /* (2026-12-08, was 128) */

uint32_t gs_tempo_clamp(int32_t tempo)
{
    if (tempo < (int32_t)GS_TEMPO_BASE)
        return GS_TEMPO_BASE;
    if (tempo > (int32_t)GS_TEMPO_MAX)
        return GS_TEMPO_MAX;
    return (uint32_t)tempo;
}

static const char *const div_names[GS_DIVS] = {
    "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64",
    "1/1T", "1/2T", "1/4T", "1/8T", "1/16T", "1/32T", "1/64T"};

void gs_div_text(char *buf, int div)
{
    const char *s = div >= 0 && div < GS_DIVS ? div_names[div] : "--";
    while ((*buf++ = *s++) != 0)
        ;
}

static char *put_uint(char *p, uint32_t v, int min_digits)
{
    char tmp[10];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v || n < min_digits);
    while (n)
        *p++ = tmp[--n];
    return p;
}

uint32_t gs_tempo_step(uint32_t tempo)
{
    return (tempo + 6) / 12 * 12;
}

void gs_tempo_text(char *buf, uint32_t tempo, int fine)
{
    char *p = buf;
    uint32_t whole = tempo / 120, rest = tempo % 120;
    if (fine) {
        uint32_t c = (rest * 100 + 60) / 120;          /* hundredths, rounded */
        if (c == 100) {
            whole++;
            c = 0;
        }
        p = put_uint(p, whole, 1);
        *p++ = '.';
        p = put_uint(p, c, 2);
    } else {
        uint32_t t = (rest * 10 + 60) / 120;            /* tenths, rounded */
        if (t == 10) {
            whole++;
            t = 0;
        }
        p = put_uint(p, whole, 1);
        *p++ = '.';
        p = put_uint(p, t, 1);
    }
    *p = 0;
}

/* frames a slice = rate x 60 x 4 / (BPM x den) [x 2/3 for triplets], with
 * BPM = tempo / 120: rate x 28800 / (tempo x den), or rate x 19200 / ...
 * rate x 28800 fits 32 bits up to 149 kHz. */
int gs_grid_make(struct gs_grid *g, uint32_t tempo, int div, uint32_t rate)
{
    uint32_t num, d;
    if (div < 0 || div >= GS_DIVS || tempo < GS_TEMPO_BASE || tempo > GS_TEMPO_MAX ||
        rate == 0 || rate > 149000u)
        return -1;
    num = rate * (div < 7 ? 28800u : 19200u);
    d = tempo << (div % 7);
    g->q = num / d;
    g->r = num % d;
    g->d = d;
    g->o = 0;
    return g->q ? 0 : -1;
}

uint32_t gs_grid_start(const struct gs_grid *g, uint32_t k)
{
    if (k > MAX_SLICES)
        k = MAX_SLICES;
    return g->o + k * g->q + k * g->r / g->d;  /* k x r < 65 x 2.3 M: no overflow */
}

uint32_t gs_grid_count(const struct gs_grid *g, uint32_t frames)
{
    uint32_t lim = frames + g->q / GS_SLICE_SLACK;
    uint32_t n = (frames > g->o ? frames - g->o : 0) / (g->q + (g->r ? 1 : 0));
    if (n > MAX_SLICES)
        n = MAX_SLICES;
    while (n < MAX_SLICES && gs_grid_start(g, n + 1) <= lim)
        n++;
    while (n && gs_grid_start(g, n) > lim)
        n--;
    return n;
}

uint32_t gs_grid_end(const struct gs_grid *g, uint32_t k, uint32_t frames)
{
    uint32_t e = gs_grid_start(g, k);
    return e < frames ? e : frames;
}

int32_t gs_slice_pick(int32_t slice, uint32_t count)
{
    if (!count || slice < 0 || (uint32_t)slice >= count)
        return -1;
    return slice;
}

static uint32_t bound(const struct gs_grid *g, uint32_t count, uint32_t frames, int32_t k)
{
    if (k <= 0)
        return g ? g->o : 0;
    if ((uint32_t)k > count)
        return frames;
    return g ? gs_grid_end(g, (uint32_t)k, frames) : frames;
}

int gs_span(const struct gs_grid *g, uint32_t count, uint32_t frames, uint32_t pick,
            int32_t len, uint32_t *start, uint32_t *end)
{
    int32_t p = (int32_t)pick;
    if (!g)
        count = 1;
    if (!len || !count || pick >= count)
        return -1;
    if (len > 0) {
        *start = bound(g, count, frames, p);
        *end = bound(g, count, frames, p + len);
    } else {
        *start = bound(g, count, frames, p + 1);
        *end = bound(g, count, frames, p + 1 + len);
    }
    return 0;
}

/* tempo(n bars) = n x 4 x 60 x 120 x rate / frames = n x 28800 x rate / frames,
 * as n x (q + r / frames) with q, r from 28800 x rate / frames */
uint32_t gs_fit(uint32_t frames, uint32_t rate, uint32_t *bars)
{
    return gs_fit_near(frames, rate, GS_TEMPO_DEFAULT, bars);
}

uint32_t gs_fit_near(uint32_t frames, uint32_t rate, uint32_t target, uint32_t *bars)
{
    uint32_t num, q, r, n, best = 0, best_n = 0, best_dist = 0xffffffffu;
    if (!frames || !rate || rate > 149000u)
        return 0;
    num = 28800u * rate;
    q = num / frames;
    r = num % frames;
    for (n = 1; n <= 64; n++) {
        uint32_t t, dist;
        if (frames > 0xffffffffu / n)
            break;
        t = n * q + n * r / frames;
        if (t > GS_FIT_MAX)
            break;
        if (t < GS_FIT_MIN)
            continue;
        dist = t > target ? t - target : target - t;
        if (dist < best_dist) {
            best_dist = dist;
            best = t;
            best_n = n;
        }
    }
    if (best && bars)
        *bars = best_n;
    return best;
}

uint32_t gs_fit_bars(uint32_t frames, uint32_t rate, uint32_t bars)
{
    uint32_t num, t;
    if (!frames || !rate || rate > 149000u || !bars || bars > 64 || frames > 0xffffffffu / bars)
        return 0;
    num = 28800u * rate;
    t = bars * (num / frames) + bars * (num % frames) / frames;
    return t >= GS_FIT_MIN && t <= GS_FIT_MAX ? t : 0;
}

/* a division and a step at each scale, in 1/96 of a quarter note (both
 * whole: 1/64T is 4, a 2x step 12) */
static const uint16_t div_units[GS_DIVS] = {384, 192, 96, 48, 24, 12, 6, 256, 128, 64, 32, 16, 8, 4};
static const uint16_t step_units[GS_SCALES] = {12, 16, 24, 32, 48, 96, 192};

int gs_div_units(int div)
{
    return div >= 0 && div < GS_DIVS ? div_units[div] : 0;
}

int gs_step_units(int scale)
{
    return scale >= 0 && scale < GS_SCALES ? step_units[scale] : 0;
}

/* the divisions the editor offers (2026-12-08): 1/64, 1/32T and 1/64T go,
 * finer than a 2x step, so they could never PRINT */
int gs_div_kept(int div)
{
    return div >= 0 && div < GS_DIVS && div != 6 && div != 12 && div != 13;
}

int gs_div_near(int div)
{
    if (gs_div_kept(div))
        return div;
    return div == 6 ? 5 : div == 12 || div == 13 ? 11 : GS_DIV_DEFAULT;
}

int gs_div_turn(int div, int steps)
{
    static const uint8_t order[] = {0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11};
    int n = (int)sizeof order, i;
    div = gs_div_near(div);
    for (i = 0; i < n && order[i] != div; i++)
        ;
    i += steps;
    return order[i < 0 ? 0 : i >= n ? n - 1 : i];
}

uint32_t gs_unit_frame(uint32_t tempo, uint32_t rate, uint32_t units)
{
    uint32_t num, q, r;
    if (!tempo || !rate || rate > 149000u)
        return 0;
    num = rate * 75u;                   /* frames of 1/96 quarter at 1/120 BPM: x 1 / tempo */
    q = num / tempo;
    r = num % tempo;
    return units * q + units * r / tempo;  /* units x r < 40000 x 36000 */
}

int gs_div_pulses(int div, int scale, int len)
{
    uint32_t p;
    if (div < 0 || div >= GS_DIVS || scale < 0 || scale >= GS_SCALES || len < 1)
        return 1;
    p = (uint32_t)len * step_units[scale] / div_units[div];
    return p < 1 ? 1 : p > (uint32_t)len ? len : (int)p;
}

int gs_div_steps(int div, int scale, int32_t len)
{
    uint32_t a;
    if (div < 0 || div >= GS_DIVS || scale < 0 || scale >= GS_SCALES || len < 1 || len > 128)
        return -1;
    a = (uint32_t)len * div_units[div];
    return a % step_units[scale] ? -1 : (int)(a / step_units[scale]);
}

int gs_print_steps(int div, int scale, uint32_t m, int len, uint8_t *step, int8_t *micro)
{
    uint32_t d, u, k;
    int n = 0;
    if (div < 0 || div >= GS_DIVS || scale < 0 || scale >= GS_SCALES || len < 1 || len > 64)
        return -1;
    d = div_units[div];
    u = step_units[scale];
    if (d < u)
        return -1;
    for (k = 0; k < m && k < 128; k++) {
        uint32_t at = k * d;                    /* units from step 1 */
        uint32_t s = (2 * at + u) / (2 * u);    /* the nearest step, a half up */
        int32_t r = (int32_t)at - (int32_t)(s * u);   /* -u/2 < r <= u/2 */
        int32_t mt = r >= 0 ? (r * 24 + (int32_t)u / 2) / (int32_t)u : -((-r * 24 + (int32_t)u / 2) / (int32_t)u);
        if (s >= (uint32_t)len)
            break;
        step[n] = (uint8_t)s;
        micro[n] = (int8_t)(mt > 23 ? 23 : mt < -23 ? -23 : mt);
        n++;
    }
    return n;
}
