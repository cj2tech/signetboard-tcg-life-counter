// Starting a game: the mode, how many players, their life, what this board shows, then how they sit around it.
#include "ui.h"
#include "theme.h"
#include "seats.h"
#include "touch_guard.h"
#include "trackers.h"
#include "../game/people.h"
#include "../game/session.h"
#include "../game/storage.h"
#include "../net/link.h"
#include <stdio.h>
#include <string.h>

using namespace game;

static lv_obj_t *s_page, *s_custom_lbl, *s_options;
static Setup     s_su;                          // the game being set up
static Setup     s_mix;                         // Custom: as its options were, before the number of players
static bool      s_hits;                        // Custom: commander damage also lowers life
static int       s_custom, s_players;           // s_players 0: only the seating of the game that is on
static bool      s_from_mode;                       // started with "Game mode"
static bool      s_ask_mode;                        // its first page is the list of modes
static enum { AT_MODE, AT_OPTIONS, AT_PLAYERS, AT_WHO, AT_LIFE, AT_CUSTOM, AT_TEAMS, AT_ARCH, AT_VIEW, AT_TURN, AT_SEATS, AT_PICK } s_at;   // the page on now
static int       s_tiles;                           // tiles on this board, and whose they are
static uint8_t   s_shown[MAX_PLAYERS];
static bool      s_whole;                           // the new game shows everyone on this board
static enum { SHOW_ALL, SHOW_FOCUS, SHOW_SINGLE } s_show;   // picked for the new game

static void    (*s_link_done)();                  // picking for a linked board: go on here
static void    (*s_mode_done)();                  // only the mode, from Settings > Game: go on here
static void    (*s_arch_done)();                  // only the archenemy, likewise
static void    (*s_host_done)();                  // a new game to host: go on here after its life total
static void    (*s_view_changed)();               // the view of the game that is on, from Settings > Game
static uint8_t   s_colors[MAX_PLAYERS];             // the players' colors, by player

static people::Seat s_who[MAX_PLAYERS];             // who plays the new game
static bool      s_who_on;                          // it is asked: not on linked boards, their names come from the boards

static int16_t *s_custom_life;       // the one the Custom page is about
static bool     s_custom_opt;        // it goes back to the options

static bool teams() { return has_pairs(s_su); }
static bool kings() { return has_roles(s_su); }
static bool arch_mode() { return s_su.mode == (uint8_t)Mode::Archenemy || (is_custom(s_su) && s_su.arch && !teams() && s_players >= 3); }   // asks who it is before the life totals
static void show_mode();
static void show_options();
static void show_players();
static void show_life();
static void show_who();
static void show_custom(const char *title = nullptr);
static void show_teams();
static void show_arch();
static void show_view();
static void after_players();
static void show_seats();
static void view_page();
static void pick_page();
static void turn_page();
static void back_cb(lv_event_t *);

static lv_obj_t *page(const char *title)
{
    ui_start_close();
    s_page = lv_obj_create(lv_layer_top());
    theme::plain(s_page);
    lv_obj_set_size(s_page, 320, 480);
    theme::screen_bg(s_page);
    lv_obj_set_style_bg_opa(s_page, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_page, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *b = theme::button(s_page, LV_SYMBOL_LEFT, 48, 44, back_cb, nullptr);
    lv_obj_align(b, LV_ALIGN_TOP_LEFT, 8, 8);
    lv_obj_t *l = theme::label(s_page, title, &lv_font_montserrat_20, theme::text());
    lv_obj_align(l, LV_ALIGN_TOP_MID, 24, 18);
    return s_page;
}

static void mark(lv_obj_t *b)      // the choice used last time
{
    lv_obj_set_style_outline_width(b, 3, 0);
    lv_obj_set_style_outline_pad(b, 0, 0);
    lv_obj_set_style_outline_color(b, theme::accent(), 0);
}

static lv_obj_t *part(lv_obj_t *o, int x, int y, int w, int h, int r, lv_color_t c, lv_opa_t opa = LV_OPA_COVER)
{
    lv_obj_t *p = lv_obj_create(o);
    theme::plain(p);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(p, w, h);
    lv_obj_set_pos(p, x, y);
    lv_obj_set_style_radius(p, r, 0);
    lv_obj_set_style_bg_color(p, c, 0);
    lv_obj_set_style_bg_opa(p, opa, 0);
    return p;
}

// A person, u pixels tall, whose head points away from the edge they sit at.
static void person(lv_obj_t *tile, int cx, int cy, int u, int rot, lv_color_t c)
{
    const int d = u * 48 / 100, bw = u * 86 / 100, bh = u * 44 / 100, o = u / 2;
    const bool side = rot == 90 || rot == 270;
    const int s = rot == 0 || rot == 270 ? -1 : 1;     // the head's side: up or left / down or right
    const int head = s < 0 ? -o : o - d, body = s < 0 ? o - bh : -o;
    if (side) {
        part(tile, cx + head, cy - d / 2, d, d, d, c);
        part(tile, cx + body, cy - bw / 2, bh, bw, bh / 2, c);
    } else {
        part(tile, cx - d / 2, cy + head, d, d, d, c);
        part(tile, cx - bw / 2, cy + body, bw, bh, bh / 2, c);
    }
}

// The board as it will look: tiles in the players' colors, an empty spot dark.
static void picture(lv_obj_t *card, int layout, int w, int h, int y)
{
    lv_obj_t *box = part(card, 0, 0, w, h, 6, theme::light() ? lv_color_hex(0x707070) : lv_color_black());
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, y);
    seats::Seat st[seats::MAX_SEATS];
    seats::Point menu;
    const int n = seats::get(s_tiles, layout, st, &menu);
    for (int i = 0; i < n; i++) {
        const int x0 = st[i].x * w / 320, y0 = st[i].y * h / 480, x1 = (st[i].x + st[i].w) * w / 320, y1 = (st[i].y + st[i].h) * h / 480;
        const int tw = x1 - x0 - 2, th = y1 - y0 - 2;
        const bool empty = st[i].player < 0;
        const lv_color_t c = empty ? theme::surface() : theme::player(s_colors[s_shown[st[i].player]]);
        lv_obj_t *t = part(box, x0 + 1, y0 + 1, tw, th, theme::rad(4), c, empty ? LV_OPA_50 : LV_OPA_COVER);
        if (!empty) person(t, tw / 2, th / 2, LV_MIN(LV_MIN(tw, th) * 7 / 10, 34), st[i].rot, theme::on(c));
    }
    if (menu.y > 420) part(box, w / 2 - 5, menu.y * h / 480 - 5, 10, 10, 5, theme::text_dim());   // its own strip
}

// ---------------------------------------------------------------- start

static void new_game()
{
    if (s_host_done || link_status() == LinkStatus::Hosting) people::begin(nullptr, 0);
    else if (!link_is_client()) {
        if (!s_who_on) {
            memset(s_who, 0, sizeof s_who);
            if (s_players == 1 && people::my_name()[0]) s_who[0].pid = people::ME;
        }
        people::begin(s_who, s_players);
    }
    session_new_game(s_su, s_players);
    if (!s_from_mode || !is_custom(s_su)) return;
    if (s_mix.arch && !s_su.arch && !teams()) {      // one or two players had no archenemy: the next game may
        if (s_su.life != usual_life(s_su)) s_mix.life = s_su.life;
        session_set_custom(s_mix);
        if (!link_is_client()) session_setup() = s_mix;
    }
    if (s_hits != (session_game().state().cmd_dmg_hits_life != 0)) session_set_cmd_dmg_hits_life(s_hits);
}

