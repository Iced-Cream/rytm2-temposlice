/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host tests for table.c with smpl-machines 0.8's tempo table: the 1.0
 * migration (design "Sample tempo store", Proposal 6), saves through
 * smpl_slot_tempo_set and smpl_tempo_watch. The core and smpl-machines
 * calls are stand-ins here (tests/stub). */
#include <stdio.h>
#include <string.h>
#include "temposlice.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/smpl.h"

void gs_project(int how, unsigned dropped);      /* ev_project, ev_sample_slot (mod.json) */
void gs_sample_slot(int32_t slot, int32_t how);

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- stand-ins ---- */
char gs_tempo[1], gs_div[1], gs_strt[1], gs_end[1], gs_frames[1];
static unsigned f_tempo[127], f_div[127], f_strt[127], f_end[127], f_frames[127];
static int tempo_writes, edited_marks, guarded, kept = 1, sets;
static unsigned order[8], norder;        /* fields written, in order */
static uint32_t smpl[128], audio[128];   /* smpl_tempo; the slot's frames, 0 empty */
static int audio_late[128];              /* the slot's audio not there yet */
volatile uint32_t gs_vsp_serial;

static unsigned *field(unsigned f)
{
    if (f == STORE(gs_tempo)) return f_tempo;
    if (f == STORE(gs_div)) return f_div;
    if (f == STORE(gs_strt)) return f_strt;
    if (f == STORE(gs_end)) return f_end;
    return f_frames;
}
unsigned core_store_get_at(unsigned f, void *item, int index, unsigned e)
{
    (void)item; (void)index;
    return field(f)[e];
}
void core_store_set_at(unsigned f, void *item, int index, unsigned e, unsigned v)
{
    (void)item; (void)index;
    if (guarded)
        return;
    if (f == STORE(gs_tempo))
        tempo_writes++;
    if (norder < 8)
        order[norder++] = f;
    field(f)[e] = v;
}
int core_store_guarded(void) { return guarded; }
void core_project_edited(void) { edited_marks++; }
int32_t core_sample_slot_audio(int32_t slot, struct core_sample_audio *a)
{
    if (slot < 1 || slot > 127) return -1;
    if (!audio[slot] || audio_late[slot]) return 0;
    a->data = 0; a->frames = audio[slot]; a->rate = 48000;
    return 1;
}
uint32_t smpl_slot_tempo(int32_t slot) { return slot >= 1 && slot <= 127 ? smpl[slot] : 0; }
int smpl_slot_tempo_set(int32_t slot, uint32_t t)
{
    if (!kept || slot < 1 || slot > 127 || (t && (t < 3600 || t > 36000)) || guarded)
        return -1;
    sets++;
    if (norder < 8)
        order[norder++] = 0xfffffffu;    /* smpl_tempo */
    smpl[slot] = t;
    gs_tempo_watch(slot);                /* smpl_tempo_watch */
    return 0;
}
int smpl_tempo_kept(void) { return kept; }
void smpl_wake(void) {}
void gs_detect_forget(int slot) { (void)slot; }

/* ---- helpers ---- */
static void reset(void)
{
    memset(f_tempo, 0, sizeof f_tempo); memset(f_div, 0, sizeof f_div);
    memset(f_strt, 0, sizeof f_strt); memset(f_end, 0, sizeof f_end);
    memset(f_frames, 0, sizeof f_frames); memset(smpl, 0, sizeof smpl);
    memset(audio, 0, sizeof audio); memset(audio_late, 0, sizeof audio_late);
    tempo_writes = edited_marks = guarded = sets = 0;
    kept = 1;
    norder = 0;
}

/* a slot as TempoSlice 1.0 saved it */
static void legacy_entry(int slot, uint32_t frames, uint32_t bpm120, int div)
{
    f_tempo[slot - 1] = bpm120 - GS_TEMPO_BASE;
    f_div[slot - 1] = (unsigned)div;
    f_strt[slot - 1] = 0;
    f_end[slot - 1] = frames;
    f_frames[slot - 1] = frames;
}

static void load_project(void)
{
    gs_project(0, 0);
    gs_table_cache_tick();
}

/* ---- tests ---- */
static void test_migrate_valid(void)
{
    reset();
    legacy_entry(5, 48000, 14400, 4);
    audio[5] = 48000;
    load_project();
    CHECK(smpl[5] == 14400);
    CHECK(GS_ENTRY_TEMPO(gs_table_find(5)) == 14400 && GS_ENTRY_DIV(gs_table_find(5)) == 4);
    CHECK(edited_marks == 0);                        /* not marked edited */
    CHECK(tempo_writes == 0 && f_tempo[4] == 14400 - GS_TEMPO_BASE);   /* gs_tempo kept, read only */
}

static void test_migrate_wrong_length(void)
{
    reset();
    legacy_entry(5, 48000, 14400, 4);
    audio[5] = 47999;                                /* another file of another length */
    load_project();
    CHECK(smpl[5] == 0 && sets == 0 && !gs_table_find(5));
}

