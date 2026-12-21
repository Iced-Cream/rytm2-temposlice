/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host stand-in for smpl-machines 0.8's smpl.h, the tempo calls only (tests/table_test.c). */
#include <stdint.h>
struct smpl_machine;
uint32_t smpl_slot_tempo(int32_t slot);
int smpl_slot_tempo_set(int32_t slot, uint32_t tempo);
int smpl_tempo_kept(void);
void smpl_wake(void);
const struct smpl_machine *smpl_sound_machine(const void *sound);