static void start_game()
{
    const int players = s_players;
    ui_start_close();
    ui_menu_close();
    ui_title_close();
    if (link_status() == LinkStatus::Hosting && !link_started()) link_lobby_start();   // boards in the lobby come along
    if (s_whole) {   // not linked: the view picked, All with one player
        Settings &st = session_settings();
        st.view = (uint8_t)(s_show == SHOW_ALL ? ViewMode::Table : ViewMode::Single);
        if (s_show != SHOW_ALL) st.focus = s_show == SHOW_FOCUS;
        session_settings_changed();
    }
    new_game();
    ui_rebuild();
    ui_sound_up();
    if (players > 1) ui_pick_first_player();   // straight on to who goes first
}

// Without asking for the mode: teams in Custom already say how many play.
static uint8_t first_page() { return is_custom(s_su) && teams() ? s_who_on ? AT_WHO : AT_LIFE : AT_PLAYERS; }

static void back_cb(lv_event_t *)
{
    ui_sound_click();
    if (s_at == AT_PLAYERS && is_custom(s_su) && s_mix.arch) s_su = s_mix;       // one or two players had no archenemy
    if ((s_at == AT_TURN || s_at == AT_SEATS) && !s_players) pick_page();
    else if (s_at == AT_TURN && s_players > 1) view_page();
    else if (s_link_done || s_arch_done) ui_start_close();       // the picked players are still below
    else if (s_at == AT_OPTIONS) show_mode();
    else if (s_at == AT_WHO && !s_from_mode) ui_start_close();   // Quick Play starts with it
    else if (s_at == first_page() && !s_ask_mode) ui_start_close();
    else if (s_at == AT_PLAYERS && is_custom(s_su)) show_options();
    else if (s_at == AT_PLAYERS) show_mode();
    else if (s_at == AT_WHO && is_custom(s_su) && teams()) show_options();
    else if (s_at == AT_WHO) show_players();
    else if (s_at == AT_LIFE && arch_mode()) show_arch();
    else if (s_who_on && (s_at == AT_LIFE || (s_at == AT_ARCH && arch_mode()) || (s_at == AT_VIEW && !s_from_mode))) show_who();
    else if (s_at == AT_ARCH && arch_mode()) show_players();
    else if (s_at == AT_LIFE && teams() && is_custom(s_su)) show_options();
    else if (s_at == AT_LIFE) show_players();
    else if (s_at == AT_SEATS && s_whole && s_players > 1) show_view();
    else if ((s_at == AT_VIEW || s_at == AT_TURN || s_at == AT_SEATS) && s_players && s_from_mode && teams()) show_teams();
    else if (s_at == AT_CUSTOM && s_custom_opt) show_options();
    else if (s_at == AT_CUSTOM || s_at == AT_TEAMS || s_at == AT_ARCH || ((s_at == AT_VIEW || s_at == AT_TURN || s_at == AT_SEATS) && s_players && s_from_mode)) show_life();
    else ui_start_close();
}

static void link_done()
{
    void (*done)() = s_link_done;
    ui_start_close();
    done();
}

static void layout_cb(lv_event_t *e)
{
    session_set_seating(s_tiles, (int)(intptr_t)lv_event_get_user_data(e));
    if (s_link_done) { link_done(); return; }
    if (s_players) { start_game(); return; }
    ui_start_close();          // only the seating, from Settings > Game
    ui_menu_close();
    ui_rebuild();
    ui_sound_up();
}

// ---------------------------------------------------------------- pages

LV_FONT_DECLARE(font_scheme_28);     // "1": the Archenemy symbol
LV_FONT_DECLARE(font_planar_26);     // "1": planeswalk
LV_FONT_DECLARE(font_bounty_28);     // "1": the cowboy

// Shown here and in Settings > Game (menu.cpp). A new mode also needs its row here.
static const struct { const char *name, *text, *icon; } MODES[(int)Mode::Count] = {
    {"Standard", "Everyone for themselves", ICON_USER},
    {"Commander", "Commander damage rules", ICON_CMD},
    {"", "", ICON_USERS},                       // HEADS
    {"Kingdoms", "Secret roles, 5 or 6 players", ICON_KING},
    {"Archenemy", "One player against the rest", "1"},
    {"Planechase", "Plane cards and the planar die", "1"},
    {"Bounty", "A reward to race for", "1"},
    {"Custom", "Mix the options of every mode", ICON_COG},
};
// Two-Headed Giant: without and with commander damage. The names go by the size of the teams.
static const char *const HEADS[2][2] = {{"2HG Standard", "2HG Commander"}, {"3HG Standard", "3HG Commander"}};
static const char *const HEADS_TEXT[2] = {"Teams of 2 or 3, shared life", "Teams with commander rules"};
static constexpr int WITH_CMD = 0x10;       // a row on the page: the mode, and this for the second one of Two-Headed Giant
static const uint8_t ORDER[] = {(uint8_t)Mode::Standard, (uint8_t)Mode::Commander, (uint8_t)Mode::TwoHeaded, (uint8_t)Mode::TwoHeaded | WITH_CMD, (uint8_t)Mode::Planechase, (uint8_t)Mode::Archenemy, (uint8_t)Mode::Bounty, (uint8_t)Mode::Kingdoms, (uint8_t)Mode::Custom};
const char *ui_mode_name(const Setup &su) { return su.mode == (uint8_t)Mode::TwoHeaded ? HEADS[team_size(su) - 2][su.cmd_dmg != 0] : MODES[su.mode < (int)Mode::Count ? su.mode : 0].name; }
const char *ui_mode_text(const Setup &su) { return su.mode == (uint8_t)Mode::TwoHeaded ? HEADS_TEXT[su.cmd_dmg != 0] : MODES[su.mode < (int)Mode::Count ? su.mode : 0].text; }

// How many play is known: who they are, then the rules.
static void to_rules() { if (!s_from_mode) show_view(); else if (arch_mode()) show_arch(); else show_life(); }
static void after_players()
{
    uint16_t id[people::MAX];
    s_who_on = s_players > 1 && !s_host_done && !s_mode_done && (link_status() == LinkStatus::Off || link_status() == LinkStatus::Searching)
               && (s_from_mode || people::my_name()[0] || people::list(id));     // Quick Play: only with someone to pick
    if (s_who_on) show_who();
    else to_rules();
}

// Custom: the size of the teams is one of its options.
static void to_players()
{
    s_players = is_custom(s_su) && teams() ? 2 * team_size(s_su) : 0;
    if (s_players) after_players();
    else show_players();
}

static void mode_cb(lv_event_t *e)
{
    ui_sound_click();
    const int pick = (int)(uintptr_t)lv_event_get_user_data(e);
    const uint8_t mode = pick & 0xF;
    const bool cmd = pick & WITH_CMD;
    session_set_custom(s_su);         // to come back to
    if (mode == (uint8_t)Mode::Custom) {
        if (!is_custom(s_su)) s_su = session_custom();
    } else if (mode != s_su.mode || (mode == (uint8_t)Mode::TwoHeaded && cmd != (s_su.cmd_dmg != 0))) {
        s_su.poison = 0;
        s_su.mate = s_su.roles = 0;
        s_su.planes = mode == (uint8_t)Mode::Planechase ? session_plane_sets() : 0;
        s_su.bounty = mode == (uint8_t)Mode::Bounty;
        s_su.arch = mode == (uint8_t)Mode::Archenemy;             // the first player, until another is picked
        s_su.schemes = s_su.arch ? session_scheme_sets() : 0;
        s_su.mode = mode;
        s_su.cmd_dmg = mode == (uint8_t)Mode::TwoHeaded ? cmd : mode != (uint8_t)Mode::Standard;
        s_su.life = (int16_t)usual_life(s_su);
        s_su.arch_life = usual_arch_life(s_su);
    }
    if (!s_mode_done) {
        if (is_custom(s_su)) show_options();
        else to_players();
        return;
    }
    void (*done)() = s_mode_done;
    session_setup() = s_su;
    ui_start_close();
    done();
}

