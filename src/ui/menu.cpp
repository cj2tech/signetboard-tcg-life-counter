// Main menu: new game (format, players), view mode, history with undo, and
// device settings. Opens upright over the whole screen.
#include "ui.h"
#include "theme.h"
#include "touch_guard.h"
#include "trackers.h"
#include "../game/session.h"
#include "../net/link.h"
#include "../net/update.h"
#include "../hal/audio.h"
#include "../hal/screen.h"
#include <stdio.h>
#include <string.h>

using namespace game;

static lv_obj_t *s_menu;
static lv_obj_t *s_hist_list;
static lv_obj_t *s_fmt_btns[4], *s_custom, *s_next_lbl;
static lv_obj_t *s_players_dd, *s_view_lbl;   // Basic settings
static lv_obj_t *s_bat_lbl, *s_bat_fill;   // Device tab: battery bar
static lv_timer_t *s_bat_timer;
static uint8_t   s_pending_players;

// ---------------------------------------------------------------- helpers

// A titled box around one group of settings (user). Its controls go in the
// object this returns; they have SECTION_W pixels.
static constexpr int SECTION_PAD = 7, SECTION_W = 300 - 2 * (SECTION_PAD + 1);
lv_obj_t *ui_section(lv_obj_t *page, const char *title)
{
    lv_obj_t *box = lv_obj_create(page);
    theme::plain(box);
    lv_obj_set_size(box, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(box, 6, 0);
    lv_obj_set_style_pad_hor(box, SECTION_PAD, 0);
    lv_obj_set_style_pad_ver(box, 8, 0);
    lv_obj_set_style_radius(box, theme::rad(12), 0);
    lv_obj_set_style_bg_color(box, theme::bg(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_color(box, lv_color_mix(theme::text_dim(), theme::surface(), 110), 0);
    theme::label(box, title, &lv_font_montserrat_14, theme::text_dim());
    return box;
}

static lv_obj_t *section(lv_obj_t *page, const char *title) { return ui_section(page, title); }

lv_obj_t *ui_row(lv_obj_t *parent, int h)
{
    lv_obj_t *r = lv_obj_create(parent);
    theme::plain(r);
    lv_obj_set_size(r, lv_pct(100), h);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 8, 0);
    return r;
}

static lv_obj_t *row(lv_obj_t *parent, int h) { return ui_row(parent, h); }

static void style_btnm(lv_obj_t *m)
{
    touch_guard(m);
    lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(m, 0, 0);
    lv_obj_set_style_pad_all(m, 0, 0);
    lv_obj_set_style_pad_gap(m, 6, 0);
    lv_obj_set_style_bg_color(m, theme::surface_hi(), LV_PART_ITEMS);
    theme::trim(m, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, theme::accent(), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(m, theme::text(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(m, theme::on_accent(), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_text_font(m, &lv_font_montserrat_18, LV_PART_ITEMS);
    lv_obj_set_style_radius(m, theme::rad(10), LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(m, 0, LV_PART_ITEMS);
}

static const char *stat_name(uint8_t st)
{
    switch ((Stat)st) {
    case Stat::Life:   return "Life";
    case Stat::Poison: return "Poison";
    case Stat::CmdDmg: return "Cmdr dmg";
    default: break;
    }
    const TrackerInfo *ti = tracker_for((Stat)st);
    return ti ? ti->name : "?";
}

// ---------------------------------------------------------------- history

static void fill_history()
{
    if (!s_hist_list) return;
    lv_obj_clean(s_hist_list);
    const Game &g = session_game();
    if (g.history_count() == 0) {
        theme::label(s_hist_list, "No changes yet.", &lv_font_montserrat_16, theme::text_dim());
        return;
    }
    for (int i = 0; i < g.history_count(); i++) {
        const Entry *e = g.history_at(i);
        lv_obj_t *r = row(s_hist_list, 30);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *dot = lv_obj_create(r);
        theme::plain(dot);
        lv_obj_set_size(dot, 10, 10);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, theme::player(g.player(e->player).color), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);

        char buf[64];
        if (e->stat == (uint8_t)Stat::Dungeon) {
            const char *who = g.player(e->player).name;
            const DungeonRoom *to = dungeon_room((uint8_t)e->after);
            const Dungeon *from_d = dungeon(dungeon_of(e->source));
            if (e->hit_life)       snprintf(buf, sizeof(buf), "%s  completed %s", who, from_d ? from_d->name : "a dungeon");
            else if (!to)          snprintf(buf, sizeof(buf), "%s  left %s", who, from_d ? from_d->name : "the dungeon");
            else if (!e->source)   snprintf(buf, sizeof(buf), "%s  entered %s", who, dungeon(dungeon_of((uint8_t)e->after))->name);
            else                   snprintf(buf, sizeof(buf), "%s  dungeon: %s", who, to->name);
        } else if (e->stat == (uint8_t)Stat::Plane) {
            lv_obj_set_style_bg_color(dot, theme::accent(), 0);   // the whole table's
            const int a = e->after & 0xFF, b = e->after >> 8 & 0xFF;
            if (e->after == -1 || a >= PLANE_COUNT) snprintf(buf, sizeof(buf), "Plane cards put on the bottom");
            else if (b < PLANE_COUNT) snprintf(buf, sizeof(buf), "Planes: %s, %s", PLANE_CARDS[a].name, PLANE_CARDS[b].name);
            else snprintf(buf, sizeof(buf), "%s: %s", plane_is_phenomenon(a) ? "Phenomenon" : "Plane", PLANE_CARDS[a].name);
        } else if (e->stat == (uint8_t)Stat::Bounty) {
            const char *name = BOUNTY_CARDS[(e->after & 0xFF) % BOUNTY_COUNT].name;
            if (e->delta == BOUNTY_CLAIM) snprintf(buf, sizeof(buf), "%s  claimed %s", g.player(e->player).name, name);
            else {
                lv_obj_set_style_bg_color(dot, theme::accent(), 0);
                if (e->after >> 8 > 1) snprintf(buf, sizeof(buf), "Bounty unclaimed: level %d", e->after >> 8);
                else snprintf(buf, sizeof(buf), "Bounty: %s", name);
            }
        } else if (e->stat == (uint8_t)Stat::Scheme) {
            const char *name = e->after >= 0 && e->after < SCHEME_COUNT ? SCHEME_CARDS[e->after].name : "";
            snprintf(buf, sizeof(buf), e->delta == SCHEME_NEXT ? "%s  scheme: %s" : "%s  abandoned %s", ui_side_name(e->player), name);
        } else if (e->stat == (uint8_t)Stat::Role) {
            if (e->hit_life) snprintf(buf, sizeof(buf), "%s  took the crown from %s", g.player(e->player).name, g.player(e->source).name);
            else snprintf(buf, sizeof(buf), "%s  the King fell", g.player(e->player).name);
        } else if (e->stat == (uint8_t)Stat::Turn) {
            if (e->after) snprintf(buf, sizeof(buf), "Turn %d:  %s", g.round_of(e->after), ui_side_name(e->player));
            else snprintf(buf, sizeof(buf), "Turn tracker reset");
        } else if (is_holder((Stat)e->stat)) {
            const char *what = e->stat == (uint8_t)Stat::Monarch ? "the monarch" : "the initiative";
            if (e->delta > 0 && e->source != NOBODY)
                snprintf(buf, sizeof(buf), "%s  took %s from %s", g.player(e->player).name, what, g.player(e->source).name);
            else
                snprintf(buf, sizeof(buf), "%s  %s %s", g.player(e->player).name,
                         e->delta > 0 ? (e->stat == (uint8_t)Stat::Monarch ? "became" : "took") : "gave up", what);
        } else if (e->stat == (uint8_t)Stat::CmdDmg)
            snprintf(buf, sizeof(buf), "%s  %s %+d (%s)", g.player(e->player).name, stat_name(e->stat),
                     e->delta, g.player(e->source).name);
        else
            snprintf(buf, sizeof(buf), "%s  %s %+d  = %d", g.player(e->player).name, stat_name(e->stat), e->delta, e->after);
        lv_obj_t *l = theme::label(r, buf, &lv_font_montserrat_14, i == 0 ? theme::text() : theme::text_dim());
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(l, 1);
    }
}

static void hist_undo_cb(lv_event_t *)
{
    if (session_undo()) {
        ui_sound_down();
        ui_refresh_all();
        fill_history();
    }
}

// ---------------------------------------------------------------- game tab

// The mode and its options are for the next new game (session_setup()); a line
// says so while they differ from the game that is on.
static void mode_picked();
static void page_again() { lv_async_call([](void *) { mode_picked(); }, nullptr); }   // from one of its own buttons
static void custom_open(int16_t *life, const char *title);

static bool s_match_sent;
static void refresh_next()
{
    const Setup su = setup_for(session_setup(), session_game().num_players()), now = session_game().setup();
    const bool match = can_best_of_3(su.mode, session_game().num_players());
    const bool kings = has_roles(su);
    const bool same = su.mode == now.mode && custom_sides(su) == custom_sides(now) && su.life == now.life && su.cmd_dmg == now.cmd_dmg && team_size(su) == team_size(now) && su.poison == now.poison && (!match || su.best_of_3 == now.best_of_3) && su.planes == now.planes && su.bounty == now.bounty && (kings ? su.open_roles == now.open_roles && su.arch_life == now.arch_life : su.schemes == now.schemes) && (arch_on(su) ? su.arch == now.arch && su.arch_life == now.arch_life : !now.arch) && players_fit(su, session_game().num_players());
    if (same || s_match_sent) lv_obj_add_flag(s_next_lbl, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(s_next_lbl, LV_OBJ_FLAG_HIDDEN);
}

// Starting life: 20 / 30 / 40 / Custom
static void refresh_format_btns()
{
    int sel = 3;
    for (int i = 0; i < 3; i++) if (session_setup().life == life_choice(session_setup(), i)) sel = i;
    for (int i = 0; i < 4; i++) {
        if (i == sel) lv_obj_add_state(s_fmt_btns[i], LV_STATE_CHECKED);
        else lv_obj_clear_state(s_fmt_btns[i], LV_STATE_CHECKED);
    }
    lv_obj_t *cl = lv_obj_get_child(s_fmt_btns[3], 0);
    if (sel == 3) lv_label_set_text_fmt(cl, "%d", session_setup().life);
    else lv_label_set_text(cl, "Custom");
    refresh_next();
}

static void life_choice_cb(lv_event_t *e)
{
    session_setup().life = (int16_t)life_choice(session_setup(), (int)(uintptr_t)lv_event_get_user_data(e));
    refresh_format_btns();
    ui_sound_click();
}

static void cmd_sw_cb(lv_event_t *e)
{
    {
        FollowLife f(session_setup());
        session_setup().cmd_dmg = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    }
    refresh_format_btns();
    if (session_setup().arch) page_again();   // the others share their life with it on
    ui_sound_click();
}

// Best of 3 works at once for a game it fits: it is game 1 then.
static void match_now(bool on)
{
    if (session_setup().mode == session_game().state().mode) session_match(on ? MatchStep::On : MatchStep::Off);
    s_match_sent = link_is_client();       // the host's answer is on its way
    refresh_next();
    if (!link_is_client()) ui_rebuild_async();
}

static void best_of_3_cb(lv_event_t *e)
{
    session_setup().best_of_3 = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    match_now(session_setup().best_of_3);
    ui_sound_click();
}

// Custom: a small box with the number and -10 -1 +1 +10
static lv_obj_t *s_custom_lbl;
static int16_t  *s_custom_life;       // the one it changes
static void custom_show() { if (s_custom_lbl) lv_label_set_text_fmt(s_custom_lbl, "%d", *s_custom_life); }

static void custom_step_cb(lv_event_t *e)
{
    int d = (int)(intptr_t)lv_event_get_user_data(e);
    int v = *s_custom_life + d;
    if (v < 1) v = 1;
    if (v > 999) v = 999;
    *s_custom_life = (int16_t)v;
    custom_show();
    ui_sound_click();
}

static void custom_close_cb(lv_event_t *)
{
    if (s_custom) { lv_obj_del(s_custom); s_custom = nullptr; s_custom_lbl = nullptr; }
    if (s_custom_life == &session_setup().life && !arch_on(session_setup())) refresh_format_btns();
    else page_again();
    ui_sound_click();
}

static void custom_cb(lv_event_t *) { ui_sound_click(); custom_open(&session_setup().life, "Starting life total"); }

static void custom_open(int16_t *life, const char *title)
{
    s_custom_life = life;
    s_custom = lv_obj_create(lv_layer_top());
    theme::plain(s_custom);
    lv_obj_set_size(s_custom, 320, 480);
    lv_obj_set_style_bg_color(s_custom, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_custom, LV_OPA_60, 0);
    lv_obj_add_flag(s_custom, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *box = lv_obj_create(s_custom);
    theme::plain(box);
    lv_obj_set_size(box, 290, LV_SIZE_CONTENT);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, theme::surface(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, theme::rad(16), 0);
    lv_obj_set_style_pad_all(box, 12, 0);
    theme::trim(box);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(box, 10, 0);
    lv_obj_t *t = theme::label(box, title, &lv_font_montserrat_18, theme::text());
    lv_obj_set_width(t, lv_pct(100));
    s_custom_lbl = theme::label(box, "", &lv_font_montserrat_48, theme::text());
    lv_obj_set_width(s_custom_lbl, lv_pct(100));
    lv_obj_set_style_text_align(s_custom_lbl, LV_TEXT_ALIGN_CENTER, 0);
    static const int STEPS[4] = {-10, -1, 1, 10};
    static const char *const STEP_TXT[4] = {"-10", "-1", "+1", "+10"};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = theme::button(box, STEP_TXT[i], 60, 48, custom_step_cb, (void *)(intptr_t)STEPS[i]);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_20, 0);
    }
    lv_obj_t *ok = theme::button(box, "Done", lv_pct(100), 46, custom_close_cb, nullptr);
    theme::set_fill(ok, theme::accent());
    custom_show();
}

static void ask(const char *title, const char *text, uintptr_t what);
// The number of players changes with the new game, so the list goes back to the game that is on.
static void show_players()
{
    const int first = players_min(session_setup()), now = session_game().num_players();
    if (players_fit(session_setup(), now)) { lv_dropdown_set_text(s_players_dd, nullptr); lv_dropdown_set_selected(s_players_dd, now - first); return; }
    static char t[4];
    snprintf(t, sizeof t, "%d", now);
    lv_dropdown_set_text(s_players_dd, t);     // not a number this mode can be played with
}

static void players_cb(lv_event_t *e)
{
    s_pending_players = (uint8_t)(lv_dropdown_get_selected(lv_event_get_target(e)) + players_min(session_setup()));
    show_players();
    ui_sound_click();
    if (s_pending_players == session_game().num_players()) return;
    char txt[64];
    snprintf(txt, sizeof(txt), "%d player%s, %d life. The current game is lost.", s_pending_players,
             s_pending_players == 1 ? "" : "s", setup_for(session_setup(), s_pending_players).life);
    ask("Start new game?", txt, 2);
}

static void go_on(void *what);
static void confirm_cb(lv_event_t *e)
{
    lv_obj_t *mbox = lv_event_get_current_target(e);
    bool yes = lv_msgbox_get_active_btn(mbox) == 0;
    uintptr_t what = (uintptr_t)lv_event_get_user_data(e);
    lv_msgbox_close(mbox);
    if (yes) go_on((void *)what);
}

static void go_on(void *user)
{
    const uintptr_t what = (uintptr_t)user;
    if (what == 0) { ui_start_new(); return; }
    if (what == 2) { ui_start_players(s_pending_players, session_setup()); return; }
    if (what == 3) { ui_end_game(); return; }
    session_restart();
    ui_menu_close();
    ui_title_close();
    ui_rebuild();
    ui_sound_up();
}

static lv_obj_t *msg_box(const char *title, const char *text, const char **btns, lv_event_cb_t cb, void *user)
{
    lv_obj_t *m = lv_msgbox_create(nullptr, title, text, btns, false);
    lv_obj_set_width(m, 280);
    lv_obj_center(m);
    lv_obj_set_style_bg_color(m, theme::surface(), 0);
    lv_obj_set_style_text_color(m, theme::text(), 0);
    theme::trim(m);
    lv_obj_t *bm = lv_msgbox_get_btns(m);
    style_btnm(bm);
    lv_obj_set_height(bm, 48);
    lv_obj_add_event_cb(m, cb, LV_EVENT_VALUE_CHANGED, user);
    return m;
}

void ui_ask(const char *title, const char *text, lv_event_cb_t cb, void *user)
{
    static const char *btns[] = {"Yes", "Cancel", ""};
    msg_box(title, text, btns, cb, user);
}
// Who won the game that is about to go comes first: its answer goes on by itself.
static void ask(const char *title, const char *text, uintptr_t what) { if (what == 3 && link_is_client() ? false : ui_people_before(go_on, (void *)what)) return; ui_ask(title, text, confirm_cb, (void *)what); }

static void new_game_cb(lv_event_t *)
{
    ask("Start new game?", "The current game is lost.", 0);
}

static void first_cb(lv_event_t *)
{
    ui_menu_close();          // runs on the game screen
    ui_pick_first_player();
}

static void title_cb(lv_event_t *)
{
    ui_sound_click();
    ui_title_open();
}

static void restart_cb(lv_event_t *) { ask("Reset totals?", "Same players and format, back to starting life.", 1); }

static void end_cb(lv_event_t *)
{
    ui_sound_click();
    if (ui_match_end()) return;      // best of 3: who won this game?
    ask("End game?", link_status() == LinkStatus::Hosting && link_boards() > 1 ? "The game ends on every linked board."
                     : link_is_client() ? "This board leaves the table. The others keep playing." : "The current game is lost.", 3);
}

static void show_view() { if (s_view_lbl) lv_label_set_text(s_view_lbl, ui_view_name()); }
static void view_open_cb(lv_event_t *) { ui_sound_click(); ui_view_open(show_view); }

lv_obj_t *ui_dropdown(lv_obj_t *parent, int w, lv_event_cb_t cb)
{
    lv_obj_t *dd = lv_dropdown_create(parent);
    touch_guard(dd);
    theme::dropdown_text(dd);
    lv_obj_set_width(dd, w);
    lv_obj_set_style_bg_color(dd, theme::surface_hi(), 0);
    lv_obj_set_style_text_color(dd, theme::text(), 0);
    lv_obj_set_style_border_width(dd, 0, 0);
    theme::trim(dd);
    lv_obj_add_event_cb(dd, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return dd;
}

// A box that only says something, next to others in a row.
static lv_obj_t *info_box(lv_obj_t *r, const char *text, int w, const lv_font_t *f)
{
    lv_obj_t *b = lv_obj_create(r);
    theme::plain(b);
    lv_obj_set_size(b, w, 44);
    lv_obj_set_style_radius(b, theme::rad(10), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_mix(theme::text_dim(), theme::surface(), 110), 0);
    lv_obj_t *l = theme::label(b, text, f, theme::text());
    lv_obj_center(l);
    return l;
}

static lv_obj_t *switch_row(lv_obj_t *tab, const char *text, bool on, lv_event_cb_t cb) { return ui_switch_row(tab, text, on, cb, 0); }

static void build_turn_rows(lv_obj_t *tab);
static void cmd_life_cb(lv_event_t *e);

// The mode, which opens the list of modes, then what goes with it.
static void mode_open_cb(lv_event_t *) { ui_sound_click(); ui_mode_open(mode_picked); }

static void build_mode(lv_obj_t *page)
{
    const Setup &su = session_setup();
    lv_obj_t *box = section(page, "GAME MODE");
    lv_obj_t *b = theme::button(box, nullptr, lv_pct(100), 54, mode_open_cb, nullptr);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_align(theme::label(b, ui_mode_name(su), &lv_font_montserrat_16, theme::text()), LV_ALIGN_LEFT_MID, 12, -10);
    lv_obj_align(theme::label(b, ui_mode_text(su), &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_LEFT_MID, 12, 11);
    lv_obj_align(theme::label(b, LV_SYMBOL_RIGHT, &lv_font_montserrat_16, theme::text_dim()), LV_ALIGN_RIGHT_MID, -12, 0);
    s_next_lbl = theme::label(box, "These start with the next new game", &lv_font_montserrat_14, theme::accent());

    char title[40];
    snprintf(title, sizeof title, "%s OPTIONS", ui_mode_name(su));
    for (char *c = title; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
    box = section(page, title);
    const bool custom = is_custom(su), kings = has_roles(su), arch = su.mode == (uint8_t)Mode::Archenemy;
    s_match_sent = s_match_sent && link_is_client();
    ui_options_use({&session_setup(), false, page_again, match_now, custom_open, session_set_cmd_dmg_hits_life, session_game().state().cmd_dmg_hits_life != 0});
    if (custom) ui_options_sides(box);
    if (su.mode == (uint8_t)Mode::TwoHeaded) ui_options_team_size(box);
    if (arch) ui_options_arch(box);
    if (kings && !custom) ui_options_roles(box);
    lv_obj_t *ll = theme::label(box, kings ? "Everyone else's starting life" : "Starting life", &lv_font_montserrat_16, theme::text());
    lv_obj_t *r = row(box, 50);
    if (arch_on(su)) {                             // it is next to the archenemy's
        lv_obj_add_flag(ll, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < 4; i++) {
        char t[8] = "Custom";
        if (i < 3) snprintf(t, sizeof t, "%d", life_choice(su, i));
        s_fmt_btns[i] = theme::button(r, t, 10, 46, i < 3 ? life_choice_cb : custom_cb, (void *)(uintptr_t)i);
        lv_obj_set_style_text_font(lv_obj_get_child(s_fmt_btns[i], 0), i < 3 ? &lv_font_montserrat_20 : &lv_font_montserrat_18, 0);
        lv_obj_set_flex_grow(s_fmt_btns[i], i < 3 ? 2 : 3);
    }
    if (custom) ui_options_custom(box);
    else {
        if (su.mode == (uint8_t)Mode::Standard) switch_row(box, "Best of 3 (two players)", su.best_of_3, best_of_3_cb);
        else {
            const bool heads = su.mode == (uint8_t)Mode::TwoHeaded;     // two modes, with it and without
            if (!heads) switch_row(box, "Commander damage", su.cmd_dmg, cmd_sw_cb);
            if (!heads || su.cmd_dmg) switch_row(box, "Commander damage also lowers life", session_game().state().cmd_dmg_hits_life, cmd_life_cb);
        }
        if (su.planes) ui_options_planes(box);
        if (su.schemes) ui_options_schemes(box);
    }
    refresh_format_btns();
}

static lv_color_t reset_red() { return lv_color_hex(0x9B1C1C); }

static void build_game_tab(lv_obj_t *tab)
{
    const Game &g = session_game();
    s_pending_players = (uint8_t)g.num_players();

    // Game actions first: who starts, then reset / new game side by side.
    // New game starts from the mode and life picked further down, and asks for the players and seating.
    theme::button(tab, "Who goes first?", lv_pct(100), 48, first_cb, nullptr);
    lv_obj_t *r = row(tab, 48);
    lv_obj_t *rl = theme::button(r, "Reset life", 10, 48, restart_cb, nullptr);
    lv_obj_set_style_bg_color(rl, theme::go(), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(rl, 0), lv_color_white(), 0);
    lv_obj_t *ng = theme::button(r, "New game", 10, 48, new_game_cb, nullptr);
    lv_obj_set_flex_grow(rl, 1);
    lv_obj_set_flex_grow(ng, 1);
    theme::set_fill(ng, theme::accent());
    lv_obj_t *eg = theme::button(tab, "End game", lv_pct(100), 48, end_cb, nullptr);
    theme::set_fill(eg, reset_red());
    lv_obj_set_style_text_color(lv_obj_get_child(eg, 0), lv_color_white(), 0);

    lv_obj_t *page = tab;
    tab = section(page, "BASIC SETTINGS");   // right under End game (user)
    s_players_dd = nullptr;
    if (!has_pairs(session_setup())) {   // else it is the size of the teams
        r = row(tab, 48);
        theme::label(r, "Players", &lv_font_montserrat_16, theme::text());
        s_players_dd = ui_dropdown(r, 100, players_cb);
        static const char ALL[] = "1\n2\n3\n4\n5\n6\n7\n8";
        const int first = players_min(session_setup());
        lv_dropdown_set_options(s_players_dd, first == KINGDOMS_MIN ? "5\n6" : ALL + 2 * (first - 1));
        lv_obj_t *list = lv_dropdown_get_list(s_players_dd);     // all eight fit above it without scrolling
        lv_obj_set_style_text_line_space(list, lv_obj_get_style_text_line_space(list, 0) - 3, 0);
        show_players();
    }
    r = row(tab, 44);
    info_box(r, "Current view", 0, &lv_font_montserrat_16);
    lv_obj_set_flex_grow(lv_obj_get_child(r, 0), 1);
    s_view_lbl = info_box(r, "", 100, &lv_font_montserrat_18);
    show_view();
    theme::button(tab, "Change view", lv_pct(100), 48, view_open_cb, nullptr);

    build_mode(page);
    build_turn_rows(page);
}

// ---------------------------------------------------------------- settings tab

static void sound_cb(lv_event_t *e)
{
    session_settings().sound = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    session_settings_changed();
    ui_sound_click();
}

static void cmd_life_cb(lv_event_t *e)
{
    session_set_cmd_dmg_hits_life(lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED));
}

static void volume_cb(lv_event_t *e)
{
    int v = lv_slider_get_value(lv_event_get_target(e));
    session_settings().volume = (uint8_t)v;
    audio_set_volume(v);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED && touch_slider_moved()) { session_settings_changed(); ui_sound_up(); }
}

static void bright_cb(lv_event_t *e)
{
    int v = lv_slider_get_value(lv_event_get_target(e));
    session_settings().brightness = (uint8_t)v;
    screen_set_brightness(v);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED && touch_slider_moved()) session_settings_changed();
}

lv_obj_t *ui_switch_row(lv_obj_t *tab, const char *text, bool on, lv_event_cb_t cb, int user)
{
    lv_obj_t *r = row(tab, 48);
    lv_obj_t *l = theme::label(r, text, &lv_font_montserrat_16, theme::text());
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_flex_grow(l, 1);
    lv_obj_t *sw = lv_switch_create(r);
    touch_guard(sw);
    lv_obj_set_style_bg_color(sw, theme::accent(), LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)user);
    return sw;
}

static void slider_row(lv_obj_t *tab, const char *text, int value, int min, lv_event_cb_t cb)
{
    lv_obj_t *r = row(tab, 44);
    theme::label(r, text, &lv_font_montserrat_16, theme::text());
    lv_obj_t *s = lv_slider_create(r);
    touch_slider(s);
    lv_obj_set_width(s, 170);
    lv_slider_set_range(s, min, 100);
    lv_slider_set_value(s, value, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s, theme::accent(), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, theme::text(), LV_PART_KNOB);
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(s, cb, LV_EVENT_RELEASED, nullptr);
    lv_obj_set_style_pad_right(r, 12, 0);
}

static const uint8_t UNDO_CHOICES[] = {3, 5, 8, 10, 15, 30};

static void undo_time_cb(lv_event_t *e)
{
    session_settings().undo_secs = UNDO_CHOICES[lv_dropdown_get_selected(lv_event_get_target(e))];
    session_settings_changed();
}

// Turns: tracker > timer > alert > interval; each needs the one before it,
// and is grayed out while that one is off.
static const uint8_t ALERT_CHOICES[] = {1, 2, 3, 4, 5, 10, 15, 20, 30};
static lv_obj_t *s_turn_row[4], *s_turn_ctl[4];

static void set_enabled(int i, bool on)
{
    if (!s_turn_ctl[i]) return;
    if (on) lv_obj_clear_state(s_turn_ctl[i], LV_STATE_DISABLED);
    else lv_obj_add_state(s_turn_ctl[i], LV_STATE_DISABLED);
    lv_obj_set_style_opa(s_turn_row[i], on ? LV_OPA_COVER : LV_OPA_40, 0);
}

static void refresh_turn_rows()
{
    uint8_t t = session_settings().turns;
    set_enabled(1, t & TURNS_ON);
    set_enabled(2, (t & TURNS_ON) && (t & TURNS_TIMER));
    set_enabled(3, (t & TURNS_ON) && (t & TURNS_TIMER) && (t & TURNS_ALERT));
}

static void turns_cb(lv_event_t *e)
{
    uint8_t bit = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    Settings &st = session_settings();
    if (lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED)) st.turns |= bit;
    else st.turns &= (uint8_t)~bit;
    session_settings_changed();
    refresh_turn_rows();
    if (bit == TURNS_ON) ui_rebuild_async();   // Double view gets or loses its bar
    else ui_refresh_all();
    ui_sound_click();
}

static void alert_mins_cb(lv_event_t *e)
{
    set_turn_alert_mins(session_settings(), ALERT_CHOICES[lv_dropdown_get_selected(lv_event_get_target(e))]);
    session_settings_changed();
}

// Turn tracker, timer and time alert (at the end of the Game tab)
static void build_turn_rows(lv_obj_t *page)
{
    const Settings &st = session_settings();
    lv_obj_t *tab = section(page, "TURNS");
    static const char *const TURN_TEXT[3] = {"Turn tracker", "Turn timer", "Time alert"};
    static const uint8_t TURN_BIT[3] = {TURNS_ON, TURNS_TIMER, TURNS_ALERT};
    for (int i = 0; i < 3; i++) {
        lv_obj_t *sw = switch_row(tab, TURN_TEXT[i], st.turns & TURN_BIT[i], turns_cb);
        lv_obj_remove_event_cb(sw, turns_cb);
        lv_obj_add_event_cb(sw, turns_cb, LV_EVENT_VALUE_CHANGED, (void *)(uintptr_t)TURN_BIT[i]);
        s_turn_ctl[i] = sw;
        s_turn_row[i] = lv_obj_get_parent(sw);
    }
    lv_obj_t *ar = row(tab, 48);
    theme::label(ar, "Alert every", &lv_font_montserrat_16, theme::text());
    lv_obj_t *ad = lv_dropdown_create(ar);
    touch_guard(ad);
    theme::dropdown_text(ad);
    lv_dropdown_set_options(ad, "1 min\n2 min\n3 min\n4 min\n5 min\n10 min\n15 min\n20 min\n30 min");
    lv_obj_set_width(ad, 100);
    lv_obj_set_style_bg_color(ad, theme::surface_hi(), 0);
    lv_obj_set_style_text_color(ad, theme::text(), 0);
    lv_obj_set_style_border_width(ad, 0, 0);
    theme::trim(ad);
    int am = turn_alert_mins(st), asel = 4;
    for (int i = 0; i < (int)sizeof(ALERT_CHOICES); i++)
        if (ALERT_CHOICES[i] == am) asel = i;
    lv_dropdown_set_selected(ad, asel);
    lv_obj_add_event_cb(ad, alert_mins_cb, LV_EVENT_VALUE_CHANGED, nullptr);
    s_turn_ctl[3] = ad;
    s_turn_row[3] = ar;
    refresh_turn_rows();
}

// Settings > Theme picker (set to 0 to hide it).
#ifndef SHOW_THEME_PICKER
#define SHOW_THEME_PICKER 1
#endif

static constexpr int TAB_SETTINGS_IDX = 6;   // checked against the tab enum below

static lv_coord_t device_scroll();
static void       device_scroll_to(lv_coord_t y);

static void theme_apply_cb(void *)
{
    lv_coord_t y = device_scroll();   // the picker is far down: stay there
    ui_menu_close();
    ui_apply_theme();
    ui_rebuild();
    ui_title_refresh();
    ui_menu_open(TAB_SETTINGS_IDX);
    device_scroll_to(y);
}

static void theme_cb(lv_event_t *e)
{
    int i = (int)(uintptr_t)lv_event_get_user_data(e);
    if (i == theme::current()) return;
    ui_sound_click();
    session_settings().theme = (uint8_t)i;
    session_settings_changed();
    lv_async_call(theme_apply_cb, nullptr);   // rebuilds the menu we are inside
}

static void reboot_cb(lv_event_t *)
{
    ui_sound_click();
    if (update_busy()) {
        static const char *btns[] = {"OK", ""};
        msg_box("Update in progress", "Wait until it is done, then reboot.", btns,
                [](lv_event_t *e) { ui_sound_click(); lv_msgbox_close(lv_event_get_current_target(e)); }, nullptr);
        return;
    }
    const bool table = link_status() == LinkStatus::Hosting || link_is_client();
    ui_ask("Reboot?", table ? "Your game and settings are saved. This device goes back to its table by itself."
                            : "Your game and settings are saved.",
           [](lv_event_t *e) {
               lv_obj_t *m = lv_event_get_current_target(e);
               const bool yes = lv_msgbox_get_active_btn(m) == 0;
               ui_sound_click();
               lv_msgbox_close(m);
               if (yes && !update_busy()) ui_reboot();
           }, nullptr);
}

// Factory reset: a box that says what is erased, and a red button that has to
// be held down for RESET_HOLD_MS (a bar fills up) so a stray tap does nothing.
static constexpr int RESET_HOLD_MS = 2000;
static lv_obj_t *s_reset, *s_reset_bar;
static bool s_reset_done;

static void reset_run_cb(lv_timer_t *) { session_factory_reset(); }   // restarts the board

static void reset_bar_cb(void *bar, int32_t v)
{
    lv_obj_set_width((lv_obj_t *)bar, lv_pct(v));
}

static void reset_full_cb(lv_anim_t *)
{
    if (s_reset_done || !s_reset) return;
    s_reset_done = true;
    lv_obj_clean(s_reset);
    lv_obj_set_style_bg_opa(s_reset, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_reset, theme::bg(), 0);
    lv_obj_t *l = theme::label(s_reset, "Erasing and restarting...", &lv_font_montserrat_20, theme::text());
    lv_obj_center(l);
    lv_timer_t *t = lv_timer_create(reset_run_cb, 600, nullptr);   // long enough to be read
    lv_timer_set_repeat_count(t, 1);
}

static void reset_hold_cb(lv_event_t *e)
{
    if (s_reset_done || !s_reset_bar) return;
    lv_anim_del(s_reset_bar, reset_bar_cb);
    if (lv_event_get_code(e) != LV_EVENT_PRESSED) {   // let go too early: start over
        lv_obj_set_width(s_reset_bar, 0);
        return;
    }
    ui_sound_click();
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_reset_bar);
    lv_anim_set_exec_cb(&a, reset_bar_cb);
    lv_anim_set_values(&a, 0, 100);
    lv_anim_set_time(&a, RESET_HOLD_MS);
    lv_anim_set_ready_cb(&a, reset_full_cb);
    lv_anim_start(&a);
}

static void reset_close()
{
    if (!s_reset) return;
    lv_obj_del(s_reset);   // also ends the bar's animation
    s_reset = s_reset_bar = nullptr;
}

static void reset_cancel_cb(lv_event_t *) { ui_sound_click(); reset_close(); }

// First half of every second bright, second half dark. Redraws only on a change.
static void reset_flash_cb(void *obj, int32_t v)
{
    lv_obj_t *w = (lv_obj_t *)obj;
    lv_color_t c = lv_color_hex(v < 500 ? 0xD92D20 : 0x4A0D0D);
    if (lv_obj_get_style_bg_color(w, 0).full != c.full) lv_obj_set_style_bg_color(w, c, 0);
}

static void reset_open_cb(lv_event_t *)
{
    ui_sound_click();
    s_reset_done = false;
    s_reset = lv_obj_create(lv_layer_top());
    theme::plain(s_reset);
    lv_obj_set_size(s_reset, 320, 480);
    lv_obj_set_style_bg_color(s_reset, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_reset, LV_OPA_60, 0);
    lv_obj_add_flag(s_reset, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *box = lv_obj_create(s_reset);
    theme::plain(box);
    lv_obj_set_size(box, 290, LV_SIZE_CONTENT);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, theme::surface(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, theme::rad(16), 0);
    lv_obj_set_style_pad_all(box, 14, 0);
    theme::trim(box);
    theme::no_gloss(box);   // Glass: the highlight would run behind the text
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(box, 12, 0);
    lv_obj_t *head = lv_obj_create(box);   // centered title between two warning signs
    theme::plain(head);
    lv_obj_set_size(head, lv_pct(100), img_warn_red.header.h);
    lv_obj_center(theme::label(head, "Factory Reset", &lv_font_montserrat_20, theme::text()));
    static const lv_img_dsc_t *const SIGN[2] = {&img_warn_red, &img_warn_white};
    for (int i = 0; i < 4; i++) {   // left red, left white, right red, right white
        lv_obj_t *im = lv_img_create(head);
        lv_img_set_src(im, SIGN[i & 1]);
        lv_obj_set_style_img_recolor(im, (i & 1) ? lv_color_white() : lv_color_hex(0xE8202A), 0);
        lv_obj_set_style_img_recolor_opa(im, LV_OPA_COVER, 0);
        lv_obj_align(im, i < 2 ? LV_ALIGN_TOP_LEFT : LV_ALIGN_TOP_RIGHT, 0, 0);
    }
    lv_obj_t *t = theme::label(box,
        "This erases everything saved on this device:\n"
        LV_SYMBOL_BULLET " All Settings and History\n"
        LV_SYMBOL_BULLET " Theme, Volume, Brightness\n"
        LV_SYMBOL_BULLET " Current Game\n"
        LV_SYMBOL_BULLET " Players, Names and Stats\n"
        LV_SYMBOL_BULLET " Sync Table\n"
        LV_SYMBOL_BULLET " Wi-Fi Networks", &lv_font_montserrat_16, theme::text());
    lv_obj_set_width(t, lv_pct(100));
    lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(t, 5, 0);
    if (link_status() != LinkStatus::Off) {
        lv_obj_t *n = theme::label(box, link_is_client() ? "This device will leave the table. The others will keep playing."
                                                         : "This device hosts the table. The others will lose their host.",
                                   &lv_font_montserrat_16, theme::text());
        lv_obj_set_width(n, lv_pct(100));
        lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP);
    }

    // Warning: bold, in a box that flashes between two reds (once a second).
    lv_obj_t *w = lv_obj_create(box);
    theme::plain(w);
    lv_obj_set_size(w, lv_pct(100), 44);
    lv_obj_set_style_bg_opa(w, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(w, theme::rad(8), 0);
    lv_obj_set_style_border_width(w, 2, 0);
    lv_obj_set_style_border_color(w, lv_color_hex(0xFF3B30), 0);
    reset_flash_cb(w, 0);
    lv_obj_center(theme::label(w, "This cannot be undone", &font_bold_19, lv_color_white()));
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, w);
    lv_anim_set_exec_cb(&a, reset_flash_cb);
    lv_anim_set_values(&a, 0, 1000);
    lv_anim_set_time(&a, 1000);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);

    lv_obj_t *b = theme::button(box, nullptr, lv_pct(100), 52, nullptr, nullptr);
    theme::set_fill(b, reset_red());
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_clip_corner(b, true, 0);
    s_reset_bar = lv_obj_create(b);
    theme::plain(s_reset_bar);
    lv_obj_set_size(s_reset_bar, 0, lv_pct(100));
    lv_obj_set_style_bg_color(s_reset_bar, lv_color_hex(0xE5484D), 0);
    lv_obj_set_style_bg_opa(s_reset_bar, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_reset_bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(theme::label(b, "Hold to Erase", &lv_font_montserrat_18, lv_color_white()));
    lv_obj_add_event_cb(b, reset_hold_cb, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(b, reset_hold_cb, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(b, reset_hold_cb, LV_EVENT_PRESS_LOST, nullptr);

    theme::button(box, "Cancel", lv_pct(100), 48, reset_cancel_cb, nullptr);
}

static void bat_timer_cb(lv_timer_t *);
// "Battery", a battery-shaped bar filled to the level, and the percentage.
// The whole fill has one color, which changes every 10% (user).
static constexpr int BAT_W = 148, BAT_H = 28, BAT_IN = 5;   // BAT_IN: outline + gap around the fill
static void build_battery_row(lv_obj_t *tab)
{
    lv_obj_t *r = row(tab, 48);
    theme::label(r, "Battery", &lv_font_montserrat_16, theme::text());
    lv_obj_t *pic = lv_obj_create(r);
    theme::plain(pic);
    lv_obj_set_size(pic, BAT_W + 6, BAT_H);
    lv_obj_t *body = lv_obj_create(pic);
    theme::plain(body);
    lv_obj_set_size(body, BAT_W, BAT_H);
    lv_obj_set_style_border_width(body, 2, 0);
    lv_obj_set_style_border_color(body, theme::text(), 0);
    lv_obj_set_style_radius(body, LV_MIN(theme::rad(7), 10), 0);
    lv_obj_t *tip = lv_obj_create(pic);
    theme::plain(tip);
    lv_obj_set_size(tip, 5, 12);
    lv_obj_align(tip, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(tip, theme::text(), 0);
    lv_obj_set_style_bg_opa(tip, LV_OPA_COVER, 0);
    s_bat_fill = lv_obj_create(body);
    theme::plain(s_bat_fill);
    lv_obj_set_size(s_bat_fill, 0, BAT_H - 2 * BAT_IN);
    lv_obj_align(s_bat_fill, LV_ALIGN_LEFT_MID, BAT_IN - 2, 0);
    lv_obj_set_style_bg_opa(s_bat_fill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_bat_fill, LV_MIN(theme::rad(4), 6), 0);
    s_bat_lbl = theme::label(r, "", &lv_font_montserrat_20, theme::text());
    lv_obj_set_width(s_bat_lbl, 58);
    lv_obj_set_style_text_align(s_bat_lbl, LV_TEXT_ALIGN_RIGHT, 0);
    bat_timer_cb(nullptr);
}

// Auto dim: a switch, and how long after the last touch (gray while off)
static const uint16_t DIM_CHOICES[] = {15, 30, 45, 60, 120, 300};
static lv_obj_t *s_dim_dd;

static void refresh_dim_row()
{
    const bool on = session_dim().on;
    if (on) lv_obj_clear_state(s_dim_dd, LV_STATE_DISABLED);
    else lv_obj_add_state(s_dim_dd, LV_STATE_DISABLED);
    lv_obj_set_style_opa(lv_obj_get_parent(s_dim_dd), on ? LV_OPA_COVER : LV_OPA_40, 0);
}

static void dim_cb(lv_event_t *e)
{
    session_set_dim(lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED), dim_secs(session_dim()));
    refresh_dim_row();
    ui_sound_click();
}

static void dim_time_cb(lv_event_t *e)
{
    session_set_dim(session_dim().on, DIM_CHOICES[lv_dropdown_get_selected(lv_event_get_target(e))]);
}

static void build_dim_rows(lv_obj_t *tab)
{
    switch_row(tab, "Auto dim", session_dim().on, dim_cb);
    lv_obj_t *r = row(tab, 48);
    theme::label(r, "Dim after", &lv_font_montserrat_16, theme::text());
    lv_obj_t *d = s_dim_dd = lv_dropdown_create(r);
    touch_guard(d);
    theme::dropdown_text(d);
    lv_dropdown_set_options(d, "15 s\n30 s\n45 s\n1 min\n2 min\n5 min");
    lv_obj_set_width(d, 100);
    lv_obj_set_style_bg_color(d, theme::surface_hi(), 0);
    lv_obj_set_style_text_color(d, theme::text(), 0);
    lv_obj_set_style_border_width(d, 0, 0);
    theme::trim(d);
    int sel = 1;
    for (int i = 0; i < (int)(sizeof(DIM_CHOICES) / sizeof(DIM_CHOICES[0])); i++)
        if (DIM_CHOICES[i] == dim_secs(session_dim())) sel = i;
    lv_dropdown_set_selected(d, sel);
    lv_obj_add_event_cb(d, dim_time_cb, LV_EVENT_VALUE_CHANGED, nullptr);
    refresh_dim_row();
}

// The added power button: what unlocking shows, and how long after locking the board goes to sleep
static const uint8_t LOCK_CHOICES[] = {15, 30, 45, 60, 120, 0};   // minutes, 0 = never

static void unlock_to_cb(lv_event_t *e)
{
    session_set_lock(lv_dropdown_get_selected(lv_event_get_target(e)) == 1, lock_sleep_mins(session_lock()));
}

static void lock_time_cb(lv_event_t *e)
{
    session_set_lock(session_lock().to_title, LOCK_CHOICES[lv_dropdown_get_selected(lv_event_get_target(e))]);
}

static lv_obj_t *lock_dropdown(lv_obj_t *tab, const char *text, const char *options, int sel, int w, lv_event_cb_t cb)
{
    lv_obj_t *r = row(tab, 48);
    theme::label(r, text, &lv_font_montserrat_16, theme::text());
    lv_obj_t *d = lv_dropdown_create(r);
    touch_guard(d);
    theme::dropdown_text(d);
    lv_dropdown_set_options(d, options);
    lv_obj_set_width(d, w);
    lv_obj_set_style_bg_color(d, theme::surface_hi(), 0);
    lv_obj_set_style_text_color(d, theme::text(), 0);
    lv_obj_set_style_border_width(d, 0, 0);
    theme::trim(d);
    lv_dropdown_set_selected(d, sel);
    lv_obj_add_event_cb(d, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return d;
}

static const uint8_t AUTO_LOCK_CHOICES[] = {0, 1, 2, 5, 10, 15, 30};   // minutes, 0 = never

// "Power button needed": a time is only set once the button was seen to work,
// as nothing else unlocks the screen (unless Unlock with has Tap).
static lv_obj_t *s_btn_box, *s_btn_check, *s_btn_text, *s_btn_dd;
static uint8_t   s_btn_mins;                 // picked, set once the button is pressed

static void button_state(bool pressed)
{
    const lv_color_t c = lv_color_hex(theme::light() ? (pressed ? 0x1B7F3B : 0xC62828) : (pressed ? 0x3DDC6E : 0xFF5A52));
    lv_obj_set_style_border_color(s_btn_check, c, 0);
    lv_obj_set_style_text_color(s_btn_text, c, 0);
    lv_obj_t *mark = lv_obj_get_child(s_btn_check, 0);
    lv_obj_set_style_text_color(mark, c, 0);
    lv_label_set_text(mark, pressed ? LV_SYMBOL_OK : "");
    lv_label_set_text(s_btn_text, pressed ? "Button pressed!" : "Press button");
}

static void button_pressed()
{
    if (!s_btn_box || !s_btn_mins) return;
    button_state(true);
    session_set_auto_lock(s_btn_mins);
    if (lv_obj_is_valid(s_btn_dd))
        for (int i = 0; i < (int)sizeof(AUTO_LOCK_CHOICES); i++) if (AUTO_LOCK_CHOICES[i] == s_btn_mins) lv_dropdown_set_selected(s_btn_dd, i);
    s_btn_mins = 0;
    ui_sound_up();
}

static void button_box(lv_obj_t *dd, int mins)
{
    static const char *btns[] = {"OK", ""};
    s_btn_dd = dd;
    s_btn_mins = (uint8_t)mins;
    lv_obj_t *m = s_btn_box = msg_box("Power button needed", "Only the added power button unlocks the screen. Press it now to check that it works, or set Unlock with to Tap.", btns,
                                      [](lv_event_t *b) { ui_sound_click(); lv_msgbox_close(lv_event_get_current_target(b)); }, nullptr);
    lv_obj_add_event_cb(m, [](lv_event_t *) { s_btn_box = nullptr; ui_power_test(nullptr); }, LV_EVENT_DELETE, nullptr);
    lv_obj_t *r = lv_obj_create(m);
    theme::plain(r);
    lv_obj_set_size(r, lv_pct(100), 40);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 10, 0);
    lv_obj_move_to_index(r, lv_obj_get_index(lv_msgbox_get_btns(m)));   // above OK
    s_btn_check = lv_obj_create(r);
    theme::plain(s_btn_check);
    lv_obj_set_size(s_btn_check, 26, 26);
    lv_obj_set_style_border_width(s_btn_check, 3, 0);
    lv_obj_set_style_radius(s_btn_check, theme::rad(5), 0);
    lv_obj_center(theme::label(s_btn_check, "", &lv_font_montserrat_16, theme::text()));
    s_btn_text = theme::label(r, "", &lv_font_montserrat_20, theme::text());
    button_state(false);
    ui_power_test(button_pressed);
}

static void auto_lock_cb(lv_event_t *e)
{
    lv_obj_t *d = lv_event_get_target(e);
    const int mins = AUTO_LOCK_CHOICES[lv_dropdown_get_selected(d)];
    if (mins && !session_lock().seen && !unlock_tap(session_lock())) { lv_dropdown_set_selected(d, 0); button_box(d, mins); return; }
    session_set_auto_lock(mins);
}

static lv_obj_t *s_auto_dd;

static void unlock_with_cb(lv_event_t *e)
{
    session_set_unlock_with((UnlockWith)lv_dropdown_get_selected(lv_event_get_target(e)));
    const int mins = session_lock().auto_mins;
    if (unlock_tap(session_lock()) || !mins || session_lock().seen) return;
    session_set_auto_lock(0);                    // the button was never seen to work: check it first
    lv_dropdown_set_selected(s_auto_dd, 0);
    button_box(s_auto_dd, mins);
}

static void build_lock_rows(lv_obj_t *tab)
{
    int at = 0;
    for (int i = 0; i < (int)sizeof(AUTO_LOCK_CHOICES); i++) if (AUTO_LOCK_CHOICES[i] == session_lock().auto_mins) at = i;
    s_auto_dd = lock_dropdown(tab, "Auto lock after", "Never\n1 min\n2 min\n5 min\n10 min\n15 min\n30 min", at, 100, auto_lock_cb);
    lock_dropdown(tab, "Unlock with", "Button\nTap\nBoth", session_lock().with, 100, unlock_with_cb);
    lock_dropdown(tab, "Unlock to", "Where I left off\nTitle page", session_lock().to_title ? 1 : 0, 170, unlock_to_cb);
    int sel = 2;
    for (int i = 0; i < (int)sizeof(LOCK_CHOICES); i++) if (LOCK_CHOICES[i] == lock_sleep_mins(session_lock())) sel = i;
    lock_dropdown(tab, "Sleep after lock", "15 min\n30 min\n45 min\n1 hour\n2 hours\nNever", sel, 100, lock_time_cb);
}

static const MenuOutline OUTLINE_CHOICES[] = {MenuOutline::Auto, MenuOutline::Both, MenuOutline::Wifi, MenuOutline::Sync, MenuOutline::Off};

static void outline_cb(lv_event_t *e)
{
    session_set_outline(OUTLINE_CHOICES[lv_dropdown_get_selected(lv_event_get_target(e))]);
    ui_net_picture_refresh();
}

static void status_cb(lv_event_t *e)
{
    session_set_status((uint8_t)(uintptr_t)lv_event_get_user_data(e), lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED));
    ui_sound_click();
}

static void join_ask_cb(lv_event_t *e) { session_set_status(STATUS_JOIN_POPUP, !lv_dropdown_get_selected(lv_event_get_target(e))); }

static void about_cb(lv_event_t *) { ui_sound_click(); ui_about_open(); }

static void build_settings_tab(lv_obj_t *tab)
{
    const Settings &st = session_settings();
    theme::button(tab, "Return to Title", lv_pct(100), 48, title_cb, nullptr);
    lv_obj_t *page = tab;
    tab = section(page, "WIRELESS INDICATORS");
    lv_obj_t *ol = lv_obj_create(tab);           // the outline and its picture: a gray box of their own (user)
    theme::plain(ol);
    lv_obj_set_size(ol, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(ol, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(ol, 8, 0);
    lv_obj_set_style_pad_bottom(ol, 6, 0);
    lv_obj_set_style_radius(ol, theme::rad(8), 0);
    lv_obj_set_style_bg_color(ol, theme::surface_hi(), 0);
    lv_obj_set_style_bg_opa(ol, LV_OPA_COVER, 0);
    theme::trim(ol);
    theme::no_gloss(ol);
    int out = 0;
    while (OUTLINE_CHOICES[out] != session_outline()) out++;
    lv_obj_t *od = lock_dropdown(ol, "Outline", "Auto\nWi-Fi + Sync\nWi-Fi\nSync\nOff", out, 150, outline_cb);
    lv_obj_set_style_bg_color(od, theme::bg(), 0);      // stands out from the gray
    ui_net_picture(ol);
    ui_switch_row(tab, "Banner", session_status_on(STATUS_BANNER), status_cb, STATUS_BANNER);
    ui_switch_row(tab, "Status sounds", session_status_on(STATUS_SOUNDS), status_cb, STATUS_SOUNDS);
    ui_switch_row(tab, "Gray out lost players", session_status_on(STATUS_GRAY), status_cb, STATUS_GRAY);
    lock_dropdown(tab, "Board joins", "Pop-up\nNotification", session_status_on(STATUS_JOIN_POPUP) ? 0 : 1, 150, join_ask_cb);
    tab = section(page, "SOUND");
    switch_row(tab, "Button sounds", st.sound, sound_cb);
    slider_row(tab, "Volume", st.volume, 0, volume_cb);
    tab = section(page, "SCREEN");
    slider_row(tab, "Brightness", st.brightness, 5, bright_cb);
    build_dim_rows(tab);
    tab = section(page, "LOCK AND SLEEP");
    build_lock_rows(tab);
    tab = section(page, "UNDO");
    lv_obj_t *ur = row(tab, 48);
    theme::label(ur, "Undo button shows for", &lv_font_montserrat_16, theme::text());
    lv_obj_t *ud = lv_dropdown_create(ur);
    touch_guard(ud);
    theme::dropdown_text(ud);
    lv_dropdown_set_options(ud, "3 s\n5 s\n8 s\n10 s\n15 s\n30 s");
    lv_obj_set_width(ud, 90);
    lv_obj_set_style_bg_color(ud, theme::surface_hi(), 0);
    lv_obj_set_style_text_color(ud, theme::text(), 0);
    lv_obj_set_style_border_width(ud, 0, 0);
    theme::trim(ud);
    int cur = undo_secs(st), sel = 1;
    for (int i = 0; i < (int)sizeof(UNDO_CHOICES); i++)
        if (UNDO_CHOICES[i] == cur) sel = i;
    lv_dropdown_set_selected(ud, sel);
    lv_obj_add_event_cb(ud, undo_time_cb, LV_EVENT_VALUE_CHANGED, nullptr);
    tab = section(page, "DEVICE");
    build_battery_row(tab);
#if SHOW_THEME_PICKER
    tab = section(page, "THEME");
    lv_obj_t *tr = lv_obj_create(tab);
    theme::plain(tr);
    lv_obj_set_size(tr, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(tr, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(tr, 4, 0);
    for (int i = 0; i < theme::NUM_THEMES; i++) {
        bool on = i == theme::current();
        lv_obj_t *b = theme::button(tr, nullptr, (SECTION_W - 2 * 4) / 3, 44, theme_cb, (void *)(uintptr_t)i);
        lv_obj_set_style_bg_color(b, theme::preview_bg(i), 0);   // each button in its own theme's colors
        lv_obj_set_style_border_color(b, theme::preview_accent(i), 0);
        lv_obj_set_style_border_width(b, on ? 3 : 0, 0);
        lv_obj_t *l = theme::label(b, theme::name(i), &lv_font_montserrat_14, theme::preview_accent(i));
        if (i == theme::THEME_CANDY || i == theme::THEME_STAINED || i == theme::THEME_BLOOD) lv_obj_set_style_text_letter_space(l, -1, 0);   // the widest names
        lv_obj_center(l);
    }
#endif
    tab = page;
    lv_obj_t *ab = theme::button(tab, nullptr, lv_pct(100), 48, about_cb, nullptr);
    lv_obj_align(theme::label(ab, "About", &lv_font_montserrat_16, theme::text()), LV_ALIGN_LEFT_MID, 10, 0);
    lv_obj_align(theme::label(ab, LV_SYMBOL_RIGHT, &lv_font_montserrat_16, theme::text_dim()), LV_ALIGN_RIGHT_MID, -10, 0);
    theme::button(tab, "Reboot", lv_pct(100), 48, reboot_cb, nullptr);
    lv_obj_t *fr = theme::button(tab, "Factory Reset", lv_pct(100), 48, reset_open_cb, nullptr);
    theme::set_fill(fr, reset_red());
    lv_obj_set_style_text_color(fr, lv_color_white(), 0);   // white on red in every theme
}

// ---------------------------------------------------------------- menu

static void close_cb(lv_event_t *) { ui_sound_click(); ui_menu_close(); }

// Two levels (user: menu too busy): Tools / Settings at the top, and a row of
// sub-tabs (icon over a short name) for the open group at the bottom.
enum { TAB_MANA, TAB_CALC, TAB_DICE, TAB_HISTORY, TAB_PEOPLE, TAB_GAME, TAB_SETTINGS, TAB_SYNC, TAB_WIFI, TAB_UPDATE, NUM_MENU_TABS };
static_assert(TAB_SETTINGS == TAB_SETTINGS_IDX, "update TAB_SETTINGS_IDX");
static const char *const TAB_ICONS[NUM_MENU_TABS] = {ICON_MANA, ICON_CALC, ICON_DICE, ICON_HISTORY, ICON_USER, ICON_GAME, ICON_COG, ICON_SYNC, ICON_WIFI, ICON_DOWNLOAD};
static const char *const TAB_NAMES[NUM_MENU_TABS] = {"Mana", "Calculator", "Dice", "History", "Players", "Game", "Device", "Sync", "Wi-Fi", "Update"};
enum { GROUP_TOOLS, GROUP_SETTINGS, NUM_GROUPS };
static const char *const GROUP_NAMES[NUM_GROUPS] = {"Tools", "Settings"};
static const char *const GROUP_ICONS[NUM_GROUPS] = {ICON_TOOLS, ICON_COG};
static const int GROUP_FIRST[NUM_GROUPS + 1] = {TAB_MANA, TAB_GAME, NUM_MENU_TABS};
static int group_of(int t) { return t >= GROUP_FIRST[GROUP_SETTINGS] ? GROUP_SETTINGS : GROUP_TOOLS; }
static int s_last_tab[NUM_GROUPS] = {TAB_MANA, TAB_GAME};   // each group reopens its last sub-tab
static lv_obj_t *s_title;   // unused with two levels (kept for the close path)
static lv_obj_t *s_tv, *s_group_btn[NUM_GROUPS], *s_sub_row;
static int s_tab = 0;

static void build_tab(int t);
static bool s_built[NUM_MENU_TABS];
static void show_tab(int t);

static void sub_cb(lv_event_t *e)
{
    int t = (int)(uintptr_t)lv_event_get_user_data(e);
    if (t == s_tab) return;
    ui_sound_click();
    show_tab(t);
}

static void group_cb(lv_event_t *e)
{
    int g = (int)(uintptr_t)lv_event_get_user_data(e);
    if (g == group_of(s_tab)) return;
    ui_sound_click();
    show_tab(s_last_tab[g]);
}

// Tools and Settings are drawn as paper folder tabs (user's pick). The open
// one is in front and runs into the page below; the other sits behind it.
static constexpr int FT_W = 132, FT_STEP = 124, FT_X = 3, FT_SLANT = 9;

static void folder_shape(lv_draw_ctx_t *ctx, int x0, int y0, int x1, int y1, lv_color_t c)
{
    const int sl = FT_SLANT;   // slanted sides, rounded top corners
    lv_point_t p[] = {{(lv_coord_t)x0, (lv_coord_t)y1}, {(lv_coord_t)(x0 + sl - 2), (lv_coord_t)(y0 + 8)},
                      {(lv_coord_t)(x0 + sl), (lv_coord_t)(y0 + 3)}, {(lv_coord_t)(x0 + sl + 3), (lv_coord_t)(y0 + 1)}, {(lv_coord_t)(x0 + sl + 7), (lv_coord_t)y0},
                      {(lv_coord_t)(x1 - sl - 7), (lv_coord_t)y0}, {(lv_coord_t)(x1 - sl - 3), (lv_coord_t)(y0 + 1)}, {(lv_coord_t)(x1 - sl), (lv_coord_t)(y0 + 3)},
                      {(lv_coord_t)(x1 - sl + 2), (lv_coord_t)(y0 + 8)}, {(lv_coord_t)x1, (lv_coord_t)y1}};
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c;
    lv_draw_polygon(ctx, &d, p, sizeof(p) / sizeof(p[0]));
}

static void folder_draw_cb(lv_event_t *e)
{
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);
    const int sel = group_of(s_tab), bot = a.y2 + 1;
    lv_color_t edge = theme::accent();
    lv_color_t back = lv_color_mix(theme::surface_hi(), theme::bg(), theme::light() ? 255 : 170);
    lv_color_t back_edge = lv_color_mix(theme::text_dim(), theme::bg(), 110);
    for (int k = 0; k < 2; k++) {
        int g = k == 0 ? !sel : sel;   // the closed one first, so the open one covers it
        int x = a.x1 + FT_X + g * FT_STEP, y = a.y1 + (g == sel ? 3 : 8);
        if (k == 1) {   // front edge of the folder, broken by the open tab
            lv_draw_rect_dsc_t d;
            lv_draw_rect_dsc_init(&d);
            d.bg_color = edge;
            lv_area_t l = {a.x1, (lv_coord_t)(bot - 2), a.x2, (lv_coord_t)(bot - 1)};
            lv_draw_rect(ctx, &d, &l);
        }
        folder_shape(ctx, x, y, x + FT_W, bot, g == sel ? edge : back_edge);
        folder_shape(ctx, x + 2, y + 2, x + FT_W - 2, bot + (g == sel ? 1 : 0), g == sel ? theme::surface() : back);
    }
}

static void style_group_btns()
{
    for (int g = 0; g < NUM_GROUPS; g++) {
        bool on = g == group_of(s_tab);
        lv_obj_set_style_translate_y(s_group_btn[g], on ? 0 : 3, 0);
        for (int i = 0; i < 2; i++)
            lv_obj_set_style_text_color(lv_obj_get_child(s_group_btn[g], i), i == 0 && on ? theme::accent() : on ? theme::text() : theme::text_dim(), 0);
    }
    lv_obj_invalidate(lv_obj_get_parent(s_group_btn[0]));   // the shapes are drawn on the strip
}

static void build_sub_row()
{
    lv_obj_clean(s_sub_row);
    int g = group_of(s_tab);
    const int tb = theme::gold_trim() ? 2 : 0;
    for (int t = GROUP_FIRST[g]; t < GROUP_FIRST[g + 1]; t++) {
        bool on = t == s_tab;
        lv_obj_t *b = theme::button(s_sub_row, nullptr, 10, 48 - 2 * tb, sub_cb, (void *)(uintptr_t)t);
        lv_obj_set_flex_grow(b, t == TAB_CALC ? 13 : 10);   // the longest name
        lv_obj_set_style_radius(b, 0, 0);
        lv_obj_set_style_pad_all(b, 2, 0);
        lv_obj_set_style_bg_color(b, on ? lv_color_mix(theme::accent(), theme::surface(), 90) : theme::bg(), 0);
        lv_obj_set_style_border_width(b, 0, 0);   // the strip carries the trim
        if (on) {
            lv_obj_set_style_border_side(b, LV_BORDER_SIDE_TOP, 0);   // toward the page
            lv_obj_set_style_border_width(b, 3, 0);
            lv_obj_set_style_border_color(b, theme::accent(), 0);
        }
        lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(b, 1, 0);
        lv_color_t c = on ? theme::text() : theme::text_dim();
        lv_obj_t *ic = theme::label(b, TAB_ICONS[t], &font_icons_24, c);
        if (!on) lv_obj_set_style_text_opa(ic, LV_OPA_70, 0);
        theme::label(b, TAB_NAMES[t], &lv_font_montserrat_12, c);
        if (t != TAB_UPDATE) continue;
        if (lv_obj_t *bell = ui_update_bell(b, &lv_font_montserrat_16)) {   // at the icon's corner
            lv_obj_add_flag(bell, LV_OBJ_FLAG_IGNORE_LAYOUT);
            lv_obj_align(bell, LV_ALIGN_TOP_MID, 19, -1);
        }
    }
}

static void show_tab(int t)
{
    if (t < 0 || t >= NUM_MENU_TABS) t = 0;
    s_tab = t;
    s_last_tab[group_of(t)] = t;
    if (!s_built[t]) build_tab(t);   // built on first open
    else if (t == TAB_HISTORY) fill_history();
    lv_tabview_set_act(s_tv, t, LV_ANIM_OFF);
    style_group_btns();
    build_sub_row();
}

static void bat_timer_cb(lv_timer_t *)
{
    if (!s_bat_lbl) return;
    const int pct = ui_battery_percent();
    lv_label_set_text_fmt(s_bat_lbl, "%d%%", pct);
    lv_obj_set_width(s_bat_fill, pct ? LV_MAX(4, (BAT_W - 2 * BAT_IN) * pct / 100) : 0);
    lv_obj_set_style_bg_color(s_bat_fill, ui_battery_color(pct), 0);
}

// The content is 300 wide in every theme: a frame around the menu comes off the padding.
static int page_pad() { return 10 - lv_obj_get_style_border_width(s_menu, 0); }

static lv_obj_t *tab_page(lv_obj_t *tv, const char *name)
{
    lv_obj_t *t = lv_tabview_add_tab(tv, name);
    lv_obj_set_flex_flow(t, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(t, page_pad(), 0);
    lv_obj_set_style_pad_row(t, 6, 0);
    lv_obj_set_scroll_dir(t, LV_DIR_VER);
    theme::scroll_page(t);
    return t;
}

static lv_obj_t *s_pages[NUM_MENU_TABS];

static void build_history_tab(lv_obj_t *ht)
{
    lv_obj_t *ub = theme::button(ht, nullptr, lv_pct(100), 46, hist_undo_cb, nullptr);
    lv_obj_t *ul = theme::label(ub, ICON_UNDO, &font_icons_16, theme::text());
    lv_obj_t *ut = theme::label(ub, "Undo last change", &lv_font_montserrat_18, theme::text());
    lv_obj_align(ul, LV_ALIGN_CENTER, -90, 0);
    lv_obj_align(ut, LV_ALIGN_CENTER, 14, 0);
    s_hist_list = lv_obj_create(ht);
    theme::plain(s_hist_list);
    lv_obj_set_width(s_hist_list, 300 + page_pad() - 1);   // reaches into the page's edge, for the scroll bar
    lv_obj_set_style_pad_right(s_hist_list, page_pad() - 1, 0);
    lv_obj_set_flex_grow(s_hist_list, 1);
    lv_obj_add_flag(s_hist_list, LV_OBJ_FLAG_SCROLLABLE);
    theme::scroll_page(s_hist_list);
    lv_obj_set_flex_flow(s_hist_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_hist_list, 2, 0);
    lv_obj_clear_flag(ht, LV_OBJ_FLAG_SCROLLABLE);
    fill_history();

}

static void build_tab(int t)
{
    if (t < 0 || t >= NUM_MENU_TABS || s_built[t] || !s_pages[t]) return;
    s_built[t] = true;
    lv_obj_t *p = s_pages[t];
    switch (t) {
    case TAB_MANA:     ui_mana_build(p); break;
    case TAB_CALC:     ui_calc_build(p); break;
    case TAB_DICE:     ui_dice_build(p); break;
    case TAB_HISTORY:  build_history_tab(p); break;
    case TAB_PEOPLE:   ui_people_build(p); break;
    case TAB_GAME:     build_game_tab(p); break;
    case TAB_SETTINGS: build_settings_tab(p); break;
    case TAB_SYNC:     ui_link_build_tab(p); break;   // link boards (user: own tab under Settings)
    case TAB_WIFI:     ui_wifi_build_tab(p); break;
    case TAB_UPDATE:   ui_update_build_tab(p); break;   // user: own tab under Settings
    }
}

// The menu hides the whole screen, but LVGL would still draw the game under it
// every time a page scrolls. This object lies over the game while the menu is
// open: it draws nothing itself and tells LVGL to skip everything below it.
static lv_obj_t *s_cover;

static void cover_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_DELETE) s_cover = nullptr;   // the game screen was built again
    else ((lv_cover_check_info_t *)lv_event_get_param(e))->res = LV_COVER_RES_COVER;
}

void ui_menu_cover()
{
    if ((!s_menu && !ui_planes_is_open() && !ui_kingdom_covers()) || s_cover) return;
    s_cover = lv_obj_create(lv_scr_act());
    theme::plain(s_cover);
    lv_obj_set_size(s_cover, 320, 480);
    lv_obj_clear_flag(s_cover, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_cover, cover_cb, LV_EVENT_COVER_CHECK, nullptr);
    lv_obj_add_event_cb(s_cover, cover_cb, LV_EVENT_DELETE, nullptr);
}

void ui_menu_uncover() { if (s_cover && !s_menu && !ui_planes_is_open() && !ui_kingdom_covers()) lv_obj_del(s_cover); }

void ui_menu_open(int start_tab)
{
    ui_player_panel_close();
    ui_menu_close();

    s_menu = lv_obj_create(lv_layer_top());
    theme::plain(s_menu);
    lv_obj_set_size(s_menu, 320, 480);
    lv_obj_set_style_bg_color(s_menu, theme::surface(), 0);
    lv_obj_set_style_bg_opa(s_menu, LV_OPA_COVER, 0);
    theme::trim(s_menu);
    theme::no_gloss(s_menu);   // full screen: a highlight would just look like a band
    lv_obj_add_flag(s_menu, LV_OBJ_FLAG_CLICKABLE);

    const int HEAD = 48, SUB = 48;
    lv_obj_t *head = lv_obj_create(s_menu);
    theme::plain(head);
    lv_obj_set_size(head, 320, HEAD);
    lv_obj_set_style_bg_color(head, theme::bg(), 0);
    lv_obj_set_style_bg_opa(head, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(head, folder_draw_cb, LV_EVENT_DRAW_MAIN_END, nullptr);
    for (int g = 0; g < NUM_GROUPS; g++) {
        s_group_btn[g] = theme::button(head, nullptr, FT_W, 38, group_cb, (void *)(uintptr_t)g);
        lv_obj_set_flex_flow(s_group_btn[g], LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(s_group_btn[g], LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(s_group_btn[g], 8, 0);
        theme::label(s_group_btn[g], GROUP_ICONS[g], &font_icons_16, theme::text());
        theme::label(s_group_btn[g], GROUP_NAMES[g], &lv_font_montserrat_20, theme::text());
        lv_obj_set_pos(s_group_btn[g], FT_X + g * FT_STEP, 6);
        lv_obj_set_style_bg_opa(s_group_btn[g], LV_OPA_TRANSP, 0);   // the shape is drawn by folder_draw_cb
        lv_obj_set_style_border_width(s_group_btn[g], 0, 0);
        theme::no_gloss(s_group_btn[g]);
    }
    lv_obj_t *x = theme::button(head, LV_SYMBOL_CLOSE, 52, 38, close_cb, nullptr);
    lv_obj_align(x, LV_ALIGN_RIGHT_MID, -6, 0);

    s_sub_row = lv_obj_create(s_menu);
    theme::plain(s_sub_row);
    lv_obj_set_size(s_sub_row, lv_pct(100), SUB);
    lv_obj_align(s_sub_row, LV_ALIGN_BOTTOM_LEFT, 0, 0);   // sub-tabs at the bottom (user)
    lv_obj_set_style_bg_color(s_sub_row, theme::bg(), 0);
    lv_obj_set_style_bg_opa(s_sub_row, LV_OPA_COVER, 0);
    theme::trim(s_sub_row);
    lv_obj_set_flex_flow(s_sub_row, LV_FLEX_FLOW_ROW);

    // The tabview only holds the pages; its own tab bar is hidden.
    s_tv = lv_tabview_create(s_menu, LV_DIR_TOP, 0);
    lv_obj_set_size(s_tv, lv_pct(100), 480 - HEAD - SUB - 2 * lv_obj_get_style_border_width(s_menu, 0));   // inside the frame some themes have
    lv_obj_set_pos(s_tv, 0, HEAD);
    lv_obj_set_style_bg_opa(s_tv, LV_OPA_TRANSP, 0);   // the menu's own background is right behind it
    lv_obj_add_flag(lv_tabview_get_tab_btns(s_tv), LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(lv_tabview_get_content(s_tv), LV_OBJ_FLAG_SCROLLABLE);   // tabs by tapping only

    // Pages are added in TAB_ order, but only the open one is filled in now;
    // the rest are built the first time they are opened (quicker opening).
    for (int i = 0; i < NUM_MENU_TABS; i++) {
        s_pages[i] = tab_page(s_tv, TAB_NAMES[i]);
        s_built[i] = false;
    }
    show_tab(start_tab >= 0 && start_tab < NUM_MENU_TABS ? start_tab : s_last_tab[GROUP_TOOLS]);
    ui_menu_cover();
    ui_title_hide(true);
    s_bat_timer = lv_timer_create(bat_timer_cb, 2000, nullptr);
    bat_timer_cb(nullptr);
    session_game().seal();
}

static lv_coord_t device_scroll() { return s_pages[TAB_SETTINGS] ? lv_obj_get_scroll_y(s_pages[TAB_SETTINGS]) : 0; }
static void device_scroll_to(lv_coord_t y)
{
    if (!s_pages[TAB_SETTINGS]) return;
    lv_obj_update_layout(s_pages[TAB_SETTINGS]);
    lv_obj_scroll_to_y(s_pages[TAB_SETTINGS], y, LV_ANIM_OFF);
}

const char *ui_menu_tab_name(int tab) { return TAB_NAMES[tab]; }
const char *ui_menu_tab_icon(int tab) { return TAB_ICONS[tab]; }
bool ui_menu_is_open() { return s_menu != nullptr; }

void ui_menu_close()
{
    if (!s_menu) return;
    reset_close();
    ui_link_close();
    ui_link_tab_gone();
    ui_people_tab_gone();
    ui_wifi_close();
    ui_update_close();
    ui_update_tab_gone();
    ui_wifi_tab_gone();
    ui_tools_close();
    ui_mana_close();
    lv_obj_del(s_menu);
    s_menu = nullptr;
    if (s_cover) lv_obj_del(s_cover);
    ui_title_hide(false);
    s_title = nullptr;
    s_tv = s_sub_row = nullptr;
    s_group_btn[0] = s_group_btn[1] = nullptr;
    if (s_custom) { lv_obj_del(s_custom); s_custom = nullptr; s_custom_lbl = nullptr; }
    s_hist_list = nullptr;
    s_bat_lbl = s_bat_fill = nullptr;
    for (int i = 0; i < NUM_MENU_TABS; i++) { s_pages[i] = nullptr; s_built[i] = false; }
    for (int i = 0; i < 4; i++) s_turn_ctl[i] = s_turn_row[i] = nullptr;
    if (s_bat_timer) { lv_timer_del(s_bat_timer); s_bat_timer = nullptr; }
}

static void mode_picked()     // the page again, with that mode's options, scrolled where it was
{
    lv_obj_t *p = s_pages[TAB_GAME];
    if (!p) return;
    const lv_coord_t y = lv_obj_get_scroll_y(p);
    lv_obj_clean(p);
    build_game_tab(p);
    lv_obj_update_layout(p);
    lv_obj_scroll_to_y(p, y, LV_ANIM_OFF);
    ui_options_show_opened();
}

void ui_menu_open_game() { ui_menu_open(TAB_GAME); }
void ui_menu_open_sync() { ui_menu_open(TAB_SYNC); }

void ui_menu_open_wifi()
{
    ui_update_close();
    if (!ui_menu_is_open()) ui_menu_open(TAB_WIFI);
    else show_tab(TAB_WIFI);
}
void ui_menu_news() { if (s_menu) build_sub_row(); }
void ui_menu_open_update()
{
    ui_update_close();
    if (!ui_menu_is_open()) ui_menu_open(TAB_UPDATE);
    else show_tab(TAB_UPDATE);
}
