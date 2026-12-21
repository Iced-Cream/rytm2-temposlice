/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host stand-in for the SDK's store.h: only what table.c uses (tests/table_test.c). */
#include <stdint.h>
#define STORE_FIELD(sym) extern char sym[]
#define STORE(sym) ((unsigned)(uintptr_t)(sym))
unsigned core_store_get_at(unsigned field, void *item, int index, unsigned element);
void core_store_set_at(unsigned field, void *item, int index, unsigned element, unsigned value);
int core_store_guarded(void);
void core_project_edited(void);
