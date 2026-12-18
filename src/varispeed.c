/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: varispeed (design doc, "Pitch lock (varispeed)"; trace:
 * ar2-slicer/varispeed-trace.md; revised 2026-12-08: no longer a lock).
 *
 * FUNC + a push of knob A (TUN) on the SMPL page turns varispeed on for a
 * TEMPO SLC sound: the sample plays at tempo in use / the slot's saved
 * TEMPO times stock's own pitch, so printed slices keep filling their
 * subdivision when the tempo changes. Again turns it off. A slot with no
 * saved entry doesn't turn on (nothing happens, no popup); off always works.
 *
 *   - the state: one bit in the sound (gs_vsp, core's sound-scope store),
 *     saved with the sound; not lockable;
 *   - the audio: each block, for a sound with varispeed on and a saved
 *     TEMPO, core_sample_rate_set(CORE_RATE_SCALE) with the ratio: every
 *     stock pitch source (TUN, FIN, their turns and p-locks, the LFO, the
 *     trig's or MIDI note) applies as normal, times the ratio; at TUN and
 *     FIN 0 it plays the tempo ratio alone. TUN and FIN keep their values.
 *     A slot with no saved TEMPO plays stock's pitch. The step is capped at
 *     4x (core);
 *   - the look: TUN's knob is stock's (a p-locked trig's inverted look
 *     shows as usual); its label reads VSP, with an XOR box around the text
 *     line under the dial (core_knob_overdraws), the value while turned as
 *     stock shows it; the header's long name is VARISPEED (core_knob_faces).
 *     FIN is plain.
 */
#include <stdint.h>
#include "analog-rytm-mk2/pages.h"
#include "analog-rytm-mk2/moments.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/samples.h"
#include "analog-rytm-mk2/screen.h"
#include "analog-rytm-mk2/smpl.h"
#include "temposlice.h"


STORE_FIELD(gs_vsp);

#define TUN_ID 39                       /* TUN's record */
#define TEMPO_NOW (*(const volatile uint32_t *)0x40287ffc)   /* the tempo playing, 1/120 BPM */

/* ---- the state ---- */

static int sound_locked(const void *s)
{
    return s && core_store_get(STORE(gs_vsp), (void *)s, 0) != 0;
}

static const unsigned char *kit_sound(int t)
{
    const unsigned char *kit = core_current_kit_item();
    return kit && t >= 0 && t < GS_TRACKS ? kit + GS_KIT_SOUNDS + GS_SOUND_SIZE * t : 0;
}

/* the track a live sound item is in the current kit, or the current track
 * (a pool sound, or none given) */
int gs_sound_track(const void *s)
{
    const unsigned char *k0 = kit_sound(0);
    uint32_t o = (uint32_t)((const unsigned char *)s - k0);
    if (s && k0 && o < GS_SOUND_SIZE * GS_TRACKS && !(o % GS_SOUND_SIZE))
        return (int)(o / GS_SOUND_SIZE);
    return core_current_track();
}

/* track t runs TEMPO SLC with varispeed on in its kit sound (the UI's view) */
static int ui_locked(int t)
{
    return t >= 0 && t < GS_TRACKS && smpl_track_machine(t) == &gs_machine &&
           sound_locked(kit_sound(t));
}

/* track t's sound has varispeed on (funcwords.c: A reads TUNE) */
int gs_vsp_ui_on(int t)
{
    return ui_locked(t);
}

/* ---- the audio ---- */

/* The rate is worked out at the UI tick (gs_vsp_machine_tick), when it can
 * change (the VSP bit, the sound's SMP, the tempo, the slot's saved TEMPO),
 * and the per-block engine only applies it (GS100 run 4, agreed
 * 2026-12-10: no store lookup or division per voice per block). Core keeps
 * a track's rate until it is set again, so the engine writes it only when
 * it differs from what it last set. A voice playing another slot than the
 * sound's SMP (an SMP lock) has its ratio worked out in the engine, as
 * before. */
static volatile uint8_t vsp_on[GS_TRACKS];     /* TEMPO SLC with VSP on, from the tick */
/* the sound's SMP slot (bits 31..24) and its Q16 ratio (bits 23..0, at most
 * 10 x 0x10000; 0 stock's pitch) in one word, so the engine never reads a
 * slot with another slot's ratio */
static volatile uint32_t vsp_pick[GS_TRACKS];
static volatile int32_t applied[GS_TRACKS];    /* the ratio last set in core, 0 stock */

/* tempo in use / the slot's saved TEMPO in Q16, 0 none */
static int32_t ratio_for(int slot)
{
    uint32_t e = slot >= 1 && slot <= 127 ? gs_table_find(slot) : 0, now = TEMPO_NOW;
    if (!e || !now)
        return 0;
    return (int32_t)((now << 16) / GS_ENTRY_TEMPO(e));   /* saved 3600..36000; now <= 36000 */
}

static void apply(int32_t track, int32_t r)
{
    if (r == applied[track])
        return;
    if (r)
        core_sample_rate_set(track, CORE_RATE_SCALE, r);
    else
        core_sample_rate_set(track, CORE_RATE_STOCK, 0);
    applied[track] = r;
}

volatile uint32_t gs_vsp_serial = 1;   /* moves when the tick changes a track's VSP state (R3) */

/* machine.c's engine, at a trig and when gs_vsp_serial moves, for a voice of track running TEMPO SLC;
 * slot is the slot the voice plays (SMP's engine word) */
void gs_vsp_engine(int32_t track, int slot)
{
    if (!vsp_on[track])
        apply(track, 0);
    else if ((uint32_t)slot == vsp_pick[track] >> 24)
        apply(track, (int32_t)(vsp_pick[track] & 0xffffffu));
    else
        apply(track, ratio_for(slot));
}

/* ev_tick (from gs_machine_tick): each track's VSP state and ratio for the
 * engine; a track that stopped running TEMPO SLC gets stock's step back */
void gs_vsp_machine_tick(void)
{
    static uint32_t last_tempo;
    int t, moved = TEMPO_NOW != last_tempo;
    uint8_t on0[GS_TRACKS];
    uint32_t pick0[GS_TRACKS];
    last_tempo = TEMPO_NOW;
    for (t = 0; t < GS_TRACKS; t++) {
        on0[t] = vsp_on[t];
        pick0[t] = vsp_pick[t];
    }
    for (t = 0; t < GS_TRACKS; t++) {
        const unsigned char *s;
        if (smpl_track_machine(t) != &gs_machine) {
            vsp_on[t] = 0;
            if (applied[t]) {
                core_sample_rate_set(t, CORE_RATE_STOCK, 0);
                applied[t] = 0;
            }
            continue;
        }
        s = smpl_track_sound(t);
        if (!sound_locked(s)) {
            vsp_on[t] = 0;
            continue;
        }
        {
            uint32_t slot = (uint32_t)(GS_SOUND_WORD(s, GS_SMP_INDEX) >> 8) & 0xff;
            vsp_pick[t] = slot << 24 | ((uint32_t)ratio_for((int)slot) & 0xffffffu);
        }
        vsp_on[t] = 1;
    }
    for (t = 0; t < GS_TRACKS; t++)
        moved |= on0[t] != vsp_on[t] || (vsp_on[t] && pick0[t] != vsp_pick[t]);
    if (moved) {
        gs_vsp_serial++;                /* the engine applies it at its next block (R3) */
        smpl_wake();                    /* quiet voices apply the new rate (R1) */
    }
}

/* ---- the look ---- */

static const struct core_knob_face vsp_face = {"VSP", "VARISPEED", 0, 0, 0, 0, 0};

static const struct core_knob_face *vsp_face_of(int32_t id, void *sound)
{
    if (id != TUN_ID || core_face_dst || !ui_locked(sound ? gs_sound_track(sound) : core_current_track()))
        return 0;   /* destination lists keep TUN */
    return &vsp_face;
}

const struct core_knob_faces gs_vsp_faces = {TUN_ID, TUN_ID, vsp_face_of};

/* an XOR box around TUN's text line (stock's page 2 inverted look's box:
 * cx - 13, cy - 14 .. cx + 13, cy - 8); none where stock's own inverted
 * look already boxes that line (page 2, a p-locked trig) */
/* trial after GS90: no box; the VSP label and the VARISPEED ON / OFF
 * header are the only signs (as page 2, which has none) */
#define VSP_BOX 0
#define BOX ((void (*)(void *, int32_t, int32_t, int32_t, int32_t, int32_t))0x40070726)

void gs_vsp_overdraw(void *gfx, int32_t cx, int32_t cy, int32_t id, int32_t compact, int32_t locked)
{
    if (!VSP_BOX || id != TUN_ID || (compact && locked) || !ui_locked(core_current_track()))
        return;
    BOX(gfx, cx - 13, cy - 14, cx + 13, cy - 8, -1);
}

/* ---- FUNC + push of A ---- */

static volatile uint8_t changed;        /* redraw the page at the next tick */

/* The push that toggles varispeed shows TUN's label, not its value
 * (batch after GS85): stock's push marks the knob as turned, which shows
 * the value; until TUN's value changes or that mark ends, the draw shows
 * the label: VSP switching on, TUN switching off (assumed). */
static int8_t label_track = -1;         /* the track the toggle was on, -1 none */
static int32_t label_value;             /* TUN's value then; -1 not seen yet */

int gs_vsp_knob_draw(int32_t id, int32_t *value, int32_t *locked, int32_t *turned)
{
    (void)locked;
    if (id != TUN_ID || label_track < 0)
        return 0;
    if (label_track != core_current_track() || (!*turned && label_value >= 0) ||
        (label_value >= 0 && *value != label_value)) {
        label_track = -1;               /* turned since, the mark gone, or another track */
        return 0;
    }
    label_value = *value;
    if (!*turned)
        return 0;
    *turned = 0;
    return 1;
}

/* from gs_knob_key: FUNC + a push of TUN, no trig or pad held; 1 taken */
int gs_vsp_key(void)
{
    int t = core_current_track(), slot;
    void *s = core_current_sound_item();
    if (t < 0 || t >= GS_TRACKS || !s || smpl_track_machine(t) != &gs_machine)
        return 0;
    if (sound_locked(s))
        core_store_set(STORE(gs_vsp), s, 0, 0);
    else {
        slot = gs_current_slot();
        if (!slot || !gs_table_find(slot))
            return 1;                   /* no saved entry: nothing, no popup (decided 2026-12-07) */
        core_store_set(STORE(gs_vsp), s, 0, 1);
    }
    label_track = (int8_t)t;
    label_value = -1;
    changed = 1;
    return sound_locked(s) ? 2 : 3;
}

#define VT_SAMPLE_VIEW 0x401e3420u
#define CTRL_DIRTY 0x20
#define VIEW_INVALIDATE ((void (*)(void *))0x40078580)

static int on_sample_view(void)
{
    const uint32_t *v = (const uint32_t *)core_top_view();
    return v && *v == VT_SAMPLE_VIEW;
}

/* the SMPL page redrawn at the next tick */
void gs_vsp_redraw(void)
{
    changed = 1;
}

void gs_vsp_tick(void *ctrl)
{
    if (changed) {
        void *v = core_top_view();
        changed = 0;
        if (v && on_sample_view())
            VIEW_INVALIDATE(v);
        if (ctrl)
            *((volatile uint8_t *)ctrl + CTRL_DIRTY) = 1;
    }
}

