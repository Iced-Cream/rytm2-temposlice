/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: the editor's audition (FUNC + YES), as the SAMPLING menu's
 * preview does it (0x40133002, OS 1.74; sampling-menu-trace.md, section 6):
 *   - point internal slot 0x82 at the slice's audio with 0x4011bf8a (no
 *     copy; the address rounded down to 16 bytes, so it can start up to 7
 *     frames early), after 0x4011c072 resets it;
 *   - give the active track one trig's parameter message (0x4009a954: the
 *     track, its kit sound, 42 words, 0xffff for "the sound's own") with the
 *     SMPL page set to play slot 0x82 whole: TUN, FIN 64, BR 0, SMP 0x82,
 *     STA 0, END 120, LOP as asked, LEV 100; the rest is the track's sound;
 *   - and a note on (0x4011e1b4), a note off to stop it.
 * The trig leaves the kit as it is. The TEMPO SLC engine leaves slot 0x82
 * alone (no span), so it plays whole on a TEMPO SLC track too. */
#include <stdint.h>
#include "analog-rytm-mk2/moments.h"
#include "analog-rytm-mk2/samples.h"
#include "temposlice.h"

#define SLOT_RESET ((void (*)(uint32_t))0x4011c072)
#define SLOT_SET ((void (*)(uint32_t, const void *, int32_t, int32_t))0x4011bf8a)
#define WORD_OF ((int32_t (*)(uint32_t))0x40006ea8)       /* a parameter id's word in the message */
#define TRIG_PARAMS ((void (*)(int32_t, void *, const uint16_t *, int32_t))0x4009a954)
#define KIT_SOUND(t) ((void *)(0x42ade3f0 + 0x15c * (t)))  /* the audio side's sound of track t */
#define NOTE ((void (*)(void *))0x4011e1b4)
#define PREVIEW_SLOT 0x82
#define WORDS 42

static uint16_t words[WORDS];
static int32_t playing = -1;            /* the track auditioning, -1 none */
static int32_t follow = -1;             /* a released audition's track, its slice still
                                         * playing out: the playhead follows it */
static uint32_t base;                   /* slot 0x82's first frame in the audio */
static const int16_t *base_audio;

static void note(int32_t track, int32_t kind)
{
    int32_t m[10];
    int i;
    for (i = 0; i < 10; i++)
        m[i] = 0;
    m[0] = track;
    m[1] = 0x3c;
    if (kind == 1) {
        m[2] = 0x7f;
        m[4] = 0x20101;
    }
    m[3] = kind;                        /* 1 on, 2 off */
    m[5] = -1;
    m[8] = 0x40;
    NOTE(m);
}

void gs_audition_stop(void)
{
    follow = -1;
    if (playing >= 0) {
        note(playing, 2);
        playing = -1;
    }
}

/* the note off, as gs_audition_stop, but the playhead keeps following the
 * slice for as long as it plays out (a trig key's preview: decided
 * 2026-12-11, the sound as before) */
void gs_audition_release(void)
{
    int32_t t = playing;
    gs_audition_stop();
    follow = t;
}

static void set(uint32_t id, uint16_t v)
{
    int32_t w = WORD_OF(id);
    if (w >= 0 && w < WORDS)
        words[w] = v;
}

/* audition frames [start, end) of audio at rate on the active track (UI task):
 * 0, -1 no track */
int gs_audition(const int16_t *audio, uint32_t start, uint32_t end, uint32_t rate, int loop)
{
    int32_t t = core_current_track();
    uintptr_t a;
    int i;
    if (t < 0 || t >= GS_TRACKS || end <= start)
        return -1;
    gs_audition_stop();
    a = (uintptr_t)(audio + start) & ~(uintptr_t)0xf;
    base = (uint32_t)((a - (uintptr_t)audio) / 2);
    base_audio = audio;
    SLOT_RESET(PREVIEW_SLOT);
    SLOT_SET(PREVIEW_SLOT, (const void *)a, (int32_t)((uintptr_t)(audio + end) - a), (int32_t)rate);
    for (i = 0; i < WORDS; i++)
        words[i] = 0xffff;
    set(0x27, 0x4000);                  /* TUN */
    set(0x28, 0x4000);                  /* FIN */
    set(0x2a, 0);                       /* BR */
    set(0x29, PREVIEW_SLOT << 8);       /* SMP */
    set(0x2b, 0);                       /* STA */
    set(0x2c, 0x7800);                  /* END */
    set(0x2d, (uint16_t)(loop ? 1 << 8 : 0));   /* LOP */
    set(0x2e, 0x6400);                  /* LEV */
    TRIG_PARAMS(t, KIT_SOUND(t), words, 0);
    note(t, 1);
    playing = t;
    return 0;
}

/* the audition's play position: 1 and *frame, the frame of audio (as given
 * to gs_audition) the voice is at; 0 none playing (its slice ended, or
 * stopped) */
int gs_audition_pos(const int16_t *audio, uint32_t *frame)
{
    uint32_t p;
    int32_t t = playing >= 0 ? playing : follow;
    if (t < 0 || audio != base_audio)
        return 0;
    if (core_sample_voice_pos(t, &p) != 1) {
        if (t == follow)
            follow = -1;                /* played out */
        return 0;
    }
    *frame = base + p;
    return 1;
}
