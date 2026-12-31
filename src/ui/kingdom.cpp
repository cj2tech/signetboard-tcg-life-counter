// Kingdoms: looking at the roles, the King's fall and the end of the game.
// What is on follows from the game's State, so linked boards agree. In a secret
// game each board only shows the roles of its own players (net/link.h).
#include "ui.h"
#include "theme.h"
#include "../game/people.h"
#include "../game/session.h"
#include "../net/link.h"
#include <stdio.h>
#include <string.h>

using namespace game;

static enum Page : uint8_t { P_NONE, P_PASS, P_ROLE, P_WAIT, P_KING, P_ASK, P_END } s_page;
static lv_obj_t *s_root;             // the page, nullptr when there is none
static uint32_t  s_key;              // what it shows
static uint32_t  s_game;             // the game all this is about
static int8_t    s_look = -1;        // whose role is on the screen
static uint8_t   s_asked;            // players out when "Keep playing" was tapped: not asked again for them
static bool      s_ended;            // the end was closed
static uint8_t   s_roles[KINGDOMS_MAX];   // to see the King and the Usurper swap

static const char *const ICON[(int)Role::Count] = {ICON_KING, ICON_KNIGHT, ICON_BANDIT, ICON_ASSASSIN, ICON_USURPER};
const char *ui_role_icon(Role r) { return ICON[(int)r]; }
lv_color_t ui_role_color(Role r)
{
    static const uint32_t C[(int)Role::Count] = {0xF0C03C, 0x5AA9FF, 0xFF6B5E, 0xB98CFF, 0x4FD08A};
    const lv_color_t c = lv_color_hex(C[(int)r]);
    return theme::light() ? lv_color_mix(c, lv_color_black(), 150) : c;
}

static void tick_async(void *) { ui_kingdom_tick(); }
static void soon() { lv_async_call(tick_async, nullptr); }   // from a button on the page it changes

// The players whose role this board may show, as bits.
static uint8_t ours() { return link_role_players(session_game().num_players()); }
bool ui_role_ours(int player) { return ours() >> player & 1; }

static bool step(RoleStep what, int player, int source = 0)
{
    return session_apply(Change{(uint8_t)player, (uint8_t)Stat::Role, (uint8_t)source, what});
}

// ---------------------------------------------------------------- buttons

static void look_cb(lv_event_t *e)
{
    ui_sound_click();
    s_look = (int8_t)(intptr_t)lv_event_get_user_data(e);
    soon();
}

static void seen_cb(lv_event_t *)
{
    const int p = s_look;
    s_look = -1;
    ui_sound_click();
    if (p >= 0) step(ROLE_SEEN, p);
    soon();
}

static void start_cb(lv_event_t *)
{
    const int king = session_game().has_role(Role::King);
    if (king >= 0 && step(ROLE_START, king, session_settings().turns & TURNS_ON ? 1 : 0)) {   // 1: with their first turn
        ui_sound_monarch();
        ui_refresh_all();
    }
    soon();
}

static void menu_cb(lv_event_t *) { ui_sound_click(); ui_menu_open(); }

static void blow_cb(lv_event_t *e)
{
    const int what = (int)(intptr_t)lv_event_get_user_data(e);
    const Game &g = session_game();
    const int king = g.has_role(Role::King), usurper = g.has_role(Role::Usurper);
    if (!what || king < 0 || usurper < 0) {
        ui_sound_click();
        for (int i = 0; i < g.num_players(); i++) if (g.is_out(i)) s_asked |= (uint8_t)(1 << i);
    } else if (step((RoleStep)what, what == ROLE_USURP ? usurper : king, king)) {
        if (what == ROLE_USURP) ui_sound_monarch();
        ui_refresh_all();
        ui_undo_show();
    }
    soon();
}

static void close_cb(lv_event_t *)
{
    ui_sound_click();
    s_ended = true;
    ui_undo_show();
    soon();
}

static void again_cb(lv_event_t *) { ui_sound_click(); ui_start_new(); }

// ---------------------------------------------------------------- pages

static lv_obj_t *text(lv_obj_t *o, int y, int w, const char *s, const lv_font_t *f, lv_color_t c)
{
    lv_obj_t *l = theme::label(o, s, f, c);
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    return l;
}

