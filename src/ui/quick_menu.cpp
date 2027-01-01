// Quick menu: hold the menu button, slide to a page, lift to open it.
// A ring around the button, or a fan above it where the button is near the edge.
// Lifting on the button itself closes it.
#include "ui.h"
#include "theme.h"
#include "../game/session.h"
#include <math.h>

static constexpr int N = 8;                       // the menu's first tabs: all but Wi-Fi and Update
static constexpr int D = 54, GROW = 4, DEAD = 34; // size of an item, how much the picked one grows by, and no pick this close to the middle
static constexpr int RING_R = 108, FAN_R = 130;

static lv_obj_t   *s_layer, *s_box, *s_item[N], *s_name;
static lv_timer_t *s_timer;
static lv_point_t  s_mid, s_last;
static bool        s_fan;
static lv_obj_t   *s_over[2];                     // the button and its outline: over the dimmed game meanwhile
static int         s_index[2];                    // where they were
static int         s_pick;

bool ui_quick_is_open() { return s_layer != nullptr; }

static lv_point_t at(int i)
{
    const float a = s_fan ? (float)M_PI * (1 - i / (N - 1.0f)) : (float)M_PI * (0.5f - 2.0f * i / N);
    const int room = lv_obj_get_height(s_box) - s_mid.y - (D + GROW) / 2 - 2;
    const float r = s_fan ? FAN_R : LV_MIN(RING_R, room);
    return {(lv_coord_t)lroundf(s_mid.x + r * cosf(a)), (lv_coord_t)lroundf(s_mid.y - r * sinf(a))};
}

static void look(int i, bool on)
{
    lv_obj_t *b = s_item[i];
    const lv_point_t p = at(i);
    const int d = on ? D + GROW : D;
    ui_rot_dirty(b);
    lv_obj_set_size(b, d, d);
    lv_obj_set_pos(b, p.x - d / 2, p.y - d / 2);
    if (on) lv_obj_add_state(b, LV_STATE_CHECKED); else lv_obj_clear_state(b, LV_STATE_CHECKED);
    lv_obj_update_layout(b);
    ui_rot_dirty(b);
}

static void pick(int i)
{
    if (i == s_pick) return;
    if (s_pick >= 0) look(s_pick, false);
    if (i >= 0) { look(i, true); ui_sound_click(); }
    s_pick = i;
    lv_label_set_text(lv_obj_get_child(s_name, 0), i < 0 ? "Slide to open" : ui_menu_tab_name(i));
    ui_rot_dirty(s_name);
}

static int under(lv_point_t p)
{
    const int dx = p.x - s_mid.x, dy = s_mid.y - p.y;
    if (dx * dx + dy * dy < DEAD * DEAD) return -1;
    const float a = atan2f(dy, dx);               // 0 right, up is positive
    if (!s_fan) return ((int)lroundf((0.5f - a / (float)M_PI) * N / 2) + N) % N;
    if (a < 0) return dy < -DEAD ? -1 : dx < 0 ? 0 : N - 1;
    return (int)lroundf((1 - a / (float)M_PI) * (N - 1));
}

void ui_quick_close()
{
    if (!s_layer) return;
    lv_timer_del(s_timer);
    ui_rot_dirty(s_box);
    lv_obj_del(s_box);
    for (int i = 0; i < 2; i++) if (s_over[i]) lv_obj_move_to_index(s_over[i], s_index[i]);
    lv_obj_del(s_layer);
    s_layer = s_box = nullptr;
}

// Follows the finger by itself: the turned game screen does not pass moves on.
static void tick(lv_timer_t *)
{
    lv_indev_t *in = lv_indev_get_next(nullptr);
    if (ui_locked()) { ui_quick_close(); return; }
    if (in->proc.state == LV_INDEV_STATE_PRESSED) {
        lv_indev_get_point(in, &s_last);
        pick(under(ui_game_point(s_last)));
        return;
    }
    const int i = s_pick;
    ui_quick_close();
    if (i >= 0) ui_menu_open(i);
}

void ui_quick_open()
{
    if (s_layer) return;
    const lv_point_t mid = ui_menu_button_pos();  // in the turned screen, if it is
    lv_obj_t *base = ui_game_base();
    s_layer = lv_obj_create(lv_layer_top());      // also keeps the game's own questions waiting
    theme::plain(s_layer);
    lv_obj_set_size(s_layer, lv_pct(100), lv_pct(100));
    s_over[0] = ui_net_outline();
    s_over[1] = ui_menu_button();
    for (int i = 0; i < 2; i++) if (s_over[i]) s_index[i] = lv_obj_get_index(s_over[i]);
    s_box = lv_obj_create(base ? base : lv_scr_act());
    theme::plain(s_box);
    lv_obj_set_size(s_box, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_box, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_box, LV_OPA_60, 0);
    lv_obj_update_layout(s_box);
    s_mid = mid;
    s_fan = lv_obj_get_height(s_box) - mid.y < 86 + D / 2;
    s_pick = -1;

    for (lv_obj_t *o : s_over) if (o) lv_obj_move_foreground(o);

    for (int i = 0; i < N; i++) {
        lv_obj_t *b = s_item[i] = theme::button(s_box, ui_menu_tab_icon(i), D, D, nullptr, nullptr);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &font_icons_24, 0);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        if (!theme::gold_trim()) {
            lv_obj_set_style_border_width(b, 2, 0);
            lv_obj_set_style_border_color(b, theme::accent(), 0);
        }
        look(i, false);
    }

    s_name = lv_obj_create(s_box);                // above the items, where the hand doesn't hide it
    theme::plain(s_name);
    lv_obj_set_size(s_name, 180, 36);
    lv_obj_set_style_radius(s_name, theme::rad(10), 0);
    lv_obj_set_style_bg_color(s_name, theme::surface(), 0);
    lv_obj_set_style_bg_opa(s_name, LV_OPA_COVER, 0);
    theme::trim(s_name);
    lv_obj_center(theme::label(s_name, "Slide to open", &lv_font_montserrat_20, theme::text()));
    lv_obj_set_pos(s_name, mid.x - 90, LV_MAX(4, at(s_fan ? N / 2 : 0).y - D / 2 - 46));
    ui_rot_dirty(s_box);

    lv_indev_get_point(lv_indev_get_next(nullptr), &s_last);
    s_timer = lv_timer_create(tick, 15, nullptr);
}
