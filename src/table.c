/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: the slice table (design doc, "Storage"; decided 2026-12-08).
 * One entry per project sample slot, by slot. The TEMPO is the slot's tempo
 * in smpl-machines' table (smpl_tempo, sample scope, 0.8; requested in
 * mod.json's storage_requests), read with smpl_slot_tempo and written with
 * smpl_slot_tempo_set, so other mods share it (sample tempo store design,
 * decided 2026-12-21). The rest is TempoSlice's own, in the project's
 * extension record (core-ar2 0.28): array fields of 127 elements, element
 * slot - 1:
 *   gs_div      4 bits  0..6 straight 1/1..1/64, 7..13 triplet
 *   gs_strt    25 bits  STRT, the first frame slice 1 plays
 *   gs_end     25 bits  END, the frame playback stops at
 *   gs_frames  25 bits  the slot's frame count when saved; 0 no entry
 *   gs_tempo   15 bits  TempoSlice 1.0's TEMPO, less 3600 (30.0 BPM): read
 *                       only, never written or cleared; copied into
 *                       smpl_tempo at a project load (migrate below), and
 *                       dropped in a later version
 * An entry whose frame count is not its slot's (another file, a stock-OS
 * edit) is ignored. A RAM mirror serves the audio side and the UI; it is
 * read again at every project load and written through on every change;
 * its TEMPO also again whenever a mod sets the slot's tempo
 * (smpl_tempo_watch).
 * A slot that gets another file, or is cleared, loses its entry
 * (ev_sample_slot). */
#include <stdint.h>
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/samples.h"
#include "analog-rytm-mk2/smpl.h"
#include "temposlice.h"

#define GS_LEGACY_TEMPO_MAX 0x7fffu      /* gs_tempo's 15 bits */

STORE_FIELD(gs_tempo); STORE_FIELD(gs_div); STORE_FIELD(gs_strt);
STORE_FIELD(gs_end); STORE_FIELD(gs_frames);

static struct {
    uint32_t frames, strt, end;
    uint16_t tempo;                     /* smpl_tempo's, 1/120 BPM; 0 none */
    uint8_t div;
} tab[128];

static uint16_t legacy[128];            /* gs_tempo as loaded, less GS_TEMPO_BASE */
static uint8_t migrate[128];            /* a 1.0 TEMPO may be copied once the slot's audio is there */
static int migrate_any;

static void mark(int slot);

/* smpl_tempo's value for the slot, kept only when in TempoSlice's range */
static uint16_t shared_tempo(int slot)
{
    uint32_t t = smpl_slot_tempo(slot);
    return t >= GS_TEMPO_BASE && t <= GS_TEMPO_MAX ? (uint16_t)t : 0;
}

static void load(void)
{
    unsigned i;
    migrate_any = 0;
    for (i = 1; i <= 127; i++) {
        tab[i].frames = core_store_get_at(STORE(gs_frames), 0, 0, i - 1);
        tab[i].strt = core_store_get_at(STORE(gs_strt), 0, 0, i - 1);
        tab[i].end = core_store_get_at(STORE(gs_end), 0, 0, i - 1);
        tab[i].tempo = shared_tempo((int)i);
        tab[i].div = (uint8_t)core_store_get_at(STORE(gs_div), 0, 0, i - 1);
        legacy[i] = (uint16_t)core_store_get_at(STORE(gs_tempo), 0, 0, i - 1);
        migrate[i] = tab[i].frames != 0;
        migrate_any |= migrate[i];
    }
}

/* DIV, STRT and END saved for the frames the slot holds now: a division,
 * and STRT < END within them */
static int own_ok(int slot, uint32_t frames)
{
    return tab[slot].frames && tab[slot].frames == frames && tab[slot].div < GS_DIVS &&
           tab[slot].strt < tab[slot].end && tab[slot].end <= frames;
}

/* the slot's entry is in use: its own part as above, and a TEMPO in
 * smpl_tempo */
static int valid(int slot, uint32_t frames)
{
    return own_ok(slot, frames) && tab[slot].tempo;
}

/* the slot's entry as TempoSlice 1.0 saved it: 1.0's valid(), with the
 * TEMPO from gs_tempo */
static int legacy_valid(int slot, uint32_t frames)
{
    return own_ok(slot, frames) && legacy[slot] <= GS_LEGACY_TEMPO_MAX &&
           legacy[slot] + GS_TEMPO_BASE <= GS_TEMPO_MAX;
}

