/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: EUCLID MODE's arithmetic (design doc, "Euclidean mode"). No
 * firmware calls, so the host tests build it too. 32-bit integer only.
 *
 * The cuts are the union of stock's two euclidean generators' pulses,
 * whatever OP is; OP picks which segments sound. Segment n runs from cut n
 * to cut n + 1, the last to the track's end. Steps turn into frames with
 * the slot's saved TEMPO at the track's speed, step 1 at the sample's start.
 */
#ifndef TEMPOSLICE_EUCLID_H
#define TEMPOSLICE_EUCLID_H

#include <stdint.h>
#include "slice.h"

#define GS_EU_MAX 64                    /* cuts: one a step, the track at most 64 steps */

/* the generators' inputs, as stock keeps them (core_euclid): pulses as
 * stored, rotations as shown (-63..+63), op 0..3 OR, XOR, AND, SUB */
struct gs_eu_in {
    int pl1, pl2, ro1, ro2, tro, op, length;
};

struct gs_eu {
    int n;                              /* cuts, 0..64 */
    int length;                         /* the steps the generators ran over */
    uint8_t step[GS_EU_MAX];            /* cut k's step, rising */
    uint8_t sounds[GS_EU_MAX];          /* 1: a combined hit, its segment plays */
};

/* stock's generator 0x400c1a04 for one row: hit[i] for i < length (as
 * the rows at 0x4196dbb8 / 0x4196db78), rotation off already combined */
void gs_eu_row(int pulses, int off, int length, uint8_t *hit);

/* both rows, the cuts and which segments sound; 0, or -1 for a length out
 * of 1..64 (n = 0) */
int gs_eu_make(const struct gs_eu_in *in, struct gs_eu *eu);

/* the cut whose segment a hit on step plays (AUTO): the one at step, or
 * the last before it; -1 none */
int gs_eu_cut_at(const struct gs_eu *eu, int step);

/* the division code (slice.h) of one step at stock's speed 0..6 (2x .. 1/8x) */
int gs_eu_div(int speed);

/* boundary k's frame: k <= 0 cut 0's step, k >= n the track's end, else
 * cut k's step; frames from g (one step a slice), clamped to frames */
uint32_t gs_eu_bound(const struct gs_eu *eu, const struct gs_grid *g, uint32_t frames, int k);

/* the span segment pick (0-based) and LEN len (in segments, as gs_span
 * counts slices) play: 0 and *start, *end; -1 for LEN 0, pick out of
 * range, or a start at or past the sample's end (silent). delay moves the
 * start (forward spans) by the trig's swing and micro timing, end_delay
 * the end, in 1/65536 of a step */
int gs_eu_span(const struct gs_eu *eu, const struct gs_grid *g, uint32_t frames, int pick,
               int32_t len, int32_t delay, int32_t end_delay, uint32_t *start, uint32_t *end);

/* frames for d/65536 of a step of g (d signed) */
int32_t gs_eu_delay_frames(const struct gs_grid *g, int32_t d);

#endif