static void show_mode()
{
    s_at = AT_MODE;
    lv_obj_t *p = page("Game mode");
    for (int k = 0; k < (int)sizeof(ORDER); k++) {
        const int i = ORDER[k] & 0xF;
        Setup su;                                  // for its name
        su.mode = (uint8_t)i;
        su.cmd_dmg = (ORDER[k] & WITH_CMD) != 0;
        const bool on = i == s_su.mode && (i != (int)Mode::TwoHeaded || su.cmd_dmg == (s_su.cmd_dmg != 0));
        lv_obj_t *b = theme::button(p, nullptr, 304, 42, mode_cb, (void *)(uintptr_t)ORDER[k]);
        lv_obj_set_pos(b, 8, 58 + k * 46);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_border_width(b, 0, 0);
        if (on) mark(b);
        lv_obj_t *ic = theme::label(b, MODES[i].icon, i == (int)Mode::Kingdoms ? &font_role_24 : i == (int)Mode::Archenemy ? &font_scheme_28 : i == (int)Mode::Planechase ? &font_planar_26 : i == (int)Mode::Bounty ? &font_bounty_28 : &font_icons_24, on ? theme::accent() : theme::text_dim());
        lv_obj_set_width(ic, 48);
        lv_obj_set_style_text_align(ic, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(ic, LV_ALIGN_LEFT_MID, 2, 0);
        lv_obj_align(theme::label(b, ui_mode_name(su), &lv_font_montserrat_18, theme::text()), LV_ALIGN_LEFT_MID, 54, -9);
        lv_obj_align(theme::label(b, ui_mode_text(su), &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_LEFT_MID, 54, 11);
    }
}

static void players_cb(lv_event_t *e)
{
    ui_sound_click();
    s_players = (int)(intptr_t)lv_event_get_user_data(e);
    if (teams()) set_team_size(s_su, s_players / 2);
    s_su = setup_for(s_su, s_players);
    after_players();
}

static void show_players()
{
    s_at = AT_PLAYERS;
    lv_obj_t *p = page("How many players?");
    for (int i = 0; kings() && i < 2; i++) {      // with the roles they get
        lv_obj_t *b = theme::button(p, nullptr, 304, 168, players_cb, (void *)(intptr_t)(KINGDOMS_MIN + i));
        lv_obj_set_pos(b, 8, 66 + i * 180);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_align(theme::label(b, i ? "6" : "5", &lv_font_montserrat_48, theme::text()), LV_ALIGN_TOP_MID, 0, 10);
        static const Role R[6] = {Role::King, Role::Knight, Role::Bandit, Role::Bandit, Role::Assassin, Role::Usurper};
        const int n = KINGDOMS_MIN + i;
        for (int k = 0; k < n; k++) lv_obj_align(theme::label(b, ui_role_icon(R[k]), &font_role_24, ui_role_color(R[k])), LV_ALIGN_TOP_MID, k * 40 - (n - 1) * 20, 84);
        lv_obj_align(theme::label(b, i ? "The same, and a Usurper" : "King, Knight, 2 Bandits, Assassin", &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_TOP_MID, 0, 128);
        if (session_game().num_players() == n) mark(b);
    }
    for (int i = 0; teams() && i < 2; i++) {      // two against two, or three against three
        Setup su = s_su;
        set_team_size(su, 2 + i);
        lv_obj_t *b = theme::button(p, nullptr, 304, 168, players_cb, (void *)(intptr_t)(4 + 2 * i));
        lv_obj_set_pos(b, 8, 66 + i * 180);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_align(theme::label(b, i ? "6" : "4", &lv_font_montserrat_48, theme::text()), LV_ALIGN_TOP_MID, 0, 6);
        for (int k = 0; k < 2; k++)
            for (int j = 0; j < 2 + i; j++) lv_obj_align(theme::label(b, ICON_USER, &font_icons_24, theme::player(k ? 2 + i : 0)), LV_ALIGN_TOP_MID, (k ? 1 : -1) * (30 + j * 34), 68);
        lv_obj_align(theme::label(b, i ? "Three-Headed Giant" : "Two-Headed Giant", &lv_font_montserrat_16, theme::text()), LV_ALIGN_TOP_MID, 0, 108);
        char t[48];
        snprintf(t, sizeof t, "%d life and %d poison for a team", usual_life(su), usual_poison(su));
        lv_obj_align(theme::label(b, t, &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_TOP_MID, 0, 134);
        if (session_game().mode() == Mode::TwoHeaded && session_game().num_players() == 4 + 2 * i) mark(b);
    }
    if (kings() || teams()) return;
    const int first = players_min(s_su), n = players_max(s_su) - first + 1, h = 408 / ((n + 1) / 2);
    for (int i = 0; i < n; i++) {
        char t[4];
        snprintf(t, sizeof t, "%d", first + i);
        lv_obj_t *b = theme::button(p, t, 148, h - 8, players_cb, (void *)(intptr_t)(first + i));
        lv_obj_set_pos(b, 8 + (i & 1) * 156, 66 + i / 2 * h);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_48, 0);
    }
}

// ---------------------------------------------------------------- who's playing

static void seat_name(char *t, int i)       // in the game being set up
{
    const people::Person *p = s_who[i].pid > people::ME ? people::get(s_who[i].pid) : nullptr;
    const char *n = s_who[i].pid == people::ME ? people::my_name() : p ? p->name : s_who[i].name;
    if (n[0]) snprintf(t, NAME_LEN, "%s", n);
    else snprintf(t, NAME_LEN, "Player %d", i + 1);
}

// On the teams' and the archenemy's pages, also for the game that is on.
static const char *name_of(int i)
{
    static char t[NAME_LEN];
    if (!s_who_on || !s_players) return session_game().player(i).name;
    seat_name(t, i);
    return t;
}

static bool s_who_new;               // a seat was changed
static void seat_cb(lv_event_t *e)
{
    ui_sound_click();
    ui_people_pick((int)(intptr_t)lv_event_get_user_data(e), s_who, s_players, show_who);
    s_who_new = true;
}

static void show_who()
{
    s_at = AT_WHO;
    lv_obj_t *p = page("Who's playing?");
    lv_obj_align(lv_obj_get_child(p, 1), LV_ALIGN_TOP_MID, -4, 18);
    lv_obj_t *nx = theme::button(p, "Next", 64, 44, [](lv_event_t *) { ui_sound_click(); to_rules(); }, nullptr);
    lv_obj_align(nx, LV_ALIGN_TOP_RIGHT, -8, 8);
    theme::set_fill(nx, theme::accent());
    const int cols = s_players > 4 ? 2 : 1, w = cols > 1 ? 148 : 304;
    bool any = false;
    for (int i = 0; i < s_players; i++) {
        const lv_color_t c = theme::player(i), on = theme::outline() ? theme::text() : theme::on(c);
        const bool known = s_who[i].pid || s_who[i].name[0];
        any |= known && s_who[i].pid != people::ME;
        lv_obj_t *b = theme::button(p, nullptr, w, 80, seat_cb, (void *)(intptr_t)i);
        lv_obj_set_pos(b, 8 + i % cols * 156, 66 + i / cols * 88);
        lv_obj_set_style_pad_all(b, 0, 0);
        theme::fill(b, c);
        char t[24];
        seat_name(t, i);
        const int x = cols > 1 ? 10 : 16;
        lv_obj_align(theme::label(b, t, cols > 1 ? &lv_font_montserrat_18 : &lv_font_montserrat_24, on), LV_ALIGN_LEFT_MID, x, -12);
        if (known) snprintf(t, sizeof t, "Player %d", i + 1);
        else snprintf(t, sizeof t, cols > 1 ? "Guest" : "Guest, tap to choose");
        lv_obj_align(theme::label(b, t, &lv_font_montserrat_14, on), LV_ALIGN_LEFT_MID, x, 17);
        lv_obj_align(theme::label(b, LV_SYMBOL_RIGHT, &lv_font_montserrat_18, on), LV_ALIGN_RIGHT_MID, cols > 1 ? -8 : -14, 0);
    }
    lv_obj_align(theme::label(p, any && !s_who_new ? "Same as last game. Tap a seat to change it." : "Tap a seat to choose who sits there.", &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_BOTTOM_MID, 0, -26);
}

// The life total is picked: on to the teams, or what this board shows.
static void after_life() { if (teams()) show_teams(); else show_view(); }

static void life_cb(lv_event_t *e)
{
    ui_sound_click();
    s_su.life = (int16_t)life_choice(s_su, (int)(intptr_t)lv_event_get_user_data(e));
    after_life();
}

static void king_life_cb(lv_event_t *e);
static void life_again() { lv_async_call([](void *) { if (s_page && s_at == AT_LIFE) show_life(); }, nullptr); }   // from a switch on the page

static void cmd_cb(lv_event_t *e)
{
    { FollowLife f(s_su); s_su.cmd_dmg = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); }
    ui_sound_click();
    life_again();
}

static void custom_cb(lv_event_t *) { ui_sound_click(); s_custom_life = &s_su.life; show_custom(); }

static void best_of_3_cb(lv_event_t *e)
{
    s_su.best_of_3 = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    ui_sound_click();
}

// Kingdoms: who sees the roles, the King's life, and the others'. "Next" goes on.
static void king_life_cb(lv_event_t *e)
{
    const int u = (int)(intptr_t)lv_event_get_user_data(e), i = u & 3;
    int16_t &life = u & 4 ? s_su.arch_life : s_su.life;
    ui_sound_click();
    if (i == 3) { s_custom_life = &life; show_custom(); return; }
    life = (int16_t)(u & 4 ? king_choice(i) : life_choice(s_su, i));
    life_again();
}

static void roles_cb(lv_event_t *e)
{
    ui_sound_click();
    s_su.open_roles = lv_event_get_user_data(e) != nullptr;
    life_again();
}

static void next_cb(lv_event_t *) { ui_sound_click(); after_life(); }

static void kings_page(lv_obj_t *p)
{
    lv_obj_t *nx = theme::button(p, "Next", 64, 44, next_cb, nullptr);
    lv_obj_align(nx, LV_ALIGN_TOP_RIGHT, -8, 8);
    theme::set_fill(nx, theme::accent());
    auto pick = [&](const char *t, int x, int y, int w, int h, const lv_font_t *f, bool on, lv_event_cb_t cb, int user) {
        lv_obj_t *b = theme::button(p, t, w, h, cb, (void *)(intptr_t)user);
        lv_obj_set_pos(b, x, y);
        lv_obj_set_style_pad_hor(b, 0, 0);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), f, 0);
        if (on) theme::set_fill(b, theme::accent());
    };
    auto head = [&](const char *t, int y, const lv_font_t *f, lv_color_t c) { lv_obj_set_pos(theme::label(p, t, f, c), 16, y); };
    const int top = is_custom(s_su) ? 66 : 168;      // Custom: the roles are with its options
    if (!is_custom(s_su)) {
        head("Roles", 62, &lv_font_montserrat_16, theme::text());
        for (int i = 0; i < 2; i++) pick(i ? "Public" : "Secret", 8 + i * 156, 84, 148, 52, &lv_font_montserrat_20, i == s_su.open_roles, roles_cb, i);
        head(s_su.open_roles ? "Everyone sees every role." : "Only you see yours. The King is known.", 142, &lv_font_montserrat_14, theme::text_dim());
    }
    for (int k = 0; k < 2; k++) {
        const int y = top + k * 78, life = k ? s_su.life : s_su.arch_life;
        head(k ? "Everyone else's life" : "The King's life", y, &lv_font_montserrat_16, theme::text());
        bool usual = false;
        for (int i = 0; i < 4; i++) {
            const int v = k ? life_choice(s_su, LV_MIN(i, 2)) : king_choice(i);
            const bool on = i < 3 ? life == v : !usual;
            usual |= on;
            char t[8] = "Custom";
            if (i < 3 || on) snprintf(t, sizeof t, "%d", i < 3 ? v : life);
            pick(t, 8 + i * 77, y + 22, 73, 46, i < 3 || on ? &lv_font_montserrat_20 : &lv_font_montserrat_16, on, king_life_cb, i + (k ? 0 : 4));
        }
    }
}

static void show_life()
{
    s_at = AT_LIFE;
    lv_obj_t *p = page(kings() ? is_custom(s_su) ? "Life totals" : "Roles and life" : !arch_on(s_su, s_players) ? "Starting life total" : arch_team(s_su, s_players) ? "The team's life total" : "The others' life total");
    auto line = [&](const char *name, int up, bool on, lv_event_cb_t cb) {
        lv_obj_align(theme::label(p, name, strlen(name) < 12 ? &lv_font_montserrat_20 : &lv_font_montserrat_18, theme::text()), LV_ALIGN_BOTTOM_LEFT, 16, -up - 6);
        lv_obj_t *sw = lv_switch_create(p);
        touch_guard(sw);
        lv_obj_set_size(sw, 64, 34);
        lv_obj_align(sw, LV_ALIGN_BOTTOM_RIGHT, -16, -up);
        lv_obj_set_style_bg_color(sw, theme::accent(), LV_PART_INDICATOR | LV_STATE_CHECKED);
        if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    };
    if (is_custom(s_su)) {}                        // picked on its own page
    else if (can_best_of_3(s_su.mode, s_players)) line("Best of 3", 10, s_su.best_of_3, best_of_3_cb);
    else if (s_su.mode > (uint8_t)Mode::TwoHeaded) line("Commander damage", 10, s_su.cmd_dmg, cmd_cb);
    if (kings()) { lv_obj_align(lv_obj_get_child(p, 1), LV_ALIGN_TOP_MID, -4, 18); kings_page(p); return; }
    bool usual = false;
    for (int i = 0; i < 4; i++) {
        const bool custom = i == 3, on = custom ? !usual : s_su.life == life_choice(s_su, i);
        usual |= on;
        char t[12];
        if (!custom) snprintf(t, sizeof t, "%d", life_choice(s_su, i));
        else if (on) snprintf(t, sizeof t, "%d", s_su.life);
        else snprintf(t, sizeof t, "Custom");
        lv_obj_t *b = theme::button(p, t, 148, 88, custom ? custom_cb : life_cb, (void *)(intptr_t)i);
        lv_obj_set_pos(b, 8 + i % 2 * 156, 66 + i / 2 * 96);
        lv_obj_t *l = lv_obj_get_child(b, 0);
        lv_obj_set_style_text_font(l, custom && !on ? &lv_font_montserrat_24 : &lv_font_montserrat_48, 0);
        if (custom && on) {
            lv_obj_align(l, LV_ALIGN_CENTER, 0, -10);
            lv_obj_align(theme::label(b, "Custom", &lv_font_montserrat_16, theme::text_dim()), LV_ALIGN_BOTTOM_MID, 0, -2);
        }
        if (on) mark(b);
    }
}

static void custom_show() { lv_label_set_text_fmt(s_custom_lbl, "%d", s_custom); }

static void custom_step_cb(lv_event_t *e)
{
    s_custom = LV_CLAMP(1, s_custom + (int)(intptr_t)lv_event_get_user_data(e), 999);
    ui_sound_click();
    custom_show();
}

static void custom_ok_cb(lv_event_t *)
{
    ui_sound_click();
    *s_custom_life = (int16_t)s_custom;
    if (s_custom_opt) show_options();
    else if (kings()) show_life();
    else after_life();
}

// With a title: from the page of options, else from the life totals.
static void show_custom(const char *title)
{
    s_at = AT_CUSTOM;
    s_custom_opt = title;
    s_custom = *s_custom_life;
    lv_obj_t *p = page(title ? title : !kings() ? "Starting life total" : s_custom_life == &s_su.life ? "The others' life total" : "The King's life total");
    s_custom_lbl = theme::label(p, "", theme::life_font(280, 160), theme::text());
    lv_obj_align(s_custom_lbl, LV_ALIGN_CENTER, 0, -80);
    custom_show();
    static const int STEP[4] = {-10, 10, -1, 1};
    static const char *const TXT[4] = {"-10", "+10", "-1", "+1"};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = theme::button(p, TXT[i], 148, 70, custom_step_cb, (void *)(intptr_t)STEP[i]);
        lv_obj_set_pos(b, 8 + (i & 1) * 156, 248 + i / 2 * 78);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_36, 0);
    }
    lv_obj_t *ok = theme::button(p, title || kings() ? "Done" : "Next", 304, 66, custom_ok_cb, nullptr);
    lv_obj_set_pos(ok, 8, 406);
    lv_obj_set_style_text_font(lv_obj_get_child(ok, 0), &lv_font_montserrat_24, 0);
    theme::set_fill(ok, theme::accent());
    if (lv_color_brightness(theme::accent()) > 160) lv_obj_set_style_text_color(lv_obj_get_child(ok, 0), lv_color_black(), 0);   // like on the title page
}