static int entry_ok(int slot)
{
    struct core_sample_audio a;
    return slot >= 1 && slot <= 127 && tab[slot].frames &&
           core_sample_slot_audio(slot, &a) == 1 && valid(slot, a.frames);
}

uint32_t gs_table_find(int slot)
{
    if (!entry_ok(slot))
        return 0;
    return GS_ENTRY(slot, tab[slot].tempo, tab[slot].div);
}

int gs_table_range(int slot, uint32_t *strt, uint32_t *end)
{
    if (!entry_ok(slot))
        return 0;
    *strt = tab[slot].strt;
    *end = tab[slot].end;
    return 1;
}

/* the slot's tempo in smpl_tempo (1/120 BPM), with or without an entry of
 * TempoSlice's (another mod may have set it); 0 none. The editor opens on
 * it on a slot with no entry. UI task */
uint32_t gs_table_tempo(int slot)
{
    return slot >= 1 && slot <= 127 ? tab[slot].tempo : 0;
}

uint32_t gs_slot_origin(int slot)
{
    return entry_ok(slot) ? tab[slot].strt : 0;
}

/* while the editor is open the project's modified mark waits for its
 * close: on the unit, the mark going from unmodified to modified flashed
 * the page beneath the editor at SAVE (GS85-GS88; not seen in the
 * emulator, Connor's unit check 2026-12-08) */
static int edited_held, edited_pending;

void gs_table_hold_edited(int hold)
{
    edited_held = hold;
    if (!hold && edited_pending) {
        edited_pending = 0;
        core_project_edited();
    }
}

static void edited(void)
{
    if (edited_held)
        edited_pending = 1;
    else
        core_project_edited();
}

/* a save (frames set): the TEMPO into smpl_tempo first, DIV, STRT and END,
 * frames last. A removal (frames 0): frames first, and the TEMPO left to
 * smpl_tempo, which the core resets itself when the slot gets another
 * sample or is cleared (sample scope). An interrupted write leaves the entry
 * whole or ignored. gs_tempo is never written. -1: smpl_tempo refused the
 * TEMPO (not kept in this build), nothing written */
static int put(int slot, uint32_t frames, uint32_t strt, uint32_t end, uint32_t tempo, int div)
{
    unsigned e = (unsigned)slot - 1;
    uint32_t was = tab[slot].frames;
    tab[slot].frames = 0;               /* the audio side sees no half entry */
    if (!frames) {
        core_store_set_at(STORE(gs_frames), 0, 0, e, 0);
    } else if (smpl_slot_tempo_set(slot, tempo) != 0) {
        tab[slot].frames = was;         /* the entry as it was */
        return -1;
    }                                   /* the watch has read the tempo back (gs_tempo_watch) */
    core_store_set_at(STORE(gs_div), 0, 0, e, (unsigned)div);
    core_store_set_at(STORE(gs_strt), 0, 0, e, strt);
    core_store_set_at(STORE(gs_end), 0, 0, e, end);
    if (frames)
        core_store_set_at(STORE(gs_frames), 0, 0, e, frames);
    migrate[slot] = 0;                  /* a 1.1 entry is never overwritten by 1.0's */
    tab[slot].strt = strt;
    tab[slot].end = end;
    tab[slot].tempo = shared_tempo(slot);
    tab[slot].div = (uint8_t)div;
    tab[slot].frames = frames;
    mark(slot);
    edited();
    return 0;
}

int gs_table_print(int slot, uint32_t tempo, int div, uint32_t strt, uint32_t end)
{
    struct core_sample_audio a;
    if (slot < 1 || slot > 127 || div < 0 || div >= GS_DIVS ||
        core_sample_slot_audio(slot, &a) != 1 || a.frames >= 1u << 25)
        return -1;
    if (end > a.frames)
        end = a.frames;
    if (strt >= end)
        return -1;
    tempo = gs_tempo_clamp((int32_t)tempo);
    return put(slot, a.frames, strt, end, tempo, div);
}

void gs_table_remove(int slot)
{
    if (slot >= 1 && slot <= 127 && tab[slot].frames)
        put(slot, 0, 0, 0, 0, 0);
}

