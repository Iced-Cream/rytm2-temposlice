/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: stock's FREEZE TRACK (FUNC + EUC off) on a TEMPO SLC track
 * keeps the euclidean sound as near as it can (batch after GS92, decided
 * 2026-12-08; project files ar2-slicer/euclid-freeze-options.md).
 *
 * The bake copies each sounding hit's data step k onto its own step s.
 * In euclidean mode SLC and LEN meant segments (cut to cut); after the
 * bake they mean DIV slices. Just before the bake (ev_euclid_bake, after 0)
 * each hit step's segment is worked out from step k's SLC and LEN (lock or
 * sound): AUTO the segment at s, SLC n segment n. Just after it (after 1)
 * each hit step gets, in one write (core_track_edit):
 *   - SLC: a segment takes the DIV slice at or just before its start
 *     (AUTO is only for EUCLIDEAN MODE tracks, decided 2026-12-18); one
 *     past slice 64 stays as baked;
 *   - LEN: from that start to the segment's end in DIVs, rounded up (the
 *     next trig cuts it), at most 63;
 *   - as locks only where the value differs from the sound's (else none).
 * LEN 0 and negative LEN stay as the bake left them. With too little lock
 * room the freeze stays stock's, without a word. */
#include <stdint.h>
#include "analog-rytm-mk2/lock.h"
#include "analog-rytm-mk2/track.h"
#include "analog-rytm-mk2/seq.h"
#include "analog-rytm-mk2/smpl.h"
#include "temposlice.h"
#include "slice.h"
#include "euclid.h"

#define APP ((unsigned (*)(void))0x4017fa0a)
#define CURRENT_PATTERN ((unsigned (*)(unsigned))0x400af0ac)
#define TRACK_REC ((unsigned (*)(unsigned, int))0x400ab29e)
#define LOCK_CODE ((int (*)(int))0x40006ea8)
#define STA_ID 0x2b                     /* SLC */
#define END_ID 0x2c                     /* LEN */
#define SLC_INDEX 21
#define LEN_INDEX 22
#define LEN_ZERO 64
#define TRACK_LOCKS 0x162a
#define STEP_LOCKS 0x58
#define CODES 42
#define NONE 0xff                       /* fz.slc / fz.len: leave the step as baked */

static struct {
    int8_t track;                       /* the track being frozen, -1 none */
    uint8_t slc[64], len[64];           /* the stored bytes for each step, NONE leave */
    uint8_t sound_slc, sound_len;
} fz = {-1, {0}, {0}, 0, 0};

static unsigned live_locks(int track)
{
    unsigned rec = TRACK_REC(CURRENT_PATTERN(APP()), track), obj;
    if (!rec || !(obj = *(unsigned *)(rec + 0x2c)))
        return 0;
    return (*(unsigned (**)(unsigned))(*(unsigned *)obj + 0x28))(obj);
}

/* step's stored byte for code: its lock's, else the sound's */
static int step_value(unsigned L, int track, int step, int code, int sound)
{
    const volatile unsigned char *w = (const volatile unsigned char *)(L + TRACK_LOCKS * (unsigned)track +
                                                                       STEP_LOCKS * (unsigned)step + 2 * (unsigned)code);
    return w[0] & 0x80 ? sound : w[0] & 0x7f;
}