// ---------------------------------------------------------------- Custom: the options (mode_options.cpp)

static void options_again() { lv_async_call([](void *) { if (s_page && s_at == AT_OPTIONS) show_options(); }, nullptr); }
static lv_coord_t s_options_y;            // scrolled to here, for coming back from a life total
static void options_life(int16_t *life, const char *title)
{
    s_custom_life = life;
    s_options_y = lv_obj_get_scroll_y(s_options);
    show_custom(title);
}
static void options_hits(bool on) { s_hits = on; }

static void options_next_cb(lv_event_t *) { ui_sound_click(); session_set_custom(s_su); s_mix = s_su; to_players(); }

static void show_options()
{
    const lv_coord_t y = !s_page ? 0 : s_at == AT_OPTIONS ? lv_obj_get_scroll_y(s_options) : s_at == AT_CUSTOM ? s_options_y : 0;
    s_at = AT_OPTIONS;
    lv_obj_t *p = page("Custom game");
    lv_obj_align(lv_obj_get_child(p, 1), LV_ALIGN_TOP_MID, -4, 18);
    lv_obj_t *nx = theme::button(p, "Next", 64, 44, options_next_cb, nullptr);
    lv_obj_align(nx, LV_ALIGN_TOP_RIGHT, -8, 8);
    theme::set_fill(nx, theme::accent());
    lv_obj_t *l = s_options = lv_obj_create(p);
    theme::plain(l);
    lv_obj_set_pos(l, 8, 60);
    lv_obj_set_size(l, 312, 420);
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(l, 6, 0);
    lv_obj_set_style_pad_ver(l, 4, 0);
    lv_obj_set_style_pad_right(l, 8, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(l, LV_DIR_VER);
    theme::scroll_page(l);
    ui_options_use({&s_su, true, options_again, nullptr, options_life, options_hits, s_hits});
    ui_options_sides(l);
    ui_options_custom(l);
    lv_obj_update_layout(l);
    lv_obj_scroll_to_y(l, y, LV_ANIM_OFF);
    ui_options_show_opened();
}

// ---------------------------------------------------------------- Two-Headed Giant: the teams

static void teams_cb(lv_event_t *e)
{
    ui_sound_click();
    s_su.mate = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    show_view();
}

// A player's box, in the team's color like the tiles.
static void name_on(lv_obj_t *q, int player, lv_color_t c, const lv_font_t *f, int max_w)
{
    lv_obj_t *l = theme::label(q, name_of(player), f, theme::outline() && lv_obj_check_type(q, &lv_btn_class) ? theme::text() : theme::on(c));
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, LV_SIZE_CONTENT, lv_font_get_line_height(f));
    lv_obj_set_style_max_width(l, max_w, 0);
    lv_obj_center(l);
}