static lv_obj_t *one_line(lv_obj_t *l)   // a long name ends in dots
{
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_height(l, lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
    return l;
}

// A whole screen in a player's color, or on the background without one.
static lv_color_t s_text;            // reads on it
static lv_obj_t *sheet(int player)
{
    theme::screen_bg(s_root);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_t *o = lv_obj_create(s_root);
    theme::plain(o);
    lv_obj_set_size(o, 314, 474);
    lv_obj_center(o);
    lv_obj_set_style_radius(o, theme::rad(12), 0);
    s_text = theme::text();
    if (player < 0) return o;
    const lv_color_t c = theme::player(session_game().player(player).color);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    theme::fill(o, c);
    theme::no_gloss(o);
    if (!theme::outline()) s_text = theme::on(c);
    return o;
}

static lv_obj_t *big_btn(lv_obj_t *o, const char *t, int y, int h, lv_event_cb_t cb, void *user, bool on_color)
{
    lv_obj_t *b = theme::button(o, t, 260, h, cb, user);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_t *l = lv_obj_get_child(b, 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
    if (on_color && !theme::outline()) {
        lv_obj_set_style_bg_color(b, lv_color_black(), 0);
        lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_NONE, 0);
        lv_obj_set_style_bg_opa(b, lv_color_brightness(s_text) > 128 ? LV_OPA_50 : LV_OPA_80, 0);
        lv_obj_set_style_text_color(l, lv_color_white(), 0);
    }
    return b;
}

static void menu_btn(lv_obj_t *o)    // a way out
{
    lv_obj_t *b = theme::button(o, nullptr, 48, 44, menu_cb, nullptr);
    lv_obj_align(b, LV_ALIGN_TOP_RIGHT, -8, 8);
    lv_obj_center(theme::label(b, ICON_MENU, &font_icons_16, theme::text()));
}

static void page_pass(int player, uint8_t mine)
{
    lv_obj_t *o = sheet(player);
    const int all = __builtin_popcount(mine);
    text(o, 118, 300, all > 1 ? "Pass the board to" : "This role is for", &lv_font_montserrat_20, s_text);
    one_line(text(o, 150, 300, session_game().player(player).name, &lv_font_montserrat_38, s_text));
    big_btn(o, "Tap to see your role", 262, 84, look_cb, (void *)(intptr_t)player, true);
    char t[16];
    snprintf(t, sizeof t, "%d of %d", __builtin_popcount(mine & ((1 << player) - 1)) + 1, all);
    if (all > 1) text(o, 424, 300, t, &lv_font_montserrat_16, s_text);
    menu_btn(o);
}

static void page_role(int player)
{
    const Role r = session_game().role(player);
    const RoleCard &card = ROLE_CARDS[(int)r];
    lv_obj_t *o = sheet(-1);
    lv_obj_set_style_border_width(o, 3, 0);
    lv_obj_set_style_border_color(o, theme::player(session_game().player(player).color), 0);
    char t[40];
    snprintf(t, sizeof t, "%s, you are %s", session_game().player(player).name, r == Role::Bandit ? "a" : "the");
    text(o, 34, 290, t, &lv_font_montserrat_18, theme::text_dim());
    text(o, 88, 290, ui_role_icon(r), &font_role_72, ui_role_color(r));
    text(o, 186, 290, card.name, &lv_font_montserrat_34, theme::text());
    text(o, 244, 264, card.goal, &lv_font_montserrat_18, theme::text());
    lv_obj_t *b = big_btn(o, "Got it, hide it", 396, 60, seen_cb, nullptr, false);
    lv_obj_set_width(b, 284);
    theme::set_fill(b, theme::accent());
}

static void page_wait(int seen, int all)
{
    lv_obj_t *o = sheet(-1);
    char t[32];
    text(o, 150, 290, "Waiting for the others", &lv_font_montserrat_24, theme::text());
    snprintf(t, sizeof t, "%d of %d know their role", seen, all);
    text(o, 190, 290, t, &lv_font_montserrat_16, theme::text_dim());
    big_btn(o, "Start now", 360, 60, start_cb, nullptr, false);
    menu_btn(o);
}

static void page_king()
{
    const Game &g = session_game();
    const int king = g.has_role(Role::King);
    lv_obj_t *o = sheet(king);
    text(o, 92, 300, ICON_KING, &font_role_72, s_text);
    char t[40];
    snprintf(t, sizeof t, "%s is the King", g.player(king).name);
    lv_point_t sz;
    lv_txt_get_size(&sz, t, &lv_font_montserrat_24, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    text(o, 192, 304, t, sz.x > 304 ? &lv_font_montserrat_18 : &lv_font_montserrat_24, s_text);
    snprintf(t, sizeof t, "%d life, and goes first", g.player(king).life);
    text(o, 236, 300, t, &lv_font_montserrat_18, s_text);
    big_btn(o, "Start the game", 348, 64, start_cb, nullptr, true);
    menu_btn(o);
}

static void page_ask()
{
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_60, 0);
    lv_obj_t *box = lv_obj_create(s_root);
    theme::plain(box);
    lv_obj_set_size(box, 300, LV_SIZE_CONTENT);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, theme::surface(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, theme::rad(16), 0);
    lv_obj_set_style_border_width(box, 3, 0);
    lv_obj_set_style_border_color(box, ui_role_color(Role::King), 0);
    lv_obj_set_style_pad_all(box, 14, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(box, 10, 0);
    lv_obj_t *r = lv_obj_create(box);
    theme::plain(r);
    lv_obj_set_size(r, lv_pct(100), 30);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 10, 0);
    theme::label(r, ICON_KING, &font_role_24, ui_role_color(Role::King));
    theme::label(r, "The King is down", &lv_font_montserrat_20, theme::text());
    text(box, 0, lv_pct(100), "Did the Usurper deal the final blow?", &lv_font_montserrat_16, theme::text_dim());
    static const struct { const char *t; int what; } B[3] = {{"Yes, they are the new King", ROLE_USURP}, {"No, the Bandits win", ROLE_FELL}, {"Keep playing", 0}};
    for (const auto &k : B) {
        lv_obj_t *b = theme::button(box, k.t, lv_pct(100), k.what ? 52 : 42, blow_cb, (void *)(intptr_t)k.what);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_16, 0);
        if (k.what != ROLE_USURP) continue;
        theme::set_fill(b, theme::go());
        lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lv_color_white(), 0);
    }
}

