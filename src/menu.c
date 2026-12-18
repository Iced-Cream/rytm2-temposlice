/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: the TEMPO SLC menu (design doc, "TempoSlice menu", decided
 * 2026-12-07; MANAGE SLICES dropped 2026-12-08 with the slot-indexed table).
 *
 *   SOUND SETTINGS > TEMPOSLICE   a row below SMPL MACH (core_sound_rows),
 *                                 on every sound; opens the submenu
 *   TMPOSLICE                     stock's checkbox menu view (core's
 *                                 core_submenu_open), with SOUND SETTINGS'
 *                                 art (0x419f11d0, its ctor's icon)
 *     SLICE EDITOR                the editor on the sound's sample
 *     AUTO-DETECT                 a checkbox in the global slot: the editor
 *                                 runs DETECT as it opens on a sample with
 *                                 no kept list
 *
 * Slices leave only when their slot is cleared or gets another file
 * (table.c); stock's SAMPLES loads, previews and clears. */
#include <stdint.h>
#include "analog-rytm-mk2/samples.h"
#include "analog-rytm-mk2/machines.h"
#include "analog-rytm-mk2/moments.h"
#include "analog-rytm-mk2/settings.h"
#include "analog-rytm-mk2/smpl.h"
#include "analog-rytm-mk2/store.h"
#include "temposlice.h"

typedef uint32_t u32;

#define NEW ((void *(*)(unsigned))0x40082a40)
#define FN_MGR 0x4019411au               /* std::function's manager for a plain pointer */
#define SP_RELEASE ((void (*)(void *))0x40170bd8)     /* (&ctrl) */
#define STR_NEW ((void (*)(void *, const char *, void *))0x401bcff0)
#define STR_DEL ((void (*)(void *))0x401bb540)
#define BLIT ((void (*)(void *, const void *, int, int, int))0x400716e0)
#define CHECKBOXES (*(const char *const *)0x419f0910)  /* two Bitmaps, 0x1c bytes each: empty, ticked
                                                         * (MIDI CONFIG > SYNC's rows, 0x4004a110) */
#define SETUP_ART ((const void *)0x419f11d0)           /* SOUND SETTINGS' art (its ctor, 0x400eef62) */

#define VIEW_DIRTY ((void (*)(void *))0x40078580)       /* (view + 0x38) */
#define CONFIRM_NEW ((void (*)(void *, unsigned, void *, void *, void *))0x4006e478)
#define CONFIRM_SIZE 0x7c
#define CONFIRM_SP ((void (*)(void *, void *))0x401a650c)   /* (&ctrl, window) */
#define SHOW ((void (*)(void *, void *, int))0x40079462)    /* (controller, &sp, 0) */
#define FONT_LIST 0x4027aa28u


struct fn {
    void *functor[2];
    unsigned mgr;
    void *inv;
};

/* ---- AUTO-DETECT ---- */

/* one bit in the global slot in use (batch after GS84, decided
 * 2026-12-08): it follows and saves with the GLOBAL slot; stored 0 is
 * ticked, so a slot with no mod data reads ticked */
STORE_FIELD(gs_nodetect);
#define GLOBAL_IN_USE (*(const volatile int32_t *)0x413189af)   /* stock's global slot, 0..3
                                                                  * (read as at 0x40099c84) */

static unsigned global_slot(void)
{
    unsigned g = (unsigned)GLOBAL_IN_USE;
    return g < 4 ? g : 0;
}

int gs_auto_detect(void)
{
    return core_store_get(STORE(gs_nodetect), 0, global_slot()) == 0;
}

static void auto_set(int on)
{
    core_store_set(STORE(gs_nodetect), 0, global_slot(), on ? 0 : 1);
}

/* stock's confirm window (two lines; YES or NO calls the functor with the
 * answer) pushed on the view controller ctrl, as MANAGE PROJECTS' delete
 * (0x40053696, with its menu view's +0x64) */
static void *confirm_on(void *ctrl, const char *line1, const char *line2, struct fn *cb)
{
    void *a, *b, *win;
    unsigned sp[2] = {0, 0};
    STR_NEW(&a, line1, 0);
    STR_NEW(&b, line2, 0);
    win = NEW(CONFIRM_SIZE);
    CONFIRM_NEW(win, FONT_LIST, &a, &b, cb);
    sp[0] = (unsigned)win;
    CONFIRM_SP(&sp[1], win);
    SHOW(ctrl, sp, 0);
    if (sp[1])
        SP_RELEASE(&sp[1]);
    STR_DEL(&b);
    STR_DEL(&a);
    return win;
}

/* the same from anywhere, given the view controller (ev_tick's ctrl):
 * done(1) on YES, done(0) on NO. Not a page view's +0x64: on a parameter
 * page that word is not the controller, and pushing there froze the UI
 * (GS71, FUNC + push of F with EUC off) */
void gs_cf_answer(void **f, int yes);   /* the functor's call: f[0] is done */

void gs_cf_answer(void **f, int yes)
{
    ((void (*)(int))f[0])((yes & 0xff) != 0);
}

void *gs_confirm(void *ctrl, const char *line1, const char *line2, void (*done)(int yes))
{
    struct fn cb = {{(void *)done, 0}, FN_MGR, (void *)gs_cf_answer};
    return ctrl ? confirm_on(ctrl, line1, line2, &cb) : 0;
}

/* LOAD (the editor's YES once saved on a sample the sound
 * doesn't play): the current track's sound plays slot, switched to
 * TEMPO SLC if it runs another SMPL machine (decided 2026-12-07) */
void gs_load_slot(int slot)
{
    int t = core_current_track();
    if (t < 0 || t >= GS_TRACKS || slot < 1 || slot > 127)
        return;
    if (smpl_track_machine(t) != &gs_machine)
        smpl_choose(t, &gs_machine);
    core_param_set(t, GS_SMP_INDEX, slot << 8, 0);
}

static int nothing(void)
{
    return 0;
}

/* ---- the TEMPO SLC submenu ---- */

static void editor_select(void **f)
{
    (void)f;
    gs_editor_open();
}

static void auto_select(void **f)
{
    auto_set(!gs_auto_detect());
    VIEW_DIRTY((char *)*f + 0x38);
}

static int auto_change(void **f, void *item, int32_t delta)
{
    (void)item;
    if (delta)
        auto_set(delta > 0);
    VIEW_DIRTY((char *)*f + 0x38);
    return 0;
}

/* the checkbox, as stock's (0x4004a110): its bitmap at x + 11 */
static void auto_draw(void **f, void *item, void *canvas, int x, int y)
{
    (void)f;
    (void)item;
    BLIT(canvas, CHECKBOXES + (gs_auto_detect() ? 0x1c : 0), x + 11, y, 0);
}

static void plain_draw(void **f, void *item, void *canvas, int x, int y)
{
    (void)f; (void)item; (void)canvas; (void)x; (void)y;
}

const char gs_t_editor[] = "SLICE EDITOR", gs_t_auto[] = "AUTO-DETECT";
extern void gs_sub_editor_label(void), gs_sub_auto_label(void);   /* menu.s */

/* core_submenu's rows are pointers to rows, each core_additem's four
 * callbacks (label, select, draw, change): submenu.s hands each pointer to
 * core_additem (GS59 crashed with the callbacks listed flat) */
static const void *const row_editor[4] = {
    (const void *)gs_sub_editor_label, (const void *)editor_select, (const void *)plain_draw, (const void *)nothing};
static const void *const row_auto[4] = {
    (const void *)gs_sub_auto_label, (const void *)auto_select, (const void *)auto_draw, (const void *)auto_change};
static const void *const sub_rows[] = {row_editor, row_auto};

static struct core_submenu sub = {"TMPOSLICE", sub_rows, 2, SETUP_ART, {0, 0, 0}};

/* the TEMPOSLICE row's press: the functor's first word is the sound setup
 * view (gs_row_menu) */
void gs_menu_open(void **f)
{
    core_submenu_open(*f, &sub);
}
