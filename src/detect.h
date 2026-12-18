/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: DETECT, the tempo of a region by autocorrelating its onset
 * envelope (design doc, "Tempo detection and FIT"), as a job done in steps
 * so the UI keeps drawing. No firmware calls (host tests build it). 32-bit
 * integer only.
 *
 *   1. envelope: four bands (one-pole splits at 150, 600 and 3000 Hz),
 *      each band's mean |x| over windows of rate/200 frames (5 ms),
 *      log2-compressed (batch 17, decided 2026-12-06: one broadband rise
 *      missed the beat of compressed breaks, e.g. 101.6 for a 76 break)
 *   2. onsets: the bands' positive first differences summed, scaled to
 *      0..255
 *   3. autocorrelation of the onsets over lags for 200..60 BPM
 *   4. each lag weighted by Ellis's tempo prior (a Gaussian on a log2 time
 *      axis, centred at 120 BPM, 1.4 octaves wide; tempo_weights.h), then
 *      the strongest lag, refined between lags by a parabola
 *   5. the candidates: the pick and the other strong weighted peaks
 *      (local maxima of at least a quarter of the pick's), each refined the
 *      same way, near-duplicates (within 2%) merged, the pick first and the
 *      rest by weighted strength; UP's order after DETECT is each candidate
 *      followed by its half and double (in 60..200 BPM), any within 2% of
 *      one already in the order left out (batch 16, decided 2026-12-06);
 *      the first in that order that makes the region (the whole sample, to its
 *      end) a whole 1, 2, 4, 8, 16 or 32 bars within 0.01 bar is moved to
 *      the front, and is the result (bar re-rank, decided 2026-12-06)
 *   6. PEAKS: every onset of at least 32/255 that is the strongest within
 *      50 ms, in time order, up to 128 (more: the first and last 64), as
 *      STRT's and END's snap points (decided 2026-12-07, Trim End 9)
 *
 * The region is the whole sample (its first 41 s), not STRT onward
 * (decided 2026-12-07, Trim End 5c).
 *
 * Methods (README.md, "References"): the onset front end follows Scheirer
 * 1998 (one band), the autocorrelation tempo estimate and its tempo
 * prior Ellis 2007.
 */
#ifndef TEMPOSLICE_DETECT_H
#define TEMPOSLICE_DETECT_H

#include <stdint.h>

#define GS_DET_WINDOWS 8192             /* 41 s at 200 windows a second; the rest is left out */
#define GS_DET_RATE 200                 /* windows a second */
#define GS_DET_LAG_MIN 60               /* 200 BPM */
#define GS_DET_LAG_MAX 200              /* 60 BPM */
#define GS_PEAKS 128                    /* snap points: the first and last 64 when there are more */
#define GS_BANDS 4                      /* the envelope's bands: < 150, 150-600, 600-3k, > 3k Hz */
#define GS_FLOOR 64                     /* added to each band's mean |x| before the log */
#define GS_CANDS 6                      /* tempo candidates, the pick first */
#define GS_SEQ (GS_CANDS * 3)           /* UP's order: each with its half and double */
#define GS_BAR_SLACK 100                /* whole bars: within a bar / 100 */

struct gs_detect {
    int32_t state;                      /* 0 idle, 1 envelope, 2 scale, 3 correlate, 4 done, -1 failed */
    uint32_t frames, rate, win;         /* the region, its rate, frames a window */
    uint32_t pos;                       /* the next frame (envelope) or lag (correlate) */
    uint32_t nwin;                      /* windows made */
    int32_t lp[GS_BANDS - 1];           /* the band split's one-pole low-passes, Q3 */
    int32_t coef[GS_BANDS - 1];         /* their coefficients, Q12 */
    uint32_t lprev[GS_BANDS];           /* each band's previous log energy, Q8 */
    uint32_t acf[GS_DET_LAG_MAX + 2];
    uint16_t onset[GS_DET_WINDOWS];
    uint32_t tempo;                     /* the result, 1/120 BPM; 0 none */
    uint32_t peaks[GS_PEAKS];           /* onsets' frames from the region's start, in time order */
    uint32_t npeaks;
    uint32_t cand[GS_CANDS];            /* tempo candidates, 1/120 BPM; cand[0] = tempo */
    uint32_t cscore[GS_CANDS];          /* their weighted strength */
    uint32_t ncand;
    uint32_t seq[GS_SEQ];               /* UP's order, 1/120 BPM; seq[0] = tempo (cand[0],
                                         * unless the bar re-rank moved one up) */
    uint32_t nseq;
};

/* starts a detection of frames frames at rate Hz: 0, or -1 too short (under
 * two seconds' worth of windows for the slowest lag) or a bad rate */
int gs_detect_start(struct gs_detect *d, uint32_t frames, uint32_t rate);

/* does about budget units of work on the region's audio data (frames
 * 16-bit mono, the same region as at the start; pass it each time, since
 * sample RAM can move between steps): 0 more to do, 1 done (tempo, peaks),
 * -1 failed (silence: no onsets) */
int gs_detect_step(struct gs_detect *d, const int16_t *data, uint32_t budget);

/* progress for a bar: done of total (total 0 before a start) */
void gs_detect_progress(const struct gs_detect *d, uint32_t *done, uint32_t *total);

#endif
