// SPDX-License-Identifier: LGPL-3.0-or-later
// Product menu presentation; OS/reset actions stay with the resident core.
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "confd.h"
#include "gui.h"
#include "gui/activity.h"
#include "gui/filepicker.h"
#include "gui/msgbox.h"
#include "piano_bootmenu.h"

static int compare_entries(const void *left, const void *right) {
    const char *a = *(const char *const *)left;
    const char *b = *(const char *const *)right;
    int64_t a_order = confd_get_integer_dict("boot.configs", a, "order", 1000);
    int64_t b_order = confd_get_integer_dict("boot.configs", b, "order", 1000);
    if (a_order != b_order) return a_order < b_order ? -1 : 1;
    return strcmp(a, b);
}

void piano_bootmenu_sort(char **names) {
    size_t count = 0;
    if (!names) return;
    while (names[count]) ++count;
    qsort(names, count, sizeof(*names), compare_entries);
}

static char selected_file[PATH_MAX];
static bool boot_file_pending;

static void start_selected_file(void *unused) {
    (void)unused;
    // The picker queues its back task after its callback. Defer one more
    // async slice so the new confirmation isn't mistaken for the picker.
    if (boot_file_pending) {
        boot_file_pending = false;
        lv_async_call(start_selected_file, NULL);
        return;
    }
    guiact_start_activity_by_name("uefi-app-start", selected_file);
}

static bool select_boot_file(bool ok, const char **paths, uint16_t count, void *unused) {
    (void)unused;
    bool selected = ok && count == 1 && paths && paths[0];
    if (selected) {
        size_t bytes = strlen(paths[0]);
        if (bytes < 4 || bytes >= sizeof(selected_file) || strcasecmp(paths[0] + bytes - 4, ".efi")) {
            msgbox_alert("Please select an EFI boot file (.efi).");
            free((void *)paths);
            return true;
        }
        memcpy(selected_file, paths[0], bytes + 1);
    }
    free((void *)paths);
    // Start on the next GUI slice, after the picker has scheduled its close.
    if (selected) { boot_file_pending = true; lv_async_call(start_selected_file, NULL); }
    return false;
}

static void pick_boot_file(void *unused) {
    (void)unused;
    struct filepicker *picker = filepicker_create(select_boot_file, "Boot from file");
    filepicker_set_max_item(picker, 1);
}

void piano_bootmenu_enter(void *data) {
    char *activity = data;
    gui_screen_init();
    gui_draw();
    if (activity && *activity) {
        if (!strcmp(activity, "boot-file")) lv_async_call(pick_boot_file, NULL);
        else guiact_start_activity_by_name(activity, NULL);
    }
    free(activity);
}

#define SATURN_MENU
#include "ProductSplashAssets.h"

static void draw_mask(lv_draw_ctx_t *ctx, const SATURN_MASK *mask, int x, int y,
                      int width, int height, bool mirror) {
    const unsigned char *data = mask->Runs;
    lv_draw_rect_dsc_t paint;
    lv_draw_rect_dsc_init(&paint);
    for (int row = 0; row < mask->Height; ++row) {
        int top = y + row * height / mask->Height;
        int bottom = y + (row + 1) * height / mask->Height - 1;
        if (top > ctx->clip_area->y2) break;
        for (int column = 0; column < mask->Width;) {
            int run = *data++;
            int count = run & 15;
            if (!count) count = *data++;
            int start = mirror ? mask->Width - column - count : column;
            column += count;
            if (run < 16 || bottom < ctx->clip_area->y1 || bottom < top) continue;
            lv_area_t area = {x + start * width / mask->Width, top,
                              x + (start + count) * width / mask->Width - 1, bottom};
            if (area.x1 > area.x2 || !_lv_area_is_on(&area, ctx->clip_area)) continue;
            paint.bg_color = lv_color_hex((run >> 4) * 0x111111);
            lv_draw_rect(ctx, &paint, &area);
        }
    }
}

static void draw_backdrop(lv_event_t *event) {
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    int mark = gui_h * 158 / 1068;
    draw_mask(ctx, &SaturnMark, (gui_w - mark) / 2, gui_h * 50 / 1068,
              mark, mark * SaturnMark.Height / SaturnMark.Width, false);
    if (gui_w < gui_h) return;
    int wing = gui_w * 16 / 100;
    int height = wing * SaturnWing.Height / SaturnWing.Width;
    int y = (gui_h - height) / 2;
    draw_mask(ctx, &SaturnWing, gui_w / 50, y, wing, height, false);
    draw_mask(ctx, &SaturnWing, gui_w - gui_w / 50 - wing, y, wing, height, true);
}