static void before(int t)
{
    struct core_euclid ce;
    struct gs_eu eu;
    struct gs_eu_in in;
    const unsigned char *snd = smpl_track_sound(t);
    uint32_t e;
    unsigned L;
    int s, k, slc, len, pick, p, b, su, du, idx, lim, cs = LOCK_CODE(STA_ID), ce_ = LOCK_CODE(END_ID);
    int need_s = 0, need_e = 0;
    uint32_t start, end;
    fz.track = -1;
    if (t < 0 || t >= GS_TRACKS || !snd || smpl_track_machine(t) != &gs_machine)
        return;
    if (cs < 0 || cs >= CODES || ce_ < 0 || ce_ >= CODES || !(L = live_locks(t)))
        return;
    e = gs_table_find((GS_SOUND_WORD(snd, GS_SMP_INDEX) >> 8) & 0x7f);
    if (!e || !core_euclid(core_pattern_now(), t, &ce) || !ce.on)
        return;
    in.pl1 = ce.pl1; in.pl2 = ce.pl2; in.ro1 = ce.ro1; in.ro2 = ce.ro2;
    in.tro = ce.tro; in.op = ce.op; in.length = ce.length;
    if (gs_eu_make(&in, &eu) != 0 || !eu.n)
        return;
    su = gs_step_units(ce.speed);
    du = gs_div_units(GS_ENTRY_DIV(e));
    if (su <= 0 || du <= 0)
        return;
    fz.sound_slc = (uint8_t)((GS_SOUND_WORD(snd, SLC_INDEX) >> 8) & 0x7f);
    fz.sound_len = (uint8_t)((GS_SOUND_WORD(snd, LEN_INDEX) >> 8) & 0x7f);
    lim = eu.length < 64 ? eu.length : 64;
    for (s = 0; s < 64; s++) {
        fz.slc[s] = fz.len[s] = NONE;
        if (s >= lim || (k = core_euclid_data_step(t, s)) < 0)
            continue;
        slc = step_value(L, t, k, cs, fz.sound_slc);
        len = step_value(L, t, k, ce_, fz.sound_len) - LEN_ZERO;
        if (len <= 0)
            continue;                   /* silent or backwards: as baked */
        pick = slc ? slc - 1 : gs_eu_cut_at(&eu, s);
        if (pick < 0 || pick >= eu.n)
            continue;                   /* past the cuts: silent either way */
        p = eu.step[pick];
        b = pick + len < eu.n ? eu.step[pick + len] : eu.length;
        idx = p * su / du;              /* the DIV slice at or before the start */
        if (idx >= 64)
            continue;                   /* past slice 64: as baked */
        fz.slc[s] = (uint8_t)(idx + 1);
        start = (uint32_t)(idx * du);
        end = (uint32_t)(b * su);
        len = end > start ? (int)((end - start + (uint32_t)du - 1) / (uint32_t)du) : 1;
        if (len > 63)
            len = 63;
        fz.len[s] = (uint8_t)(LEN_ZERO + len);
        need_s |= fz.slc[s] != fz.sound_slc;
        need_e |= fz.len[s] != fz.sound_len;
    }
    /* the lock room: a (code, track) pair takes one row (two with its fine
     * byte); with both pairs to add, each needs room for the other's */
    if ((need_s && core_lock_room(t, STA_ID, 0) < (need_e ? 2 : 0)) ||
        (need_e && core_lock_room(t, END_ID, 0) < (need_s ? 2 : 0)))
        return;                         /* stock's freeze, without a word */
    fz.track = (int8_t)t;
}

static void put(struct core_track_edit *ed, int s, int id, int code, uint8_t v, uint8_t sound)
{
    unsigned char *w = ed->locks + STEP_LOCKS * s + 2 * code;
    if (v == sound)
        w[0] = w[1] = 0xff;             /* the sound's value: no lock */
    else
        core_track_edit_lock(ed, s, id, (int)v << 8);
}

static void after(int t)
{
    struct core_track_edit ed;
    int s, cs = LOCK_CODE(STA_ID), ce_ = LOCK_CODE(END_ID);
    if (fz.track != t)
        return;
    fz.track = -1;
    if (core_track_edit(t, &ed) != 0)
        return;
    for (s = 0; s < 64; s++)
        if (fz.slc[s] != NONE) {
            put(&ed, s, STA_ID, cs, fz.slc[s], fz.sound_slc);
            put(&ed, s, END_ID, ce_, fz.len[s], fz.sound_len);
        }
    core_track_edit_done(&ed, 1);
}

/* ev_euclid_bake */
void gs_euclid_bake(int track, int after_bake)
{
    if (after_bake)
        after(track);
    else
        before(track);
}
