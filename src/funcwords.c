/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: the FUNC + push words on SMPL page 1 (batch 06, decided
 * 2026-12-18). While FUNC is held on a TEMPO SLC sound's SMPL page 1, each
 * knob whose push does something with FUNC (gs_knob_key) shows a word in
 * place of its knob, centred across the knob and its label (batch 07),
 * with its label hidden; a knob being turned (stock's "turned" mark, which
 * shows its value in place of the label) keeps its own look:
 *   A  VARI (varispeed on), or TUNE when varispeed is on already
 *   E  EDIT (the slice editor)
 *   F  TMPO (the tempo in use to the saved TEMPO)
 *   G  PRNT (quick PRINT)
 * A core_knob_faces entry (SMP's look, no dial) and a core_params entry
 * (an empty text), both ahead of smpl-machines', clear the knob; the
 * core_knob_overdraws entry draws the word. */
#include <stdint.h>
#include "analog-rytm-mk2/pages.h"
#include "analog-rytm-mk2/moments.h"
#include "analog-rytm-mk2/smpl.h"
#include "analog-rytm-mk2/screen.h"
#include "temposlice.h"

#define FIRST_REC 39                    /* the SMPL page's records, knobs A..H */
#define LAST_REC 46
#define TUN_ID 0x27                     /* A */
#define STA_ID 0x2b                     /* E */
#define END_ID 0x2c                     /* F */
#define LOP_ID 0x2d                     /* G */
#define NUMBER_LOOK 41                  /* SMP's: the value as text, no dial */
#define K_FUNC 0x80
#define WORD_DY 6                       /* the word: its bottom row this far below the knob centre */

extern uint32_t KEY_HELD(int32_t key);
extern const struct core_knob_face *smpl_face(int32_t id, void *sound);
int gs_vsp_ui_on(int t);                /* varispeed.c */

static volatile uint8_t turned[8];      /* each knob's mark at its last draw */
static volatile uint8_t compact;        /* the last knob drawn was SMPL page 2's */
static uint8_t func_was;

static int has_word(int32_t id)
{
    return id == TUN_ID || id == STA_ID || id == END_ID || id == LOP_ID;
}

/* the word shows for id now */
static int shown(int32_t id)
{
    int t;
    if (!has_word(id) || compact || turned[id - FIRST_REC] || core_face_dst || !KEY_HELD(K_FUNC))
        return 0;
    t = core_current_track();
    return t >= 0 && t < GS_TRACKS && smpl_track_machine(t) == &gs_machine && !gs_editor_is_open();
}

static const char *word(int32_t id)
{
    switch (id) {
    case TUN_ID:
        return gs_vsp_ui_on(core_current_track()) ? "TUNE" : "VARI";
    case STA_ID:
        return "EDIT";
    case END_ID:
        return "TMPO";
    default:
        return "PRNT";
    }
}

/* core_knob_draws: note each knob's turned mark; never answers */
int gs_fw_knob_draw(int32_t id, int32_t *value, int32_t *locked, int32_t *turned_)
{
    (void)value;
    (void)locked;
    if (id >= FIRST_REC && id <= LAST_REC)
        turned[id - FIRST_REC] = *turned_ != 0;
    return 0;
}

/* core_knob_overdraws: which page the knobs are on, and the word, centred
 * across the knob and its label (batch 07, decided 2026-12-18); the face
 * draws nothing there (SMP's look with an empty text) */
void gs_fw_overdraw(void *gfx, int32_t cx, int32_t cy, int32_t id, int32_t compact_, int32_t locked)
{
    (void)locked;
    compact = compact_ != 0;
    if (shown(id))
        core_text_draw(gfx, CORE_FONT_MAIN, cx, cy - WORD_DY, CORE_ALIGN_CENTRE, word(id));
}

static const struct core_knob_face *face_of(int32_t id, void *sound)
{
    static struct core_knob_face f[4];
    const struct core_knob_face *sf;
    struct core_knob_face *w;
    if (!shown(id) || !(sf = smpl_face(id, sound)))
        return 0;
    w = &f[id == TUN_ID ? 0 : id - STA_ID + 1];
    *w = *sf;
    w->label = "";                      /* the label hidden */
    w->look = NUMBER_LOOK;
    w->ui = 0;                          /* LEN's own UI record would keep its dial */
    return w;
}

const struct core_knob_faces gs_fw_faces = {TUN_ID, LOP_ID, face_of};

static int text_of(struct core_text *t)
{
    if (!shown(t->id))
        return CORE_TEXT_PASS;
    t->buf[0] = 0;                      /* gs_fw_overdraw draws the word */
    return CORE_TEXT_DONE;
}

const struct core_param gs_fw_params = {TUN_ID, LOP_ID, 0, 0, text_of};

/* ev_tick (from gs_machine_tick): the page redrawn when FUNC goes down or up */
void gs_fw_tick(void)
{
    uint8_t f = KEY_HELD(K_FUNC) != 0;
    if (f != func_was) {
        func_was = f;
        gs_vsp_redraw();
    }
}