/* smpl_tempo_watch (mod.json): a mod (TempoSlice too) set the slot's tempo.
 * The RAM copy reads it again, with frames cleared around it so the audio
 * side sees no half entry, and the slot is marked: the trig path's cache,
 * a VSP ratio and quiet voices follow (mark). UI task */
void gs_tempo_watch(int32_t slot)
{
    uint32_t frames;
    if (slot < 1 || slot > 127)
        return;
    frames = tab[slot].frames;
    tab[slot].frames = 0;
    tab[slot].tempo = shared_tempo((int)slot);
    tab[slot].frames = frames;
    mark((int)slot);
}

/* Migration of TempoSlice 1.0 data (design Proposal 6, decided
 * 2026-12-21): after a project load, each slot whose 1.0 entry is valid
 * for the audio it holds (1.0's check, gs_tempo for the TEMPO) and whose
 * smpl_tempo is 0 gets smpl_tempo = gs_tempo + 3600. gs_tempo stays as it
 * is and the project is not marked edited (smpl_slot_tempo_set marks
 * nothing): a project left unsaved copies again at its next load, a saved
 * one keeps both. Not while the core's store guard is on (extension fields
 * take no writes); a slot whose audio is not there yet waits for it. A slot
 * whose entry is saved again, or that gets another sample, drops out. UI
 * task, from gs_table_cache_tick */
static void migrate_tick(void)
{
    int i, waiting = 0;
    if (!migrate_any || core_store_guarded())
        return;
    for (i = 1; i <= 127; i++) {
        struct core_sample_audio a;
        if (!migrate[i])
            continue;
        if (core_sample_slot_audio(i, &a) != 1) {
            waiting = 1;
            continue;
        }
        migrate[i] = 0;
        if (legacy_valid(i, a.frames) && !smpl_slot_tempo(i))
            smpl_slot_tempo_set(i, (uint32_t)legacy[i] + GS_TEMPO_BASE);   /* gs_tempo_watch follows */
    }
    migrate_any = waiting;
}

int gs_slot_grid(int slot, struct gs_grid *g, struct core_sample_audio *a)
{
    uint32_t e = gs_table_find(slot);
    if (!e || core_sample_slot_audio(slot, a) != 1 ||
        gs_grid_make(g, GS_ENTRY_TEMPO(e), GS_ENTRY_DIV(e), a->rate) != 0)
        return -1;
    g->o = tab[slot].strt;
    a->frames = tab[slot].end;
    return 0;
}

/* The trig path's cache (GS100 run 4 CPU items, 2026-12-10): per slot, the
 * entry, its grid and slice count, as gs_slot_grid + gs_grid_count give
 * them, for the audio the slot held when it was worked out. The UI side
 * works a slot out again when it is marked (a put, a project load, a new
 * file in the slot) and until its audio is there; the audio side uses it
 * only when it is ready and the slot's audio has the same frames and rate,
 * and otherwise works it out as before. ready is cleared first and set
 * last, so the audio side never reads a half-written slot. */
struct gs_slot_cache gs_cache[128];    /* temposlice.h (R7: read inline by the trig) */
#define cache gs_cache
static uint8_t marked[128];

static void mark(int slot)
{
    if (slot >= 1 && slot <= 127) {
        cache[slot].ready = 0;
        marked[slot] = 1;
        gs_vsp_serial++;                /* a VSP ratio may follow the entry (R3) */
        smpl_wake();                    /* a quiet voice's VSP ratio may follow the entry (R1) */
    }
}

static void mark_all(void)
{
    int i;
    for (i = 1; i <= 127; i++)
        mark(i);
}

#define BARRIER() __asm__ volatile("" ::: "memory")

/* 1 done (ready or nothing to keep), 0 try again (audio not there yet) */
static int fill(int slot)
{
    struct core_sample_audio a;
    /* a slot with no entry leaves the grid as it is here: one slice of no
     * frames, never the stack's bytes (gs_grid_start divides by d: a 0
     * there was a divide trap when an unsliced sample finished loading,
     * GS118-GS136, found 2026-12-14) */
    struct gs_grid g = {0, 0, 1, 0};
    uint32_t e, own, count = 0;
    if (core_sample_slot_audio(slot, &a) != 1)
        return !tab[slot].frames;       /* no audio: only an entry waits for it */
    own = a.frames;
    e = gs_table_find(slot);
    if (e && gs_slot_grid(slot, &g, &a) == 0)
        count = gs_grid_count(&g, a.frames);    /* a.frames is END here */
    if (count) {
        uint32_t k;
        for (k = 0; k <= count; k++)
            cache[slot].start[k] = gs_grid_start(&g, k);
    }
    cache[slot].sliced = count != 0;
    cache[slot].count = count;
    cache[slot].e = e;
    cache[slot].g = g;
    cache[slot].end = a.frames;         /* as gs_slot_grid left it, sliced or not */
    cache[slot].frames = own;
    cache[slot].rate = a.rate;
    cache[slot].serial++;
    BARRIER();
    cache[slot].ready = 1;
    return 1;
}

