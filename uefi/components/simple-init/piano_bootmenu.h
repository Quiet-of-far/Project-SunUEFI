// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

void piano_bootmenu_sort(char **names);
// Takes ownership of the optional activity string returned by confd.
void piano_bootmenu_enter(void *activity);
void piano_bootmenu_row(lv_obj_t *item, bool power);
void piano_bootmenu_layout(lv_obj_t *screen, lv_obj_t *page, lv_obj_t *title,
                           lv_obj_t *timer, lv_obj_t *confirm);