static void draw_selection(lv_event_t *event) {
    lv_obj_t *item = lv_event_get_target(event);
    if (!(lv_obj_get_state(item) & (LV_STATE_FOCUSED | LV_STATE_PRESSED))) return;
    lv_area_t box;
    lv_obj_get_coords(item, &box);
    int mid = (box.y1 + box.y2) / 2;
    int bevel = lv_area_get_height(&box) * 5 / 18;
    lv_point_t points[] = {
        {box.x1, mid}, {box.x1 + bevel, box.y1}, {box.x2 - bevel, box.y1},
        {box.x2, mid}, {box.x2 - bevel, box.y2}, {box.x1 + bevel, box.y2}
    };
    lv_draw_rect_dsc_t paint;
    lv_draw_rect_dsc_init(&paint);
    paint.bg_color = lv_color_white();
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    lv_draw_polygon(ctx, &paint, points, 6);
    lv_draw_line_dsc_t stripe;
    lv_draw_line_dsc_init(&stripe);
    stripe.width = 3;
    stripe.color = lv_color_hex(0xf0f0f0);
    int height = box.y2 - box.y1;
    for (int x = box.x1 + bevel; x + height < box.x2 - bevel; x += 14) {
        lv_point_t a = {x, box.y2}, b = {x + height, box.y1};
        lv_draw_line(ctx, &stripe, &a, &b);
    }
}

void piano_bootmenu_row(lv_obj_t *item, bool power) {
    lv_obj_remove_style_all(item);
    lv_obj_set_size(item, lv_pct(100), gui_h * (power ? 80 : 72) / 1068);
    lv_obj_set_style_pad_hor(item, gui_w / 40, 0);
    lv_obj_set_style_text_font(item, gui_font_small, 0);
    lv_obj_set_style_text_color(item, lv_color_hex(0xd4d4d6), 0);
    lv_obj_set_style_text_color(item, lv_color_black(), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(item, lv_color_black(), LV_STATE_PRESSED);
    lv_obj_set_style_border_side(item, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(item, 1, 0);
    lv_obj_set_style_border_color(item, lv_color_hex(0x29292b), 0);
    lv_obj_add_event_cb(item, draw_selection, LV_EVENT_DRAW_MAIN, NULL);
}

void piano_bootmenu_layout(lv_obj_t *screen, lv_obj_t *page, lv_obj_t *title,
                           lv_obj_t *timer, lv_obj_t *confirm) {
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(screen, 0, 0);
    lv_obj_set_style_text_color(screen, lv_color_white(), 0);
    lv_obj_add_event_cb(screen, draw_backdrop, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_set_size(page, lv_pct(gui_w >= gui_h ? 54 : 92), lv_pct(62));
    lv_obj_set_style_pad_all(page, 0, 0);
    lv_obj_set_style_pad_row(page, 0, 0);
    lv_obj_set_style_radius(page, 0, 0);
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_align(page, LV_ALIGN_CENTER, 0, gui_h / 80);
    lv_obj_set_style_text_font(title, gui_font_small, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, gui_h * 16 / 100);
    lv_obj_set_style_text_color(timer, lv_color_hex(0xababab), 0);
    lv_obj_align(timer, LV_ALIGN_BOTTOM_MID, 0, gui_h * 11 / 100);
    lv_obj_remove_style_all(confirm);
    lv_obj_set_size(confirm, lv_pct(60), gui_h / 12);
    lv_obj_align(confirm, LV_ALIGN_BOTTOM_MID, 0, gui_h / 50);
    lv_obj_set_style_text_font(confirm, gui_font_small, 0);
    lv_obj_set_style_text_color(confirm, lv_color_hex(0xc5c5c5), 0);
    lv_obj_set_style_text_color(confirm, lv_color_white(), LV_STATE_FOCUSED);
    lv_obj_set_style_border_side(confirm, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(confirm, 3, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(confirm, lv_color_white(), LV_STATE_FOCUSED);
}