// Teams of three: a column each. A tapped player changes teams with the one who has been in the other longest.
static uint8_t s_team[2][3];        // the first player is always s_team[0][0]

static void team_swap_cb(lv_event_t *e)
{
    const int u = (int)(intptr_t)lv_event_get_user_data(e), side = u >> 4, at = u & 0xF, from = side ? 1 : 0;   // from: the other team's longest, not the first player
    ui_sound_click();
    uint8_t *mine = s_team[side], *other = s_team[!side];
    const uint8_t goes = mine[at], comes = other[from];
    for (int i = at; i < 2; i++) mine[i] = mine[i + 1];
    mine[2] = comes;
    for (int i = from; i < 2; i++) other[i] = other[i + 1];
    other[2] = goes;
    const uint8_t bits = (uint8_t)(1 | 1 << s_team[0][1] | 1 << s_team[0][2]);
    for (uint8_t m = MATE_3; m <= MATE_LAST; m++) if (team_bits(m) == bits) s_su.mate = m;
    lv_async_call([](void *) { if (s_page && s_at == AT_TEAMS) show_teams(); }, nullptr);
}

static void teams_of_three(lv_obj_t *p)
{
    lv_obj_align(lv_obj_get_child(p, 1), LV_ALIGN_TOP_MID, -4, 18);
    lv_obj_t *nx = theme::button(p, "Next", 64, 44, [](lv_event_t *) { ui_sound_click(); show_view(); }, nullptr);
    lv_obj_align(nx, LV_ALIGN_TOP_RIGHT, -8, 8);
    theme::set_fill(nx, theme::accent());
    uint8_t bits = (uint8_t)(1 | 1 << s_team[0][1] | 1 << s_team[0][2]);
    if (bits != team_bits(s_su.mate)) {                 // just got here
        bits = team_bits(s_su.mate);
        int n[2] = {};
        for (int i = 0; i < 6; i++) { const int side = !(bits >> i & 1); s_team[side][n[side]++] = (uint8_t)i; }
    }
    lv_obj_align(theme::label(p, "Tap a player to switch teams", &lv_font_montserrat_16, theme::text_dim()), LV_ALIGN_TOP_MID, 0, 66);
    for (int side = 0; side < 2; side++) {
        const lv_color_t c = theme::player(team_lead(s_su.mate, s_team[side][0]));
        int y = 0;
        for (int i = 0; i < 6; i++) {                   // in the players' order
            if ((bits >> i & 1) == side) continue;
            int at = 0;
            while (s_team[side][at] != i) at++;
            lv_obj_t *q = theme::button(p, nullptr, 148, 104, i ? team_swap_cb : nullptr, (void *)(intptr_t)(side << 4 | at));
            lv_obj_set_pos(q, 8 + side * 156, 100 + y++ * 112);
            lv_obj_set_style_pad_all(q, 0, 0);
            theme::fill(q, c);
            name_on(q, i, c, &lv_font_montserrat_18, 136);
        }
    }
}

