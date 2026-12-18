/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: EUCLID MODE's arithmetic (euclid.h). The generator follows
 * stock's 0x400c1a04 (ARMKII\work\ar2-slicer\euclid-trace.md, section 2):
 * rotations clamped to +-(length - 1), gen k's offset -(TRO + ROk) taken
 * up into 0.. as 32 x length - (TRO + ROk), pulses clamped to 0..length,
 * then an accumulator spread. OP's four functors (0x400bf7ae..0x400bf7d6,
 * traced 2026-12-07): OR, XOR, AND, gen 1 and not gen 2. */
#include "euclid.h"

static int clamp_rot(int r, int length)
{
    int m = length - 1;
    return r > m ? m : r < -m ? -m : r;
}

void gs_eu_row(int pulses, int off, int length, uint8_t *hit)
{
    int p = pulses < 0 ? 0 : pulses > length ? length : pulses, acc, i;
    acc = (p * off) % length;
    for (i = 0; i < length; i++) {
        hit[i] = acc < p;
        acc += p;
        if (acc >= length)
            acc -= length;
    }
}

static int combine(int op, int a, int b)
{
    switch (op) {
    case 0: return a || b;
    case 1: return a != b;
    case 2: return a && b;
    case 3: return a && !b;
    default: return 0;
    }
}

int gs_eu_make(const struct gs_eu_in *in, struct gs_eu *eu)
{
    uint8_t g1[GS_EU_MAX], g2[GS_EU_MAX];
    int L = in->length, tro, r1, r2, o1, o2, i;
    eu->n = 0;
    eu->length = 0;
    if (L < 1 || L > GS_EU_MAX)
        return -1;
    tro = clamp_rot(in->tro, L);
    r1 = clamp_rot(in->ro1, L);
    r2 = clamp_rot(in->ro2, L);
    o1 = -(tro + r1);
    if (o1 < 0)
        o1 = L * 32 - (tro + r1);
    o2 = -(tro + r2);
    if (o2 < 0)
        o2 = L * 32 - (tro + r2);
    gs_eu_row(in->pl1, o1, L, g1);
    gs_eu_row(in->pl2, o2, L, g2);
    eu->length = L;
    for (i = 0; i < L; i++)
        if (g1[i] || g2[i]) {
            eu->step[eu->n] = (uint8_t)i;
            eu->sounds[eu->n] = (uint8_t)combine(in->op, g1[i], g2[i]);
            eu->n++;
        }
    return 0;
}

int gs_eu_cut_at(const struct gs_eu *eu, int step)
{
    int k = eu->n - 1;
    while (k >= 0 && eu->step[k] > step)
        k--;
    return k;
}

int gs_eu_div(int speed)
{
    /* 2x 1/32, 3/2x 1/16T, 1x 1/16, 3/4x 1/8T, 1/2x 1/8, 1/4x 1/4, 1/8x 1/2 */
    static const uint8_t div[7] = {5, 11, 4, 10, 3, 2, 1};
    return speed >= 0 && speed < 7 ? div[speed] : 4;
}

uint32_t gs_eu_bound(const struct gs_eu *eu, const struct gs_grid *g, uint32_t frames, int k)
{
    uint32_t s, f;
    if (!eu->n)
        return 0;
    s = k <= 0 ? eu->step[0] : k >= eu->n ? (uint32_t)eu->length : eu->step[k];
    f = gs_grid_start(g, s);
    return f < frames ? f : frames;
}

int32_t gs_eu_delay_frames(const struct gs_grid *g, int32_t d)
{
    /* q + r/d frames a step; q >> 4 keeps q x d in 32 bits (a step under
     * 2^20 frames, |d| under 2^17) */
    int32_t q = (int32_t)(g->q >> 4);
    return q * d / 4096;
}

int gs_eu_span(const struct gs_eu *eu, const struct gs_grid *g, uint32_t frames, int pick,
               int32_t len, int32_t delay, int32_t end_delay, uint32_t *start, uint32_t *end)
{
    int32_t a, b;
    if (!len || pick < 0 || pick >= eu->n)
        return -1;
    if (len > 0) {
        a = (int32_t)gs_eu_bound(eu, g, frames, pick) + gs_eu_delay_frames(g, delay);
        b = (int32_t)gs_eu_bound(eu, g, frames, pick + len) + gs_eu_delay_frames(g, end_delay);
        if (a < 0)
            a = 0;
        if (b > (int32_t)frames)
            b = (int32_t)frames;
        if ((uint32_t)a >= frames || b <= a)
            return -1;
    } else {
        a = (int32_t)gs_eu_bound(eu, g, frames, pick + 1);
        b = (int32_t)gs_eu_bound(eu, g, frames, pick + 1 + len);
        if ((uint32_t)b >= frames || a <= b)
            return -1;
    }
    *start = (uint32_t)a;
    *end = (uint32_t)b;
    return 0;
}