static void test_migrate_keeps_existing(void)
{
    reset();
    legacy_entry(5, 48000, 14400, 4);
    audio[5] = 48000;
    smpl[5] = 12000;                                 /* a tempo already in smpl_tempo */
    load_project();
    CHECK(smpl[5] == 12000 && sets == 0);
    CHECK(GS_ENTRY_TEMPO(gs_table_find(5)) == 12000);
}

static void test_migrate_again(void)
{
    uint32_t e;
    reset();
    legacy_entry(5, 48000, 17280, 2);
    audio[5] = 48000;
    load_project();
    e = gs_table_find(5);
    smpl[5] = 0;                                     /* project left unsaved: smpl_tempo as saved */
    load_project();
    CHECK(gs_table_find(5) == e && smpl[5] == 17280 && sets == 2);
    load_project();                                  /* saved with both: nothing more to do */
    CHECK(gs_table_find(5) == e && sets == 2 && edited_marks == 0);
}

static void test_migrate_guarded(void)
{
    reset();
    legacy_entry(9, 1000, 14400, 0);
    audio[9] = 1000;
    guarded = 1;
    load_project();
    CHECK(smpl[9] == 0);
    gs_table_cache_tick();
    CHECK(smpl[9] == 0);
    guarded = 0;                                     /* the guard lifts */
    gs_table_cache_tick();
    CHECK(smpl[9] == 14400 && gs_table_find(9));
}

static void test_migrate_waits_for_audio(void)
{
    reset();
    legacy_entry(3, 2000, 21600, 1);
    audio[3] = 2000;
    audio_late[3] = 1;
    load_project();
    CHECK(smpl[3] == 0);
    audio_late[3] = 0;
    gs_table_cache_tick();
    CHECK(smpl[3] == 21600 && GS_ENTRY_TEMPO(gs_table_find(3)) == 21600);
}

static void test_save(void)
{
    reset();
    audio[7] = 96000;
    load_project();
    norder = 0;
    gs_table_hold_edited(0);
    CHECK(gs_table_print(7, 13200, 4, 100, 90000) == 0);
    CHECK(smpl[7] == 13200 && tempo_writes == 0 && edited_marks == 1);
    CHECK(norder == 5 && order[0] == 0xfffffffu && order[4] == STORE(gs_frames));   /* tempo first, frames last */
    CHECK(GS_ENTRY_TEMPO(gs_table_find(7)) == 13200);
    {
        uint32_t s, e;
        CHECK(gs_table_range(7, &s, &e) && s == 100 && e == 90000);
    }
}

static void test_save_not_kept(void)
{
    reset();
    audio[7] = 96000;
    legacy_entry(8, 1000, 14400, 0);
    audio[8] = 1000;
    load_project();
    kept = 0;
    CHECK(gs_table_print(7, 13200, 4, 0, 96000) == -1);
    CHECK(f_frames[6] == 0 && edited_marks == 0 && !gs_table_find(7));
    CHECK(gs_table_print(8, 13200, 4, 0, 1000) == -1);     /* a refused save keeps the entry */
    CHECK(GS_ENTRY_TEMPO(gs_table_find(8)) == 14400 && f_div[7] == 0);
}

static void test_watch(void)
{
    reset();
    legacy_entry(5, 48000, 14400, 4);
    audio[5] = 48000;
    audio[6] = 5000;
    load_project();
    CHECK(smpl_slot_tempo_set(5, 15000) == 0);       /* another mod sets the tempo */
    CHECK(GS_ENTRY_TEMPO(gs_table_find(5)) == 15000);
    CHECK(smpl_slot_tempo_set(6, 16000) == 0);       /* a slot with no entry */
    CHECK(!gs_table_find(6) && gs_table_tempo(6) == 16000);
    CHECK(smpl_slot_tempo_set(5, 0) == 0);           /* cleared: the entry is not in use */
    CHECK(!gs_table_find(5) && gs_table_tempo(5) == 0);
}

static void test_sample_slot(void)
{
    reset();
    legacy_entry(5, 48000, 14400, 4);
    audio[5] = 48000;
    audio_late[5] = 1;
    load_project();
    audio[5] = 48000;                                /* another file of the same length */
    smpl[5] = 0;                                     /* the core resets smpl_tempo */
    gs_sample_slot(5, 0);
    audio_late[5] = 0;
    gs_table_cache_tick();
    CHECK(smpl[5] == 0 && f_frames[4] == 0 && !gs_table_find(5));
}

int main(void)
{
    test_migrate_valid();
    test_migrate_wrong_length();
    test_migrate_keeps_existing();
    test_migrate_again();
    test_migrate_guarded();
    test_migrate_waits_for_audio();
    test_save();
    test_save_not_kept();
    test_watch();
    test_sample_slot();
    printf("%d of %d table checks passed\n", runs - fails, runs);
    return fails != 0;
}
