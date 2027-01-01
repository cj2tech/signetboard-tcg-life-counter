// Title page: shown when the board starts, and from Settings > Device.
// Resume (only with a game in progress), start a new game, link boards, or the settings.
#include "ui.h"
#include "theme.h"
#include "../game/session.h"
#include "../net/link.h"
#include "../net/update.h"
#include <stdio.h>
#include <string.h>

using namespace game;

LV_IMG_DECLARE(img_logo);

static lv_obj_t *s_title = nullptr, *s_details = nullptr, *s_logo, *s_bar;
static bool      s_entered = false;   // a game was opened since the board started

// Something happened in the game, or it was on the screen before.
bool ui_game_in_progress()
{
    const Game &g = session_game();
    if (s_entered || g.state().games || link_is_client() || link_started() || g.history_count() || g.turn()) return true;
    for (int i = 0; i < g.num_players(); i++)
        if (g.player(i).life != g.start_life(i)) return true;
    return false;
}

// "4 players - Commander - Turn 6", "2 players - Best of 3, 1 - 0"
static void details(char *t, size_t size)
{
    const Game &g = session_game();
    const int n = g.num_players();
    int k = g.mode() == Mode::TwoHeaded ? 0 : snprintf(t, size, "%d player%s  " LV_SYMBOL_BULLET "  ", n, n == 1 ? "" : "s");   // the mode says how many
    if (g.state().best_of_3) k += snprintf(t + k, size - k, "Best of 3, %d - %d", g.state().wins[0], g.state().wins[1]);
    else k += snprintf(t + k, size - k, "%s", ui_mode_name(g.setup()));
    if ((session_settings().turns & TURNS_ON) && g.turn()) snprintf(t + k, size - k, "  " LV_SYMBOL_BULLET "  Turn %d", g.round());
}

static void resume_cb(lv_event_t *)
{
    ui_sound_up();
    ui_title_close();
}

// 0: New Game, asks everything. Quick Play: 20 = Standard, two players, best of 3. 40 = Commander with four.
static void start(int life)
{
    if (!life) { ui_start_new(true); return; }
    Setup su;                                          // Commander, 40 life
    if (life == 20) {
        su.mode = (uint8_t)Mode::Standard;
        su.cmd_dmg = 0;
        su.best_of_3 = 1;
        su.life = 20;
    }
    ui_start_players(life == 20 ? 2 : 4, su);
}

static void confirm_cb(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_current_target(e);
    bool yes = lv_msgbox_get_active_btn(m) == 0;
    int life = (int)(intptr_t)lv_event_get_user_data(e);
    lv_msgbox_close(m);
    if (yes) start(life);
}

static void start_go(void *life) { start((int)(intptr_t)life); }

static void start_cb(lv_event_t *e)
{
    int life = (int)(intptr_t)lv_event_get_user_data(e);
    ui_sound_click();
    if (!ui_game_in_progress()) { start(life); return; }
    if (ui_people_before(start_go, (void *)(intptr_t)life)) return;      // who won it?
    ui_ask("Start new game?", "The current game is lost.", confirm_cb, (void *)(intptr_t)life);
}

static void sync_cb(lv_event_t *)
{
    ui_sound_click();
    if (session_settings().link_off) link_enable(true);
    ui_menu_open_sync();
}

static void settings_cb(lv_event_t *)
{
    ui_sound_click();
    ui_menu_open_game();
}

static lv_obj_t *wide(lv_obj_t *box, const char *icon, const char *txt, int h, lv_event_cb_t cb, int life = 0)
{
    lv_obj_t *b = theme::button(box, nullptr, lv_pct(100), h, cb, (void *)(intptr_t)life);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(b, 10, 0);
    lv_obj_set_style_radius(b, theme::rad(14), 0);
    const struct { const char *t; const lv_font_t *f; } part[2] = {{icon, &font_icons_24}, {txt, &lv_font_montserrat_24}};
    for (const auto &p : part) {
        if (!p.t) continue;
        lv_obj_t *l = theme::label(b, p.t, p.f, theme::text());
        lv_obj_remove_local_style_prop(l, LV_STYLE_TEXT_COLOR, 0);   // follows the button's
    }
    return b;
}

// A bar above the logo while a new version waits. Tapping it opens the update.
void ui_title_news()
{
    if (!s_title) return;
    if (!ui_update_bar()) {
        if (s_bar) { lv_obj_del(s_bar); s_bar = nullptr; }
    } else {
        if (!s_bar) {
            s_bar = theme::button(s_title, "", 288, 32, [](lv_event_t *) { ui_sound_click(); ui_update_open(UpdatePage::GitHub); }, nullptr);
            lv_obj_set_ext_click_area(s_bar, 6);
            lv_obj_align(s_bar, LV_ALIGN_TOP_MID, 0, 6);
            lv_obj_set_style_pad_all(s_bar, 0, 0);
            lv_obj_set_style_radius(s_bar, theme::rad(14), 0);
            lv_obj_set_style_border_width(s_bar, 2, 0);
            lv_obj_set_style_border_color(s_bar, theme::accent(), 0);
            lv_obj_set_style_text_font(lv_obj_get_child(s_bar, 0), &lv_font_montserrat_16, 0);
        }
        char t[48];
        snprintf(t, sizeof t, LV_SYMBOL_DOWNLOAD "  Update available: %s", update_news());
        lv_label_set_text(lv_obj_get_child(s_bar, 0), t);
    }
    lv_obj_align(s_logo, LV_ALIGN_TOP_MID, 0, !s_details ? 62 : s_bar ? 42 : 20);
}

