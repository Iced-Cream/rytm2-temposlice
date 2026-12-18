/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TempoSlice: stock's GRID and STEP RECORDING, closed while the editor is
 * open and back when it closes (batch 2026-12-09, item 2-3). Built in
 * core's shape (a core candidate: a mode setter beside core-ar2's ev_mode).
 *
 * Stock 1.74's UI state (made by 0x401816f4, kept at 0x419f28d8, as
 * core-ar2's ui.c reads it): +0x161 recording allowed, +0x168 GRID
 * RECORDING, +0x169 live recording, +0x16a STEP RECORDING, +0x16c 13 words
 * (one per track) the step setter clears as it turns on. Setters:
 * 0x400362da(ui, on) GRID, 0x400363cc(ui, on) STEP (on also turns GRID on);
 * RECORD in STEP RECORDING clears +0x16a and turns GRID off (0x40036304),
 * as rec_close does. A Euclidean track's purple GRID state is the same
 * byte; its EUC setting is never touched. Live recording needs the pattern
 * playing, which the editor never opens with. */
#include <stdint.h>
#include "temposlice.h"

#define UI_STATE (*(uint8_t *volatile *)0x419f28d8u)
#define UI_ALLOWED 0x161
#define UI_GRID 0x168
#define UI_STEP 0x16a
#define UI_STEPS 0x16c
#define UI_STEPS_LEN 0x34

typedef void (*ui_set_t)(void *ui, uint32_t on);
#define GRID_SET ((ui_set_t)0x400362dau)
#define STEP_SET ((ui_set_t)0x400363ccu)

static struct {
    uint8_t grid, step;
    uint8_t steps[UI_STEPS_LEN];
} was;

void gs_rec_close(void)
{
    uint8_t *ui = UI_STATE;
    unsigned i;
    was.grid = was.step = 0;
    if (!ui || !ui[UI_ALLOWED])
        return;
    if (ui[UI_STEP]) {
        was.step = 1;
        for (i = 0; i < UI_STEPS_LEN; i++)
            was.steps[i] = ui[UI_STEPS + i];
        STEP_SET(ui, 0);
        GRID_SET(ui, 0);
    } else if (ui[UI_GRID]) {
        was.grid = 1;
        GRID_SET(ui, 0);
    }
}

void gs_rec_restore(void)
{
    uint8_t *ui = UI_STATE;
    unsigned i;
    if (ui && ui[UI_ALLOWED]) {
        if (was.step) {
            STEP_SET(ui, 1);            /* GRID on too; its track words cleared, so */
            for (i = 0; i < UI_STEPS_LEN; i++)
                ui[UI_STEPS + i] = was.steps[i];        /* each track's step comes back */
        } else if (was.grid) {
            GRID_SET(ui, 1);
        }
    }
    was.grid = was.step = 0;
}