static void show_teams()
{
    s_at = AT_TEAMS;
    if (!s_su.mate) s_su.mate = 1;
    lv_obj_t *p = page(team_size(s_su) == 3 ? "Teams" : "Who plays together?");
    if (team_size(s_su) == 3) { teams_of_three(p); return; }
    for (int mate = 1; mate <= 3; mate++) {
        lv_obj_t *b = theme::button(p, nullptr, 304, 118, teams_cb, (void *)(uintptr_t)mate);
        lv_obj_set_pos(b, 8, 66 + (mate - 1) * 128);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_border_width(b, 0, 0);
        if (mate == LV_MAX(s_su.mate, 1)) mark(b);
        int col[4] = {};
        for (int i = 0; i < 4; i++) {
            const int lead = team_lead((uint8_t)mate, i);     // the team's color, as on its tiles
            const lv_color_t c = theme::player(lead);
            lv_obj_t *q = part(b, 10 + col[lead]++ * 144, lead ? 62 : 12, 140, 44, theme::rad(8), c);
            name_on(q, i, c, &lv_font_montserrat_16, 130);
        }
    }
}

// ---------------------------------------------------------------- Archenemy: who it is

// who: the archenemy from 1, 0 = everyone, -1 = at random
static void arch_cb(lv_event_t *e)
{
    int who = (int)(intptr_t)lv_event_get_user_data(e);
    if (who < 0) who = 1 + (int)(storage_random() % (uint32_t)s_players);
    ui_sound_click();
    { FollowLife f(s_su); s_su.arch = (uint8_t)who; }
    if (!s_arch_done) { if (arch_mode()) show_life(); else show_view(); return; }
    void (*done)() = s_arch_done;
    session_setup() = s_su;
    ui_start_close();
    done();
}