lv_obj_t *ui_title_on_top()
{
    return s_title && !lv_obj_has_flag(s_title, LV_OBJ_FLAG_HIDDEN) && lv_obj_get_child(lv_layer_top(), -1) == s_title ? s_title : nullptr;
}

void ui_title_open()
{
    ui_title_close();
    ui_player_panel_close();
    ui_planes_close();
    ui_menu_close();
    s_title = lv_obj_create(lv_layer_top());
    theme::plain(s_title);
    lv_obj_set_size(s_title, 320, 480);
    theme::screen_bg(s_title);
    lv_obj_set_style_bg_opa(s_title, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_title, LV_OBJ_FLAG_CLICKABLE);

    const bool resume = ui_game_in_progress();
    lv_obj_t *logo = s_logo = lv_img_create(s_title);
    lv_img_set_src(logo, &img_logo);
    lv_obj_align(logo, LV_ALIGN_TOP_MID, 0, resume ? 20 : 62);

    lv_obj_t *box = lv_obj_create(s_title);
    theme::plain(box);
    lv_obj_set_size(box, 288, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(box, resume ? 10 : 12, 0);
    lv_obj_align(box, LV_ALIGN_BOTTOM_MID, 0, resume ? -14 : -40);
    if (resume) {
        lv_obj_t *r = wide(box, ICON_PLAY, "Resume", 70, resume_cb);
        theme::set_fill(r, theme::go());
        lv_obj_set_style_text_color(r, lv_color_white(), 0);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(r, 3, 0);
        char t[56];
        details(t, sizeof t);
        lv_obj_t *l = s_details = theme::label(r, t, &lv_font_montserrat_14, lv_color_white());
        lv_obj_set_width(l, lv_pct(100));
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
    auto pair = [&](int h) {   // two buttons side by side
        lv_obj_t *r = lv_obj_create(box);
        theme::plain(r);
        lv_obj_set_size(r, lv_pct(100), h);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(r, 10, 0);
        return r;
    };
    auto accent = [](lv_obj_t *b) {
        theme::set_fill(b, theme::accent());
        if (lv_color_brightness(theme::accent()) > 160) lv_obj_set_style_text_color(b, lv_color_black(), 0);   // reads better on yellow, gold and light blue
    };
    accent(wide(box, nullptr, "New Game", 52, start_cb, 0));
    // Quick Play: fewer questions, in a box like the ones in Settings
    lv_obj_t *q = lv_obj_create(box);
    theme::plain(q);
    lv_obj_set_size(q, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(q, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_all(q, 9, 0);
    lv_obj_set_style_pad_top(q, 7, 0);
    lv_obj_set_style_pad_row(q, 6, 0);
    lv_obj_set_style_pad_column(q, 8, 0);
    lv_obj_set_style_radius(q, theme::rad(14), 0);
    lv_obj_set_style_border_width(q, 1, 0);
    lv_obj_set_style_border_color(q, lv_color_mix(theme::text_dim(), theme::surface(), 110), 0);
    lv_obj_t *cap = theme::label(q, "QUICK PLAY", &lv_font_montserrat_14, theme::text_dim());
    lv_obj_set_width(cap, lv_pct(100));
    lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = wide(q, nullptr, i ? "Commander" : "Standard", 60, start_cb, i ? 40 : 20);
        lv_obj_set_width(b, 130);
        lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_pad_row(b, 2, 0);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_18, 0);
        lv_obj_t *l = theme::label(b, i ? "40 Life" : "20 Life Best of 3", &lv_font_montserrat_14, theme::text());
        lv_obj_remove_local_style_prop(l, LV_STYLE_TEXT_COLOR, 0);
        accent(b);
    }
    lv_obj_t *r = pair(52);
    lv_obj_t *low[2] = {wide(r, ICON_SYNC, "Sync Play", 52, sync_cb), wide(r, ICON_COG, "Settings", 52, settings_cb)};
    for (lv_obj_t *b : low) {
        lv_obj_set_width(b, 10);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_style_pad_hor(b, 4, 0);
        lv_obj_set_style_pad_column(b, 7, 0);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 1), &lv_font_montserrat_16, 0);
    }
    ui_title_news();
}

void ui_title_close()
{
    ui_start_close();
    if (!s_title) return;
    lv_obj_del(s_title);
    s_title = s_details = s_bar = nullptr;
    s_entered = true;
}

void ui_end_game()
{
    link_end_table();
    session_match(MatchStep::Off);      // the match is over too
    session_restart();
    ui_menu_close();
    ui_title_close();
    ui_link_close();
    ui_rebuild();
    s_entered = false;         // nothing to resume
    ui_title_open();
    ui_sound_down();
}

void ui_title_update()
{
    if (!s_details) return;
    char t[56];
    details(t, sizeof t);
    if (strcmp(t, lv_label_get_text(s_details))) lv_label_set_text(s_details, t);
}
void ui_title_hide(bool on)
{
    if (!s_title) return;
    if (on) lv_obj_add_flag(s_title, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(s_title, LV_OBJ_FLAG_HIDDEN);
}
bool ui_title_is_open() { return s_title; }
void ui_title_refresh() { if (s_title) { lv_obj_del(s_title); s_title = s_details = s_bar = nullptr; ui_title_open(); } }
