// Main game screen: one tile per visible player, laid out for the view mode.
// Tap the right half of a tile for +1, the left half for -1, hold for +/-5
// repeating. Tap the name to open that player's panel (poison, commander damage).
#include "ui.h"
#include "theme.h"
#include "trackers.h"
#include "seats.h"
#include "../game/session.h"
#include "../net/link.h"
#include "../hal/audio.h"
#include "../game/storage.h"
#include <stdio.h>
#include <initializer_list>
#include <string.h>

using namespace game;

LV_FONT_DECLARE(font_scheme_28);     // the Archenemy symbol
LV_FONT_DECLARE(font_scheme_18);
LV_FONT_DECLARE(font_bounty_28);     // the cowboy

static constexpr int SCR_W = 320, SCR_H = 480;
static constexpr int GAP = 3;
static constexpr int HOLD_STEP = 5;
static constexpr int REPEAT_MS = 350;

enum Switcher : uint8_t { SW_NONE = 0, SW_LOCAL = 1, SW_OPP = 2 };

struct Slot {
    int16_t x, y, w, h, rot;
    int8_t  player;
    uint8_t switcher;
};

// Badges in the tile's status row, in priority order: poison, commander
// damage, then the counters (icon with the number under it). Only non-zero
// ones show; what does not fit becomes "+N". Monarch and initiative sit
// beside the name instead.
enum { B_POISON = 0, B_CMD, B_FIRST_COUNTER, NUM_BADGES = B_FIRST_COUNTER + NUM_COUNTERS };

// Space between the things on the name plate line (plate, arrows, buttons).
static constexpr int LINE_GAP = 3;

struct Tile {
    lv_obj_t *box, *life, *delta, *name, *status;
    lv_obj_t *crown;         // monarch icon left of the name
    lv_obj_t *arch;          // the archenemy's symbol there, or that of a role everyone knows. nullptr in other games
    bool      sym;           // it shows
    lv_obj_t *init, *init_gate, *init_icon, *init_lvl;   // button right of the name plate: initiative / dungeon
    lv_obj_t *turn, *turn_icon, *turn_lbl;   // button left of the name plate: end turn (turn tracker)
    bool      bar;           // this tile's turn tracker sits in the bar (Single, or Double: bottom tile)
    lv_obj_t *start;         // Double with a bar: start button on this tile, else nullptr
    lv_obj_t *pass;          // bar: separate pass-turn button (holds turn_icon), else nullptr
    lv_obj_t *clock, *clock_lbl;   // bar: the turn time in its own box right of the round
    lv_obj_t *pass_lbl;      // its text: "Pass turn", or "Waiting for <player>"
    bool      active;                        // it's this player's turn (tile has a frame)
    lv_obj_t *info, *info_lbl;               // no bar: box with the turn and time
    lv_obj_t *minus, *plus;                  // the faint signs
    bool      low;                           // wide but low tile: badges in the top right corner
    int16_t   digits_top;                    // where the life digits start, from the top of the tile
    int8_t    status_y;
    int8_t    signs_up;                      // how far they are moved up, clear of the buttons
    bool      stacked;       // pass button above that box (narrow tiles from 6 players on), not beside it
    bool      turn_short;                    // narrow tile: the box says "T2", not "Turn 2"
    lv_obj_t *head;          // name plate
    int16_t   head_w;
    lv_obj_t *won[2];        // best of 3: a dot on the plate per game needed, filled when won (else nullptr)
    lv_obj_t *badge[NUM_BADGES], *badge_lbl[NUM_BADGES], *more;
    lv_obj_t *gap;           // empty slot in the badge row around the menu button (2 players / Double)
    bool      split;         // badge row is split around the menu button
    bool      big;           // Single view: big badges, wrapping into two rows
    int16_t   badge_shown[NUM_BADGES];
    int8_t   player;
    int16_t  rot;
    int16_t  shown_life;
    int16_t  delta_sum;
    uint32_t delta_t;
    int      shown_out;     // -1 unknown
    uint8_t  shown_gray;
    lv_color_t name_color;
    lv_obj_t *out;               // player is out: skull and crossbones instead of the life total and badges
    bool      peek;              // out, but - / + was just tapped: the life total shows for a moment
    lv_obj_t *flash;             // red flash over the tile when they go out
    int8_t   shown_frame;   // -1: tile frame not set yet
    Slot     slot;
    int16_t  cw, ch, margin, head_h;
    int16_t  top;           // the name plate is at the top edge: room for it above the rest, else 0
    int16_t  life_y, life_down;   // focus mode: the life total's place, and how far it goes down for two rows of badges
    int8_t   status_pos;    // where the summary sits now (see place_corners)
};

static Tile      s_tiles[MAX_PLAYERS];
static int       s_tile_count = 0;
static lv_obj_t *s_undo_btn;            // holder: countdown ring + button
static lv_obj_t *s_undo_ring;
static uint32_t  s_undo_until;          // undo button shows until this tick
static uint32_t  s_undo_len;            // full countdown length, ms
static constexpr int MENU_D = 46, MENU_DH = 52, UNDO_D = 42;   // center button sizes (the menu button is a D20, a bit taller than wide)
static lv_obj_t *s_menu_btn;     // for the battery badge
static lv_obj_t *s_base;         // horizontal solo view: the turned box everything is in, else nullptr
static lv_obj_t *s_strip;        // in there: covers the bar, to draw it again
lv_obj_t *ui_game_base() { return s_base; }
lv_obj_t *ui_menu_button() { return s_menu_btn; }
lv_point_t ui_menu_button_pos()
{
    if (!s_menu_btn) return {-100, -100};
    lv_obj_update_layout(s_menu_btn);
    lv_area_t a;
    lv_obj_get_coords(s_menu_btn, &a);
    return {(lv_coord_t)((a.x1 + a.x2) / 2), (lv_coord_t)((a.y1 + a.y2) / 2)};
}
static constexpr int UNDO_RING = UNDO_D + 10;    // undo button plus its countdown ring
static lv_area_t s_avoid[3];            // screen areas of the center buttons: menu, undo, plane
static lv_point_t s_plane_at;           // Planechase: the plane button
static bool plane_on() { return session_game().planechase() || session_game().bounty_on() || session_game().archenemy(); }   // its button, for Bounty and Archenemy too
static lv_timer_t *s_timer;

// ---------------------------------------------------------------- sound

static bool sound_on() { return session_settings().sound && !ui_locked(); }
void ui_sound_up()    { if (sound_on()) audio_up(); }
void ui_sound_down()  { if (sound_on()) audio_down(); }
void ui_sound_click() { if (sound_on()) audio_click(); }
void ui_sound_monarch() { if (sound_on()) audio_fanfare(); }   // someone became the monarch
void ui_sound_out() { if (sound_on()) audio_out(); }   // someone is out of the game
void ui_sound_initiative() { if (sound_on()) audio_treasure(); }   // someone took the initiative

// ---------------------------------------------------------------- players who are out

// A player counts as out once their numbers have stood still for a moment, so
// correcting a tap too many doesn't set off the sound. Back in is immediate.
static constexpr uint32_t OUT_SETTLE_MS = 700, FLASH_HOLD_MS = 400, FLASH_MS = 1000;
static uint8_t  s_out;                    // players shown as out (bits)
static uint32_t s_out_game;               // game_id s_out belongs to, so a new or loaded game starts silent
static bool     s_out_known;
static int32_t  s_out_sig[MAX_PLAYERS];
static uint32_t s_out_since[MAX_PLAYERS];
static uint8_t  s_flash_wait;             // flash still to come (a menu or panel covers the tile)
static uint32_t s_flash_t[MAX_PLAYERS];   // when the flash started, 0 = none

static bool shows_out(int p) { return (s_out >> p & 1) && session_game().is_out(p); }

// ---------------------------------------------------------------- players whose board is away

// Linked boards: the tile of a player whose board can't be reached fades to gray,
// and the name becomes what is wrong, until it is back.
static constexpr uint32_t AWAY_FADE_MS = 500, AWAY_FRAME_MS = 50;
struct AwayLook {
    LinkAway now, text;      // as it is, and what the name says (changes halfway the fade)
    uint32_t since;
    bool     fading;
    uint8_t  gray, gray_from, name_opa;
};
static AwayLook s_away[MAX_PLAYERS];

static lv_color_t away_mix(int player, lv_color_t c, uint32_t gray = 0x50555A)
{
    const uint8_t k = s_away[player].gray;
    return k ? lv_color_mix(lv_color_hex(gray), c, k) : c;
}
static lv_opa_t away_opa(int player) { return (lv_opa_t)(255 - s_away[player].gray * 110 / 255); }   // counters and signs
static lv_color_t away_color(LinkAway a)
{
    const bool l = theme::light();
    return lv_color_hex(a == LinkAway::Quiet ? (l ? 0xB05A00 : 0xFFB020) : l ? 0xC62828 : 0xFF6B6B);
}
static const char *away_text(LinkAway a, bool small)
{
    return a == LinkAway::Quiet ? (small ? "Lost" : "Reconnecting...") : a == LinkAway::Gone ? (small ? "Offline" : "Disconnected") : "Left";
}

// ---------------------------------------------------------------- best of 3: games won

static constexpr int WON_D = 14, WON_GAP = 5, WON_EDGE = 7;
static constexpr int WON_W = 2 * WON_D + WON_GAP + WON_EDGE + 6;   // what they take of the plate
static lv_color_t won_color() { return lv_color_hex(theme::light() ? 0xB8860B : 0xF2C94C); }