static void show_arch()
{
    s_at = AT_ARCH;
    lv_obj_t *p = page("Who's the archenemy?");
    Setup one = s_su;                 // what picking a player gives
    { FollowLife f(one); one.arch = 1; }
    char t[48];
    snprintf(t, sizeof t, arch_team(one) ? "%d life, against %d for the team" : "%d life, against %d each", one.arch_life, one.life);
    lv_obj_align(theme::label(p, t, &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_TOP_MID, 24, 44);
    const int cols = s_players > 4 ? 2 : 1, w = cols > 1 ? 148 : 304;
    for (int i = 0; i < s_players; i++) {
        const lv_color_t c = theme::player(i);
        lv_obj_t *b = theme::button(p, nullptr, w, 72, arch_cb, (void *)(intptr_t)(i + 1));
        lv_obj_set_pos(b, 8 + i % cols * 156, 72 + i / cols * 80);
        theme::fill(b, c);
        lv_obj_center(theme::label(b, name_of(i), cols > 1 ? &lv_font_montserrat_18 : &lv_font_montserrat_20, theme::outline() ? theme::text() : theme::on(c)));
        if (s_su.arch == i + 1) mark(b);
    }
    lv_obj_t *r = theme::button(p, "Pick at random", s_arch_done || is_custom(s_su) ? 304 : 148, 60, arch_cb, (void *)(intptr_t)-1);
    lv_obj_set_pos(r, 8, 412);
    lv_obj_set_style_text_font(lv_obj_get_child(r, 0), &lv_font_montserrat_16, 0);
    if (s_arch_done || is_custom(s_su)) return;       // Custom: picked with its options
    lv_obj_t *a = theme::button(p, nullptr, 148, 60, arch_cb, nullptr);
    lv_obj_set_pos(a, 164, 412);
    lv_obj_set_style_pad_all(a, 0, 0);
    lv_obj_align(theme::label(a, "Everyone", &lv_font_montserrat_16, theme::text()), LV_ALIGN_CENTER, 0, -10);
    lv_obj_align(theme::label(a, "Supervillain Rumble", &lv_font_montserrat_12, theme::text_dim()), LV_ALIGN_CENTER, 0, 12);
    if (!s_su.arch) mark(a);
}

static void view_cb(lv_event_t *e)
{
    s_show = (decltype(s_show))(intptr_t)lv_event_get_user_data(e);
    ui_sound_click();
    if (s_show != SHOW_ALL) { turn_page(); return; }   // one player on the board: no seating
    show_seats();
}

// A small board showing the whole table, one player under the others, or one player.
static void view_picture(lv_obj_t *card, int show)
{
    const int w = 74, h = 104;
    lv_obj_t *box = part(card, 14, 11, w, h, 6, theme::light() ? lv_color_hex(0x707070) : lv_color_black());
    auto tile = [&](int player, int x, int y, int tw, int th, int rot, int u) {
        const lv_color_t c = theme::player(!s_link_done && teams() ? team_lead(s_su.mate, player) : player % 8);
        lv_obj_t *t = part(box, x + 1, y + 1, tw - 2, th - 2, theme::rad(4), c);
        if (u) person(t, (tw - 2) / 2, (th - 2) / 2, u, rot, theme::on(c));
    };
    if (show == SHOW_ALL) {
        seats::Seat st[seats::MAX_SEATS];
        seats::Point menu;
        const int k = session_seating(s_players) < seats::count(s_players) ? session_seating(s_players) : 0;
        const int n = seats::get(s_players, k, st, &menu);
        for (int i = 0; i < n; i++) {
            if (st[i].player < 0) continue;
            const int x0 = st[i].x * w / 320, y0 = st[i].y * h / 480, x1 = (st[i].x + st[i].w) * w / 320, y1 = (st[i].y + st[i].h) * h / 480;
            tile(st[i].player, x0, y0, x1 - x0, y1 - y0, st[i].rot, LV_MIN(LV_MIN(x1 - x0, y1 - y0) * 6 / 10, 28));
        }
        return;
    }
    const int strip = show == SHOW_FOCUS ? 18 : 0, k = s_players - 1;
    for (int i = 0; strip && i < k; i++) tile(i + 1, w * i / k, 0, w * (i + 1) / k - w * i / k, strip, 0, 0);
    tile(0, 0, strip, w, h - strip - 12, 0, 40);
    part(box, w / 2 - 4, h - 10, 8, 8, 4, theme::text_dim());
}

static void seats_page();

// Only on a board that isn't linked: linked boards show the players picked there.
static void show_view()
{
    uint8_t shown[MAX_PLAYERS];
    s_show = SHOW_ALL;
    if (s_host_done) {   // each board picks its players next, then the host starts it
        void (*done)() = s_host_done;
        ui_start_close();
        new_game();
        ui_rebuild();
        done();
        return;
    }
    if (s_players < 2 || link_view_players(s_players, shown, true)) { show_seats(); return; }
    s_whole = true;
    view_page();
}

static void view_page()
{
    s_at = AT_VIEW;
    const int first = s_link_done ? 1 : 0;    // one player on a linked board: Focus or Single
    lv_obj_t *p = page("What to show?");
    static const char *const NAME[3] = {"Party", "Focus", "Solo"};
    static const char *const TEXT[3] = {"The whole table on this board", "Your player, and the others' life totals", "Only your player"};
    const Settings &st = session_settings();
    const int now = !first && st.view != (uint8_t)ViewMode::Single ? SHOW_ALL : st.focus ? SHOW_FOCUS : SHOW_SINGLE;
    for (int i = first; i < 3; i++) {
        lv_obj_t *b = theme::button(p, nullptr, 304, 128, view_cb, (void *)(intptr_t)i);
        lv_obj_set_pos(b, 8, 66 + (i - first) * 136);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_border_width(b, 0, 0);
        if (i == now) mark(b);
        view_picture(b, i);
        lv_obj_t *l = theme::label(b, NAME[i], &lv_font_montserrat_24, theme::text());
        lv_obj_set_pos(l, 106, 28);
        l = theme::label(b, TEXT[i], &lv_font_montserrat_14, theme::text_dim());
        lv_obj_set_width(l, 184);
        lv_obj_set_pos(l, 106, 62);
    }
}

// ---------------------------------------------------------------- one player: which way the board is turned

static void turn_cb(lv_event_t *e)
{
    session_set_solo_turn((SoloTurn)(intptr_t)lv_event_get_user_data(e));
    if (s_link_done) {
        session_settings().focus = s_show == SHOW_FOCUS;
        session_settings_changed();
        link_done();
        return;
    }
    if (s_players) { start_game(); return; }
    ui_start_close();          // from Settings > Game
    ui_menu_close();
    ui_rebuild();
    ui_sound_up();
}

// The board lying that way, with the game on it. The light edge is its top.
static void turn_picture(lv_obj_t *card, SoloTurn turn, bool focus, int others)
{
    const bool up = turn == SoloTurn::Upright;
    const int w = up ? 74 : 108, h = up ? 108 : 74, E = 5;       // E: the edge around the screen
    lv_obj_t *box = part(card, 8 + (112 - w) / 2, (128 - h) / 2, w, h, 8, theme::light() ? lv_color_hex(0x707070) : lv_color_hex(0x3A4250));
    const int sw = w - 2 * E, sh = h - 2 * E, strip = focus ? 15 : 0;
    lv_obj_t *scr = part(box, E, E, sw, sh, 3, lv_color_black());
    for (int i = 0; focus && i < others; i++) {
        const int x0 = sw * i / others, x1 = sw * (i + 1) / others;
        part(scr, x0 + 1, 1, LV_MAX(2, x1 - x0 - 2), strip - 2, theme::rad(2), theme::player((i + 1) % 8));
    }
    const lv_color_t c = theme::player(0);
    lv_obj_t *t = part(scr, 1, strip + 1, sw - 2, sh - strip - 12, theme::rad(4), c);
    person(t, (sw - 2) / 2, (sh - strip - 12) / 2, up ? 36 : focus ? 28 : 36, 0, theme::on(c));
    part(scr, sw / 2 - 3, sh - 8, 6, 6, 3, theme::text_dim());
    const lv_color_t mark = theme::accent();
    if (up) part(box, w / 2 - 14, 0, 28, 3, 1, mark);
    else part(box, turn == SoloTurn::Left ? 0 : w - 3, h / 2 - 14, 3, 28, 1, mark);
}

static void turn_page()
{
    s_at = AT_TURN;
    lv_obj_t *p = page("How is it turned?");
    static const char *const NAME[3] = {"Upright", "Turned left", "Turned right"};
    static const char *const TEXT[3] = {"The top of the board is up", "The top of the board points left", "The top of the board points right"};
    const bool focus = s_players ? s_show == SHOW_FOCUS : session_settings().focus && session_game().num_players() > 1;
    const int others = (s_players ? s_players : session_game().num_players()) - 1;
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = theme::button(p, nullptr, 304, 128, turn_cb, (void *)(intptr_t)i);
        lv_obj_set_pos(b, 8, 66 + i * 136);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_border_width(b, 0, 0);
        if (i == (int)session_solo_turn()) mark(b);
        turn_picture(b, (SoloTurn)i, focus, others);
        lv_obj_t *l = theme::label(b, NAME[i], &lv_font_montserrat_24, theme::text());
        lv_obj_set_pos(l, 132, 28);
        l = theme::label(b, TEXT[i], &lv_font_montserrat_14, theme::text_dim());
        lv_obj_set_width(l, 160);
        lv_obj_set_pos(l, 132, 62);
    }
}

// ---------------------------------------------------------------- the view of the game that is on

static const struct { const char *name; ViewMode view; bool focus; int tiles; } VIEWS[6] = {
    {"Solo", ViewMode::Single, false, 1}, {"Focus", ViewMode::Single, true, 1}, {"Duo", ViewMode::Double, false, 2},
    {"Trio", ViewMode::Trio, false, 3},   {"Quad", ViewMode::Quad, false, 4},   {"All", ViewMode::Table, false, MAX_PLAYERS},
};

static int view_now()
{
    const Settings &st = session_settings();
    for (int i = 0; i < 5; i++) if ((uint8_t)VIEWS[i].view == st.view && (i > 1 || VIEWS[i].focus == (bool)st.focus)) return i;
    return 5;
}

const char *ui_view_name() { return VIEWS[view_now()].name; }

static lv_obj_t *s_local_dd, *s_opp_dd;     // on that page; no opponent list outside Duo

static void view_changed()
{
    session_settings_changed();
    ui_rebuild();
    if (s_view_changed) s_view_changed();
}

static void names_changed()       // the two can't be the same player: the other one may have moved on
{
    view_changed();
    lv_dropdown_set_selected(s_local_dd, session_settings().local_player);
    if (s_opp_dd) lv_dropdown_set_selected(s_opp_dd, session_settings().opponent);
    ui_sound_click();
}

static void pick_cb(lv_event_t *e)
{
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    session_settings().view = (uint8_t)VIEWS[i].view;
    if (VIEWS[i].view == ViewMode::Single) session_settings().focus = VIEWS[i].focus;
    ui_sound_click();
    view_changed();
    if (VIEWS[i].view == ViewMode::Single) turn_page();
    else pick_page();
}

static void local_cb(lv_event_t *e)
{
    session_settings().local_player = (uint8_t)lv_dropdown_get_selected(lv_event_get_target(e));
    names_changed();
}

static void opp_cb(lv_event_t *e)
{
    session_settings().opponent = (uint8_t)lv_dropdown_get_selected(lv_event_get_target(e));
    names_changed();
}

static void pick_more_cb(lv_event_t *)
{
    ui_sound_click();
    if (session_view_players(s_shown) > 1) show_seats();
    else turn_page();
}

