/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: what the parts share. */
#ifndef TEMPOSLICE_H
#define TEMPOSLICE_H

#include <stdint.h>
#include "slice.h"
#include "analog-rytm-mk2/samples.h"

#define GS_TRACKS 12

/* table.c: the project's slice table, one entry per sample slot, mirrored
 * in RAM for the audio side */
uint32_t gs_table_find(int slot);              /* the slot's entry (GS_ENTRY), 0 none; any context */
int gs_table_range(int slot, uint32_t *strt, uint32_t *end);   /* 1: STRT, END set; 0 none */
uint32_t gs_slot_origin(int slot);             /* the entry's STRT, 0 none */
void gs_rec_close(void);                       /* GRID/STEP RECORDING off for the editor (recmode.c) */
void gs_rec_restore(void);                     /* and back as it closes */
uint32_t gs_table_tempo(int slot);             /* the slot's smpl_tempo, entry or not; 0 none; UI task */
int gs_table_print(int slot, uint32_t tempo, int div, uint32_t strt, uint32_t end);   /* 0, -1 bad or tempo not kept; UI task */
void gs_tempo_watch(int32_t slot);             /* smpl_tempo_watch's entry (mod.json) */
void gs_table_remove(int slot);                /* UI task */

/* the grid for a slot: 0 and *g (its origin STRT) and *a (its frames END);
 * -1 no entry or no audio */
struct core_sample_audio;
int gs_slot_grid(int slot, struct gs_grid *g, struct core_sample_audio *a);
/* the audio side's trig path: slot's grid from a per-slot cache the UI
 * keeps (gs_table_cache_tick), else worked out as gs_slot_grid does. a is
 * the slot's audio (core_sample_slot_audio's, read by the caller); on
 * return a->frames is what gs_slot_grid leaves (END when it succeeds). 1
 * sliced: *g, *count (> 0), *e (GS_ENTRY); 0 unsliced */
int gs_slot_lookup(int slot, struct core_sample_audio *a, struct gs_grid *g, uint32_t *count, uint32_t *e,
                   const uint32_t **st);    /* *st: the cached starts (gs_span_table), or 0 */
/* the trig path's slot cache, kept by table.c's UI side: ready cleared
 * first and set last */
struct gs_slot_cache {
    volatile uint8_t ready;
    uint8_t sliced;
    uint16_t serial;                    /* moves at every fill (R9's plans key on it) */
    uint32_t frames, rate, count, e, end;
    struct gs_grid g;
    uint32_t start[65];                 /* gs_grid_start(&g, k), k 0..count (comparison G3) */
};
extern struct gs_slot_cache gs_cache[128];
int gs_slot_trig_slow(int slot, struct core_sample_audio *a, struct gs_grid *g, const struct gs_grid **gp,
                      uint32_t *count, uint32_t *e, const uint32_t **st);
/* the trig path in one step (R4, inline R7): -1 no audio; 0 unsliced; 1
 * sliced: *gp the grid (the cache's, or g worked out), *count, *e, and
 * *st the cached starts or 0 */
static inline int gs_slot_trig(int slot, struct core_sample_audio *a, struct gs_grid *g, const struct gs_grid **gp,
                               uint32_t *count, uint32_t *e, const uint32_t **st)
{
    struct gs_slot_cache *c = &gs_cache[slot];
    if (slot >= 1 && slot <= 127 && c->ready) {
        __asm__ volatile("" ::: "memory");
        a->data = 0;
        a->frames = c->end;
        a->rate = c->rate;
        if (!c->sliced)
            return 0;
        *gp = &c->g;
        *count = c->count;
        *e = c->e;
        *st = c->start;
        return 1;
    }
    return gs_slot_trig_slow(slot, a, g, gp, count, e, st);
}
int gs_slot_audio(int slot, struct core_sample_audio *a);    /* frames and rate, cached; 1 or 0 */
void gs_table_cache_tick(void);                /* ev_tick: refresh the slots marked */

extern volatile uint32_t gs_vsp_serial;    /* varispeed.c: moves at every VSP change (R3) */

/* machine.c */
extern const struct smpl_machine gs_machine;