static void won_build(lv_obj_t *plate, lv_obj_t **won)
{
    for (int i = 0; i < 2; i++) {
        won[i] = nullptr;
        if (!session_game().state().best_of_3) continue;
        lv_obj_t *o = won[i] = lv_obj_create(plate);
        theme::plain(o);
        lv_obj_add_flag(o, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(o, WON_D, WON_D);
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(o, 2, 0);
        lv_obj_set_style_border_color(o, won_color(), 0);
        lv_obj_set_style_bg_color(o, won_color(), 0);
    }
}

static void won_refresh(lv_obj_t *const *won, int player)
{
    if (!won[0] || player > 1) return;
    for (int i = 0; i < 2; i++) {
        lv_obj_set_style_bg_opa(won[i], i < session_game().state().wins[player] ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        // not the padding: it makes room for them beside a long name
        lv_obj_align(won[i], LV_ALIGN_RIGHT_MID, lv_obj_get_style_pad_right(lv_obj_get_parent(won[i]), 0) - WON_EDGE - (1 - i) * (WON_D + WON_GAP), 0);
    }
}

// ---------------------------------------------------------------- layout

static constexpr int BAR_H = 56, BAR_BTN_H = 40, BAR_TURN_W = 74, BAR_EDGE = 5;
static lv_coord_t s_bar_y;       // middle of the bar (in s_bar: of that box)
static lv_area_t s_bar_area;     // where it is on the screen
static lv_obj_t *s_bar;          // bar between the tiles: its boxes, with the text turned toward the player it is for; else nullptr
static int       s_bar_rot;      // 0, or 180: facing the players above it

static bool turns_on() { return session_settings().turns & TURNS_ON; }
static int seating(int tiles)
{
    const int l = session_seating(tiles);
    return l < seats::count(tiles) ? l : 0;
}
// Two tiles above each other or three tiles, with the turn tracker on: the bar
// runs between them (three stacked or four: under them).
static bool table_bar()
{
    uint8_t shown[MAX_PLAYERS];
    const int n = session_view_players(shown);
    return turns_on() && n > 1 && seats::has_bar(n, seating(n));
}

static int shown_count()
{
    uint8_t shown[MAX_PLAYERS];
    return session_view_players(shown);
}

// Four tiles: the bar is at the bottom of the screen, without the menu button (user).
// Layouts with an empty spot: the turn tracker is in there (user).
static bool bar_spot()
{
    const int n = shown_count();
    return table_bar() && seats::in_spot(n, seating(n));
}
static bool bar_under() { return table_bar() && shown_count() == 4; }

// Focus mode of the Single view: the other players' names and life totals sit in
// a strip above the tile.
// From 7 players on the boxes are narrow: "Player" over "2", in a taller strip.
static bool two_lines() { return session_game().num_players() > 6; }
static int focus_h() { return two_lines() ? 76 : 66; }
static bool focus()
{
    const Settings &st = session_settings();
    return (ViewMode)st.view == ViewMode::Single && session_game().num_players() > 1 && st.focus;
}

// One player on a board that lies on its side: the whole game screen (and the
// player page) is turned, and laid out 480 wide and 320 tall.
static int solo_rot()
{
    if (shown_count() > 1) return 0;
    const SoloTurn t = session_solo_turn();
    return t == SoloTurn::Left ? 90 : t == SoloTurn::Right ? 270 : 0;
}
static int scr_w() { return solo_rot() ? SCR_H : SCR_W; }
static int scr_h() { return solo_rot() ? SCR_W : SCR_H; }

static lv_area_t s_empty;        // the empty spot of some layouts, x2 = 0: none

// The tiles sit as picked when the game started (seats.h).
static int layout(Slot *out, lv_point_t *menu)
{
    const Settings &st = session_settings();
    const int n = session_game().num_players();
    uint8_t shown[MAX_PLAYERS];
    const int cnt = session_view_players(shown);
    s_empty = {0, 0, 0, 0};
    if (cnt <= 1) {
        const bool single = (ViewMode)st.view == ViewMode::Single;
        const int W = scr_w(), H = scr_h();
        out[0] = {0, 0, (lv_coord_t)W, (lv_coord_t)(H - BAR_H), 0, (int8_t)shown[0], single && n > 1 ? SW_LOCAL : SW_NONE};
        if (focus()) { out[0].y = focus_h(); out[0].h -= focus_h(); }
        *menu = {(lv_coord_t)(W / 2), (lv_coord_t)(H - BAR_H / 2)};
        return 1;
    }
    seats::Seat s[seats::MAX_SEATS];
    seats::Point m;
    const int spots = seats::get(cnt, seating(cnt), s, &m, table_bar() && !bar_spot() ? BAR_H : 0);
    const bool duo = (ViewMode)st.view == ViewMode::Double;
    if (duo) { shown[0] = st.local_player; shown[1] = st.opponent; }   // the arrows change them, also with 2 players
    int k = 0;
    for (int i = 0; i < spots; i++) {
        if (s[i].player < 0) {
            s_empty = {s[i].x, s[i].y, (lv_coord_t)(s[i].x + s[i].w - 1), (lv_coord_t)(s[i].y + s[i].h - 1)};
            continue;
        }
        out[k++] = {s[i].x, s[i].y, s[i].w, s[i].h, s[i].rot, (int8_t)shown[s[i].player],
                    !duo ? SW_NONE : s[i].player ? SW_OPP : SW_LOCAL};
    }
    *menu = {(lv_coord_t)m.x, (lv_coord_t)m.y};
    return k;
}

// ---------------------------------------------------------------- tile events

static void change_life(Tile &t, int delta)
{
    Change c{(uint8_t)t.player, (uint8_t)Stat::Life, 0, (int16_t)delta};
    if (session_apply(c)) {
        if (delta > 0) ui_sound_up(); else ui_sound_down();
        ui_refresh_player(t.player);
    }
}

static void zone_cb(lv_event_t *e)
{
    uintptr_t u = (uintptr_t)lv_event_get_user_data(e);
    Tile &t = s_tiles[u >> 1];
    int sign = (u & 1) ? 1 : -1;
    switch (lv_event_get_code(e)) {
    case LV_EVENT_SHORT_CLICKED:        change_life(t, sign); break;
    case LV_EVENT_LONG_PRESSED:
    case LV_EVENT_LONG_PRESSED_REPEAT:  change_life(t, sign * HOLD_STEP); break;
    default: break;
    }
}

static void name_cb(lv_event_t *e)
{
    Tile &t = s_tiles[(uintptr_t)lv_event_get_user_data(e)];
    ui_sound_click();
    ui_player_panel_open(t.player, t.rot);
}

// Initiative / dungeon button beside the name: opens the dungeon screen.
static void dungeon_btn_cb(lv_event_t *e)
{
    Tile &t = s_tiles[(uintptr_t)lv_event_get_user_data(e)];
    ui_sound_click();
    ui_player_panel_open_dungeon(t.player, t.rot);
}

// ---------------------------------------------------------------- turns

static uint32_t s_turn_tick;     // when the current turn started (timer)
static int      s_turn_seen = -1;

static bool timer_on() { return (session_settings().turns & (TURNS_ON | TURNS_TIMER)) == (TURNS_ON | TURNS_TIMER); }
static bool alert_on() { return timer_on() && (session_settings().turns & TURNS_ALERT); }
static constexpr uint32_t ALERT_FLASH_MS = 4000;
static uint32_t s_alert_until;   // the turn button flashes until this tick

static void start_undo_timer();
static void refresh_undo();
static void badge_cb(lv_event_t *e);

static bool on_screen(int player)
{
    for (int i = 0; i < s_tile_count; i++) if (s_tiles[i].player == player) return true;
    return false;
}

static bool turn_here()      // it is the turn of someone on this board
{
    for (int i = 0; i < s_tile_count; i++) if (session_game().has_turn(s_tiles[i].player)) return true;
    return false;
}

const char *ui_side_name(int player)
{
    static char t[3 * NAME_LEN + 8];
    const Game &g = session_game();
    const int k = g.side_size(player);
    if (k == 1) return g.player(player).name;
    if (!g.pairs()) return "the others";
    bool plain = true;
    int num;
    for (int i = 0; i < g.num_players(); i++) if (g.same_team(i, player)) plain &= sscanf(g.player(i).name, "Player %d", &num) == 1;
    int at = snprintf(t, sizeof t, plain ? "Players " : ""), done = 0;
    for (int i = 0; i < g.num_players(); i++) {
        if (!g.same_team(i, player)) continue;
        done++;
        at += snprintf(t + at, sizeof t - at, "%s%s", g.player(i).name + (plain ? 7 : 0), done == k ? "" : done == k - 1 ? " & " : ", ");
    }
    return t;
}

// Active player's button ends the turn; before the first turn every tile's
// button starts the game with that player.
static void turn_btn_cb(lv_event_t *e)
{
    Tile &t = s_tiles[(uintptr_t)lv_event_get_user_data(e)];
    const Game &g = session_game();
    Change c{0, (uint8_t)Stat::Turn, 0, 1};
    if (g.turn_player() < 0) { c.player = (uint8_t)(g.starter() < 0 ? t.player : g.starter()); c.source = 1; }   // the archenemy or the King always goes first
    else if (g.has_turn(t.player) || (t.bar && turn_here())) c.player = (uint8_t)g.next_turn_player();
    else return;
    if (session_apply(c)) {
        ui_sound_up();
        ui_refresh_all();
        start_undo_timer();
        refresh_undo();
    }
}

static constexpr int STACK_H = 31;   // the round and time box is at least this tall with two lines in it

// In the box on a tile: "Turn 2" with this turn's time under it (just the round without
// the timer). Short, for narrow tiles: "T2".
static void turn_text(char *buf, size_t n, bool small)
{
    int k = snprintf(buf, n, small ? "T%d" : "Turn %d", session_game().round());
    if (timer_on()) {
        unsigned sec = (lv_tick_get() - s_turn_tick) / 1000;
        snprintf(buf + k, n - k, "\n%u:%02u", sec / 60, sec % 60);
    }
}

// The turn tracker sits in a bar at the bottom of the screen (Single view) or
// between two or three tiles: round and timer on the left, then undo and
// menu, and pass turn filling the right side (grayed out while it is the turn
// of a player who isn't on the screen).
static bool in_bar(const Tile &t) { return t.bar; }

// The theme's color as seen on the menu button (its ring or fill).
static lv_color_t menu_color()
{
    if (theme::mono()) return theme::text();
    if (theme::current() == theme::THEME_MODERN) return lv_color_hex(0x667489);
    return theme::accent();
}

static void to_bar(lv_obj_t *b, lv_obj_t *scr)
{
    lv_obj_set_parent(b, scr);
    lv_obj_set_height(b, BAR_BTN_H);
    lv_obj_set_style_min_width(b, BAR_BTN_H + 4, 0);
    lv_obj_set_style_pad_hor(b, 10, 0);
    lv_obj_set_style_pad_column(b, 5, 0);
    lv_obj_set_style_bg_color(b, theme::surface_hi(), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_60, LV_STATE_PRESSED);
    theme::trim(b);
}

static constexpr int PLANE_D = 42;
// Fills the side next to the menu; the plane button sits in between.
static int bar_pass_w() { return (scr_w() - MENU_D) / 2 - 8 - BAR_EDGE - (plane_on() ? PLANE_D + 2 : 0); }
static constexpr int BAR_HALF_W = (SCR_W - 2 * BAR_EDGE - 4) / 2;         // without the menu button in between

static bool undo_shown() { return s_undo_btn && !lv_obj_has_flag(s_undo_btn, LV_OBJ_FLAG_HIDDEN); }

// Sets a bar box's text in the largest of three sizes that fits, measured with
// 0s (the widest digit) so the ticking clock doesn't move things.
static void fit_label(lv_obj_t *box, lv_obj_t *lbl, const char *txt, int w, bool big = false)
{
    char wide[24];
    int n = 0;
    for (; txt[n] && n < (int)sizeof(wide) - 1; n++) wide[n] = txt[n] >= '0' && txt[n] <= '9' ? '0' : txt[n];
    wide[n] = 0;
    static const lv_font_t *const FONTS[] = {&lv_font_montserrat_22, &lv_font_montserrat_16, &lv_font_montserrat_14, &lv_font_montserrat_12};
    const lv_font_t *f = nullptr;
    lv_point_t sz;
    for (const lv_font_t *c : FONTS) {
        if (c == FONTS[0] && !big) continue;
        f = c;
        lv_txt_get_size(&sz, wide, c, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (sz.x <= w - 3) break;
    }
    lv_obj_set_width(box, w);
    lv_label_set_text(lbl, txt);
    if (lv_obj_get_style_text_font(lbl, 0) != f) lv_obj_set_style_text_font(lbl, f, 0);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);   // never two lines
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(lbl, w);
}

// Left side of the bar: "T3" and "1:05" in two boxes, or one wide "Turn 3"
// without the timer. Both get narrower while undo is up. Minutes count past the hour.
// The boxes keep their places on the screen when the bar is turned; only what is
// in them faces the other way. So in the turned bar "left" is its right side.
static void bar_left(lv_obj_t *box, int y, int x = BAR_EDGE)
{
    lv_obj_align(box, s_bar_rot ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, s_bar_rot ? -x : x, s_bar_y + y);
}

// The empty spot: the round and the time above a big pass button. Clear of the
// menu button, which can cover a corner. Upside down it is the same, turned.
static void spot_box(lv_obj_t *box, int x, int y, int w, int h)
{
    const int W = lv_area_get_width(&s_bar_area), H = lv_area_get_height(&s_bar_area);
    lv_obj_align(box, LV_ALIGN_TOP_LEFT, s_bar_rot ? W - x - w : x, s_bar_rot ? H - y - h : y);
    lv_obj_set_size(box, w, h);
}

static void set_spot_label(Tile &t)
{
    const int M = 5, W = lv_area_get_width(&s_bar_area) - 2 * M, H = lv_area_get_height(&s_bar_area);
    const int top = s_avoid[0].y2 > s_bar_area.y1 ? s_avoid[0].y2 - s_bar_area.y1 + 4 : M;
    const bool rows = H >= 200;                  // room for the time under the round
    const int h = 40, half = (W - 4) / 2;
    char buf[24];
    snprintf(buf, sizeof(buf), "Turn %d", session_game().round());
    int y = top + h + 4;
    if (timer_on()) {
        const unsigned sec = (lv_tick_get() - s_turn_tick) / 1000;
        char clk[16];
        snprintf(clk, sizeof(clk), "%u:%02u", sec / 60, sec % 60);
        lv_obj_clear_flag(t.clock, LV_OBJ_FLAG_HIDDEN);
        fit_label(t.clock, t.clock_lbl, clk, rows ? W : half, rows);
        if (rows) spot_box(t.clock, M, y, W, h);
        else spot_box(t.clock, M + half + 4, top, half, h);
        if (rows) y += h + 4;
    } else lv_obj_add_flag(t.clock, LV_OBJ_FLAG_HIDDEN);
    const int w = timer_on() && !rows ? half : W;
    fit_label(t.turn, t.turn_lbl, buf, w, w == W);
    spot_box(t.turn, M, top, w, h);
    spot_box(t.pass, M, y, W, H - M - y);
}

static void set_bar_label(Tile &t)
{
    if (bar_spot()) return set_spot_label(t);
    char buf[24];
    const Game &g = session_game();
    const bool under = bar_under();
    const int room = under || undo_shown() ? BAR_TURN_W : bar_pass_w();
    if (!timer_on()) {
        lv_obj_add_flag(t.clock, LV_OBJ_FLAG_HIDDEN);
        snprintf(buf, sizeof(buf), "Turn %d", g.round());
        return fit_label(t.turn, t.turn_lbl, buf, room);
    }
    unsigned sec = (lv_tick_get() - s_turn_tick) / 1000;
    char clk[16];
    snprintf(clk, sizeof(clk), "%u:%02u", sec / 60, sec % 60);
    lv_obj_clear_flag(t.clock, LV_OBJ_FLAG_HIDDEN);
    const int h = under ? BAR_BTN_H : 23;   // beside each other, or one above the other
    snprintf(buf, sizeof(buf), "Turn %d", g.round());
    lv_obj_set_height(t.turn, h); lv_obj_set_height(t.clock, h);
    fit_label(t.turn, t.turn_lbl, buf, BAR_TURN_W);
    if (under) bar_left(t.clock, -BAR_BTN_H / 2, BAR_EDGE + BAR_HALF_W - BAR_TURN_W);
    else bar_left(t.clock, s_bar_rot ? -25 : 2);
    fit_label(t.clock, t.clock_lbl, clk, BAR_TURN_W);
}

static void set_turn_label(Tile &t)
{
    if (in_bar(t)) return set_bar_label(t);
    const int h = timer_on() ? LV_MAX(t.head_h, STACK_H) : t.head_h;
    char buf[24];
    turn_text(buf, sizeof(buf), t.turn_short);
    lv_label_set_text(t.info_lbl, buf);
    const lv_font_t *f = t.head_h > 26 ? &lv_font_montserrat_14 : &lv_font_montserrat_12;
    if (lv_obj_get_style_text_font(t.info_lbl, 0) != f) lv_obj_set_style_text_font(t.info_lbl, f, 0);
    lv_point_t sz, clk = {0, 0};
    if (timer_on()) {
        const int space = h - 2 - 2 * lv_font_get_line_height(f);
        lv_obj_set_style_text_line_space(t.info_lbl, LV_MIN(space, 0), 0);
        lv_txt_get_size(&clk, "00:00", f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    }
    for (char *c = buf; *c; c++) if (*c >= '0' && *c <= '9') *c = '0';   // widest digit: the ticking clock doesn't move things
    lv_txt_get_size(&sz, buf, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_width(t.info_lbl, LV_MAX(sz.x, clk.x));
    lv_obj_set_height(t.info, h);
}

static void switch_cb(lv_event_t *e)
{
    uintptr_t u = (uintptr_t)lv_event_get_user_data(e);
    int which = u & 0xFF;                 // SW_LOCAL / SW_OPP
    int dir = (u >> 8) ? 1 : -1;
    Settings &st = session_settings();
    int n = session_game().num_players();
    uint8_t &target = (which == SW_LOCAL) ? st.local_player : st.opponent;
    uint8_t other = (which == SW_LOCAL) ? st.opponent : st.local_player;
    bool double_view = (ViewMode)st.view == ViewMode::Double;
    int v = target;
    for (int i = 0; i < n; i++) {
        v = (v + dir + n) % n;
        if (!double_view || v != other) break;
    }
    target = (uint8_t)v;
    session_settings_changed();
    ui_sound_click();
    ui_rebuild_async();   // this tile is deleted by the rebuild
}

// ---------------------------------------------------------------- tile building

static lv_obj_t *make_zone(lv_obj_t *box, int idx, bool plus, int cw, int ch)
{
    lv_obj_t *z = lv_obj_create(box);
    theme::plain(z);
    lv_obj_set_size(z, cw / 2, ch);
    lv_obj_set_pos(z, plus ? cw / 2 : 0, 0);
    lv_obj_add_flag(z, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(z, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_set_style_bg_color(z, lv_color_white(), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(z, LV_OPA_20, LV_STATE_PRESSED);
    uintptr_t u = ((uintptr_t)idx << 1) | (plus ? 1 : 0);
    lv_obj_add_event_cb(z, zone_cb, LV_EVENT_SHORT_CLICKED, (void *)u);
    lv_obj_add_event_cb(z, zone_cb, LV_EVENT_LONG_PRESSED, (void *)u);
    lv_obj_add_event_cb(z, zone_cb, LV_EVENT_LONG_PRESSED_REPEAT, (void *)u);

    lv_obj_t *g = theme::label(z, plus ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS, &lv_font_montserrat_20, theme::text());
    lv_obj_set_style_text_opa(g, LV_OPA_50, 0);
    lv_obj_align(g, plus ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, plus ? -10 : 10, 0);
    return z;
}

static constexpr int BADGE_H = 41, BADGE_H_MIN = 32;   // small badges: lower where the digits need the room

// A badge: icon with a white number under it, on a dark box with a line in the
// counter's color. Big ones are for the Single view.
static lv_obj_t *make_counter(lv_obj_t *parent, Stat st, lv_color_t color, lv_obj_t **num, bool big, int h)
{
    lv_obj_t *c = lv_obj_create(parent);
    theme::plain(c);
    lv_obj_set_size(c, big ? 42 : 24, big ? LV_SIZE_CONTENT : h);   // fixed width so icon and number center on each other
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    const int extra = h - BADGE_H_MIN;   // small: shared by the top, the middle and the bottom
    lv_obj_set_style_pad_row(c, big ? 0 : (extra + 2) / 3 - 3, 0);
    lv_obj_set_style_pad_top(c, big ? 4 : (extra + 1) / 3, 0);
    lv_obj_set_style_pad_bottom(c, big ? 4 : 0, 0);
    lv_obj_set_style_radius(c, theme::rad(4), 0);
    lv_obj_set_style_bg_color(c, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(c, theme::light() ? LV_OPA_COVER : LV_OPA_70, 0);
    lv_obj_set_style_border_side(c, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(c, big ? 4 : 2, 0);
    lv_obj_set_style_border_color(c, color, 0);
    counter_icon(c, st, big ? 24 : 16, color);
    if (num) *num = theme::label(c, "0", big ? &lv_font_montserrat_22 : &lv_font_montserrat_14, lv_color_white());
    if (!big)   // keeps the number clear of the line
        for (uint32_t i = 0; i < lv_obj_get_child_cnt(c); i++) lv_obj_set_style_translate_y(lv_obj_get_child(c, i), -1, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
    return c;
}

// Maps a rectangle in a tile's own (turned) frame to screen coordinates.
static lv_area_t frame_to_screen(const Slot &s, int cw, int ch, lv_area_t r)
{
    auto map = [&](int u, int v, int &X, int &Y) {
        switch (s.rot) {
        case 90:  X = ch - 1 - v; Y = u; break;
        case 270: X = v; Y = cw - 1 - u; break;
        case 180: X = cw - 1 - u; Y = ch - 1 - v; break;
        default:  X = u; Y = v; break;
        }
    };
    int x1, y1, x2, y2;
    map(r.x1, r.y1, x1, y1);
    map(r.x2, r.y2, x2, y2);
    int ox = s.x + GAP, oy = s.y + GAP;
    return lv_area_t{(lv_coord_t)(ox + LV_MIN(x1, x2)), (lv_coord_t)(oy + LV_MIN(y1, y2)),
                     (lv_coord_t)(ox + LV_MAX(x1, x2)), (lv_coord_t)(oy + LV_MAX(y1, y2))};
}

// How much of a screen area the center buttons cover, in pixels.
static int covered(const lv_area_t &a)
{
    int px = 0;
    for (const lv_area_t &b : s_avoid) {
        lv_area_t tmp;
        if (_lv_area_intersect(&tmp, &a, &b)) px += lv_area_get_size(&tmp);
    }
    return px;
}

// Puts the badge row at the top of the tile (toward the table center),
// centered unless the center buttons sit there (2 players / Double view and
// the row is not split around them); then the freer top corner.
// The recent-change number sits just under the life total.
static void place_corners(Tile &t)
{
    lv_obj_update_layout(t.box);
    int m = t.margin, sw = lv_obj_get_width(t.status), sh = lv_obj_get_height(t.status);
    auto rect = [&](int pos, int w, int h) {
        int x = pos == 0 ? m : pos == 1 ? t.cw - m - w : (t.cw - w) / 2;
        return frame_to_screen(t.slot, t.cw, t.ch, {(lv_coord_t)x, 2, (lv_coord_t)(x + w), (lv_coord_t)(2 + h)});
    };
    int sp = t.low ? 1 : 2;
    if (!t.low && !t.split && covered(rect(2, sw, sh))) sp = covered(rect(1, sw, sh)) < covered(rect(0, sw, sh)) ? 1 : 0;
    static const lv_align_t AL[3] = {LV_ALIGN_TOP_LEFT, LV_ALIGN_TOP_RIGHT, LV_ALIGN_TOP_MID};
    const int X[3] = {m, -m, 0};
    // Low tiles: the badges go up as far as they need to clear the digits.
    const int free_y = t.digits_top - 1 - sh - lv_obj_get_style_border_width(t.box, 0);
    const int sy = t.big ? 4 : t.low ? 0 : LV_CLAMP(0, free_y, 4);
    if (sp != t.status_pos || sy != t.status_y) {
        t.status_pos = (int8_t)sp;
        t.status_y = (int8_t)sy;
        lv_obj_align(t.status, AL[sp], X[sp], sy);
    }
    // The life label's box has empty space under the digits; tuck the number into it.
    const lv_font_t *lf = lv_obj_get_style_text_font(t.life, 0);
    int below = lf->base_line;                              // baseline to bottom of the box
    int dy = -(below * 3 / 4);
    int bottom = t.ch - t.head_h - 4;                       // keep clear of the name bar
    int lh = lv_obj_get_height(t.delta);
    int y = lv_obj_get_y(t.life) + lv_obj_get_height(t.life) + dy;
    if (y + lh > bottom) dy -= y + lh - bottom;
    if (t.low) lv_obj_align_to(t.delta, t.life, LV_ALIGN_OUT_LEFT_MID, -4, 0);   // the badges are on the right
    else if (-dy <= below && !s_base) lv_obj_align_to(t.delta, t.life, LV_ALIGN_OUT_BOTTOM_MID, 0, dy);
    else lv_obj_align_to(t.delta, t.life, LV_ALIGN_OUT_RIGHT_BOTTOM, 2, -below);   // no room under (or horizontal): beside the digits
}

// From the bottom edge, where it was just put, to the same place at the top edge.
static void to_top(const Tile &t, lv_obj_t *o)
{
    const int a = lv_obj_get_style_align(o, 0);
    if (a < LV_ALIGN_BOTTOM_LEFT || a > LV_ALIGN_BOTTOM_RIGHT) return;
    lv_obj_align(o, (lv_align_t)(a - LV_ALIGN_BOTTOM_LEFT + LV_ALIGN_TOP_LEFT), lv_obj_get_style_x(o, 0), -lv_obj_get_style_y(o, 0) - t.top);
}

static void empty_spot(lv_obj_t *parent, int x, int y)
{
    lv_obj_t *e = lv_obj_create(parent);
    theme::plain(e);
    lv_obj_clear_flag(e, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(e, x, y);
    lv_obj_set_size(e, lv_area_get_width(&s_empty) - 2 * GAP, lv_area_get_height(&s_empty) - 2 * GAP);
    lv_obj_set_style_radius(e, theme::rad(14), 0);
    lv_obj_set_style_bg_color(e, theme::surface(), 0);
    lv_obj_set_style_bg_opa(e, LV_OPA_50, 0);
}

// Badges with something to show
static int badge_count(int player)
{
    const Game &g = session_game();
    const Player &p = g.player(player);
    int k = (p.poison != 0) + (g.is_commander() && g.max_cmd_dmg(player));
    for (int i = 0; i < NUM_COUNTERS; i++) k += p.ctr[i] != 0;
    return k;
}
// Horizontal: one row of big badges, or of small ones when they don't fit or with the others on top.
static bool wide_big(int player) { return !focus() && badge_count(player) <= 8; }

static void build_tile(lv_obj_t *board, int idx, const Slot &s)
{
    Tile &t = s_tiles[idx];
    t = Tile{};
    t.player = s.player;
    t.rot = s_base ? (int16_t)solo_rot() : s.rot;   // which way its pages and questions face
    t.shown_out = -1;
    t.shown_frame = -1;
    t.slot = s;
    t.status_pos = -1;
    t.bar = shown_count() <= 1 || (table_bar() && idx == 0);

    int w = s.w - 2 * GAP, h = s.h - 2 * GAP;
    bool side = (s.rot == 90 || s.rot == 270);
    int cw = side ? h : w, ch = side ? w : h;       // size in the tile's own (rotated) frame
    t.box = ui_rotated_box(board, s.x + GAP, s.y + GAP, w, h, s.rot);
    t.cw = (int16_t)cw;
    t.ch = (int16_t)ch;
    lv_obj_set_style_bg_opa(t.box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(t.box, theme::rad(14), 0);
    lv_obj_set_style_clip_corner(t.box, true, 0);
    theme::signs(t.box);

    t.minus = lv_obj_get_child(make_zone(t.box, idx, false, cw, ch), 0);
    t.plus = lv_obj_get_child(make_zone(t.box, idx, true, cw, ch), 0);

    // The upper one of two stacked tiles: the menu button is on its lower edge, so
    // the name plate goes to the top (user's choice) and the rest below it. The
    // code below still counts on a plate at the bottom, but only 8 px of it is left.
    if (s.rot == 0 && s.y == 0 && s.w == SCR_W && s.h == SCR_H / 2) {
        t.top = 36;
        lv_obj_set_style_pad_top(t.box, t.top, 0);
        lv_obj_set_style_pad_bottom(t.box, -8, 0);
        lv_obj_set_y(lv_obj_get_parent(t.minus), -t.top);   // the whole tile stays tappable
        lv_obj_set_y(lv_obj_get_parent(t.plus), -t.top);
        ch -= t.top - 8;
        t.ch = (int16_t)ch;
    }

    bool small = ch < 140 || cw < 140;
    const lv_font_t *name_font = small ? &lv_font_montserrat_14 : &lv_font_montserrat_18;
    int head_h = small ? 26 : 34;

    // Name bar at the player's edge of the tile (the center of the table is
    // where the menu pill sits). Tapping it opens the player's panel.
    lv_obj_t *head = lv_obj_create(t.box);
    theme::plain(head);
    int head_w = s.switcher ? cw - 2 * (4 + 44 + LINE_GAP) : small ? cw - 12 : cw * 7 / 10;
    lv_obj_set_size(head, head_w, head_h);
    lv_obj_align(head, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_obj_add_flag(head, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(head, theme::rad(10), 0);
    lv_obj_set_style_bg_color(head, theme::plate(), 0);
    lv_obj_set_style_bg_opa(head, theme::plate_opa(), 0);           // as dark as the counter badges
    lv_obj_set_style_bg_opa(head, LV_OPA_60, LV_STATE_PRESSED);
    theme::trim(head);   // Fantasy: gold trim
    lv_obj_add_event_cb(head, name_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)idx);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(head, small ? 4 : 6, 0);
    t.head_w = (int16_t)head_w;
    t.crown = counter_icon(head, Stat::Monarch, 16, lv_color_hex(tracker_for(Stat::Monarch)->color));
    t.arch = session_game().arch() == s.player ? theme::label(head, "1", &font_scheme_18, theme::text())
           : session_game().kingdom() ? theme::label(head, "", &font_role_14, theme::text()) : nullptr;
    t.sym = session_game().arch() == s.player;
    t.name = theme::label(head, "", name_font, theme::text());
    if (theme::mono() && session_game().pairs()) {   // tiles without colors: the plate has the team's
        const lv_color_t c = theme::player(session_game().player(s.player).color);
        lv_obj_set_style_bg_color(head, c, 0);
        lv_obj_set_style_bg_opa(head, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(t.name, theme::on(c), 0);
    }
    t.name_color = lv_obj_get_style_text_color(t.name, 0);
    lv_label_set_long_mode(t.name, LV_LABEL_LONG_DOT);
    lv_obj_set_style_max_width(t.name, head_w - 8 - 2 * lv_obj_get_style_border_width(head, 0), 0);
    t.head = head;
    won_build(head, t.won);
    // Own button right of the name plate, shown while the player has the
    // initiative or is in a dungeon (placed in refresh_tile).
    t.init = lv_obj_create(t.box);
    theme::plain(t.init);
    lv_obj_set_size(t.init, LV_SIZE_CONTENT, head_h);
    lv_obj_set_style_min_width(t.init, head_h, 0);
    lv_obj_set_style_pad_hor(t.init, 5, 0);
    lv_obj_set_style_radius(t.init, theme::rad(10), 0);
    lv_obj_set_style_bg_color(t.init, theme::plate(), 0);
    lv_obj_set_style_bg_opa(t.init, theme::plate_opa(), 0);
    lv_obj_set_style_bg_opa(t.init, LV_OPA_60, LV_STATE_PRESSED);
    lv_obj_set_flex_flow(t.init, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(t.init, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(t.init, 3, 0);
    lv_obj_add_flag(t.init, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(t.init, dungeon_btn_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)idx);
    t.init_gate = counter_icon(t.init, Stat::Initiative, head_h >= 32 ? 20 : 17, counter_color(Stat::Initiative));   // has the initiative
    t.init_icon = theme::label(t.init, ICON_MAP, &font_icons_16, lv_color_hex(0xD7B377));            // only in a dungeon
    t.init_lvl = theme::label(t.init, "", small ? &lv_font_montserrat_12 : &lv_font_montserrat_14, lv_color_hex(0xD7B377));
    lv_obj_add_flag(t.crown, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(t.init, LV_OBJ_FLAG_HIDDEN);
    // Turn button left of the name plate (turn tracker on; placed in refresh_tile)
    auto turn_btn = [&](lv_obj_t **icon) {
        lv_obj_t *b = lv_obj_create(t.box);
        theme::plain(b);
        lv_obj_set_size(b, LV_SIZE_CONTENT, head_h);
        lv_obj_set_style_min_width(b, head_h, 0);
        lv_obj_set_style_pad_hor(b, 6, 0);
        lv_obj_set_style_radius(b, theme::rad(10), 0);
        lv_obj_set_style_bg_color(b, theme::plate(), 0);
        lv_obj_set_style_bg_opa(b, theme::plate_opa(), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_60, LV_STATE_PRESSED);
        lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(b, 5, 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(b, turn_btn_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)idx);
        *icon = theme::label(b, ICON_NEXT, &font_icons_16, theme::text());
        lv_obj_add_flag(b, LV_OBJ_FLAG_HIDDEN);
        return b;
    };
    t.turn = turn_btn(&t.turn_icon);
    t.turn_lbl = theme::label(t.turn, "", small ? &lv_font_montserrat_12 : &lv_font_montserrat_14, theme::text());
    lv_obj_move_foreground(t.turn_icon);   // after the text
    if (!in_bar(t)) {
        t.info = turn_btn(&t.info_lbl);
        lv_obj_clear_flag(t.info, LV_OBJ_FLAG_CLICKABLE);   // touches go through to - / +
        lv_obj_set_style_min_width(t.info, 0, 0);
        lv_obj_set_style_pad_hor(t.info, 4, 0);
        lv_obj_set_style_text_align(t.info_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_flag(t.turn_lbl, LV_OBJ_FLAG_HIDDEN);
    }
    if (in_bar(t) && table_bar()) {
        lv_obj_t *icon;
        t.start = turn_btn(&icon);
        lv_label_set_text(icon, ICON_PLAY);
        lv_obj_set_style_text_opa(icon, LV_OPA_60, 0);
        lv_obj_align(t.start, LV_ALIGN_BOTTOM_LEFT, 4, -2 - head_h - LINE_GAP);
    }
    if (in_bar(t)) {
        if (table_bar()) {   // a box of its own, so its text can turn around
            s_bar = board = ui_rotated_box(board, s_bar_area.x1, s_bar_area.y1, lv_area_get_width(&s_bar_area), lv_area_get_height(&s_bar_area), 180);
            s_bar_y = BAR_H / 2;
            if (bar_spot()) empty_spot(board, 0, 0);
        }
        t.pass = lv_obj_create(board);
        lv_obj_add_flag(t.pass, LV_OBJ_FLAG_USER_1);   // shows when it is pressed, also in a turned box
        theme::plain(t.pass);
        lv_obj_set_size(t.pass, LV_SIZE_CONTENT, BAR_BTN_H);
        lv_obj_set_style_radius(t.pass, theme::rad(10), 0);
        lv_obj_set_flex_flow(t.pass, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(t.pass, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_add_flag(t.pass, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(t.pass, turn_btn_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)idx);
        lv_obj_set_parent(t.turn_icon, t.pass);
        to_bar(t.pass, board);
        lv_obj_set_style_pad_hor(t.pass, 4, 0);
        lv_obj_set_style_pad_column(t.pass, 7, 0);
        // CHECKED = "Pass turn" is showing: border in the theme's color (thicker
        // with gold trim, where every box already has a thin gold border)
        lv_obj_set_style_border_width(t.pass, theme::gold_trim() ? 3 : 2, LV_STATE_CHECKED);
        lv_obj_set_style_border_color(t.pass, menu_color(), LV_STATE_CHECKED);
        lv_obj_set_style_border_opa(t.pass, LV_OPA_COVER, LV_STATE_CHECKED);
        t.pass_lbl = theme::label(t.pass, "", &lv_font_montserrat_16, theme::text());
        lv_obj_set_style_text_align(t.pass_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(t.pass_lbl, LV_LABEL_LONG_DOT);
        lv_obj_move_foreground(t.turn_icon);   // after the text
        lv_obj_add_flag(t.pass, LV_OBJ_FLAG_HIDDEN);
        to_bar(t.turn, board);
        lv_obj_clear_flag(t.turn, LV_OBJ_FLAG_CLICKABLE);   // only shows the round and time
        lv_obj_set_style_pad_hor(t.turn, 0, 0);
        lv_obj_set_style_min_width(t.turn, 0, 0);
        t.clock = turn_btn(&t.clock_lbl);
        to_bar(t.clock, board);
        lv_obj_clear_flag(t.clock, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_pad_hor(t.clock, 0, 0);
        lv_obj_set_style_min_width(t.clock, 0, 0);
    }
    t.active = false;

    if (s.switcher) {
        for (int dir = 0; dir < 2; dir++) {
            lv_obj_t *b = lv_btn_create(t.box);
            theme::no_press_anim(b);
            lv_obj_set_size(b, 44, head_h);
            lv_obj_set_style_bg_color(b, theme::plate(), 0);
            lv_obj_set_style_bg_opa(b, theme::plate_opa(), 0);
            lv_obj_set_style_shadow_width(b, 0, 0);
            lv_obj_set_style_radius(b, theme::rad(10), 0);
            lv_obj_align(b, dir ? LV_ALIGN_BOTTOM_RIGHT : LV_ALIGN_BOTTOM_LEFT, dir ? -4 : 4, -2);
            if (t.top) to_top(t, b);
            lv_obj_t *l = theme::label(b, dir ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT, &lv_font_montserrat_16, theme::text());
            lv_obj_center(l);
            uintptr_t u = s.switcher | (dir << 8);
            lv_obj_add_event_cb(b, switch_cb, LV_EVENT_CLICKED, (void *)u);
        }
    }

    // Life total
    // Single view has room for every badge, bigger and in two rows.
    t.big = s_base ? wide_big(s.player) : focus() || (s.w >= 300 && s.h >= 400);
    int status_h = t.big ? s_base ? 66 : 2 * 66 + 4 : BADGE_H_MIN;   // badge: icon over number
    // The low, wide tile (7 players): the badges sit right of the number
    // instead of above it, and the digits are as big as on the six other tiles.
    t.low = cw > 200 && ch < 100;
    const lv_font_t *lf = t.low ? theme::life_font((SCR_H - s.h) / 3 - 2 * GAP - 2 * 36, SCR_W / 2 - 2 * GAP - head_h - status_h - 8)
                                : theme::life_font(cw - 2 * 36, ch - head_h - status_h - 8);
    // The digits stay clear of the name plate, also with the active player's frame
    // on (it pushes the plate up).
    const int frame = LV_MAX(turns_on() ? 4 : 0, theme::tile_frame_width());
    const int plate_y = ch - frame - 2 - head_h;
    auto digit_height = [](const lv_font_t *f) {
        lv_font_glyph_dsc_t zero;
        return lv_font_get_glyph_dsc(f, &zero, '0', 0) ? (int)zero.box_h : (int)lv_font_get_line_height(f);
    };
    int digits_h = digit_height(lf);
    // Badges get their full height; where the digits leave too little room (the
    // bottom player of 5), the life total goes one size down.
    if (t.low) status_h = BADGE_H - 5;   // clear of the + sign
    else if (s_base) {   // horizontal: the digits get smaller until the badges fit above them
        while (plate_y - 3 - digits_h - 2 - frame < status_h + 6) {
            const lv_font_t *next = theme::life_font(cw - 2 * 36, lv_font_get_line_height(lf) - 1);
            if (lv_font_get_line_height(next) >= lv_font_get_line_height(lf)) break;
            lf = next;
            digits_h = digit_height(lf);
        }
    }
    else if (!t.big) {
        auto room = [&] { return plate_y - 3 - digits_h - 2 - frame; };
        if (ch < 140 && room() < BADGE_H_MIN + 4) {
            lf = theme::life_font(cw - 2 * 36, lv_font_get_line_height(lf) - 1);
            digits_h = digit_height(lf);
        }
        status_h = LV_CLAMP(BADGE_H_MIN, room(), BADGE_H);
    }
    t.life = theme::label(t.box, "", lf, theme::text());
    int life_y = ((t.big && !s_base ? 28 : status_h) - head_h) / 2;   // Single view: keep it where it was before the big badges
    int digits_end = ch / 2 + life_y + lv_font_get_line_height(lf) / 2 - theme::digit_bottom_gap(lf);
    int lift = LV_MAX(0, digits_end - (plate_y - 3));
    if (t.low) lift = digits_end - (frame + plate_y + digits_h) / 2;   // centered above the plate
    life_y -= lift;
    digits_end -= lift;
    if (focus() && !s_base) {   // the digits in the middle of the tile, level with - and +
        const int off = ch / 2 - (digits_end - digits_h / 2);
        life_y += off;
        digits_end += off;
        t.life_y = (int16_t)life_y;
        t.life_down = (int16_t)LV_MAX(0, status_h + 20 - (digits_end - digits_h));   // clear of a second row of badges
    }
    t.digits_top = (int16_t)(digits_end - digits_h);
    lv_obj_align(t.life, LV_ALIGN_CENTER, 0, life_y);

    // Recent change, e.g. "-3", fades after a pause
    t.delta = theme::label(t.box, "", small ? &lv_font_montserrat_16 : &lv_font_montserrat_22, theme::text());
    lv_obj_add_flag(t.delta, LV_OBJ_FLAG_HIDDEN);

    t.margin = (int16_t)(small ? 8 : 14);
    t.head_h = (int16_t)head_h;

    // Out of the game: a skull and crossbones in the space above the name plate.
    // - and + still work.
    {
        const int room = ch - head_h - 4;
        int px = room >= 170 ? 140 : room >= 104 && cw >= 140 ? 96 : 56;
        int y = -(head_h + 2) / 2;
        lv_area_t on_scr = frame_to_screen(s, cw, ch, {(lv_coord_t)(cw / 2 - 48), (lv_coord_t)(ch / 2 + y - 48), (lv_coord_t)(cw / 2 + 48), (lv_coord_t)(ch / 2 + y + 48)}), hit;
        if (px == 96 && _lv_area_intersect(&hit, &on_scr, &s_avoid[0])) {   // the menu button is in the way: smaller and lower
            px = 76;
            y += 11;
        }
        t.out = theme::bones(t.box, px);   // in the theme's own style
        lv_obj_align(t.out, LV_ALIGN_CENTER, 0, y);
        lv_obj_add_flag(t.out, LV_OBJ_FLAG_HIDDEN);
    }

    // Status badges: monarch, initiative, poison, commander damage, counters
    t.status = lv_obj_create(t.box);
    theme::plain(t.status);
    if (t.big) {
        lv_obj_set_size(t.status, cw - 2 * t.margin, status_h);
        lv_obj_set_flex_flow(t.status, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(t.status, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_column(t.status, 6, 0);
        lv_obj_set_style_pad_row(t.status, 4, 0);
    } else {
        lv_obj_set_size(t.status, LV_SIZE_CONTENT, status_h);
        lv_obj_set_flex_flow(t.status, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(t.status, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(t.status, 2, 0);
    }
    for (int b = 0; b < NUM_BADGES; b++) {
        Stat st;
        lv_color_t col;
        if (b == B_POISON)   { st = Stat::Poison; col = theme::light() ? lv_color_hex(0x9BE15D) : theme::poison(); }   // on a dark box
        else if (b == B_CMD) { st = Stat::CmdDmg; col = lv_color_white(); }
        else {
            const TrackerInfo &ti = tracker(2 + (b - B_FIRST_COUNTER));   // after monarch, initiative
            st = ti.stat;
            col = counter_color(ti.stat);
        }
        t.badge[b] = make_counter(t.status, st, col, &t.badge_lbl[b], t.big, status_h);
        t.badge_shown[b] = -1;
        lv_obj_set_ext_click_area(t.badge[b], t.big ? 3 : 1);
        lv_obj_add_event_cb(t.badge[b], badge_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)(idx << 8 | b));
    }
    t.more = theme::label(t.status, "", small ? &lv_font_montserrat_14 : &lv_font_montserrat_16, theme::text());
    t.gap = lv_obj_create(t.status);
    theme::plain(t.gap);
    lv_obj_set_size(t.gap, MENU_D + 16, 1);
    lv_obj_add_flag(t.gap, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(t.more, LV_OBJ_FLAG_HIDDEN);

    t.flash = lv_obj_create(t.box);
    theme::plain(t.flash);
    lv_obj_clear_flag(t.flash, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(t.flash, cw, t.top ? h : ch);
    lv_obj_set_y(t.flash, -t.top);
    lv_obj_set_style_bg_color(t.flash, theme::bad(), 0);
    lv_obj_add_flag(t.flash, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_to_index(t.flash, 0);   // under everything on the tile
}

// Shows non-zero badges that fit in the tile's top row (the change number
// needs its own corner), and "+N" for the rest.
static void refresh_badges(Tile &t)
{
    const Game &g = session_game();
    const Player &p = g.player(t.player);
    int val[NUM_BADGES];
    val[B_POISON] = p.poison;
    val[B_CMD] = g.is_commander() ? g.max_cmd_dmg(t.player) : 0;
    for (int i = 0; i < NUM_COUNTERS; i++) val[B_FIRST_COUNTER + i] = p.ctr[i];

    for (int b = 0; b < NUM_BADGES; b++) {
        if (val[b] && val[b] != t.badge_shown[b]) lv_label_set_text_fmt(t.badge_lbl[b], "%d", val[b]);
        t.badge_shown[b] = (int16_t)val[b];
    }
    int pad = lv_obj_get_style_pad_column(t.status, 0);
    // Full width (the change number moves down if the row gets wide). When the
    // menu button sits at the middle of the top edge (2 players / Double), the
    // row splits around it.
    lv_area_t mid = frame_to_screen(t.slot, t.cw, t.ch, {(lv_coord_t)(t.cw / 2 - 12), 2, (lv_coord_t)(t.cw / 2 + 12), 2 + BADGE_H});
    // Only the menu button counts here: undo is there for a few seconds and may
    // cover a badge, instead of leaving no room for badges at all.
    auto under_menu = [](const lv_area_t &a) { lv_area_t tmp; return _lv_area_intersect(&tmp, &a, &s_avoid[0]); };
    t.split = under_menu(mid);
    int gap_w = t.split ? lv_obj_get_style_width(t.gap, 0) + pad : 0;
    int room = t.big ? 100000 : t.cw - (t.split ? 6 : 2 * t.margin) - gap_w;   // big: wraps, all fit
    if (!t.big && !t.split) {   // menu button near one end: the row stops before it
        int best = 0;
        for (int side = 0; side < 2; side++) {
            int w = room;
            while (w > 0) {
                int x = side ? t.cw - t.margin - w : t.margin;
                if (!under_menu(frame_to_screen(t.slot, t.cw, t.ch, {(lv_coord_t)x, 2, (lv_coord_t)(x + w), 2 + BADGE_H}))) break;
                w -= 2;
            }
            best = LV_MAX(best, w);
        }
        room = best;
    }
    if (t.low) {   // right of a three digit number
        lv_point_t sz;
        lv_txt_get_size(&sz, "188", lv_obj_get_style_text_font(t.life, 0), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        room = (t.cw - sz.x) / 2 - t.margin - 4;
    }
    int left = 0;                                   // non-zero badges not placed yet
    for (int b = 0; b < NUM_BADGES; b++) left += val[b] != 0;
    int used = 0, hidden = 0;
    for (int b = 0; b < NUM_BADGES; b++) {
        bool show = false;
        if (val[b]) {
            left--;
            lv_obj_clear_flag(t.badge[b], LV_OBJ_FLAG_HIDDEN);
            lv_obj_update_layout(t.badge[b]);
            int w = lv_obj_get_width(t.badge[b]) + (used ? pad : 0);
            int reserve = (left || hidden) ? 22 : 0;   // space for "+N" if anything else is waiting
            if (!hidden && used + w <= room - reserve) { used += w; show = true; }
            else hidden++;
        }
        if (!show) lv_obj_add_flag(t.badge[b], LV_OBJ_FLAG_HIDDEN);
    }
    // Gap goes after half of the row ("+N" counts too).
    int shown = 0;
    for (int b = 0; b < NUM_BADGES; b++) shown += !lv_obj_has_flag(t.badge[b], LV_OBJ_FLAG_HIDDEN);
    if (t.split && shown) {
        int want = (shown + (hidden ? 1 : 0) + 1) / 2, seen = 0, at = 0;
        for (int b = 0; b < NUM_BADGES && seen < want; b++)
            if (!lv_obj_has_flag(t.badge[b], LV_OBJ_FLAG_HIDDEN)) { seen++; at = b + 1; }
        lv_obj_move_to_index(t.gap, at);
        lv_obj_clear_flag(t.gap, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(t.gap, LV_OBJ_FLAG_HIDDEN);
    }
    if (hidden) {
        lv_label_set_text_fmt(t.more, "+%d", hidden);
        lv_obj_clear_flag(t.more, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(t.more, LV_OBJ_FLAG_HIDDEN);
    }
    // Keep the gap centered on the menu button when one side is wider.
    int shift = 0;
    if (t.split && shown) {
        lv_obj_update_layout(t.status);
        shift = lv_obj_get_width(t.status) / 2 - (lv_obj_get_x(t.gap) + lv_obj_get_width(t.gap) / 2);
    }
    const int edge = LV_MAX(0, (t.cw - lv_obj_get_width(t.status)) / 2 - 6);   // but never off the tile
    lv_obj_set_style_translate_x(t.status, LV_CLAMP(-edge, shift, edge), 0);
}

// ---------------------------------------------------------------- one counter, changed on the tile
// Tapping a badge opens a small box on that player's own tile (facing them) with
// - and +. It closes by itself, or with a tap beside it. The other tiles stay usable.
static constexpr uint32_t POP_MS = 4000;
static lv_obj_t *s_pop, *s_pop_num;      // layer over the tile, and the number in the box
static lv_obj_t *s_pop_old;              // closed, and deleted in the next tick (it may be closing from its own event)
static int       s_pop_tile, s_pop_badge;
static int       s_pop_from;             // commander damage: the opponent it is from, -1 = still to be picked
static uint32_t  s_pop_until;

static Stat badge_stat(int b)
{
    return b == B_POISON ? Stat::Poison : b == B_CMD ? Stat::CmdDmg : tracker(2 + b - B_FIRST_COUNTER).stat;
}

static int badge_value(int player, int b)
{
    const Player &p = session_game().player(player);
    return b == B_POISON ? p.poison : b == B_CMD ? p.cmd_dmg[s_pop_from] : p.ctr[b - B_FIRST_COUNTER];
}

static void pop_free()
{
    if (s_pop_old) lv_obj_del(s_pop_old);
    s_pop_old = nullptr;
}

static void pop_close()
{
    if (!s_pop) return;
    pop_free();
    lv_obj_add_flag(s_pop, LV_OBJ_FLAG_HIDDEN);
    s_pop_old = s_pop;
    s_pop = nullptr;
    ui_rot_dirty(s_tiles[s_pop_tile].box);
}

// The number, in the largest font that fits between the buttons.
static void pop_number(int v)
{
    char txt[8];
    snprintf(txt, sizeof(txt), "%d", v);
    const int room = lv_obj_get_style_width(lv_obj_get_parent(s_pop_num), 0) - 2;
    const lv_font_t *f = nullptr;
    for (int px : {48, 32, 24}) {
        if (px == 48 && lv_obj_get_style_height(lv_obj_get_parent(s_pop_num), 0) < 44) continue;   // low tile
        lv_point_t sz;
        f = theme::num_font(px);
        lv_txt_get_size(&sz, txt, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (sz.x <= room) break;
        f = &lv_font_montserrat_16;      // three digits on a small tile
    }
    if (lv_obj_get_style_text_font(s_pop_num, 0) != f) lv_obj_set_style_text_font(s_pop_num, f, 0);
    lv_label_set_text(s_pop_num, txt);
}

static void pop_cb(lv_event_t *e)
{
    const int sign = lv_event_get_user_data(e) ? 1 : -1;
    const lv_event_code_t c = lv_event_get_code(e);
    if (!s_pop || (c != LV_EVENT_SHORT_CLICKED && c != LV_EVENT_LONG_PRESSED && c != LV_EVENT_LONG_PRESSED_REPEAT)) return;
    Tile &t = s_tiles[s_pop_tile];
    const Stat st = badge_stat(s_pop_badge);
    const TrackerInfo *ti = tracker_for(st);
    s_pop_until = lv_tick_get() + POP_MS;
    if (session_apply(Change{(uint8_t)t.player, (uint8_t)st, (uint8_t)(st == Stat::CmdDmg ? s_pop_from : 0), (int16_t)(sign * (ti ? ti->step : 1) * (c == LV_EVENT_SHORT_CLICKED ? 1 : HOLD_STEP))})) {
        if ((sign > 0) == (st != Stat::Poison && st != Stat::CmdDmg)) ui_sound_up(); else ui_sound_down();
        ui_refresh_player(t.player);
    }
}

static void pop_open(int idx, int b, int from);

static void pop_from_cb(lv_event_t *e)   // an opponent picked: their - and +
{
    ui_sound_click();
    pop_open(s_pop_tile, B_CMD, (int)(uintptr_t)lv_event_get_user_data(e));
}

static void badge_cb(lv_event_t *e)
{
    const uintptr_t u = (uintptr_t)lv_event_get_user_data(e);
    const int idx = (int)(u >> 8), b = (int)(u & 0xFF);
    ui_sound_click();
    // One opponent, as with two players: the damage can only be from them.
    const Game &g = session_game();
    int from = -1, foes = 0;
    for (int p = 0; b == B_CMD && p < g.num_players(); p++) if (!g.same_team(p, s_tiles[idx].player)) { from = p; foes++; }
    pop_open(idx, b, foes == 1 ? from : -1);
}

static void pop_open(int idx, int b, int from)
{
    Tile &t = s_tiles[idx];
    pop_close();
    s_pop_from = from;
    const bool pick = b == B_CMD && from < 0;
    const Stat st = badge_stat(b);
    const TrackerInfo *ti = tracker_for(st);
    const lv_color_t col = st == Stat::Poison ? lv_color_hex(0x9BE15D) : pick ? lv_color_white()
                         : b == B_CMD ? lv_color_mix(theme::player(session_game().player(from).color), lv_color_white(), 200) : counter_color(st);
    s_pop_tile = idx;
    s_pop_badge = b;
    s_pop_until = lv_tick_get() + POP_MS;

    const int bw = lv_obj_get_style_border_width(t.box, 0), cw = t.cw - 2 * bw;
    const int H = lv_obj_get_height(t.box) - 2 * bw;
    s_pop = lv_obj_create(t.box);
    theme::plain(s_pop);
    lv_obj_set_size(s_pop, cw, H);
    lv_obj_set_y(s_pop, -t.top);
    lv_obj_set_style_bg_color(s_pop, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_pop, LV_OPA_50, 0);
    lv_obj_add_event_cb(s_pop, [](lv_event_t *) { pop_close(); }, LV_EVENT_CLICKED, nullptr);

    const int w = LV_MIN(cw - 6, t.big ? 260 : pick ? 250 : 210);
    int foes = 0;                    // not their teammates
    for (int p = 0; p < session_game().num_players(); p++) foes += !session_game().same_team(p, t.player);
    const int cols = foes <= 3 && w >= 180 ? foes : foes > 4 && w >= 180 ? 4 : 2, rows = (foes + cols - 1) / cols;
    const int h = LV_MIN(H - 8, t.big ? 124 : pick && rows > 1 ? 144 : 104);
    lv_obj_t *box = lv_obj_create(s_pop);
    theme::plain(box);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x15181E), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, theme::rad(12), 0);
    lv_obj_set_style_border_color(box, col, 0);
    lv_obj_set_style_border_width(box, 2, 0);
    // In the middle, or as far down as it takes to clear the menu and plane buttons.
    int y = (H - h) / 2;
    auto hits_menu = [&](int at) {
        const int x = (t.cw - w) / 2, v = at + bw;
        const lv_area_t a = frame_to_screen(t.slot, t.cw, lv_obj_get_height(t.box), {(lv_coord_t)x, (lv_coord_t)v, (lv_coord_t)(x + w), (lv_coord_t)(v + h)});
        lv_area_t hit;
        return _lv_area_intersect(&hit, &a, &s_avoid[0]) || _lv_area_intersect(&hit, &a, &s_avoid[2]);
    };
    if (hits_menu(y))
        for (int k = y + 1; k <= H - h - 4; k++) if (!hits_menu(k)) { y = k; break; }
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, y);

    const int iw = w - 4, ih = h - 4;
    const int bt = LV_MIN(iw * 32 / 100, 64), bh = ih - 32;
    lv_obj_t *top = lv_obj_create(box);
    theme::plain(top);
    lv_obj_clear_flag(top, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(top, iw, 20);
    lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, 5, 0);
    counter_icon(top, st, 16, col);
    theme::label(top, b == B_CMD ? (pick ? (w >= 180 ? "Damage from?" : "From?") : session_game().player(from).name) : ti ? ti->name : "Poison", &lv_font_montserrat_14, lv_color_white());
    if (pick) {     // one button per opponent, in their color, with the damage so far
        s_pop_num = nullptr;
        const int gap = 4, bw2 = (iw - 6 - gap * (cols - 1)) / cols, bh2 = (bh - gap * (rows - 1)) / rows;
        int k = 0;
        for (int p = 0; p < session_game().num_players(); p++) {
            if (session_game().same_team(p, t.player)) continue;
            const Player &o = session_game().player(p);
            lv_obj_t *f = theme::button(box, nullptr, bw2, bh2, pop_from_cb, (void *)(uintptr_t)p);
            theme::fill(f, theme::player(o.color));
            lv_obj_set_style_pad_all(f, 0, 0);
            lv_obj_set_pos(f, 3 + k % cols * (bw2 + gap), 29 + k / cols * (bh2 + gap));
            const lv_color_t ink = theme::outline() ? theme::text() : lv_color_white();
            const bool two = bh2 >= 44;
            char nm[NAME_LEN + 1];
            snprintf(nm, sizeof(nm), "%s", o.name);
            int num = 0;
            if (bw2 < (two ? 62 : 100) && sscanf(o.name, "Player %d", &num) == 1) snprintf(nm, sizeof(nm), "P%d", num);
            lv_obj_t *l = theme::label(f, nm, &lv_font_montserrat_12, ink);
            lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
            lv_obj_set_size(l, two ? bw2 - 6 : bw2 / 2 - 3, 15);
            lv_obj_set_style_text_align(l, two ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
            lv_obj_align(l, two ? LV_ALIGN_TOP_MID : LV_ALIGN_LEFT_MID, two ? 0 : 5, two ? 5 : 0);
            l = theme::label(f, "", two && bh2 >= 54 ? &lv_font_montserrat_24 : two ? &lv_font_montserrat_20 : &lv_font_montserrat_16, ink);
            lv_label_set_text_fmt(l, "%d", session_game().player(t.player).cmd_dmg[p]);
            lv_obj_align(l, two ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_RIGHT_MID, two ? 0 : -5, two ? -4 : 0);
            k++;
        }
        ui_rot_dirty(t.box);
        return;
    }
    for (int k = 0; k < 2; k++) {
        lv_obj_t *b2 = theme::button(box, k ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS, bt, bh, nullptr, nullptr);
        lv_obj_set_style_bg_color(b2, lv_color_hex(0x39414F), 0);
        lv_obj_set_style_text_color(b2, lv_color_white(), 0);
        lv_obj_align(b2, k ? LV_ALIGN_BOTTOM_RIGHT : LV_ALIGN_BOTTOM_LEFT, k ? -3 : 3, -3);
        lv_obj_add_event_cb(b2, pop_cb, LV_EVENT_ALL, (void *)(uintptr_t)k);
    }
    const int mid = iw - 2 * bt - 6;
    lv_obj_t *m = lv_obj_create(box);
    theme::plain(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(m, mid, bh);
    lv_obj_align(m, LV_ALIGN_BOTTOM_MID, 0, -3);
    s_pop_num = theme::label(m, "", theme::num_font(24), lv_color_white());
    pop_number(badge_value(t.player, b));
    lv_obj_center(s_pop_num);
    ui_rot_dirty(t.box);
}

static void pop_refresh(const Tile &t)
{
    if (s_pop && s_pop_num && s_pop_tile == &t - s_tiles) pop_number(badge_value(t.player, s_pop_badge));
}

static void start_undo_timer()
{
    s_undo_len = (uint32_t)undo_secs(session_settings()) * 1000;
    s_undo_until = lv_tick_get() + s_undo_len;
}

void ui_undo_show() { start_undo_timer(); refresh_undo(); }

static void undo_cb(lv_event_t *)
{
    if (session_undo()) {
        start_undo_timer();   // stay up for more undos
        ui_sound_down();
        ui_refresh_all();
    }
}

static void menu_cb(lv_event_t *)
{
    if (ui_quick_is_open()) return;      // the end of a hold, not a tap
    ui_sound_click();
    ui_menu_open();
}

lv_point_t ui_game_point(lv_point_t p)
{
    if (!s_base) return p;
    return solo_rot() == 90 ? lv_point_t{p.y, (lv_coord_t)(SCR_W - 1 - p.x)} : lv_point_t{(lv_coord_t)(SCR_H - 1 - p.y), p.x};
}

static lv_obj_t *round_btn(lv_obj_t *scr, lv_point_t at, int d, const char *icon, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_btn_create(scr);
    theme::no_press_anim(b);
    lv_obj_set_size(b, d, d);
    lv_obj_set_pos(b, at.x - d / 2, at.y - d / 2);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, theme::surface(), 0);
    lv_obj_set_style_bg_color(b, theme::accent(), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(b, theme::bg(), 0);
    lv_obj_set_style_border_width(b, 3, 0);
    theme::trim(b, 0, 3);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *l = theme::label(b, icon, &font_icons_16, theme::text());
    lv_obj_center(l);
    return b;
}

// Center buttons follow the theme (user): outline themes get a dark (or white)
// fill with a thick colored ring and icon, the rest a themed fill.
static void style_round(lv_obj_t *b, lv_color_t c, lv_color_t icon)
{
    lv_obj_t *l = lv_obj_get_child(b, 0);
    if (theme::outline()) {
        lv_obj_set_style_bg_color(b, theme::bg(), 0);
        lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_NONE, 0);
        lv_obj_set_style_border_color(b, c, 0);
        lv_obj_set_style_border_width(b, theme::OUTLINE_W, 0);
        lv_obj_set_style_bg_color(b, lv_color_mix(c, theme::bg(), 90), LV_STATE_PRESSED);
        lv_obj_set_style_text_color(l, c, 0);
    } else {
        theme::paint(b, c);
        lv_obj_set_style_bg_color(b, lv_color_mix(lv_color_white(), c, 70), LV_STATE_PRESSED);
        lv_obj_set_style_text_color(l, icon, 0);
    }
}

// Menu sits where tiles meet (seats.h); undo pops up beside it for a few seconds after a
// change, along the gap between tiles (below or above it when that gap is upright;
// left of it in the bar, where pass turn is on the right).
static void center_points(lv_point_t menu, lv_point_t *undo)
{
    const int n = shown_count();
    const bool bar = n <= 1 || (table_bar() && !bar_under() && !bar_spot());
    const int side = bar ? 0 : bar_spot() ? -1 : seats::undo_side(n, seating(n));
    // The plane button is opposite undo. With a wide tile there (its life total
    // is in the way), it is on undo's side and undo pops up behind it.
    const int far = (MENU_DH + UNDO_RING) / 2 + 3, near = ((side ? MENU_DH : MENU_D) + PLANE_D) / 2 - 1;
    const bool stack = plane_on() && side < 0;
    s_plane_at = stack ? lv_point_t{menu.x, (lv_coord_t)(menu.y - near)}
               : side ? lv_point_t{menu.x, (lv_coord_t)(menu.y - side * near)}
                      : lv_point_t{(lv_coord_t)(menu.x + (bar ? 1 : -1) * near), menu.y};
    *undo = side ? lv_point_t{menu.x, (lv_coord_t)(menu.y + side * (far + (stack ? PLANE_D - 2 : 0)))}
                      : lv_point_t{(lv_coord_t)(menu.x + (bar ? -1 : 1) * ((MENU_D + UNDO_RING) / 2 + 3)), menu.y};
    s_avoid[0] = {(lv_coord_t)(menu.x - MENU_D / 2), (lv_coord_t)(menu.y - MENU_DH / 2),
                  (lv_coord_t)(menu.x + MENU_D / 2), (lv_coord_t)(menu.y + MENU_DH / 2)};
    s_avoid[1] = {(lv_coord_t)(undo->x - UNDO_RING / 2), (lv_coord_t)(undo->y - UNDO_RING / 2),
                  (lv_coord_t)(undo->x + UNDO_RING / 2), (lv_coord_t)(undo->y + UNDO_RING / 2)};
    if (plane_on()) s_avoid[2] = {(lv_coord_t)(s_plane_at.x - PLANE_D / 2), (lv_coord_t)(s_plane_at.y - PLANE_D / 2),
                               (lv_coord_t)(s_plane_at.x + PLANE_D / 2), (lv_coord_t)(s_plane_at.y + PLANE_D / 2)};
    else s_avoid[2] = {-100, -100, -100, -100};
}

// A round button's icon the right way up, or upside down for the player at the top.
// The font has no turned icons, so that one is a picture made from the icon's pixels.
static void turn_undo_icon(bool down)
{
    static uint8_t px[24 * 24];
    static lv_img_dsc_t img;
    lv_obj_t *b = lv_obj_get_child(s_undo_btn, 1), *l = lv_obj_get_child(b, 0), *im = lv_obj_get_child(b, 1);
    if (!im) {
        if (!down) return;
        const lv_font_t *f = lv_obj_get_style_text_font(l, 0);
        lv_font_glyph_dsc_t g;
        const uint32_t ch = _lv_txt_encoded_next(ICON_UNDO, nullptr);
        if (!lv_font_get_glyph_dsc(f, &g, ch, 0) || g.box_w * g.box_h > (int)sizeof(px)) return;
        const uint8_t *map = lv_font_get_glyph_bitmap(f, ch);
        const int n = g.box_w * g.box_h, max = (1 << g.bpp) - 1;
        if (!map) return;
        for (int i = 0; i < n; i++) {        // last pixel first
            const int at = i * g.bpp;
            px[n - 1 - i] = (uint8_t)(((map[at / 8] >> (8 - g.bpp - at % 8)) & max) * 255 / max);
        }
        img.header.cf = LV_IMG_CF_ALPHA_8BIT;
        img.header.w = g.box_w;
        img.header.h = g.box_h;
        img.data_size = n;
        img.data = px;
        im = lv_img_create(b);
        lv_img_set_src(im, &img);
        lv_obj_set_style_img_recolor(im, lv_obj_get_style_text_color(l, 0), 0);
        lv_obj_set_style_img_recolor_opa(im, LV_OPA_COVER, 0);
        lv_obj_center(im);
    }
    if (down) { lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(im, LV_OBJ_FLAG_HIDDEN); }
    else      { lv_obj_clear_flag(l, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(im, LV_OBJ_FLAG_HIDDEN); }
}

// The text in the bar between the tiles faces the player whose turn it is: upside down
// for those above it, also when they sit at the side (user). With four players and
// in an empty spot it is upside down on every turn (user), unless all sit on the same side. On a linked board
// that doesn't show them, it faces the first one here that the turn will come to.
static bool turn_bar(bool built)
{
    if (!s_bar || !s_undo_btn) return false;
    const Game &g = session_game();
    const int n = g.num_players(), tp = g.turn_player();
    int rot = tp < 0 ? 0 : s_bar_rot;        // not started: the bar is empty
    for (int k = 0; tp >= 0 && k < n; k++) {
        const int p = (tp + k) % n;
        if (k && g.is_out(p)) continue;
        int i = 0;
        while (i < s_tile_count && !g.same_team(s_tiles[i].player, p)) i++;
        if (i < s_tile_count) {
            const Slot &s = s_tiles[i].slot;
            rot = s.rot && s.y + s.h <= s_bar_area.y1 ? 180 : 0;
            break;
        }
    }
    if (tp >= 0 && (bar_under() || bar_spot())) {
        rot = 0;
        for (int i = 0; i < s_tile_count; i++) if (s_tiles[i].rot) rot = 180;
    }
    if (rot == s_bar_rot && !built) return false;
    s_bar_rot = rot;
    const bool down = rot == 180;
    ui_rot_turn(s_bar, rot);
    if (!bar_under() && !bar_spot()) turn_undo_icon(down);
    return true;
}

LV_FONT_DECLARE(font_planar_26);
static void plane_cb(lv_event_t *) { ui_sound_click(); ui_planes_open(); }

// The bounty's reward level on its button.
static lv_obj_t *s_level;
static void refresh_level()
{
    if (!s_level) return;
    const State &st = session_game().state();
    if (st.bounty != BOUNTY_OFFERED) { lv_obj_add_flag(s_level, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_clear_flag(s_level, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text_fmt(lv_obj_get_child(s_level, 0), "%d", st.bounty_level);
    ui_rot_dirty(s_level);
}

static void build_center(lv_obj_t *scr, lv_point_t menu, lv_point_t undo)
{
    s_level = nullptr;
    ui_net_build(scr, menu);
    // Undo: an orange button inside a ring that empties as time runs out.
    const int RING = UNDO_RING;
    s_undo_btn = lv_obj_create(scr);
    theme::plain(s_undo_btn);
    lv_obj_set_size(s_undo_btn, RING, RING);
    lv_obj_set_pos(s_undo_btn, undo.x - RING / 2, undo.y - RING / 2);
    lv_obj_set_style_radius(s_undo_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_undo_btn, theme::bg(), 0);
    lv_obj_set_style_bg_opa(s_undo_btn, LV_OPA_COVER, 0);
    s_undo_ring = lv_arc_create(s_undo_btn);
    lv_obj_set_size(s_undo_ring, RING - 2, RING - 2);
    lv_obj_center(s_undo_ring);
    lv_obj_remove_style(s_undo_ring, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(s_undo_ring, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_bg_angles(s_undo_ring, 0, 360);
    lv_arc_set_rotation(s_undo_ring, 270);              // starts at 12 o'clock
    lv_arc_set_range(s_undo_ring, 0, 1000);
    lv_obj_set_style_arc_width(s_undo_ring, 4, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_undo_ring, 4, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_undo_ring, theme::surface_hi(), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_undo_ring, lv_color_hex(0xF0A030), LV_PART_INDICATOR);
    lv_obj_set_style_pad_all(s_undo_ring, 0, 0);
    lv_obj_t *b = round_btn(s_undo_btn, {(lv_coord_t)(RING / 2), (lv_coord_t)(RING / 2)}, UNDO_D - 6, ICON_UNDO, undo_cb);
    lv_obj_set_style_border_width(b, 0, 0);
    theme::trim(b);
    // orange stands out while it is up; brighter as a ring on dark outline themes
    // (Gradient: pink into orange, so the hue shift stays warm)
    style_round(b, lv_color_hex(theme::light() ? 0xD9730D : theme::outline() ? 0xF0A030
                                : theme::current() == theme::THEME_GRADIENT || theme::current() == theme::THEME_STAINED ? 0xF0457A : 0xC77A1A), lv_color_white());
    lv_obj_add_flag(s_undo_btn, LV_OBJ_FLAG_HIDDEN);
    if (plane_on()) {
        lv_obj_t *pb = round_btn(scr, s_plane_at, PLANE_D, "1", plane_cb);
        lv_obj_set_style_text_font(lv_obj_get_child(pb, 0), session_game().archenemy() ? &font_scheme_28 : session_game().planechase() ? &font_planar_26 : &font_bounty_28, 0);
        style_round(pb, theme::gold_trim() ? theme::surface_hi() : theme::mono() ? theme::bg() : theme::current() == theme::THEME_MODERN ? theme::accent() : theme::surface_hi(),
                    theme::gold_trim() ? theme::accent() : theme::mono() || theme::current() != theme::THEME_MODERN ? menu_color() : lv_color_white());
        if (theme::outline()) lv_obj_set_style_border_color(pb, menu_color(), 0), lv_obj_set_style_text_color(lv_obj_get_child(pb, 0), menu_color(), 0);
        if (session_game().bounty_on()) {
            s_level = lv_obj_create(scr);
            theme::plain(s_level);
            lv_obj_clear_flag(s_level, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_size(s_level, 20, 20);
            lv_obj_set_pos(s_level, s_plane_at.x + 7, s_plane_at.y - 23);
            lv_obj_set_style_radius(s_level, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(s_level, lv_color_white(), 0);
            lv_obj_set_style_bg_opa(s_level, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(s_level, 2, 0);
            lv_obj_set_style_border_color(s_level, lv_color_black(), 0);
            lv_obj_center(theme::label(s_level, "", &lv_font_montserrat_12, lv_color_black()));
        }
    }
    // Menu: the D20 from the logo with the menu lines on it, in the theme's dice colors.
    lv_obj_t *mb = lv_btn_create(scr);
    lv_obj_remove_style_all(mb);
    lv_obj_set_size(mb, MENU_D, MENU_DH);
    lv_obj_set_pos(mb, menu.x - MENU_D / 2, menu.y - MENU_DH / 2);
    lv_obj_set_style_bg_img_src(mb, ui_menu_die(), 0);
    lv_obj_set_style_bg_img_recolor(mb, lv_color_white(), LV_STATE_PRESSED);
    lv_obj_set_style_bg_img_recolor_opa(mb, 70, LV_STATE_PRESSED);
    lv_obj_add_event_cb(mb, menu_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(mb, [](lv_event_t *) { ui_sound_click(); ui_quick_open(); }, LV_EVENT_LONG_PRESSED, nullptr);
    s_menu_btn = mb;
}

// ---------------------------------------------------------------- refresh

// Horizontal: another badge size, which moves the digits too. Undo stays up.
static void resize_badges()
{
    static bool waiting;
    if (waiting) return;
    waiting = true;
    lv_async_call([](void *) {
        waiting = false;
        if (!s_base || !s_tile_count || s_tiles[0].big == wide_big(s_tiles[0].player)) return;
        const uint32_t until = s_undo_until;
        const bool pop = s_pop;            // the counter being changed stays open too
        const int badge = s_pop_badge, from = s_pop_from;
        ui_rebuild();
        if (pop) pop_open(0, badge, from);
        s_undo_until = until;
        refresh_undo();
    }, nullptr);
}

// Kingdoms: a role everyone knows stands in for a name nobody has changed. On tiles
// only with public roles, in a secret game those have the name and the symbol.
static bool role_name(int player, bool tile)
{
    int num;
    return (tile ? session_game().state().kingdom == KINGDOM_PUBLIC : session_game().role_known(player)) && sscanf(session_game().player(player).name, "Player %d", &num) == 1;
}
static int sym_w() { return session_game().kingdom() ? 17 : 15; }   // room for the symbol before a name

static void refresh_tile(Tile &t)
{
    const Game &g = session_game();
    const Player &p = g.player(t.player);
    bool out = shows_out(t.player);

    const AwayLook &aw = s_away[t.player];
    if (t.shown_out != (int)out || t.shown_gray != aw.gray) {
        t.shown_out = out;
        t.shown_gray = aw.gray;
        const lv_color_t col = away_mix(t.player, theme::player(p.color)), dark = away_mix(t.player, theme::player_dark(p.color), 0x35383C);
        lv_obj_set_style_opa(t.status, away_opa(t.player), 0);
        lv_obj_set_style_opa(t.minus, away_opa(t.player), 0);
        lv_obj_set_style_opa(t.plus, away_opa(t.player), 0);
        // Outline look: a very dark tint of the player color (black when out)
        lv_obj_set_style_bg_color(t.box, theme::mono() ? (theme::light() ? lv_color_hex(out ? 0xDFDFDF : 0xFFFFFF) : lv_color_black())   // pure white / black (user)
                                       : theme::outline() ? (out ? lv_color_black() : theme::dark_tint(col))
                                       : out ? dark : col, 0);
        if (!theme::outline()) theme::paint(t.box, out ? dark : col);
        t.shown_frame = -1;   // outline look: frame color follows out/in
        lv_obj_set_style_text_color(t.life, away_mix(t.player, out ? theme::bad() : theme::outline() ? theme::num_color(theme::player(p.color)) : theme::text(), 0xA6A8AC), 0);
    }
    // 7-8 players: tiles are small, so default names shorten to "P 3"
    char nm[NAME_LEN + 1];
    int num = 0;
    if (shown_count() >= 7 && sscanf(p.name, "Player %d", &num) == 1 && num > 0) snprintf(nm, sizeof(nm), "P %d", num);
    else snprintf(nm, sizeof(nm), "%s", p.name);
    if (g.kingdom()) {
        t.sym = g.role_known(t.player);
        if (t.sym) lv_label_set_text(t.arch, ui_role_icon(g.role(t.player)));
        if (t.sym) lv_obj_clear_flag(t.arch, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(t.arch, LV_OBJ_FLAG_HIDDEN);
        if (role_name(t.player, true)) snprintf(nm, sizeof(nm), "%s", ROLE_CARDS[(int)g.role(t.player)].name);
    }
    const bool away = aw.text != LinkAway::No;
    if (away) snprintf(nm, sizeof(nm), "%s", away_text(aw.text, true));      // the long one below, if it fits
    const bool plate = theme::mono() && g.pairs();      // the plate has the team's color
    lv_obj_set_style_text_color(t.name, away && !plate ? away_color(aw.text) : t.name_color, 0);
    lv_obj_set_style_text_opa(t.name, aw.fading ? aw.name_opa : LV_OPA_COVER, 0);
    if (strcmp(lv_label_get_text(t.name), nm)) lv_label_set_text(t.name, nm);
    // Tapping - or + on a player who is out shows the life total until the taps settle.
    if (!out) t.peek = false;
    else if (p.life != t.shown_life && !lv_obj_has_flag(t.out, LV_OBJ_FLAG_HIDDEN)) { t.peek = true; t.delta_sum = 0; }
    const bool bones = out && !t.peek;
    if (bones) { lv_obj_clear_flag(t.out, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(t.life, LV_OBJ_FLAG_HIDDEN); }
    else       { lv_obj_add_flag(t.out, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(t.life, LV_OBJ_FLAG_HIDDEN); }
    if (out) lv_obj_add_flag(t.status, LV_OBJ_FLAG_HIDDEN);   // counters come back with the player
    else     lv_obj_clear_flag(t.status, LV_OBJ_FLAG_HIDDEN);
    bool crown = g.monarch() == t.player, has_init = g.initiative() == t.player;
    const DungeonRoom *dr = dungeon_room(p.dungeon);
    bool init = has_init || dr;
    if (crown) lv_obj_clear_flag(t.crown, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(t.crown, LV_OBJ_FLAG_HIDDEN);
    if (init) {
        lv_obj_t *on = has_init ? t.init_gate : t.init_icon, *off = has_init ? t.init_icon : t.init_gate;
        lv_obj_clear_flag(on, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(off, LV_OBJ_FLAG_HIDDEN);
        if (dr) { lv_label_set_text_fmt(t.init_lvl, "%d", dr->level + 1); lv_obj_clear_flag(t.init_lvl, LV_OBJ_FLAG_HIDDEN); }
        else lv_obj_add_flag(t.init_lvl, LV_OBJ_FLAG_HIDDEN);
        // The initiative icon is bigger than the map, but the button keeps the
        // size it has around a 16 px icon with 5 px on both sides.
        int w = LV_SIZE_CONTENT;
        if (has_init) {
            lv_point_t sz = {0, 0};
            const lv_font_t *f = t.head_h >= 32 ? (dr ? &font_counters_18 : &font_counters_20)   // room for the level
                                                : (dr ? &font_counters_16 : &font_counters_17);
            lv_obj_set_style_text_font(t.init_gate, f, 0);
            lv_obj_set_style_text_font(lv_obj_get_child(t.init_gate, 0), f, 0);
            if (dr) lv_txt_get_size(&sz, lv_label_get_text(t.init_lvl), lv_obj_get_style_text_font(t.init_lvl, 0), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            w = LV_MAX(t.head_h, 5 + 16 + (dr ? 3 + sz.x : 0) + 5);
        }
        lv_obj_set_width(t.init, w);
        lv_obj_set_style_pad_hor(t.init, has_init ? 0 : 5, 0);
        lv_obj_set_style_pad_column(t.init, has_init ? 1 : 3, 0);
        lv_obj_clear_flag(t.init, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(t.init, LV_OBJ_FLAG_HIDDEN);
    }
    // Turn tracker: the active player's tile gets a frame and the end-turn
    // button; before the first turn every tile shows a start button.
    const int tp = turns_on() ? g.turn_player() : -1;
    const bool active = tp >= 0 && g.has_turn(t.player);
    const bool bar2 = table_bar();       // the bar has the turn tracker, tiles only the start buttons
    const bool turn_btn = turns_on() && (bar2 ? (t.bar ? tp >= 0 : tp < 0) : tp < 0 || active || t.bar);
    if (t.start) {
        if (turns_on() && tp < 0) lv_obj_clear_flag(t.start, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(t.start, LV_OBJ_FLAG_HIDDEN);
    }
    if (active != t.active || t.shown_frame < 0) {
        t.active = active;
        t.shown_frame = 1;
        // Active turn: white frame. Otherwise the theme's tile frame, if any.
        lv_obj_set_style_border_color(t.box, active ? theme::active_frame() : away_mix(t.player, out && theme::outline() ? theme::player_dark(p.color) : theme::tile_frame(p.color), 0x6E7378), 0);
        lv_obj_set_style_border_width(t.box, active ? 4 : theme::tile_frame_width(), 0);
    }
    // the active frame (border) takes room on both sides of the line
    const int cw = t.cw - 2 * lv_obj_get_style_border_width(t.box, 0);
    int info_w = 0;   // the turn and time box in the name plate line
    if (t.info && !(turn_btn && tp >= 0)) lv_obj_add_flag(t.info, LV_OBJ_FLAG_HIDDEN);
    if (turn_btn) {
        lv_label_set_text(t.turn_icon, tp >= 0 ? ICON_NEXT : ICON_PLAY);
        lv_obj_set_style_text_opa(t.turn_icon, tp >= 0 ? LV_OPA_COVER : LV_OPA_60, 0);
        if (tp >= 0) {
            t.turn_short = false;
            set_turn_label(t);
            if (in_bar(t)) {
                lv_obj_clear_flag(t.turn_lbl, LV_OBJ_FLAG_HIDDEN);
            } else {
                // Box, pass button and name plate in one line. On the narrow tiles from
                // 6 players on (or when that line has no room) the pass button goes on
                // top of the box. "T2" when "Turn 2" squeezes the name.
                lv_obj_clear_flag(t.info, LV_OBJ_FLAG_HIDDEN);
                t.stacked = g.num_players() >= 6 && cw <= 200;
                lv_obj_set_width(t.turn, LV_SIZE_CONTENT);
                lv_obj_update_layout(t.turn);
                const int pass_w = lv_obj_get_width(t.turn);
                const int line = cw - 12 - LINE_GAP - (init ? 40 : 0) - (crown ? 22 : 0);
                for (int i = 0; i < 2; i++) {
                    t.turn_short = i;
                    set_turn_label(t);
                    lv_obj_set_width(t.info, LV_SIZE_CONTENT);
                    lv_obj_update_layout(t.info);
                    info_w = lv_obj_get_width(t.info);
                    lv_point_t nsz;   // (the name may get smaller)
                    lv_txt_get_size(&nsz, lv_label_get_text(t.name), t.head_h > 26 && !i ? &lv_font_montserrat_18 : &lv_font_montserrat_14, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
                    const int left = line - LV_MIN(nsz.x + 10, 100);
                    if (info_w + (t.stacked ? 0 : LINE_GAP + pass_w) <= left) break;
                    if (i) t.stacked = true;
                }
                if (t.stacked) info_w = LV_MAX(info_w, pass_w);
                lv_obj_set_width(t.info, info_w);
            }
        } else {
            lv_obj_add_flag(t.turn_lbl, LV_OBJ_FLAG_HIDDEN);
            if (t.info) lv_obj_set_width(t.turn, LV_SIZE_CONTENT);
        }
        lv_obj_clear_flag(t.turn, LV_OBJ_FLAG_HIDDEN);
        if (t.pass) {   // before the first turn there is no round to show yet
            lv_obj_clear_flag(t.pass, LV_OBJ_FLAG_HIDDEN);
            if (tp < 0) { lv_obj_add_flag(t.turn, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(t.clock, LV_OBJ_FLAG_HIDDEN); }
            const bool can_tap = tp < 0 || turn_here();   // someone else's turn: gray and dead
            lv_obj_set_style_opa(t.pass, can_tap ? LV_OPA_COVER : LV_OPA_60, 0);
            if (tp >= 0 && can_tap) lv_obj_add_state(t.pass, LV_STATE_CHECKED);
            else lv_obj_clear_state(t.pass, LV_STATE_CHECKED);
            const lv_font_t *f = can_tap && bar_spot() ? &lv_font_montserrat_18 : can_tap ? &lv_font_montserrat_16 : plane_on() && !bar_under() && !bar_spot() ? &lv_font_montserrat_12 : &lv_font_montserrat_14;
            lv_obj_set_style_text_font(t.pass_lbl, f, 0);
            if (can_tap) {
                lv_label_set_text(t.pass_lbl, "Pass turn");
                lv_obj_set_size(t.pass_lbl, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
                if (plane_on() && tp >= 0 && !bar_under() && !bar_spot()) lv_obj_add_flag(t.turn_icon, LV_OBJ_FLAG_HIDDEN);   // no room beside the plane button
                else lv_obj_clear_flag(t.turn_icon, LV_OBJ_FLAG_HIDDEN);
            } else {   // two lines; a long name ends in dots
                lv_label_set_text_fmt(t.pass_lbl, "Waiting for\n%s", ui_side_name(tp));
                lv_obj_set_size(t.pass_lbl, LV_PCT(100), 2 * lv_font_get_line_height(f) + lv_obj_get_style_text_line_space(t.pass_lbl, 0));
                lv_obj_add_flag(t.turn_icon, LV_OBJ_FLAG_HIDDEN);
            }
            if (tp < 0) lv_obj_add_flag(t.pass_lbl, LV_OBJ_FLAG_HIDDEN);   // just the play icon
            else lv_obj_clear_flag(t.pass_lbl, LV_OBJ_FLAG_HIDDEN);
            if (can_tap) lv_obj_add_flag(t.pass, LV_OBJ_FLAG_CLICKABLE);
            else lv_obj_clear_flag(t.pass, LV_OBJ_FLAG_CLICKABLE);
        }
    } else {
        lv_obj_add_flag(t.turn, LV_OBJ_FLAG_HIDDEN);
        if (t.pass) { lv_obj_add_flag(t.pass, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(t.clock, LV_OBJ_FLAG_HIDDEN); }
    }

    int pad = lv_obj_get_style_pad_column(t.head, 0);
    // Button placement: beside the plate when there is room, above the
    // arrows when the view has player-switch arrows, else the plate shrinks.
    int head_w = t.head_w;
    int side = (cw - t.head_w) / 2;
    int rw = 0, lw = 0;   // room the buttons need beside the plate
    if (init) { lv_obj_update_layout(t.init); rw = lv_obj_get_width(t.init); }
    if (turn_btn) { lv_obj_update_layout(t.turn); lw = lv_obj_get_width(t.turn); if (t.info && tp >= 0) lw = t.stacked ? info_w : info_w + LINE_GAP + lw; }
    // Upright tiles: the plane button can cover an end of the bottom line. Then the line is shorter there.
    int in_l = 0, in_r = 0;
    if (plane_on() && !t.slot.rot && !t.slot.switcher && !in_bar(t)) {
        const lv_area_t &a = s_avoid[2];
        const int bx = t.slot.x + GAP, by = t.slot.y + t.slot.h - GAP, bw = t.slot.w - 2 * GAP;
        if (a.y2 > by - 2 - t.head_h && a.y1 < by) {
            if (a.x1 <= bx && a.x2 > bx) in_l = a.x2 - bx - 2;
            if (a.x1 < bx + bw && a.x2 >= bx + bw) in_r = bx + bw - a.x1 - 2;
        }
    }
    if (in_bar(t)) {   // the turn tracker is in the bar; undo pops up between it and the menu
        head_w = t.head_w - (t.slot.switcher ? t.cw - cw : 0);
        lv_obj_align(t.head, LV_ALIGN_BOTTOM_MID, 0, -2);
        if (init) {
            if (t.slot.switcher) lv_obj_align(t.init, LV_ALIGN_BOTTOM_RIGHT, -4, -2 - t.head_h - LINE_GAP);
            else lv_obj_align(t.init, LV_ALIGN_BOTTOM_RIGHT, -LV_MAX(4, (side - rw) / 2), -2);
        }
        const int cy = s_bar_y - BAR_BTN_H / 2;
        if (turn_btn && !bar_spot()) {
            // here, because the timer can be switched on and off during a game
            if (plane_on() && !bar_under()) lv_obj_set_style_pad_hor(t.pass, 2, 0);
            lv_obj_set_width(t.pass, !bar_under() ? bar_pass_w() : timer_on() ? BAR_HALF_W : SCR_W - 2 * BAR_EDGE - BAR_TURN_W - 4);   // four, no timer: all the room that is left (user)
            bar_left(t.turn, !timer_on() || bar_under() ? -BAR_BTN_H / 2 : s_bar_rot ? 2 : -25);
            if (!timer_on()) lv_obj_set_height(t.turn, BAR_BTN_H);
            lv_obj_align(t.pass, s_bar_rot ? LV_ALIGN_TOP_LEFT : LV_ALIGN_TOP_RIGHT, s_bar_rot ? BAR_EDGE : -BAR_EDGE, cy);
        }
    } else if (t.slot.switcher) {
        head_w = t.head_w - (t.cw - cw);
        lv_obj_align(t.head, LV_ALIGN_BOTTOM_MID, 0, -2);
        if (init) lv_obj_align(t.init, LV_ALIGN_BOTTOM_RIGHT, -4, -2 - t.head_h - LINE_GAP);
        if (turn_btn) lv_obj_align(t.turn, LV_ALIGN_BOTTOM_LEFT, 4, -2 - t.head_h - LINE_GAP);
    } else if (!in_l && !in_r && side >= LV_MAX(rw, lw) + 2 * LINE_GAP) {   // centered in the space beside the plate
        lv_obj_align(t.head, LV_ALIGN_BOTTOM_MID, 0, -2);
        if (init) lv_obj_align(t.init, LV_ALIGN_BOTTOM_RIGHT, -(side - rw) / 2, -2);
        if (turn_btn) lv_obj_align(t.turn, LV_ALIGN_BOTTOM_LEFT, (side - lw) / 2, -2);
    } else {
        int left = in_l + (turn_btn ? lw + LINE_GAP : 0), right = in_r + (init ? rw + LINE_GAP : 0);
        // both buttons and too little plate left: the dungeon button goes up a row
        lv_point_t nsz;
        lv_txt_get_size(&nsz, lv_label_get_text(t.name), lv_obj_get_style_text_font(t.name, 0), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        int min_plate = LV_MIN(nsz.x + 14, 50) + (crown ? 16 + pad : 0) + (t.sym ? sym_w() + pad : 0);
        bool init_up = init && turn_btn && cw - 12 - left - right < min_plate;
        if (init_up) right = in_r;
        head_w = LV_MIN(t.head_w, cw - 12 - left - right);
        int x = 6 + left + (cw - 12 - left - right - head_w) / 2;
        lv_obj_align(t.head, LV_ALIGN_BOTTOM_LEFT, x, -2);
        // the button in the middle of the space between the plate and the edge
        const int edge = in_r + (init_up || turn_btn ? 6 : LV_MAX(6, (cw - in_r - x - head_w - rw) / 2));
        if (init) lv_obj_align(t.init, LV_ALIGN_BOTTOM_RIGHT, -edge, init_up ? -2 - t.head_h - LINE_GAP : -2);
        if (turn_btn) lv_obj_align(t.turn, LV_ALIGN_BOTTOM_LEFT, 6 + in_l, -2);
    }
    if (t.info && turn_btn && tp >= 0) {
        const int x = lv_obj_get_style_x(t.turn, 0);
        lv_obj_align(t.info, LV_ALIGN_BOTTOM_LEFT, x, -2);
        if (t.stacked) lv_obj_align(t.turn, LV_ALIGN_BOTTOM_LEFT, x, -2 - lv_obj_get_style_height(t.info, 0) - LINE_GAP);
        else lv_obj_align(t.turn, LV_ALIGN_BOTTOM_LEFT, x + info_w + LINE_GAP, -2);
    }
    // The - and + signs stay clear of buttons and boxes under them.
    int up = 0;
    if (t.info && turn_btn && tp >= 0) {
        lv_obj_update_layout(t.box);
        const int cy = (t.minus->coords.y1 + t.minus->coords.y2) / 2 + t.signs_up;
        up = LV_MAX(0, cy + 5 - (t.stacked ? t.turn : t.info)->coords.y1);
        if (init && t.init->coords.y2 < t.head->coords.y1) up = LV_MAX(up, cy + 10 - t.init->coords.y1);
    }
    if (plane_on() && !t.slot.rot && !in_bar(t)) {   // and of the plane button
        lv_obj_update_layout(t.box);
        lv_obj_t *const signs[2] = {t.minus, t.plus};
        for (lv_obj_t *o : signs) {
            lv_area_t a = o->coords, tmp;
            a.y1 += t.signs_up - up; a.y2 += t.signs_up - up;
            const int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
            a = {(lv_coord_t)(cx - 8), (lv_coord_t)(cy - 8), (lv_coord_t)(cx + 8), (lv_coord_t)(cy + 8)};
            if (_lv_area_intersect(&tmp, &a, &s_avoid[2])) up += a.y2 - s_avoid[2].y1 + 2;
        }
    }
    if (focus() && !s_base) {   // a second row of badges pushes the life total and the signs down
        const int down = badge_count(t.player) > 6 ? t.life_down : 0;
        lv_obj_align(t.life, LV_ALIGN_CENTER, 0, t.life_y + down);
        up = -down;
    }
    if (up != t.signs_up) {
        t.signs_up = up;
        lv_obj_set_y(t.minus, -up);
        lv_obj_set_y(t.plus, -up);
    }
    if (t.top) { to_top(t, t.head); if (init) to_top(t, t.init); }
    lv_obj_set_width(t.head, head_w);
    // The name stays in the middle of the plate if it is clear of the dots there.
    int name_w = head_w - 8 - 2 * lv_obj_get_style_border_width(t.head, 0) - (crown ? 16 + pad : 0) - (t.sym ? sym_w() + pad : 0);
    if (t.won[0]) {
        lv_point_t nsz;
        lv_txt_get_size(&nsz, lv_label_get_text(t.name), t.head_h > 26 ? &lv_font_montserrat_18 : &lv_font_montserrat_14, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const bool mid = nsz.x <= name_w + 8 - 2 * WON_W;
        lv_obj_set_style_pad_right(t.head, mid ? 0 : WON_W, 0);
        if (!mid) name_w -= WON_W;
        won_refresh(t.won, t.player);
    }
    if (t.head_h > 26) {   // a big name that doesn't fit beside the buttons gets smaller
        lv_point_t nsz;
        lv_txt_get_size(&nsz, lv_label_get_text(t.name), &lv_font_montserrat_18, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const bool fits = (head_w >= t.head_w && !t.won[0]) || nsz.x <= name_w;
        const lv_font_t *f = fits ? &lv_font_montserrat_18 : &lv_font_montserrat_14;
        if (lv_obj_get_style_text_font(t.name, 0) != f) lv_obj_set_style_text_font(t.name, f, 0);
    }
    lv_obj_set_style_max_width(t.name, name_w, 0);
    if (away) {
        const lv_font_t *const fonts[2] = {&lv_font_montserrat_18, &lv_font_montserrat_14};
        for (int i = t.head_h > 26 ? 0 : 1; i < 2; i++) {
            lv_point_t nsz;
            lv_txt_get_size(&nsz, away_text(aw.text, false), fonts[i], 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            if (nsz.x > name_w) continue;
            lv_obj_set_style_text_font(t.name, fonts[i], 0);
            lv_label_set_text(t.name, away_text(aw.text, false));
            break;
        }
    }

    if (p.life != t.shown_life || !lv_label_get_text(t.life)[0]) {
        if (lv_label_get_text(t.life)[0]) {      // not the first draw: show the change
            t.delta_sum += p.life - t.shown_life;
            t.delta_t = lv_tick_get();
            if (t.delta_sum && !bones) {
                lv_label_set_text_fmt(t.delta, "%+d", t.delta_sum);
                lv_obj_set_style_text_color(t.delta, t.delta_sum > 0 ? theme::good() : lv_color_hex(0xFFD0D0), 0);
                lv_obj_clear_flag(t.delta, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(t.delta, LV_OBJ_FLAG_HIDDEN);
            }
        }
        t.shown_life = p.life;
        lv_label_set_text_fmt(t.life, "%d", p.life);
    }

    if (bones) lv_obj_add_flag(t.delta, LV_OBJ_FLAG_HIDDEN);

    if (s_base && t.big != wide_big(t.player)) resize_badges();
    refresh_badges(t);
    place_corners(t);
    pop_refresh(t);
    ui_rot_dirty(t.box);
}

// ---------------------------------------------------------------- focus mode: the other players

struct Other { lv_obj_t *box, *name, *life, *out, *won[2]; int8_t player; int16_t w; };
static Other s_others[MAX_PLAYERS];
static int   s_other_count;

static void build_others(lv_obj_t *scr)
{
    s_other_count = 0;
    if (!focus()) return;
    const int n = session_game().num_players(), k = n - 1, me = s_tiles[0].player, W = scr_w();
    for (int i = 0; i < k; i++) {
        Other &o = s_others[s_other_count++];
        o.player = (int8_t)((me + 1 + i) % n);   // seat order, starting left of this board's player
        const int a = W * i / k, b = W * (i + 1) / k, g = k > 5 ? 1 : k > 4 ? 2 : GAP;
        o.box = lv_obj_create(scr);
        theme::plain(o.box);
        lv_obj_clear_flag(o.box, LV_OBJ_FLAG_CLICKABLE);
        o.w = (int16_t)(b - a - 2 * g);
        lv_obj_set_pos(o.box, a + g, GAP);
        lv_obj_set_size(o.box, o.w, focus_h() - GAP - 1);
        lv_obj_set_style_radius(o.box, theme::rad(10), 0);
        lv_obj_set_style_bg_opa(o.box, LV_OPA_COVER, 0);
        o.name = theme::label(o.box, "", o.w > 90 ? &lv_font_montserrat_14 : &lv_font_montserrat_12, theme::text());
        lv_label_set_long_mode(o.name, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_align(o.name, LV_TEXT_ALIGN_CENTER, 0);
        o.life = theme::label(o.box, "", theme::num_font(28), theme::text());
        o.out = theme::label(o.box, ICON_OUT, &font_icons_24, theme::bad());
        won_build(o.box, o.won);
    }
}

// Largest font whose number fits: the theme's, or plain ones where even its smallest is too wide.
static const lv_font_t *others_font(const char *txt, int w, bool plain)
{
    static const int PX[] = {36, 32, 28, 24};
    static const lv_font_t *const PLAIN[] = {&lv_font_montserrat_28, &lv_font_montserrat_24, &lv_font_montserrat_20, &lv_font_montserrat_16};
    for (int i = 0; i < 4; i++) {
        const lv_font_t *f = plain ? PLAIN[i] : theme::num_font(PX[i]);
        lv_point_t sz;
        lv_txt_get_size(&sz, txt, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (sz.x <= w) return f;
    }
    return plain ? PLAIN[3] : nullptr;
}

static void refresh_others()
{
    const Game &g = session_game();
    bool plain = false;      // the same kind of digits in every box
    for (int i = 0; i < s_other_count; i++) {
        char life[8];
        snprintf(life, sizeof(life), "%d", g.player(s_others[i].player).life);
        if (!others_font(life, s_others[i].w - 8, false)) plain = true;
    }
    for (int i = 0; i < s_other_count; i++) {
        Other &o = s_others[i];
        const Player &p = g.player(o.player);
        const bool out = shows_out(o.player), active = turns_on() && g.has_turn(o.player);
        const AwayLook &aw = s_away[o.player];
        const lv_color_t col = away_mix(o.player, out ? theme::player_dark(p.color) : theme::player(p.color));
        if (theme::mono()) lv_obj_set_style_bg_color(o.box, theme::light() ? lv_color_hex(out ? 0xDFDFDF : 0xFFFFFF) : lv_color_black(), 0);
        else if (theme::outline()) lv_obj_set_style_bg_color(o.box, out ? lv_color_black() : theme::dark_tint(col), 0);
        else theme::paint(o.box, col);
        const int bw = active ? (o.w > 55 ? 3 : 2) : LV_MIN(theme::tile_frame_width(), 2);
        lv_obj_set_style_border_color(o.box, active ? theme::active_frame() : away_mix(o.player, out && theme::outline() ? theme::player_dark(p.color) : theme::tile_frame(p.color), 0x6E7378), 0);
        lv_obj_set_style_border_width(o.box, bw, 0);
        const int in = o.w - 2 * bw - 2;
        char nm[NAME_LEN + 1];
        lv_point_t sz;
        snprintf(nm, sizeof(nm), "%s", role_name(o.player, false) ? ROLE_CARDS[(int)g.role(o.player)].name : p.name);
        const char *num = "";      // second line
        if (two_lines()) {
            char *sp = strrchr(nm, ' ');
            if (sp) { *sp = 0; num = p.name + (sp - nm) + 1; }
        }
        for (int len = (int)strlen(nm); len > 1; nm[--len] = 0) {   // a long name loses its end
            lv_txt_get_size(&sz, nm, lv_obj_get_style_text_font(o.name, 0), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            if (sz.x <= o.w - 1) break;
        }
        if (*num) lv_label_set_text_fmt(o.name, "%s\n%s", nm, num);
        else lv_label_set_text(o.name, nm);
        lv_obj_set_width(o.name, o.w);
        if (two_lines()) lv_obj_set_style_text_line_space(o.name, -2, 0);
        char life[8];
        snprintf(life, sizeof(life), "%d", p.life);
        const lv_font_t *f = others_font(life, plain ? in : o.w - 8, plain);
        lv_obj_set_style_text_font(o.life, f, 0);
        lv_obj_set_style_text_color(o.life, away_mix(o.player, theme::outline() ? theme::num_color(theme::player(p.color)) : theme::text(), 0xA6A8AC), 0);
        lv_obj_set_style_text_color(o.name, aw.text == LinkAway::No ? theme::text() : away_color(aw.text), 0);   // no room for words here
        lv_obj_set_style_text_opa(o.name, aw.fading ? aw.name_opa : LV_OPA_COVER, 0);
        lv_label_set_text(o.life, life);
        lv_obj_update_layout(o.box);
        // Names at the same height in every box, the digits in the middle of what is left
        lv_font_glyph_dsc_t zero;
        const int dh = lv_font_get_glyph_dsc(f, &zero, '0', 0) ? (int)zero.box_h : 24;
        const int nh = lv_obj_get_height(o.name), ih = lv_obj_get_height(o.box);
        const int slot = 26, y = (ih - nh - 3 - slot) / 2 - bw;
        lv_obj_align(o.name, LV_ALIGN_TOP_MID, 0, y);
        const int lh = lv_font_get_line_height(f), top = lh - theme::digit_bottom_gap(f) - dh;
        lv_obj_align(o.life, LV_ALIGN_TOP_MID, 0, y + nh + 3 + (slot - dh) / 2 - top);
        lv_obj_align(o.out, LV_ALIGN_TOP_MID, 0, y + nh + 2);
        won_refresh(o.won, o.player);
        if (out) { lv_obj_add_flag(o.life, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(o.out, LV_OBJ_FLAG_HIDDEN); }
        else     { lv_obj_clear_flag(o.life, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(o.out, LV_OBJ_FLAG_HIDDEN); }
        ui_rot_dirty(o.box);
    }
}

static void refresh_undo()
{
    if (!s_undo_btn) return;
    int32_t left = (int32_t)(s_undo_until - lv_tick_get());
    bool show = session_game().can_undo_from(link_origin()) && left > 0;
    if (show == lv_obj_has_flag(s_undo_btn, LV_OBJ_FLAG_HIDDEN)) {
        if (show) lv_obj_clear_flag(s_undo_btn, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_undo_btn, LV_OBJ_FLAG_HIDDEN);
        for (int i = 0; i < s_tile_count; i++)   // the round box may get wider or narrower
            if (s_tiles[i].bar && session_game().turn_player() >= 0) { set_turn_label(s_tiles[i]); ui_rot_dirty(s_bar); }
        ui_rot_dirty(s_strip);
    }
    if (show && s_undo_len) {
        int v = (int)((int64_t)left * 1000 / s_undo_len);
        if (lv_arc_get_value(s_undo_ring) != v) { lv_arc_set_value(s_undo_ring, v); ui_rot_dirty(s_undo_btn); }
    }
}

void ui_refresh_player(int player)   // called after every change
{
    for (int i = 0; i < s_tile_count; i++)
        if (session_game().same_team(s_tiles[i].player, player)) refresh_tile(s_tiles[i]);
    if (turn_bar(false))   // that player is out, or back in
        for (int i = 0; i < s_tile_count; i++) if (s_tiles[i].bar) { refresh_tile(s_tiles[i]); ui_rot_dirty(s_bar); }
    refresh_others();
    start_undo_timer();
    refresh_undo();
    ui_player_panel_refresh();
}

void ui_refresh_all()
{
    turn_bar(false);
    for (int i = 0; i < s_tile_count; i++) refresh_tile(s_tiles[i]);
    if (s_bar) ui_rot_dirty(s_bar);
    ui_rot_dirty(s_strip);
    refresh_others();
    refresh_undo();
    ui_player_panel_refresh();
    refresh_level();
    ui_planes_refresh();
}

// Every 20 ms: starts and runs the fades of players whose board comes or goes.
void ui_away_tick()
{
    static uint32_t last;
    const uint32_t now = lv_tick_get();
    if (now - last < AWAY_FRAME_MS) return;
    last = now;
    uint8_t changed = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        AwayLook &a = s_away[i];
        const LinkAway is = session_status_on(STATUS_GRAY) ? link_away(i) : LinkAway::No;
        if (is != a.now) {
            a.now = is;
            a.since = now;
            a.gray_from = a.gray;
            a.fading = true;
        }
        if (!a.fading) continue;
        const float x = LV_MIN(1.0f, (float)(now - a.since) / AWAY_FADE_MS), k = x * x * (3 - 2 * x);
        a.gray = (uint8_t)(a.gray_from + ((a.now == LinkAway::No ? 0 : 255) - a.gray_from) * k);
        if (x >= 0.5f) a.text = a.now;
        a.name_opa = (uint8_t)(a.text == a.now ? 255 * LV_MAX(0.0f, 2 * k - 1) : 255 * LV_MAX(0.0f, 1 - 2 * k));
        if (x >= 1) a.fading = false;
        changed |= (uint8_t)(1 << i);
    }
    if (!changed) return;
    for (int i = 0; i < s_tile_count; i++) if (changed >> s_tiles[i].player & 1) refresh_tile(s_tiles[i]);
    refresh_others();
}

// ---------------------------------------------------------------- monarch / initiative steal
// When the monarch or the initiative holder loses life, ask (facing them) who
// dealt it: combat damage passes the monarch and the initiative to that player.

static lv_obj_t *s_steal;      // backdrop of the prompt, nullptr when closed
static int8_t    s_steal_victim = -1;

// What the prompt hands over: the monarch, the initiative, or both at once.
enum StealWhat : uint8_t { STEAL_MONARCH = 1, STEAL_INITIATIVE = 2, STEAL_BOTH = 3 };

static void steal_close()
{
    if (!s_steal) return;
    lv_obj_del_async(s_steal);
    s_steal = nullptr;
    ui_rot_only(nullptr);
}

static void steal_end()
{
    steal_close();
    s_steal_victim = -1;
}

// user data: (what << 8) | (player + 1), player 0 = not combat damage
static void steal_pick_cb(lv_event_t *e)
{
    uintptr_t u = (uintptr_t)lv_event_get_user_data(e);
    uint8_t what = (uint8_t)(u >> 8);
    int to = (int)(u & 0xFF) - 1;
    bool ok = to >= 0 && s_steal_victim >= 0;
    steal_end();
    if (!ok) { ui_sound_click(); return; }
    bool crowned = false, took = false;
    if (what & STEAL_MONARCH)    crowned = session_apply(Change{(uint8_t)to, (uint8_t)Stat::Monarch, 0, 1});
    if (what & STEAL_INITIATIVE) took = session_apply(Change{(uint8_t)to, (uint8_t)Stat::Initiative, 0, 1});
    if (crowned || took) {
        // Both: fanfare, short pause, then the chime (the audio queue plays them in turn)
        if (crowned) ui_sound_monarch();
        if (crowned && took && session_settings().sound) audio_tone(0, 120);
        if (took) ui_sound_initiative();
        ui_refresh_all();
        start_undo_timer();
        refresh_undo();
    }
}

// Prompt facing the player who lost life. Monarch: gold, initiative: purple,
// both: a gold-to-purple frame and one tap hands over both.
static void steal_show(uint8_t what, int rot)
{
    const Game &g = session_game();
    const int victim = s_steal_victim;
    const lv_color_t gold = lv_color_hex(tracker_for(Stat::Monarch)->color);
    const lv_color_t purple = lv_color_hex(tracker_for(Stat::Initiative)->color);

    s_steal = lv_obj_create(lv_layer_top());
    theme::plain(s_steal);
    lv_obj_set_size(s_steal, 320, 480);
    lv_obj_set_style_bg_color(s_steal, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_steal, LV_OPA_60, 0);
    lv_obj_add_flag(s_steal, LV_OBJ_FLAG_CLICKABLE);

    // Frame: the rotated box itself, its color (or gradient) showing as a 3 px edge
    bool side = rot == 90 || rot == 270;
    const int bw = 300, box_h = side ? 280 : 240, frame = 3;   // box size in its own frame
    lv_obj_t *fr = side ? ui_rotated_box(s_steal, 20, 90, 280, 300, rot)
                        : ui_rotated_box(s_steal, 10, 120, 300, 240, rot);
    lv_obj_set_style_radius(fr, theme::rad(16), 0);
    lv_obj_set_style_bg_opa(fr, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(fr, what == STEAL_INITIATIVE ? purple : gold, 0);
    if (what == STEAL_BOTH) {
        lv_obj_set_style_bg_grad_color(fr, purple, 0);
        lv_obj_set_style_bg_grad_dir(fr, LV_GRAD_DIR_HOR, 0);
    }
    lv_obj_set_style_pad_all(fr, frame, 0);

    lv_obj_t *box = lv_obj_create(fr);
    theme::plain(box);
    lv_obj_set_size(box, bw - 2 * frame, box_h - 2 * frame);
    lv_obj_set_style_bg_color(box, theme::surface(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, theme::rad(13), 0);
    lv_obj_set_style_pad_all(box, 10, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(box, 6, 0);
    lv_obj_set_style_pad_column(box, 6, 0);

    lv_obj_t *top = lv_obj_create(box);
    theme::plain(top);
    lv_obj_set_size(top, lv_pct(100), 26);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, 6, 0);
    if (what & STEAL_MONARCH) {
        counter_icon(top, Stat::Monarch, 24, gold);
        theme::label(top, "Monarch", &lv_font_montserrat_20, gold);
    }
    if (what == STEAL_BOTH) theme::label(top, "+", &lv_font_montserrat_20, theme::text_dim());
    if (what & STEAL_INITIATIVE) {
        counter_icon(top, Stat::Initiative, 24, counter_color(Stat::Initiative));
        theme::label(top, "Initiative", &lv_font_montserrat_20, purple);
    }
    lv_obj_t *sub = theme::label(box, what == STEAL_BOTH ? "Combat damage from? They take both."
                                    : what == STEAL_MONARCH ? "Combat damage from? They become the monarch."
                                                            : "Combat damage from? They take the initiative.",
                                 &lv_font_montserrat_14, theme::text_dim());
    lv_obj_set_width(sub, lv_pct(100));

    // Player buttons fill the space between the text and "Not combat damage":
    // rows of up to 2-3, each row's buttons sharing its full width.
    const int gap = 6, no_h = 38;
    const int cw = bw - 2 * frame - 2 * 10;
    lv_obj_update_layout(box);
    int used = lv_obj_get_y(sub) + lv_obj_get_height(sub) + gap;
    int avail = box_h - 2 * frame - 2 * 10 - used - gap - no_h;
    int n = g.num_players(), k = n - g.side_size(victim);
    int cols = k <= 2 ? 1 : k <= 4 ? 2 : 3;
    int rows = (k + cols - 1) / cols;
    int bh = LV_MAX(32, (avail - gap * (rows - 1)) / rows);
    int idx = 0;
    for (int i = 0; i < n; i++) {
        if (g.same_team(i, victim)) continue;
        bool out = g.is_out(i);
        int row = idx / cols, in_row = LV_MIN(cols, k - row * cols);
        int w = (cw - gap * (in_row - 1)) / in_row;
        idx++;
        lv_obj_t *b = theme::button(box, nullptr, w, bh, out ? nullptr : steal_pick_cb,
                                    (void *)(uintptr_t)((what << 8) | (i + 1)));
        if (out) {   // out of the game: gray and not tappable
            lv_obj_set_style_bg_color(b, theme::surface_hi(), 0);
            lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE);
        } else {
            theme::fill(b, theme::player(g.player(i).color));
        }
        lv_obj_t *l = theme::label(b, g.player(i).name, bh >= 56 && w >= 120 ? &lv_font_montserrat_20 : &lv_font_montserrat_14,
                                   out ? theme::text_dim() : theme::outline() ? theme::text() : lv_color_white());
        if (out) lv_obj_set_style_text_opa(l, LV_OPA_50, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_width(l, w - 8);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(l);
    }
    lv_obj_t *no = theme::button(box, nullptr, lv_pct(100), no_h, steal_pick_cb, (void *)(uintptr_t)(what << 8));
    lv_obj_t *nl = theme::label(no, "Not combat damage", &lv_font_montserrat_14, theme::text());
    lv_obj_center(nl);
    ui_rot_only(fr);
}

// The monarch and/or initiative holder lost life: ask who dealt it.
static void steal_prompt(int victim, int rot)
{
    const Game &g = session_game();
    uint8_t what = (g.monarch() == victim ? STEAL_MONARCH : 0) | (g.initiative() == victim ? STEAL_INITIATIVE : 0);
    if (!what || s_steal || g.num_players() < 2) return;
    if (lv_obj_get_child_cnt(lv_layer_top()) > 0) return;   // menu or a panel is open
    if (g.is_out(victim)) return;
    // A side that shares its life loses it on every tile: only the player who was hit counts.
    if (g.shares_life() && g.history_count() && g.history_at(0)->player != victim) return;
    s_steal_victim = (int8_t)victim;
    steal_show(what, rot);
}

// Watches every player's numbers, whatever changed them (tile, player panel,
// calculator, a linked board): sound, flash and passing the turn on.
static void out_tick(uint32_t now)
{
    const Game &g = session_game();
    const int n = g.num_players();
    if (!s_out_known || s_out_game != g.state().game_id) {
        const uint8_t was = s_out;
        s_out_known = true;
        s_out_game = g.state().game_id;
        s_out = s_flash_wait = 0;
        for (int i = 0; i < n; i++) if (g.is_out(i)) s_out |= 1 << i;
        for (uint32_t &f : s_flash_t) f = 0;
        if (was != s_out) ui_refresh_all();
        return;
    }
    for (int i = 0; i < n; i++) {
        const Player &p = g.player(i);
        const int32_t sig = p.life * 65536 + p.poison * 256 + g.max_cmd_dmg(i);
        if (sig != s_out_sig[i]) { s_out_sig[i] = sig; s_out_since[i] = now; }
        const uint8_t bit = (uint8_t)(1 << i);
        if (!g.is_out(i)) {
            if (s_out & bit) { s_out &= ~bit; s_flash_wait &= ~bit; s_flash_t[i] = 0; ui_refresh_all(); }
            continue;
        }
        if ((s_out & bit) || now - s_out_since[i] < OUT_SETTLE_MS) continue;
        s_out |= bit;
        s_flash_wait |= bit;
        // Linked boards: only the ones showing this player make the sound.
        // Several players at once (a board wipe): one sound.
        static uint32_t last_sound;
        if ((link_status() == LinkStatus::Off || on_screen(i)) && (!last_sound || now - last_sound > 1500)) {
            ui_sound_out();
            last_sound = now;
        }
        // Out on their own turn: the turn moves on (the host does it for linked boards).
        if (turns_on() && !g.teams() && g.turn_player() == i && g.sides_in() >= 2 && !link_is_client()) {
            if (session_apply(Change{(uint8_t)g.next_turn_player(), (uint8_t)Stat::Turn, 0, 1})) start_undo_timer();
        }
        ui_refresh_all();
    }
    // One red flash that fades, once nothing covers the tiles
    if (s_flash_wait && lv_obj_get_child_cnt(lv_layer_top()) == 0) {
        for (int i = 0; i < n; i++) if (s_flash_wait >> i & 1) s_flash_t[i] = now ? now : 1;
        s_flash_wait = 0;
    }
    for (int k = 0; k < s_tile_count; k++) {
        Tile &t = s_tiles[k];
        const uint32_t t0 = s_flash_t[t.player], at = now - t0;
        const bool on = t0 && at < FLASH_MS;
        if (!on && lv_obj_has_flag(t.flash, LV_OBJ_FLAG_HIDDEN)) continue;
        if (on) {
            lv_obj_clear_flag(t.flash, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_opa(t.flash, at < FLASH_HOLD_MS ? 220 : (lv_opa_t)(220 * (FLASH_MS - at) / (FLASH_MS - FLASH_HOLD_MS)), 0);
        } else {
            lv_obj_add_flag(t.flash, LV_OBJ_FLAG_HIDDEN);
        }
        ui_rot_dirty(t.box);
    }
    for (int i = 0; i < n; i++) if (s_flash_t[i] && now - s_flash_t[i] >= FLASH_MS) s_flash_t[i] = 0;
}

// ---------------------------------------------------------------- best of 3
// When a game is over: who won, then who starts the next one, or the end of the
// match. What is asked follows from the game's State, so linked boards ask the
// same and the first answer counts.

enum MatchAsk : uint8_t { ASK_NONE, ASK_WON, ASK_STARTS, ASK_OVER };
static lv_obj_t *s_match;            // backdrop of the prompt, nullptr when closed
static MatchAsk  s_match_ask;
static uint32_t  s_match_game;       // the game it is about
static uint8_t   s_match_seen;       // players out when "Keep playing" was tapped: not asked again for them
static bool      s_match_end;        // opened with End game
static uint32_t  s_match_sent;       // joined board: answered at this tick, the host's copy is on its way (0 = no)
static MatchAsk  s_match_sent_ask;   // ... to this

static void match_close()
{
    if (s_match) lv_obj_del_async(s_match);
    s_match = nullptr;
    s_match_ask = ASK_NONE;
}

enum MatchBtn : uintptr_t { MB_P1 = 0, MB_P2, MB_DRAW, MB_KEEP, MB_END, MB_BACK, MB_AGAIN };

static void match_btn_cb(lv_event_t *e)
{
    const uintptr_t b = (uintptr_t)lv_event_get_user_data(e);
    const MatchAsk ask = s_match_ask;
    match_close();
    s_match_end = false;
    if (link_is_client() && b != MB_KEEP) { s_match_sent = lv_tick_get() | 1; s_match_sent_ask = ask; }
    switch (b) {
    case MB_KEEP: ui_sound_click(); s_match_seen = s_out; return;
    case MB_END:  ui_end_game(); return;
    case MB_BACK: s_match_seen = 0; ui_sound_down(); session_match(MatchStep::Back); break;
    case MB_AGAIN:
        ui_sound_up();
        session_match(MatchStep::Again);
        ui_rebuild();
        ui_pick_first_player();
        return;
    default:
        ui_sound_up();
        session_match(ask == ASK_WON ? MatchStep::Won : MatchStep::Next, (uint8_t)b);
        if (ask == ASK_STARTS) { ui_rebuild(); return; }   // no "+20" on the tiles
        break;
    }
    ui_refresh_all();
}

static void match_show(MatchAsk ask)
{
    const Game &g = session_game();
    const State &st = g.state();
    s_match_ask = ask;
    s_match_game = st.game_id;
    ui_dim_wake();
    s_match = lv_obj_create(lv_layer_top());
    theme::plain(s_match);
    lv_obj_set_size(s_match, SCR_W, SCR_H);
    lv_obj_set_style_bg_color(s_match, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_match, LV_OPA_60, 0);
    lv_obj_add_flag(s_match, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *box = lv_obj_create(s_match);
    theme::plain(box);
    lv_obj_set_size(box, 300, LV_SIZE_CONTENT);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, theme::surface(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, theme::rad(16), 0);
    lv_obj_set_style_border_width(box, 3, 0);
    lv_obj_set_style_border_color(box, won_color(), 0);
    lv_obj_set_style_pad_all(box, 12, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(box, 8, 0);
    auto text = [&](const char *s, const lv_font_t *f, lv_color_t c) {
        lv_obj_t *l = theme::label(box, s, f, c);
        lv_obj_set_width(l, lv_pct(100));
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    };
    auto btn = [&](const char *s, int h, MatchBtn what) {
        lv_obj_t *b = theme::button(box, s, lv_pct(100), h, match_btn_cb, (void *)what);
        if (what <= MB_P2) {
            const lv_color_t c = theme::player(g.player((int)what).color);
            theme::fill(b, c);
            lv_obj_set_style_text_color(lv_obj_get_child(b, 0), theme::outline() ? theme::text() : theme::on(c), 0);
        }
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), h > 50 ? &lv_font_montserrat_18 : &lv_font_montserrat_16, 0);
        return b;
    };
    char t[64];
    const int w0 = st.wins[0], w1 = st.wins[1];
    const char *const n[2] = {g.player(0).name, g.player(1).name};
    if (ask == ASK_WON) {
        snprintf(t, sizeof t, "Who won game %d?", st.games + 1);
        text(t, &lv_font_montserrat_20, theme::text());
        if (w0 == w1) snprintf(t, sizeof t, "It is %d - %d", w0, w1);
        else snprintf(t, sizeof t, "%s leads %d - %d", n[w1 > w0], LV_MAX(w0, w1), LV_MIN(w0, w1));
        if (st.games) text(t, &lv_font_montserrat_16, theme::text_dim());
        btn(n[0], 58, MB_P1);
        btn(n[1], 58, MB_P2);
        btn("Draw", 44, MB_DRAW);
        btn("Keep playing", 44, MB_KEEP);
        if (s_match_end) {
            lv_obj_t *b = btn("End match", 44, MB_END);
            theme::set_fill(b, lv_color_hex(0x9B1C1C));
            lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lv_color_white(), 0);
        }
    } else if (ask == ASK_STARTS) {
        snprintf(t, sizeof t, "%d - %d", w0, w1);
        text(t, &lv_font_montserrat_48, won_color());
        snprintf(t, sizeof t, "Who goes first in game %d?", st.games + 1);
        text(t, &lv_font_montserrat_20, theme::text());
        const bool draw = st.last_result == MATCH_DRAW;
        if (st.chooser > 1) snprintf(t, sizeof t, "A draw: whoever chose last time chooses again");
        else snprintf(t, sizeof t, draw ? "A draw, so %s chooses again" : "%s lost, so they choose", n[st.chooser]);
        text(t, &lv_font_montserrat_16, theme::text_dim());
        btn(n[0], 58, MB_P1);
        btn(n[1], 58, MB_P2);
        btn("Change the result", 44, MB_BACK);
    } else {
        const int w = w1 > w0;
        snprintf(t, sizeof t, "%s wins the match", n[w]);
        text(t, &lv_font_montserrat_20, theme::text());
        snprintf(t, sizeof t, "%d - %d", st.wins[w], st.wins[1 - w]);
        text(t, &lv_font_montserrat_48, won_color());
        theme::set_fill(btn("New match", 58, MB_AGAIN), theme::accent());
        btn("Back to title", 44, MB_END);
        btn("Change the result", 44, MB_BACK);
    }
}

static void match_tick()
{
    const Game &g = session_game();
    MatchAsk want = ASK_NONE;
    if (g.state().game_id != s_match_game) { s_match_game = g.state().game_id; s_match_seen = 0; s_match_end = false; }
    s_match_seen &= s_out;                   // back in: ask again the next time
    if (g.state().best_of_3 && !(link_is_client() && link_status() != LinkStatus::Linked)) {   // host gone: the menu is needed
        if (g.phase() == Phase::WhoStarts) want = ASK_STARTS;
        else if (g.phase() == Phase::Over) want = ASK_OVER;
        else {
            bool flash = s_flash_wait;       // the red flash first
            for (uint32_t f : s_flash_t) flash |= f != 0;
            if (s_match_end || ((s_out & ~s_match_seen) && !flash)) want = ASK_WON;
        }
    }
    if (s_match_sent) {
        if (lv_tick_elaps(s_match_sent) < 1500) { if (want == s_match_sent_ask) return; }
        s_match_sent = 0;
    }
    if (want == s_match_ask) return;
    match_close();
    if (want == ASK_NONE || lv_obj_get_child_cnt(lv_layer_top()) > 0) return;   // later, when nothing covers the game (also the old prompt)
    match_show(want);
}

bool ui_match_is_open() { return s_match; }

bool ui_match_end()
{
    if (!session_game().state().best_of_3) return false;
    ui_menu_close();
    ui_title_close();
    s_match_end = true;
    return true;
}

bool ui_out_settled()
{
    const Game &g = session_game();
    if (!s_out_known || s_out_game != g.state().game_id || s_flash_wait) return false;
    for (int i = 0; i < g.num_players(); i++) if (s_flash_t[i] || g.is_out(i) != (s_out >> i & 1)) return false;
    return true;
}

static void tick_cb(lv_timer_t *)
{
    pop_free();
    if (s_pop && (int32_t)(s_pop_until - lv_tick_get()) <= 0) pop_close();
    uint32_t now = lv_tick_get();
    out_tick(now);
    match_tick();
    ui_kingdom_tick();
    ui_people_tick();
    ui_player_panel_tick();
    ui_planes_tick();
    for (int i = 0; i < s_tile_count; i++) {
        Tile &t = s_tiles[i];
        if (t.peek && now - t.delta_t > MERGE_MS) {   // still out: back to the skull
            t.peek = false;
            t.delta_sum = 0;
            refresh_tile(t);
        }
        if (t.delta_sum && now - t.delta_t > MERGE_MS) {
            if (t.delta_sum < 0) steal_prompt(t.player, t.rot);   // monarch / initiative may change hands
            t.delta_sum = 0;
            lv_obj_add_flag(t.delta, LV_OBJ_FLAG_HIDDEN);
            ui_rot_dirty(t.box);
        }
    }
    refresh_undo();
    session_tick();

    // Turn timer: restart on every new turn, redraw the label once a second
    const Game &g = session_game();
    int seen = g.turn() * MAX_PLAYERS + g.turn_player();
    if (seen != s_turn_seen) { s_turn_seen = seen; s_turn_tick = now; s_alert_until = now;
        if (turns_on() && g.turn_player() >= 0 && turn_here()) ui_dim_wake();   // passed from a linked board
    }
    static uint32_t last_sec;
    uint32_t sec = (now - s_turn_tick) / 1000;
    if (timer_on() && sec != last_sec) {
        last_sec = sec;
        // Time alert: beeps and flashes every N minutes of the same turn
        bool alert = alert_on() && g.turn_player() >= 0 && sec > 0 && sec % (uint32_t)(turn_alert_mins(session_settings()) * 60) == 0;
        if (alert) {
            s_alert_until = now + ALERT_FLASH_MS;
            if (!ui_locked()) audio_alert();   // the theme's alert
            ui_dim_wake();
        }
        bool flash = (int32_t)(s_alert_until - now) > 0;
        for (int i = 0; i < s_tile_count; i++) {
            Tile &t = s_tiles[i];
            if (table_bar() ? !t.bar || g.turn_player() < 0 : !t.active && !(t.bar && g.turn_player() >= 0)) continue;
            set_turn_label(t);
            bool lit = flash && (sec % 2 == 0 || alert);   // blinks once a second
            lv_obj_t *box = t.bar ? t.clock : t.info;
            lv_obj_set_style_bg_color(box, lit ? theme::bad() : in_bar(t) ? theme::surface_hi() : theme::plate(), 0);
            lv_obj_set_style_bg_opa(box, lit || in_bar(t) ? LV_OPA_COVER : theme::plate_opa(), 0);
            ui_rot_dirty(box);
        }
    }
}

static void pick_hide();
static void pick_tick();

void ui_rebuild()
{
    s_pop = s_pop_old = nullptr;     // deleted with the tiles
    lv_obj_t *scr = lv_scr_act();
    ui_quick_close();
    pick_hide();
    steal_end();     // players may have changed
    match_close();   // asked again on the next tick
    ui_kingdom_close();   // likewise
    lv_obj_clean(scr);
    s_undo_btn = nullptr;
    s_menu_btn = nullptr;
    s_base = s_strip = nullptr;
    theme::screen_bg(scr);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    if (const int rot = solo_rot()) {
        scr = s_base = ui_rotated_box(scr, 0, 0, SCR_W, SCR_H, rot);
        theme::screen_bg(s_base);        // fades from its own top to its own bottom
        lv_obj_set_style_bg_opa(s_base, LV_OPA_COVER, 0);
        s_strip = lv_obj_create(s_base);
        theme::plain(s_strip);
        lv_obj_clear_flag(s_strip, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(s_strip, scr_w(), BAR_H);
        lv_obj_set_pos(s_strip, 0, scr_h() - BAR_H);
    }

    Slot slots[MAX_PLAYERS];
    lv_point_t menu, undo;
    s_tile_count = layout(slots, &menu);
    s_bar_y = bar_under() ? SCR_H - BAR_H / 2 : menu.y;
    s_bar_area = {0, (lv_coord_t)(s_bar_y - BAR_H / 2), (lv_coord_t)(scr_w() - 1), (lv_coord_t)(s_bar_y + BAR_H / 2 - 1)};
    if (bar_spot()) s_bar_area = {(lv_coord_t)(s_empty.x1 + GAP), (lv_coord_t)(s_empty.y1 + GAP), (lv_coord_t)(s_empty.x2 - GAP), (lv_coord_t)(s_empty.y2 - GAP)};
    s_bar = nullptr;
    s_bar_rot = 0;
    center_points(menu, &undo);
    for (int i = 0; i < s_tile_count; i++) build_tile(scr, i, slots[i]);
    build_others(scr);
    if (s_empty.x2 && !bar_spot()) empty_spot(scr, s_empty.x1 + GAP, s_empty.y1 + GAP);
    build_center(scr, menu, undo);
    turn_bar(true);
    s_undo_until = 0;
    ui_refresh_all();
    ui_battery_badge();
    ui_menu_cover();
    ui_planes_refresh();
    pick_tick();     // "who goes first" goes on where it was
}

// ---------------------------------------------------------------- who goes first

// Dims every tile but one; the lit tile goes around the table, slowing down,
// and stops on a random player. The menu and undo buttons stay clear. Views that
// don't show everyone spin names in a banner instead. Tap anywhere to dismiss
// once it has stopped.
// Linked boards all show it: the host picks (net/link.h, LinkPick) and what is
// lit depends only on the time since it began, so they stay together.
static constexpr uint32_t PICK_RESULT_MS = 4000;   // the result stays up this long
static constexpr uint32_t PICK_ASK_MS = 1500;      // no answer from the host: pick on this board alone
static lv_obj_t   *s_pick_layer, *s_pick_dim[MAX_PLAYERS], *s_pick_banner, *s_pick_lbl;
static lv_timer_t *s_pick_timer;
static LinkPick    s_pick;
static int         s_pick_step;              // step on screen, -1 = none yet
static bool        s_pick_on, s_pick_tiles, s_pick_done;
static bool        s_pick_ours;              // this board starts the turn tracker with the result
static bool        s_pick_asked;             // waiting for the host
static uint32_t    s_pick_ask_at;

// When a step comes up, ms after the start: 80 ms each, the last ones slower.
static uint32_t pick_step_at(int step)
{
    uint32_t ms = 0;
    for (int i = 0; i < step; i++) {
        int left = s_pick.steps - i;
        ms += i == 0 || left > 8 ? 80 : 80 + (8 - left) * 45;
    }
    return ms;
}

static void pick_hide()
{
    if (s_pick_layer) { lv_obj_del_async(s_pick_layer); s_pick_layer = nullptr; }
    for (lv_obj_t *&d : s_pick_dim) if (d) { lv_obj_del(d); d = nullptr; }
    if (s_base && s_pick_banner) { lv_obj_del(s_pick_banner); ui_rot_dirty(s_base); }   // else gone with the layer
    s_pick_banner = nullptr;
    s_pick_step = -1;
}

static void pick_end()
{
    if (s_pick_timer) { lv_timer_del(s_pick_timer); s_pick_timer = nullptr; }
    pick_hide();
    s_pick_on = s_pick_asked = false;
}

static void pick_show(int step)
{
    int n = s_pick.players;
    bool final = step >= s_pick.steps;
    int player = (s_pick.target - (s_pick.steps - step) + 1000 * n) % n;
    const Game &g = session_game();
    if (g.teams()) {   // from team to team
        player = g.lead(s_pick.target);
        for (int i = 0; (s_pick.steps - step) % 2 && i < n; i++) if (!g.same_team(i, s_pick.target)) { player = g.lead(i); break; }
    }
    if (s_pick_tiles) {
        for (int i = 0; i < s_tile_count; i++) {
            bool lit = g.same_team(s_tiles[i].player, player);
            lv_obj_set_style_bg_opa(s_pick_dim[i], lit ? LV_OPA_TRANSP : LV_OPA_70, 0);
        }
    }
    const Player &p = session_game().player(player);
    if (s_pick_tiles && !final) {
        lv_obj_add_flag(s_pick_banner, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(s_pick_banner, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(s_pick_banner, theme::player(p.color), 0);
        lv_obj_set_style_text_color(s_pick_lbl, theme::on(theme::player(p.color)), 0);
        if (final) lv_label_set_text_fmt(s_pick_lbl, g.side_size(player) > 1 ? "%s\ngo first!" : "%s goes first!", ui_side_name(player));
        else lv_label_set_text(s_pick_lbl, ui_side_name(player));
        if (g.pairs()) {   // all their names, over two lines
            lv_obj_set_style_text_font(s_pick_lbl, &lv_font_montserrat_20, 0);
            lv_obj_set_style_text_align(s_pick_lbl, LV_TEXT_ALIGN_CENTER, 0);
        }
        ui_rot_dirty(s_pick_banner);
    }
}

static void pick_tap_cb(lv_event_t *)
{
    if (!s_pick_done) return;        // only once it has stopped
    lv_point_t p;
    lv_indev_get_point(lv_indev_get_act(), &p);
    p = ui_game_point(p);
    const bool banner = _lv_area_is_point_on(&s_pick_banner->coords, &p, 0);
    const bool menu = !banner && _lv_area_is_point_on(&s_avoid[0], &p, 0);
    const bool undo = !banner && undo_shown() && _lv_area_is_point_on(&s_avoid[1], &p, 0);
    pick_end();
    if (menu) menu_cb(nullptr);      // a center button the banner leaves in view works with the same tap
    else if (undo) undo_cb(nullptr);
}

static void pick_build()
{
    ui_link_close();                 // another board may have started it
    ui_menu_close();
    ui_player_panel_close();
    int n = s_pick.players;
    s_pick_tiles = s_tile_count == n && n > 1;
    s_pick_layer = lv_obj_create(lv_layer_top());
    theme::plain(s_pick_layer);
    lv_obj_set_size(s_pick_layer, SCR_W, SCR_H);
    lv_obj_add_flag(s_pick_layer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_pick_layer, pick_tap_cb, LV_EVENT_CLICKED, nullptr);
    // Dims go over the tiles, under the center buttons and the outline: the menu button is never
    // dimmed. One per player, or one for everything if not all players are here.
    for (int i = 0; i < (s_pick_tiles ? s_tile_count : 1); i++) {
        lv_obj_t *const above = ui_net_outline() ? ui_net_outline() : s_undo_btn;
        lv_obj_t *d = lv_obj_create(lv_obj_get_parent(above));
        lv_obj_move_to_index(d, lv_obj_get_index(above));
        theme::plain(d);
        lv_obj_set_style_bg_color(d, lv_color_black(), 0);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
        if (s_pick_tiles) {
            const Slot &sl = s_tiles[i].slot;
            lv_obj_set_pos(d, sl.x + GAP, sl.y + GAP);
            lv_obj_set_size(d, sl.w - 2 * GAP, sl.h - 2 * GAP);
            lv_obj_set_style_radius(d, theme::rad(14), 0);
        } else {
            lv_obj_set_size(d, scr_w(), scr_h());
            ui_rot_dirty(s_base);
            lv_obj_set_style_bg_opa(d, LV_OPA_60, 0);
        }
        s_pick_dim[i] = d;
    }
    s_pick_banner = lv_obj_create(s_base ? s_base : s_pick_layer);   // horizontal: turned with the game screen
    theme::plain(s_pick_banner);
    lv_obj_set_size(s_pick_banner, 280, 64);
    lv_obj_center(s_pick_banner);
    lv_obj_set_style_radius(s_pick_banner, theme::rad(16), 0);
    lv_obj_set_style_bg_opa(s_pick_banner, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_pick_banner, lv_color_white(), 0);
    lv_obj_set_style_border_width(s_pick_banner, 3, 0);
    lv_obj_clear_flag(s_pick_banner, LV_OBJ_FLAG_CLICKABLE);
    s_pick_lbl = theme::label(s_pick_banner, "", &lv_font_montserrat_24, theme::text());
    lv_obj_center(s_pick_lbl);
    lv_obj_add_flag(s_pick_banner, LV_OBJ_FLAG_HIDDEN);
}

// The result: the turn tracker starts with them, once for the whole table.
static void pick_result()
{
    s_pick_done = true;
    ui_sound_up();
    if (!turns_on()) return;
    if (s_pick_ours) {
        Change c{s_pick.target, (uint8_t)Stat::Turn, 1, 1};
        // For a joined board that asked: in its name, so it can undo it.
        bool other = link_status() == LinkStatus::Hosting && s_pick.by;
        if (!(other ? session_apply_from(c, s_pick.by) : session_apply(c))) return;
        if (other) link_on_host_change();
        ui_refresh_all();
        if (other) return;
    } else if (link_origin() != s_pick.by) return;
    start_undo_timer();
}

static void pick_start_here(uint8_t by);

static void pick_tick()
{
    if (s_pick_asked && lv_tick_elaps(s_pick_ask_at) >= PICK_ASK_MS) {   // host gone, or older firmware
        s_pick_asked = false;
        pick_start_here(link_origin());
    }
    if (!s_pick_on) return;
    uint32_t at = storage_millis() - s_pick.start_ms, total = pick_step_at(s_pick.steps);
    bool fits = session_game().num_players() == s_pick.players;
    if (at >= total + PICK_RESULT_MS || (!fits && s_pick_ours)) { pick_end(); return; }
    // Another board's new game may still be on its way here, or the host hasn't started the game yet.
    if (!fits || link_waiting()) return;
    if (!s_pick_layer) pick_build();
    int step = s_pick_step < 0 ? 0 : s_pick_step;
    while (step < s_pick.steps && at >= pick_step_at(step + 1)) step++;
    if (step == s_pick_step) return;
    bool first = s_pick_step < 0;
    s_pick_step = step;
    pick_show(step);
    if (step >= s_pick.steps) { if (!s_pick_done) pick_result(); }
    else if (!first && session_settings().sound) audio_tone(1500, 10);
}

static void pick_timer_cb(lv_timer_t *) { pick_tick(); }

static void pick_run(bool ours)
{
    s_pick_on = true;
    s_pick_done = false;
    s_pick_ours = ours;
    if (!s_pick_timer) s_pick_timer = lv_timer_create(pick_timer_cb, 20, nullptr);
    pick_tick();
}

// Picks on this board, and shows it on the boards linked to it.
static void pick_start_here(uint8_t by)
{
    pick_end();
    int n = session_game().num_players();
    if (n < 2 || session_game().roles_dealing()) return;   // the King goes first, once everyone knows their role
    s_pick.id = storage_random() | 1;
    s_pick.start_ms = storage_millis();
    s_pick.players = (uint8_t)n;
    s_pick.target = (uint8_t)(storage_random() % (uint32_t)n);
    s_pick.steps = (uint8_t)(2 * n + 8 + storage_random() % (uint32_t)n);   // a couple of laps, then slow down
    if (session_game().starter() >= 0) { s_pick.target = (uint8_t)session_game().starter(); s_pick.steps = 1; }   // always the archenemy or the King
    s_pick.by = by;
    if (link_status() == LinkStatus::Hosting) link_share_pick(s_pick, pick_step_at(s_pick.steps) + PICK_RESULT_MS / 2);
    pick_run(true);
}

void ui_pick_first_player()
{
    ui_title_close();
    pick_end();
    if (session_game().roles_dealing() && !link_is_client()) return;
    if (!link_ask_pick()) { pick_start_here(link_origin()); return; }
    s_pick_asked = true;             // the host answers with ui_pick_from_link()
    s_pick_ask_at = lv_tick_get();
    s_pick_timer = lv_timer_create(pick_timer_cb, 20, nullptr);
}

void ui_pick_from_link()
{
    ui_dim_wake();
    ui_title_close();
    bool host = link_status() == LinkStatus::Hosting;
    // Already picking: the board that asked gets to see that one.
    if (host && s_pick_on && !s_pick_done && s_pick.players == session_game().num_players()) return;
    if (host) { pick_start_here(link_pick_asker()); return; }
    pick_end();
    s_pick = link_pick();
    pick_run(false);
}

bool ui_pick_is_open() { return s_pick_layer; }

static void rebuild_cb(void *) { ui_rebuild(); }
void ui_rebuild_async() { lv_async_call(rebuild_cb, nullptr); }

// CRT scan lines (Code Rain): a see-through layer over everything that
// darkens every third pixel row. It takes no touches, and only the parts of
// the screen being redrawn get their lines drawn again.
static lv_obj_t *s_scan = nullptr;
static void scan_draw_cb(lv_event_t *e)
{
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    const lv_area_t *clip = ctx->clip_area;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_black();
    d.bg_opa = LV_OPA_40;
    for (lv_coord_t y = clip->y1 - clip->y1 % 3; y <= clip->y2; y += 3) {
        lv_area_t a = {clip->x1, y, clip->x2, y};
        lv_draw_rect(ctx, &d, &a);
    }
}
static void scanlines_update()
{
    if (theme::scanlines() && !s_scan) {
        s_scan = lv_obj_create(lv_layer_sys());
        theme::plain(s_scan);
        lv_obj_set_size(s_scan, LV_HOR_RES, LV_VER_RES);
        lv_obj_clear_flag(s_scan, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(s_scan, scan_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
    } else if (!theme::scanlines() && s_scan) {
        lv_obj_del(s_scan);
        s_scan = nullptr;
    }
    lv_obj_invalidate(lv_layer_sys());
}

void ui_apply_theme()
{
    theme::set_theme(session_settings().theme);
    audio_set_style(session_settings().theme);   // UI sounds follow the theme
    lv_disp_t *disp = lv_disp_get_default();
    lv_theme_t *th = lv_theme_default_init(disp, theme::accent(), theme::bad(), !theme::light(), &lv_font_montserrat_16);
    lv_disp_set_theme(disp, th);
    scanlines_update();
}

void ui_touch_ready()
{
    // Slower hold-repeat than LVGL's default so +/-5 steps are easy to stop.
    for (lv_indev_t *in = lv_indev_get_next(nullptr); in; in = lv_indev_get_next(in))
        in->driver->long_press_repeat_time = REPEAT_MS;
}

void ui_init()
{
    ui_apply_theme();
    ui_rebuild();
    if (!s_timer) s_timer = lv_timer_create(tick_cb, 100, nullptr);   // also drives the undo ring
    ui_link_init();
    ui_title_open();   // always first after switching on; needs to know if this board is linked
    ui_wifi_init();
    ui_update_init();
    ui_battery_init();
    ui_dim_init();
    ui_power_init();
}
