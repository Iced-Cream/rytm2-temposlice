/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: the slice table (design doc, "Storage"; decided 2026-12-08).
 * One entry per project sample slot, by slot, in the project's extension
 * record (core-ar2 0.28): five array fields of 127 elements, element
 * slot - 1:
 *   gs_tempo   15 bits  stock's tempo units (1/120 BPM) less 3600 (30.0 BPM)
 *   gs_div      4 bits  0..6 straight 1/1..1/64, 7..13 triplet
 *   gs_strt    25 bits  STRT, the first frame slice 1 plays
 *   gs_end     25 bits  END, the frame playback stops at
 *   gs_frames  25 bits  the slot's frame count when saved; 0 no entry
 * An entry whose frame count is not its slot's (another file, a stock-OS
 * edit) is ignored. A RAM mirror serves the audio side and the UI; it is
 * read again at every project load and written through on every change.
 * A slot that gets another file, or is cleared, loses its entry
 * (ev_sample_slot). */
#include <stdint.h>
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/samples.h"
#include "analog-rytm-mk2/smpl.h"
#include "temposlice.h"

STORE_FIELD(gs_tempo); STORE_FIELD(gs_div); STORE_FIELD(gs_strt);
STORE_FIELD(gs_end); STORE_FIELD(gs_frames);

static struct {
    uint32_t frames, strt, end;
    uint16_t tempo;                     /* less GS_TEMPO_BASE */
    uint8_t div;
} tab[128];

static void mark(int slot);

static void load(void)
{
    unsigned i;
    for (i = 1; i <= 127; i++) {
        tab[i].frames = core_store_get_at(STORE(gs_frames), 0, 0, i - 1);
        tab[i].strt = core_store_get_at(STORE(gs_strt), 0, 0, i - 1);
        tab[i].end = core_store_get_at(STORE(gs_end), 0, 0, i - 1);
        tab[i].tempo = (uint16_t)core_store_get_at(STORE(gs_tempo), 0, 0, i - 1);
        tab[i].div = (uint8_t)core_store_get_at(STORE(gs_div), 0, 0, i - 1);
    }
}

/* the slot's entry is in use: saved for the frames the slot holds now,
 * with a division, a tempo and STRT < END within them */
static int valid(int slot, uint32_t frames)
{
    return tab[slot].frames && tab[slot].frames == frames && tab[slot].div < GS_DIVS &&
           tab[slot].tempo + GS_TEMPO_BASE <= GS_TEMPO_MAX &&
           tab[slot].strt < tab[slot].end && tab[slot].end <= frames;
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
    return GS_ENTRY(slot, tab[slot].tempo + GS_TEMPO_BASE, tab[slot].div);
}

int gs_table_range(int slot, uint32_t *strt, uint32_t *end)
{
    if (!entry_ok(slot))
        return 0;
    *strt = tab[slot].strt;
    *end = tab[slot].end;
    return 1;
}

/* the slot's saved TEMPO in
 * stock's 1/120 BPM units, 0 with no valid entry. It is TempoSlice's entry
 * in smpl-machines' smpl_tempo_srcs (mod.json), so other mods get it from
 * smpl_slot_tempo (decided 2026-12-14); a lookup only */
uint32_t ts_slot_tempo(int slot)
{
    return entry_ok(slot) ? (uint32_t)tab[slot].tempo + GS_TEMPO_BASE : 0;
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

static void put(int slot, uint32_t frames, uint32_t strt, uint32_t end, uint32_t tempo, int div)
{
    unsigned e = (unsigned)slot - 1;
    /* frames last on a save and first on a removal: an interrupted write
     * leaves the entry whole or ignored */
    if (!frames)
        core_store_set_at(STORE(gs_frames), 0, 0, e, 0);
    core_store_set_at(STORE(gs_tempo), 0, 0, e, tempo);
    core_store_set_at(STORE(gs_div), 0, 0, e, (unsigned)div);
    core_store_set_at(STORE(gs_strt), 0, 0, e, strt);
    core_store_set_at(STORE(gs_end), 0, 0, e, end);
    if (frames)
        core_store_set_at(STORE(gs_frames), 0, 0, e, frames);
    tab[slot].frames = 0;               /* the audio side sees no half entry */
    tab[slot].strt = strt;
    tab[slot].end = end;
    tab[slot].tempo = (uint16_t)tempo;
    tab[slot].div = (uint8_t)div;
    tab[slot].frames = frames;
    mark(slot);
    edited();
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
    put(slot, a.frames, strt, end, tempo - GS_TEMPO_BASE, div);
    return 0;
}

void gs_table_remove(int slot)
{
    if (slot >= 1 && slot <= 127 && tab[slot].frames)
        put(slot, 0, 0, 0, 0, 0);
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
    mark(slot);
}
