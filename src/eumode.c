/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: a euclidean track's cuts (the arithmetic is euclid.c). SLC
 * on AUTO plays hit-to-next-hit segments on any track whose EUCLIDEAN SEQ
 * (stock's EUC) is on, and SLC n segment n there (machine.c; decided
 * 2026-12-08, replacing the separate EUCLIDEAN SLICE mode, its per-track
 * bit and FUNC + push F). */
#include <stdint.h>
#include "analog-rytm-mk2/seq.h"
#include "temposlice.h"
#include "euclid.h"

/* pattern's track's cuts: 1 and *eu; 0 with EUC off */
int gs_eu_cuts(int pattern, int track, struct gs_eu *eu, int *speed)
{
    struct core_euclid ce;
    struct gs_eu_in in;
    if (pattern < 0 || !core_euclid_on(pattern, track) || !core_euclid(pattern, track, &ce))
        return 0;                       /* EUC's byte first: the trig path on a plain track */
    in.pl1 = ce.pl1;
    in.pl2 = ce.pl2;
    in.ro1 = ce.ro1;
    in.ro2 = ce.ro2;
    in.tro = ce.tro;
    in.op = ce.op;
    in.length = ce.length;
    if (gs_eu_make(&in, eu) != 0)
        return 0;
    if (speed)
        *speed = ce.speed;
    return 1;
}

/* the current pattern's cuts of track with EUC on, and slot's grid at the
 * pattern's speed for track (SLC n on such a track is hit segment n; batch
 * after GS84, decided 2026-12-08): eu->n, 0 EUC off or no saved entry */
int gs_eu_track(int track, int slot, uint32_t rate, struct gs_eu *eu, struct gs_grid *g)
{
    uint32_t e;
    int speed;
    if (!gs_eu_cuts(core_pattern_now(), track, eu, &speed) || !(e = gs_table_find(slot)))
        return 0;
    if (gs_grid_make(g, GS_ENTRY_TEMPO(e), gs_eu_div(speed), rate) != 0)
        return 0;
    g->o = gs_slot_origin(slot);        /* the segments from STRT */
    return eu->n;
}

/* track's sounding hits in the current pattern (a Euclidean PRINT with
 * none refuses: NO TRIG EVENTS / TO PRINT TO, batch after GS90); -1 EUC off */
int gs_eu_hits(int track)
{
    struct core_euclid ce;
    struct gs_eu_in in;
    struct gs_eu eu;
    int k, n = 0;
    if (!core_euclid(core_pattern_now(), track, &ce))
        return -1;
    in.pl1 = ce.pl1;
    in.pl2 = ce.pl2;
    in.ro1 = ce.ro1;
    in.ro2 = ce.ro2;
    in.tro = ce.tro;
    in.op = ce.op;
    in.length = ce.length;
    if (gs_eu_make(&in, &eu) != 0)
        return 0;
    for (k = 0; k < eu.n; k++)
        n += eu.sounds[k] != 0;
    return n;
}