void gs_table_cache_tick(void)
{
    int i;
    static int guarded;
    /* the guard lifting starts the extension a guarded load left out
     * (core-ar2 0.36): read the table again, as at a load */
    if (guarded && !core_store_guarded()) {
        load();
        mark_all();
    }
    guarded = core_store_guarded();
    migrate_tick();
    for (i = 1; i <= 127; i++)
        if (marked[i] && fill(i))
            marked[i] = 0;
}

/* the slot's frames and rate for the audio side's trig path: from the
 * cache while it holds the slot (marked again by every slot change, a
 * project load and a put), else core_sample_slot_audio's answer. a->data
 * is 0 from the cache: the trig path never reads the audio. 1, or 0 no
 * audio (comparison F4) */
int gs_slot_audio(int slot, struct core_sample_audio *a)
{
    if (slot >= 1 && slot <= 127 && cache[slot].ready) {
        BARRIER();
        a->data = 0;
        a->frames = cache[slot].frames;
        a->rate = cache[slot].rate;
        return 1;
    }
    return core_sample_slot_audio(slot, a) == 1;
}

/* a is the slot's audio as core_sample_slot_audio gave it; *a, *g, *count
 * and *e as gs_slot_grid, gs_grid_count and gs_table_find give them; *st
 * the grid's starts from the cache (gs_span_table), 0 when worked out */
int gs_slot_lookup(int slot, struct core_sample_audio *a, struct gs_grid *g, uint32_t *count, uint32_t *e,
                   const uint32_t **st)
{
    *st = 0;
    if (slot >= 1 && slot <= 127 && cache[slot].ready) {
        BARRIER();
        if (cache[slot].frames == a->frames && cache[slot].rate == a->rate) {
            a->frames = cache[slot].end;
            if (!cache[slot].sliced)
                return 0;
            *g = cache[slot].g;
            *count = cache[slot].count;
            *e = cache[slot].e;
            *st = cache[slot].start;
            return 1;
        }
    }
    if (gs_slot_grid(slot, g, a) != 0 || !(*count = gs_grid_count(g, a->frames)))
        return 0;
    *e = gs_table_find(slot);
    return 1;
}

/* the trig path in one call (trig path R4): gs_slot_audio and
 * gs_slot_lookup together, reading the cache in place. -1 no audio; 0
 * unsliced (*a as gs_slot_lookup leaves it); 1 sliced: *gp the grid (the
 * cache's, or g worked out), *count, *e, and *st the cached starts or 0 */
int gs_slot_trig_slow(int slot, struct core_sample_audio *a, struct gs_grid *g, const struct gs_grid **gp,
                      uint32_t *count, uint32_t *e, const uint32_t **st)
{
    if (core_sample_slot_audio(slot, a) != 1)
        return -1;
    *st = 0;
    *gp = g;
    if (gs_slot_grid(slot, g, a) != 0 || !(*count = gs_grid_count(g, a->frames)))
        return 0;
    *e = gs_table_find(slot);
    return 1;
}

/* ev_project: the loaded or new project's table */
void gs_project(int how, unsigned dropped)
{
    (void)how;
    (void)dropped;
    gs_detect_forget(0);
    load();
    mark_all();
}

/* ev_sample_slot: the slot's audio changed, so its slices are gone, and
 * its DETECT list */
void gs_sample_slot(int32_t slot, int32_t how)
{
    (void)how;
    gs_detect_forget(slot);
    gs_table_remove(slot);
    if (slot >= 1 && slot <= 127) {
        migrate[slot] = 0;
        tab[slot].tempo = shared_tempo((int)slot);   /* the core's reset of smpl_tempo */
    }
    mark(slot);
}