static void page_end(Reign won)
{
    const Game &g = session_game();
    static const struct { const char *t; Role icon, also; } W[4] = {
        {"The King wins!", Role::King, Role::King}, {"The King and Knight win!", Role::King, Role::Knight},
        {"The Bandits win!", Role::Bandit, Role::Bandit}, {"The Assassin wins!", Role::Assassin, Role::Assassin}};
    const auto &w = W[(int)won - (int)Reign::King];
    uint8_t winners = 0;
    for (int i = 0; i < g.num_players(); i++) if (g.role(i) == w.icon || g.role(i) == w.also) winners |= (uint8_t)(1 << i);
    if (people::any_saved()) people::record(winners);
    lv_obj_t *o = sheet(-1);
    text(o, 14, 300, ui_role_icon(w.icon), &font_role_72, ui_role_color(w.icon));
    text(o, 98, 306, w.t, &lv_font_montserrat_24, theme::text());
    for (int i = 0; i < g.num_players(); i++) {
        const Role r = g.role(i);
        lv_obj_t *q = lv_obj_create(o);
        theme::plain(q);
        lv_obj_set_size(q, 290, 40);
        lv_obj_align(q, LV_ALIGN_TOP_MID, 0, 138 + i * 46);
        lv_obj_set_style_radius(q, theme::rad(10), 0);
        lv_obj_set_style_bg_color(q, theme::surface(), 0);
        lv_obj_set_style_bg_opa(q, LV_OPA_COVER, 0);
        const bool winner = r == w.icon || r == w.also;
        if (winner) {
            lv_obj_set_style_border_width(q, 3, 0);
            lv_obj_set_style_border_color(q, theme::accent(), 0);
        }
        const int in = winner ? 0 : 3;   // the border takes room
        lv_obj_t *dot = lv_obj_create(q);
        theme::plain(dot);
        lv_obj_set_size(dot, 16, 16);
        lv_obj_set_style_radius(dot, 8, 0);
        lv_obj_set_style_bg_color(dot, theme::player(g.player(i).color), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_align(dot, LV_ALIGN_LEFT_MID, 9 + in, 0);
        lv_obj_t *n = one_line(theme::label(q, g.player(i).name, &lv_font_montserrat_16, theme::text()));
        lv_obj_set_width(n, 126);
        lv_obj_align(n, LV_ALIGN_LEFT_MID, 33 + in, 0);
        lv_obj_t *ic = theme::label(q, ui_role_icon(r), &font_role_24, ui_role_color(r));
        lv_obj_set_width(ic, 34);
        lv_obj_set_style_text_align(ic, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(ic, LV_ALIGN_RIGHT_MID, -5 - in, 0);
        lv_obj_align(theme::label(q, ROLE_CARDS[(int)r].name, &lv_font_montserrat_16, ui_role_color(r)), LV_ALIGN_RIGHT_MID, -44 - in, 0);
    }
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = theme::button(o, i ? "New game" : "Close", 141, 46, i ? again_cb : close_cb, nullptr);
        lv_obj_align(b, LV_ALIGN_BOTTOM_LEFT, 12 + i * 149, -4);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_16, 0);
        if (i) theme::set_fill(b, theme::accent());
    }
}

