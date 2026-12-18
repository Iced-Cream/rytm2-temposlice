/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: a row in the sound setup menu, through core's core_sound_rows
 * (design doc, "TempoSlice menu"):
 *   TEMPOSLICE    on every sound, below SMPL MACH; YES opens the TEMPO SLC
 *                 submenu (menu.c), its parent the sound setup view, which
 *                 the press functor carries in its first word
 * The rows are stock's 0x54-byte menu items (0x40072fbc), as smpl-machines'
 * SMPL MACH row is; the press functor is called as SETTINGS rows' are
 * (core-ar2's core_setting_add), with the functor's address. */
#include <stdint.h>
#include "analog-rytm-mk2/moments.h"
#include "temposlice.h"

struct functor {
    void *data[2];
    void *manager;
    void *invoker;
};

#define NEW ((uint32_t (*)(uint32_t))0x400827c4)          /* operator new; answers in %d0 */
#define ROW_INIT ((void (*)(void *, struct functor *, struct functor *, struct functor *, \
                            struct functor *, int32_t, int32_t))0x40072fbc)
#define MGR_LABEL ((void *)0x400ee470)
#define MGR_DRAW ((void *)0x400ee4c2)
#define MGR_TURN ((void *)0x400ee514)
#define MGR_PLAIN ((void *)0x4019411a)                     /* std::function's manager for a plain pointer */

extern char gs_row_menu_label_s[];     /* rows.s */
const char gs_row_menu_text[] = "TEMPOSLICE";
void gs_menu_open(void **f);            /* menu.c */

static void nothing_draw(void *f, void *row, void *ctx, int32_t x, int32_t y)
{
    (void)f; (void)row; (void)ctx; (void)x; (void)y;
}

static void nothing_turn(void *f, void *row, int32_t delta)
{
    (void)f; (void)row; (void)delta;
}

static void *make(struct functor *label, struct functor *press, struct functor *draw, struct functor *turn)
{
    uint32_t row = NEW(0x54);
    if (row)
        ROW_INIT((void *)row, label, press, draw, turn, -1, 8);
    return (void *)row;
}

/* core_sound_rows entries, in order, as the menu is built (at boot) */
void *gs_row_menu(void *view)
{
    struct functor label = {{0, 0}, MGR_LABEL, gs_row_menu_label_s};
    struct functor press = {{view, 0}, MGR_PLAIN, (void *)gs_menu_open};
    struct functor draw = {{0, 0}, MGR_DRAW, (void *)nothing_draw};
    struct functor turn = {{0, 0}, MGR_TURN, (void *)nothing_turn};
    return make(&label, &press, &draw, &turn);
}