static lv_obj_t *name_row(lv_obj_t *p, const char *text, int selected, lv_event_cb_t cb)
{
    lv_obj_t *r = ui_row(p, 44);
    theme::label(r, text, &lv_font_montserrat_16, theme::text());
    lv_obj_t *dd = ui_dropdown(r, 160, cb);
    const Game &g = session_game();
    char opts[MAX_PLAYERS * (NAME_LEN + 1)] = "";
    for (int i = 0; i < g.num_players(); i++) {
        if (i) strcat(opts, "\n");
        strcat(opts, g.player(i).name);
    }
    lv_dropdown_set_options(dd, opts);
    lv_dropdown_set_selected(dd, selected);
    return dd;
}

// A small board with that many tiles.
static void pick_picture(lv_obj_t *card, int i)
{
    const int w = 46, h = 66, n = LV_MIN(VIEWS[i].tiles, session_game().num_players());
    lv_obj_t *box = part(card, 8, 6, w, h, 5, theme::light() ? lv_color_hex(0x707070) : lv_color_black());
    auto tile = [&](int player, int x, int y, int tw, int th, int rot, int u) {
        const lv_color_t c = theme::player(session_game().player(player).color);
        lv_obj_t *t = part(box, x + 1, y + 1, tw - 2, th - 2, theme::rad(3), c);
        if (u) person(t, (tw - 2) / 2, (th - 2) / 2, u, rot, theme::on(c));
    };
    if (n == 1) {
        const int strip = VIEWS[i].focus ? 13 : 0, k = LV_MIN(3, session_game().num_players() - 1);
        for (int q = 0; strip && q < k; q++) tile(q + 1, w * q / k, 0, w * (q + 1) / k - w * q / k, strip, 0, 0);
        tile(0, 0, strip, w, h - strip, 0, 26);
        return;
    }
    seats::Seat st[seats::MAX_SEATS];
    seats::Point menu;
    const int m = seats::get(n, session_seating(n) < seats::count(n) ? session_seating(n) : 0, st, &menu);
    for (int q = 0; q < m; q++) {
        if (st[q].player < 0) continue;
        const int x0 = st[q].x * w / 320, y0 = st[q].y * h / 480, x1 = (st[q].x + st[q].w) * w / 320, y1 = (st[q].y + st[q].h) * h / 480;
        tile(st[q].player, x0, y0, x1 - x0, y1 - y0, st[q].rot, LV_MIN(LV_MIN(x1 - x0, y1 - y0) * 6 / 10, 18));
    }
}

static void pick_page()
{
    s_at = AT_PICK;
    lv_obj_t *p = page("Change view");
    const Settings &st = session_settings();
    const int now = view_now();
    for (int i = 0; i < 6; i++) {
        lv_obj_t *b = theme::button(p, nullptr, 148, 78, pick_cb, (void *)(intptr_t)i);
        lv_obj_set_pos(b, 8 + (i & 1) * 156, 62 + i / 2 * 86);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_border_width(b, 0, 0);
        if (i == now) mark(b);
        pick_picture(b, i);
        lv_obj_set_pos(theme::label(b, VIEWS[i].name, &lv_font_montserrat_20, theme::text()), 66, 27);
    }
    lv_obj_t *rows = lv_obj_create(p);
    theme::plain(rows);
    lv_obj_set_size(rows, 304, LV_SIZE_CONTENT);
    lv_obj_set_pos(rows, 8, 324);
    lv_obj_set_flex_flow(rows, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(rows, 6, 0);
    s_local_dd = name_row(rows, "This device is", st.local_player, local_cb);
    s_opp_dd = st.view == (uint8_t)ViewMode::Double ? name_row(rows, "Opponent", st.opponent, opp_cb) : nullptr;
    theme::button(rows, session_view_players(s_shown) > 1 ? "Change layout" : "Turn the board", lv_pct(100), 46, pick_more_cb, nullptr);
}

void ui_view_open(void (*changed)())
{
    s_link_done = s_host_done = s_arch_done = nullptr;
    s_view_changed = changed;
    s_players = 0;
    s_from_mode = false;
    pick_page();
}

// Skipped with one tile on this board: nothing to choose.
static void show_seats()
{
    const int n = s_players ? s_players : session_game().num_players();
    s_tiles = link_view_players(n, s_shown, s_players != 0);
    // Not linked: a new game is for everyone at this board, also when a view with
    // fewer players was on (Single is left behind by linked boards, too).
    s_whole = !s_tiles && s_players;
    if (s_whole) for (int i = 0; i < n; i++) s_shown[s_tiles++] = (uint8_t)i;
    if (!s_tiles) s_tiles = session_view_players(s_shown, n);
    if (s_tiles < 2) {
        if (s_whole) { s_show = SHOW_ALL; turn_page(); }
        else if (s_players) start_game();
        else ui_start_close();
        return;
    }
    for (int i = 0; i < MAX_PLAYERS; i++) s_colors[i] = !s_players ? session_game().player(i).color : (uint8_t)(teams() && i < s_players ? team_lead(s_su.mate, i) : i);
    seats_page();
}

static void seats_page()
{
    s_at = AT_SEATS;
    lv_obj_t *p = page("Who sits where?");
    const int k = seats::count(s_tiles), now = session_seating(s_tiles) < k ? session_seating(s_tiles) : 0;
    for (int i = 0; i < k; i++) {
        lv_obj_t *b = theme::button(p, nullptr, 148, 200, layout_cb, (void *)(intptr_t)i);
        lv_obj_set_pos(b, 8 + (i & 1) * 156, 62 + i / 2 * 208);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_border_width(b, 0, 0);
        if (i == now) mark(b);
        picture(b, i, 100, 150, 8);
        lv_obj_t *l = theme::label(b, seats::name(s_tiles, i), &lv_font_montserrat_14, theme::text());
        lv_obj_set_width(l, 144);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_update_layout(l);
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 179 - lv_obj_get_height(l) / 2);
    }
}

void ui_start_link(const uint8_t *who, const uint8_t *colors, int count, int players, void (*done)())
{
    s_link_done = done;
    s_host_done = s_arch_done = nullptr;
    s_players = players;
    s_tiles = count;
    for (int i = 0; i < count; i++) s_shown[i] = who[i];
    for (int i = 0; i < players; i++) s_colors[i] = colors[i];
    if (count > 1) seats_page();
    else view_page();
}

static void who_begin()
{
    s_who_on = s_who_new = false;
    people::last_seats(s_who);
}

void ui_start_new(bool ask_mode)
{
    s_link_done = s_host_done = s_mode_done = s_arch_done = nullptr;
    s_su = session_setup();
    s_mix = Setup();
    s_hits = session_game().state().cmd_dmg_hits_life;
    s_from_mode = true;
    who_begin();
    s_ask_mode = ask_mode;
    if (ask_mode) show_mode();
    else to_players();
}

void ui_arch_open(void (*done)())
{
    s_link_done = s_host_done = s_mode_done = nullptr;
    s_who_on = false;
    s_arch_done = done;
    s_su = session_setup();
    s_players = session_game().num_players() < 3 ? 4 : session_game().num_players();
    show_arch();
}

void ui_mode_open(void (*done)())
{
    ui_start_new(true);
    s_mode_done = done;
}

void ui_start_host(void (*done)())
{
    ui_start_new(true);
    s_host_done = done;
}

void ui_start_players(int players, const Setup &su)
{
    s_link_done = s_host_done = s_arch_done = nullptr;
    s_players = players;
    s_su = setup_for(su, players);
    s_from_mode = false;
    s_mode_done = nullptr;
    who_begin();
    after_players();
}

bool ui_start_is_open() { return s_page; }
void ui_start_close()
{
    ui_people_close();
    if (s_page) { lv_obj_del(s_page); s_page = nullptr; }
}