// ---------------------------------------------------------------- which page

void ui_kingdom_tick()
{
    const Game &g = session_game();
    const State &st = g.state();
    if (st.game_id != s_game) {
        s_game = st.game_id;
        s_look = -1;
        s_asked = 0;
        s_ended = false;
        memcpy(s_roles, st.role, sizeof s_roles);
    }
    if (g.kingdom() && memcmp(s_roles, st.role, sizeof s_roles)) {   // the King and the Usurper swapped, maybe on another board
        memcpy(s_roles, st.role, sizeof s_roles);
        ui_rebuild();                 // no "-39" on the tiles
        return;
    }
    Page want = P_NONE;
    int arg = 0, seen = 0;
    uint8_t mine = 0;
    if (g.kingdom() && !link_waiting() && !(link_is_client() && link_status() != LinkStatus::Linked)) {   // host gone: the menu is needed
        const Reign now = g.reign();
        if (now == Reign::Playing || now == Reign::WhoDidIt) s_ended = false;
        uint8_t out = 0;
        for (int i = 0; i < g.num_players(); i++) if (g.is_out(i)) out |= (uint8_t)(1 << i);
        s_asked &= out;               // back in: ask again the next time
        if (g.roles_dealing()) {
            mine = ours();
            if (s_look >= 0 && ((st.roles_seen | ~mine) >> s_look & 1)) s_look = -1;
            for (int i = g.num_players() - 1; i >= 0; i--) {
                if (st.roles_seen >> i & 1) seen++;
                else if (mine >> i & 1) { want = P_PASS; arg = i; }
            }
            if (s_look >= 0) { want = P_ROLE; arg = s_look; }
            else if (want == P_NONE && g.roles_all_seen()) want = P_KING;
            else if (want == P_NONE) { want = P_WAIT; arg = seen; }
        } else if (ui_out_settled()) {
            if (now == Reign::WhoDidIt) { if (out & ~s_asked) want = P_ASK; }
            else if (now != Reign::Playing && !s_ended) { want = P_END; arg = (int)now; }
        }
    }
    const uint32_t key = (uint32_t)want | (uint32_t)arg << 8 | (uint32_t)mine << 16;
    if (s_root ? key == s_key : want == P_NONE) return;
    if (want == P_NONE) { ui_kingdom_close(); return; }
    if (!s_root) {
        if (lv_obj_get_child_cnt(lv_layer_top()) > 0) return;   // later, when nothing covers the game
        s_root = lv_obj_create(lv_layer_top());
        theme::plain(s_root);
        lv_obj_set_size(s_root, 320, 480);
        lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
        ui_menu_cover();
    }
    lv_obj_clean(s_root);
    s_page = want;
    s_key = key;
    ui_dim_wake();
    switch (want) {
    case P_PASS: page_pass(arg, mine); break;
    case P_ROLE: page_role(arg); break;
    case P_WAIT: page_wait(seen, g.num_players()); break;
    case P_KING: page_king(); break;
    case P_ASK:  page_ask(); ui_menu_uncover(); break;
    default:     page_end((Reign)arg); ui_sound_monarch(); break;
    }
}

bool ui_kingdom_is_open() { return s_root; }
bool ui_kingdom_covers() { return s_root && s_page != P_ASK; }

void ui_kingdom_close()
{
    if (!s_root) return;
    lv_obj_del_async(s_root);
    s_root = nullptr;
    s_page = P_NONE;
    ui_menu_uncover();
}