/* editor.c: opens the editor on the current sound's SMP slot (UI task) */
void gs_editor_open(void);
void gs_editor_open_at(int slot);              /* the editor on slot */
int gs_editor_is_open(void);
void gs_table_hold_edited(int hold);       /* 1: the modified mark waits; 0: made now if due */

/* menu.c: the TEMPO SLC menu */
void gs_detect_forget(int slot);               /* editor.c: drop slot's DETECT list (0: the RAM copy only) */
int gs_auto_detect(void);                        /* AUTO-DETECT ticked (global slot bit) */
void gs_load_slot(int slot);                   /* LOAD: the current sound plays slot, as TEMPO SLC */

/* print.c: PRINT's pattern writes on the current pattern (UI task) */
int gs_print_track(int track, int *len, int *scale);  /* -1 none; 1 euclidean mode; 0 */
int gs_print_room(int track, int clear);  /* 1: an SLC lock fits with steps 1..clear cleared */
/* clears steps 1..clear (<= 64, past the length too), then n trigs with SLC locks */
void gs_print_write(int track, const uint8_t *step, const int8_t *micro, int n, int clear);
int gs_print_matches(int track, const uint8_t *step, const int8_t *micro, int n, int clear);  /* 1: already printed */
int gs_print_len_value(int div, int scale);   /* the TRIG LEN index DIV's length gives; -1 bad */
int gs_print_len_get(int track);              /* the track's TRIG LEN index; -1 none */
void gs_print_len_set(int track, int v);
uint32_t gs_tempo_in_use(void);           /* the pattern's or the global tempo, 1/120 BPM */
void gs_tempo_set_in_use(uint32_t t);
void gs_print_euclid(int track, const uint8_t *val);   /* SLC lock val[s] on step s + 1 (0 none), steps 1..64 */
int gs_print_euclid_matches(int track, const uint8_t *val, int n);  /* 1: already printed so */  /* PL1 = pulses when PL1 and PL2 are 0 */
int gs_ext_sync(void);                        /* 1: the tempo follows an external clock */
int gs_tempo_key(void);                       /* FUNC + push of B: 1 the tempo was set */
void gs_print_euc_on(int track);              /* the track's EUC on (stock's setter) */
void *gs_confirm(void *ctrl, const char *line1, const char *line2, void (*done)(int yes));

/* audition.c */
int gs_audition(const int16_t *audio, uint32_t start, uint32_t end, uint32_t rate, int loop);
void gs_audition_stop(void);
void gs_audition_release(void);            /* note off; the playhead follows the slice out */
int gs_audition_pos(const int16_t *audio, uint32_t *frame);

/* varispeed.c: pitch lock */
void gs_vsp_engine(int32_t track, int slot);  /* audio interrupt: at a trig, and when gs_vsp_serial moves */
void gs_vsp_machine_tick(void);
int gs_vsp_key(void);                         /* FUNC + push of TUN: 0 not taken, 1 nothing done, 2 on, 3 off */

void gs_fw_tick(void);                        /* funcwords.c: FUNC's words on SMPL page 1 */
void gs_vsp_redraw(void);                     /* the SMPL page redrawn at the next tick */

/* eumode.c: a euclidean track's cuts, 1 with EUC on (SLC AUTO's segments) */
struct gs_eu;
int gs_eu_cuts(int pattern, int track, struct gs_eu *eu, int *speed);
void gs_euclid_bake(int track, int after_bake);  /* ev_euclid_bake: FREEZE TRACK keeps the segments (freeze.c) */
int gs_eu_hits(int track);                    /* the current pattern's sounding hits; -1 EUC off */
/* the current pattern's cuts of track with EUC on, and slot's grid at its
 * speed (one step a slice): the cut count, 0 EUC off or no saved entry */
struct gs_grid;
int gs_eu_track(int track, int slot, uint32_t rate, struct gs_eu *eu, struct gs_grid *g);
int gs_sound_track(const void *sound);        /* varispeed.c: the track a kit sound is on */

/* the current sound's sample slot (SMP's word), 0 none */
int gs_current_slot(void);

/* live sound layout (OS 1.74; as smpl-machines has it) */
#define GS_SOUND_SIZE 152
#define GS_KIT_SOUNDS 42
#define GS_SOUND_WORD(s, i) (*(const int16_t *)((const unsigned char *)(s) + 0x14 + 2 * (i)))
#define GS_SMP_INDEX 19

#endif
