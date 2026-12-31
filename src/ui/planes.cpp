// The table's cards: the plane everyone is on (Planechase) with the planar die,
// the bounty that is up (Bounty), the schemes (Archenemy), and which cards are
// in the decks. The decks are in game/planes.h, bounty.h, schemes.h and
// Game::apply (Stat::Plane, Bounty, Scheme).
#include "ui.h"
#include "theme.h"
#include "touch_guard.h"
#include "../game/session.h"
#include "../net/link.h"
#include <stdio.h>
#include <string.h>

using namespace game;

LV_FONT_DECLARE(font_plane_14);     // Montserrat with the mana, tap and chaos symbols
LV_FONT_DECLARE(font_plane_16);
LV_FONT_DECLARE(font_plane_18);
LV_FONT_DECLARE(font_planar_26);    // the die's symbols: "1" planeswalk, "6" chaos
LV_FONT_DECLARE(font_scheme_28);    // "1": the Archenemy symbol
LV_FONT_DECLARE(font_bounty_28);    // "1": the cowboy
#define SYM_WALK   "1"
#define SYM_CHAOS  "6"
#define SYM_SCHEME "A"              // see symbol()
#define SYM_BOUNTY "B"

static constexpr uint32_t LANDED_MS = 1500;   // the roll stays up this long
static constexpr uint32_t NEWS_MS = 5000;     // "New plane"
static constexpr uint32_t NEWS_NEXT_MS = 3000;   // ... with more news after it

// V_PLANE is the page itself: a plane, the bounty or the schemes, by tab. The
// others: cards from the plane deck, one of five picked to read, who claimed
// the bounty or whose turn it is, an ongoing scheme.
enum View : uint8_t { V_PLANE, V_REVEAL, V_PICK, V_WHO, V_SCHEME };
enum Kind : uint8_t { K_PLANE, K_SCHEME, K_BOUNTY };

static lv_obj_t   *s_page, *s_undo, *s_dim, *s_news;
static lv_timer_t *s_land;
static uint32_t    s_undo_until, s_news_until;
static View        s_view;
static uint8_t     s_tab;             // which plane, when there are more; then the bounty, then the schemes
static Kind        s_kind;            // what that tab shows
static int         s_top;             // where the page starts, below the tabs or the name
static uint8_t     s_pick;            // V_PICK: which of the five. V_SCHEME: its place in the deck
static int         s_chaos = -1;      // chaos was rolled on this card
static int         s_face;            // what was rolled
static uint8_t     s_roll_pos;        // State::plane_pos then

// What of the game the page shows. Changes on linked boards count too.
struct Seen {
    uint32_t game;
    uint8_t  sets, pos, now[PLANES_MAX];
    uint8_t  bounty, bounty_pos, level;
    uint8_t  scheme_sets, scheme_pos, scheme_now, schemes_held;
    uint16_t turn;                    // not compared
    bool same_planes(const Seen &o) const { return game == o.game && sets == o.sets && pos == o.pos && !memcmp(now, o.now, sizeof now); }
    bool operator==(const Seen &o) const { return same_planes(o) && bounty == o.bounty && bounty_pos == o.bounty_pos && level == o.level && scheme_sets == o.scheme_sets &&
                                               scheme_pos == o.scheme_pos && scheme_now == o.scheme_now && schemes_held == o.schemes_held; }
};
static Seen     s_seen;
static bool     s_seen_ok;
static int      s_cost;               // on the Roll button
static uint32_t s_turn;

static Seen look()
{
    const State &st = session_game().state();
    Seen v{st.game_id, st.plane_sets, st.plane_pos, {}, st.bounty, st.bounty_pos, st.bounty_level, st.scheme_sets, st.scheme_pos, st.scheme_now, st.schemes_held, st.turn};
    memcpy(v.now, st.plane_now, sizeof v.now);
    return v;
}

static void build();

static bool any_cards() { return session_game().planechase() || session_game().bounty_on() || session_game().archenemy(); }
static int  tab_count() { return session_game().planes_in_play() + session_game().bounty_on() + session_game().archenemy(); }
static int  tab_of(Kind k) { return k == K_PLANE ? 0 : session_game().planes_in_play() + (k == K_SCHEME && session_game().bounty_on()); }
static Kind kind_of(int tab) { return tab < session_game().planes_in_play() ? K_PLANE : tab == tab_of(K_BOUNTY) && session_game().bounty_on() ? K_BOUNTY : K_SCHEME; }
static bool turns_run() { return session_settings().turns & TURNS_ON && session_game().turn_player() >= 0; }

// ---------------------------------------------------------------- parts

static lv_obj_t *new_page(const char *title, lv_event_cb_t back)
{
    lv_obj_t *p = lv_obj_create(lv_layer_top());
    theme::plain(p);
    lv_obj_set_size(p, 320, 480);
    theme::screen_bg(p);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *b = theme::button(p, LV_SYMBOL_LEFT, 48, 44, back, nullptr);
    lv_obj_align(b, LV_ALIGN_TOP_LEFT, 8, 8);
    if (title) lv_obj_align(theme::label(p, title, &lv_font_montserrat_20, theme::text()), LV_ALIGN_TOP_MID, 24, 18);
    return p;
}

static lv_obj_t *new_list(lv_obj_t *p, int y, int h)
{
    lv_obj_t *l = lv_obj_create(p);
    theme::plain(l);
    lv_obj_set_size(l, 304, h);
    lv_obj_set_pos(l, 8, y);
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(l, 8, 0);
    touch_page(l);
    return l;
}

static lv_obj_t *symbol(lv_obj_t *p, const char *sym, lv_color_t c, bool small = false)
{
    if (!strcmp(sym, SYM_SCHEME)) return theme::label(p, "1", &font_scheme_28, c);
    if (!strcmp(sym, SYM_BOUNTY)) return theme::label(p, "1", &font_bounty_28, c);
    return theme::label(p, sym, !sym[1] ? &font_planar_26 : small ? &font_icons_16 : &font_icons_24, c);
}

static lv_color_t quiet_frame() { return lv_color_mix(theme::text_dim(), theme::surface(), 110); }

static lv_obj_t *box(lv_obj_t *p, lv_color_t frame)
{
    lv_obj_t *o = lv_obj_create(p);
    theme::plain(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(o, 304, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(o, 9, 0);
    lv_obj_set_style_radius(o, theme::rad(12), 0);
    lv_obj_set_style_bg_color(o, theme::surface(), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 2, 0);
    lv_obj_set_style_border_color(o, frame, 0);
    return o;
}

// A line that is exactly full puts the space after it at the start of the next
// one: the label is a bit narrower then.
static void wrap(lv_obj_t *l, int w)
{
    const lv_font_t *f = lv_obj_get_style_text_font(l, 0);
    const char *t = lv_label_get_text(l);
    for (int less = 0; less < 24; less += 2) {
        lv_obj_set_width(l, w - less);
        bool ok = true;
        for (const char *p = t; *p && ok;) {
            p += _lv_txt_get_next_line(p, f, 0, w - less, nullptr, LV_TEXT_FLAG_NONE);
            ok = *p != ' ';
        }
        if (ok) return;
    }
    lv_obj_set_width(l, w);
}

// The buttons at the bottom: a symbol, a line and a smaller one under it.
static void foot(const char *sym, const char *txt, const char *sub, int x, int w, bool main, lv_event_cb_t cb, int arg = 0)
{
    lv_obj_t *b = theme::button(s_page, nullptr, w, 58, cb, (void *)(intptr_t)arg);
    lv_obj_set_pos(b, x, 414);
    lv_obj_set_style_pad_hor(b, w > 130 ? 8 : 4, 0);
    if (main) theme::set_fill(b, theme::accent());
    const lv_color_t c = !main ? theme::text() : lv_color_brightness(theme::accent()) > 160 ? lv_color_black() : theme::on_accent();
    const int left = sym ? 32 : 0;
    if (sym) lv_obj_align(symbol(b, sym, c), LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *l = theme::label(b, txt, w > 130 ? &lv_font_montserrat_16 : &lv_font_montserrat_14, c);
    if (sym) lv_obj_align(l, LV_ALIGN_LEFT_MID, left, sub ? -9 : 0);
    else lv_obj_align(l, LV_ALIGN_CENTER, 0, sub ? -9 : 0);
    if (!sub) return;
    l = theme::label(b, sub, &lv_font_montserrat_14, c);
    if (sym) lv_obj_align(l, LV_ALIGN_LEFT_MID, left, 10);
    else lv_obj_align(l, LV_ALIGN_CENTER, 0, 10);
}

static bool can_undo();
static bool undo_room() { return s_view == V_PLANE && can_undo(); }   // for its button in the corner

// A card's name at the top, in the largest size that fits, and a line under it.
static void head(const char *name, const char *sub)
{
    static const lv_font_t *const F[] = {&lv_font_montserrat_20, &font_plane_16, &font_plane_14};
    const int room = undo_room() ? 196 : 248;
    const lv_font_t *f = nullptr;
    for (const lv_font_t *t : F) {
        lv_point_t sz;
        lv_txt_get_size(&sz, name, t, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        f = t;
        if (sz.x <= room) break;
    }
    lv_obj_t *n = theme::label(s_page, name, f, theme::text());
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_set_size(n, room, lv_font_get_line_height(f));
    lv_obj_set_pos(n, 66, 9 + (24 - lv_font_get_line_height(f)) / 2);
    n = theme::label(s_page, sub, &font_plane_14, theme::text_dim());
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_set_size(n, room, lv_font_get_line_height(&font_plane_14));
    lv_obj_set_pos(n, 66, 34);
}

static void world(const PlaneCard &c, char *t, size_t n)
{
    if (plane_is_phenomenon((int)(&c - PLANE_CARDS))) snprintf(t, n, "Phenomenon");
    else snprintf(t, n, "Plane \xE2\x80\xA2 %s", c.world);
}

static void head(const PlaneCard &c)
{
    char t[64];
    world(c, t, sizeof t);
    head(c.name, t);
}

// ---------------------------------------------------------------- what the buttons do

static void apply(Stat st, int who, uint8_t mark, int what)
{
    if (!session_apply(Change{(uint8_t)(who < 0 ? 0 : who), (uint8_t)st, mark, (int16_t)what})) return;
    s_view = V_PLANE;
    s_tab = (uint8_t)tab_of(st == Stat::Plane ? K_PLANE : st == Stat::Bounty ? K_BOUNTY : K_SCHEME);
    s_undo_until = lv_tick_get() + (uint32_t)undo_secs(session_settings()) * 1000;
    ui_undo_show();
    ui_sound_up();
    ui_refresh_all();
}

static void step(int what) { apply(Stat::Plane, session_game().turn_player(), session_game().state().plane_pos, what); }
static void bounty_step(int what, int who) { apply(Stat::Bounty, who, session_game().bounty_mark(), what); }
static void bounty_next_cb(lv_event_t *) { bounty_step(BOUNTY_NEXT, session_game().turn_player()); }
static void scheme_step(int what, int who) { apply(Stat::Scheme, who, session_game().state().scheme_pos, what); }
static void abandon_cb(lv_event_t *e) { scheme_step(SCHEME_ABANDON + (int)(intptr_t)lv_event_get_user_data(e), 0); }

static void who_cb(lv_event_t *e)
{
    const int who = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_kind == K_SCHEME) scheme_step(SCHEME_NEXT, who);
    else bounty_step(BOUNTY_CLAIM, who);
}

static void scheme_next_cb(lv_event_t *)
{
    if (turns_run()) { scheme_step(SCHEME_NEXT, session_game().turn_player()); return; }
    if (session_game().num_players() == 1 || session_game().arch() >= 0) { scheme_step(SCHEME_NEXT, 0); return; }
    ui_sound_click();
    s_view = V_WHO;
    build();
}

static void claim_cb(lv_event_t *)
{
    if (turns_run() && session_game().side_size(session_game().turn_player()) == 1) { bounty_step(BOUNTY_CLAIM, session_game().turn_player()); return; }   // a team: which of them?
    if (session_game().num_players() == 1) { bounty_step(BOUNTY_CLAIM, 0); return; }
    ui_sound_click();
    s_view = V_WHO;
    build();
}

static void step_cb(lv_event_t *e) { step((int)(intptr_t)lv_event_get_user_data(e)); }

static void back_cb(lv_event_t *)
{
    ui_sound_click();
    if (s_view == V_PLANE) { ui_planes_close(); return; }
    s_view = s_view == V_PICK ? V_REVEAL : V_PLANE;
    build();
}

static void reveal_cb(lv_event_t *) { ui_sound_click(); s_view = V_REVEAL; build(); }
static void tab_cb(lv_event_t *e) { ui_sound_click(); s_tab = (uint8_t)(uintptr_t)lv_event_get_user_data(e); build(); }
static void reset_cb(lv_event_t *) { ui_sound_click(); ui_planar_reset(); build(); }

static void ongoing_cb(lv_event_t *e)
{
    ui_sound_click();
    s_pick = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    s_view = V_SCHEME;
    build();
}

static void pick_cb(lv_event_t *e)
{
    ui_sound_click();
    s_pick = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    s_view = V_PICK;
    build();
}

static bool can_undo()
{
    const Game &g = session_game();
    return (int32_t)(s_undo_until - lv_tick_get()) > 0 && g.history_count() &&
           (g.history_at(0)->stat == (uint8_t)Stat::Plane || g.history_at(0)->stat == (uint8_t)Stat::Bounty ||
            g.history_at(0)->stat == (uint8_t)Stat::Scheme) &&
           g.can_undo_from(link_origin()) && g.origin_at(0) == link_origin();
}

static void undo_cb(lv_event_t *)
{
    if (!can_undo()) return;
    const Stat st = (Stat)session_game().history_at(0)->stat;
    if (!session_undo()) return;
    s_undo_until = lv_tick_get() + (uint32_t)undo_secs(session_settings()) * 1000;
    s_view = V_PLANE;
    s_tab = (uint8_t)tab_of(st == Stat::Plane ? K_PLANE : st == Stat::Bounty ? K_BOUNTY : K_SCHEME);
    ui_sound_down();
    ui_refresh_all();
}

// ---------------------------------------------------------------- the planar die

// The page is built again or closed after this, which deletes the box too.
static void die_gone()
{
    if (s_land) { lv_timer_del(s_land); s_land = nullptr; }
    if (!s_dim) return;
    ui_planar_close();
    lv_obj_add_flag(s_dim, LV_OBJ_FLAG_HIDDEN);   // not drawn again
    s_dim = nullptr;
}

static void die_done()
{
    const int face = s_face;
    die_gone();
    const State &st = session_game().state();
    const bool same = st.plane_pos == s_roll_pos;   // or another board moved the table on meanwhile
    if (same && face == 6) s_chaos = session_game().plane(s_tab);
    if (same && face == 1) step(PLANE_WALK);
    else build();
}

static void land_cb(lv_timer_t *) { die_done(); }
static void dim_cb(lv_event_t *) { if (s_land) die_done(); }   // a tap goes on at once

static void landed(int face)
{
    s_face = face;
    s_land = lv_timer_create(land_cb, LANDED_MS, nullptr);
}

static void roll_cb(lv_event_t *)
{
    if (s_dim) return;
    s_chaos = -1;
    s_roll_pos = session_game().state().plane_pos;
    s_dim = lv_obj_create(s_page);
    theme::plain(s_dim);
    lv_obj_set_size(s_dim, 320, 480);
    lv_obj_set_style_bg_color(s_dim, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_dim, LV_OPA_60, 0);
    lv_obj_add_flag(s_dim, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_dim, dim_cb, LV_EVENT_CLICKED, nullptr);
    ui_planar_roll(s_dim, landed);
}

// ---------------------------------------------------------------- the page

// A card's text and chaos text, as large as fits.
static void card_text(lv_obj_t *list, int card, const char *special)
{
    const PlaneCard &c = PLANE_CARDS[card];
    lv_obj_t *l1 = nullptr, *l2 = nullptr;
    if (c.text[0]) {
        l1 = theme::label(box(list, quiet_frame()), c.text, &font_plane_18, theme::text());
        lv_obj_set_width(l1, 282);
        lv_obj_set_style_text_line_space(l1, 2, 0);
    }
    if (c.chaos[0]) {
        lv_obj_t *b = box(list, theme::accent());
        if (s_chaos == card) {        // it was just rolled
            lv_obj_set_style_bg_color(b, lv_color_mix(theme::accent(), theme::surface(), 90), 0);
            lv_obj_set_style_border_width(b, 4, 0);
            lv_obj_set_style_pad_all(b, 7, 0);
        }
        lv_obj_align(theme::label(b, SYM_CHAOS, &font_planar_26, s_chaos == card ? theme::text() : theme::accent()), LV_ALIGN_LEFT_MID, 0, 0);
        l2 = theme::label(b, c.chaos, &font_plane_18, theme::text());
        lv_obj_set_width(l2, 244);
        lv_obj_set_style_text_line_space(l2, 2, 0);
        lv_obj_set_pos(l2, 38, 0);
    }
    if (special) {
        const int sp = plane_special(card);
        lv_obj_t *b = theme::button(list, special, 304, 46, sp == PLANE_ADD ? step_cb : reveal_cb, (void *)(intptr_t)sp);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_16, 0);
    }
    static const lv_font_t *const F[3] = {&font_plane_18, &font_plane_16, &font_plane_14};
    for (const lv_font_t *f : F) {
        if (l1) lv_obj_set_style_text_font(l1, f, 0), wrap(l1, 282);
        if (l2) lv_obj_set_style_text_font(l2, f, 0), wrap(l2, 244);
        lv_obj_update_layout(list);
        if (lv_obj_get_scroll_bottom(list) <= 0) break;
    }
}

// The top: a tab for each card when there are more, with its name if there is
// room and else below them. One card has its name at the top.
static void top(const char *name, const char *sub)
{
    const Game &g = session_game();
    const int planes = g.planes_in_play(), count = tab_count();
    s_top = 62;
    if (count < 2) { head(name, sub); return; }
    if (count > 2 || g.archenemy()) {
        const int w = ((undo_room() ? 198 : 250) - (count - 1) * 4) / count;
        for (int k = 0; k < count; k++) {
            const Kind kind = kind_of(k);
            lv_obj_t *b = theme::button(s_page, nullptr, w, 44, tab_cb, (void *)(uintptr_t)k);
            lv_obj_set_pos(b, 62 + k * (w + 4), 8);
            lv_obj_set_style_pad_all(b, 0, 0);
            lv_obj_set_style_border_width(b, k == s_tab ? 3 : 0, 0);
            lv_obj_set_style_border_color(b, theme::accent(), 0);
            lv_obj_center(symbol(b, kind == K_PLANE ? SYM_WALK : kind == K_BOUNTY ? SYM_BOUNTY : SYM_SCHEME, k == s_tab ? theme::accent() : theme::text_dim()));
        }
        lv_obj_t *l = theme::label(s_page, name, &font_plane_18, theme::text());
        lv_point_t sz;
        lv_txt_get_size(&sz, name, &font_plane_18, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (sz.x > 298) lv_obj_set_style_text_font(l, &font_plane_14, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_size(l, 298, 22);
        lv_obj_set_pos(l, 12, 59);
        lv_obj_set_pos(theme::label(s_page, sub, &font_plane_14, theme::text_dim()), 12, 81);
        s_top = 103;
        return;
    }
    {
        const int w = ((undo_room() ? 198 : 250) - (count - 1) * 4) / count;
        for (int k = 0; k < count; k++) {
            const bool plane = k < planes, sym = g.bounty_on();
            lv_obj_t *b = theme::button(s_page, nullptr, w, 44, tab_cb, (void *)(uintptr_t)k);
            lv_obj_set_pos(b, 62 + k * (w + 4), 8);
            lv_obj_set_style_pad_all(b, 0, 0);
            lv_obj_set_style_border_width(b, k == s_tab ? 3 : 0, 0);
            lv_obj_set_style_border_color(b, theme::accent(), 0);
            if (sym) lv_obj_align(symbol(b, plane ? SYM_WALK : SYM_BOUNTY, k == s_tab ? theme::accent() : theme::text_dim(), true),
                                  LV_ALIGN_LEFT_MID, plane ? 0 : 5, 0);
            lv_obj_t *l = theme::label(b, plane ? PLANE_CARDS[g.plane(k)].name : g.bounty() < 0 ? "Bounty" : BOUNTY_CARDS[g.bounty()].name, w < 125 ? &lv_font_montserrat_12 : &lv_font_montserrat_14, k == s_tab ? theme::text() : theme::text_dim());
            lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
            lv_obj_set_width(l, w - (sym ? 32 : 10));
            lv_obj_set_style_max_height(l, 36, 0);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_align(l, LV_ALIGN_CENTER, sym ? 12 : 0, 0);
        }
    }
}

static void build_plane()
{
    const Game &g = session_game();
    const int count = g.planes_in_play();
    const int card = g.plane(s_tab);
    if (card < 0) return;
    char w[64];
    world(PLANE_CARDS[card], w, sizeof w);
    top(PLANE_CARDS[card].name, w);

    const int sp = plane_special(card);
    const char *extra = sp == PLANE_ADD ? (count < PLANES_MAX ? "Chaos: add the next plane" : nullptr)
                      : sp == PLANE_BOTTOM_1 ? "Chaos: see the top card" : sp == PLANE_BOTTOM_3 ? "Chaos: reveal three cards"
                      : sp == PLANE_BOTTOM_PLANE ? "Chaos: reveal the next plane" : nullptr;
    card_text(new_list(s_page, s_top, 406 - s_top), card, extra);

    if (sp == PLANE_MERGE) foot(SYM_WALK, "Planeswalk", "To the next two planes", 8, 304, true, step_cb, PLANE_MERGE);
    else if (sp == PLANE_PICK) foot(SYM_WALK, "Reveal five planes", "Pick the one to go to", 8, 304, true, reveal_cb);
    else if (plane_is_phenomenon(card)) foot(SYM_WALK, "Planeswalk", "Go on to the next plane", 8, 304, true, step_cb, PLANE_WALK);
    else {
        s_cost = ui_planar_cost();
        char cost[16] = "Free";
        if (s_cost) snprintf(cost, sizeof cost, "%d mana", s_cost);
        // Without the turn tracker nothing says when a new turn begins.
        const bool reset = s_cost && !turns_run();
        if (reset) {
            foot(SYM_CHAOS, "Roll", cost, 8, 104, true, roll_cb);
            foot(nullptr, "Reset", "cost", 118, 64, false, reset_cb);
        } else foot(SYM_CHAOS, "Roll planar die", cost, 8, 172, true, roll_cb);
        foot(SYM_WALK, "Planeswalk", nullptr, 188, 124, false, step_cb, PLANE_WALK);
    }
}

// Cards from the top of the deck, for the few cards that ask for it.
static void build_reveal()
{
    const Game &g = session_game();
    const int sp = plane_special(g.plane(s_tab));
    uint8_t card[5];
    const bool five = sp == PLANE_PICK;
    const int n = g.plane_reveal(five ? 5 : sp == PLANE_BOTTOM_3 ? 3 : 1, five || sp == PLANE_BOTTOM_PLANE, card, 5);
    if (s_view == V_PICK && s_pick < n) {
        head(PLANE_CARDS[card[s_pick]]);
        card_text(new_list(s_page, 62, 344), card[s_pick], nullptr);
        foot(SYM_WALK, "Planeswalk here", "The others go to the bottom", 8, 304, true, step_cb, PLANE_PICK + s_pick);
        return;
    }
    if (sp == PLANE_BOTTOM_1 && n) {
        head(PLANE_CARDS[card[0]]);
        card_text(new_list(s_page, 62, 344), card[0], nullptr);
        foot(nullptr, "Keep on top", nullptr, 8, 148, true, back_cb);
        foot(nullptr, "Put on bottom", nullptr, 164, 148, false, step_cb, PLANE_BOTTOM_1);
        return;
    }
    lv_obj_align(theme::label(s_page, five ? "Pick a plane" : n == 1 ? "The next plane" : "The next cards", &lv_font_montserrat_20, theme::text()), LV_ALIGN_TOP_MID, 24, 18);
    lv_obj_t *list = new_list(s_page, 62, five ? 410 : 344);
    for (int i = 0; i < n; i++) {
        const PlaneCard &c = PLANE_CARDS[card[i]];
        if (five) {
            lv_obj_t *b = theme::button(list, nullptr, 304, 62, pick_cb, (void *)(uintptr_t)i);
            lv_obj_set_style_pad_all(b, 0, 0);
            lv_obj_align(theme::label(b, c.name, &lv_font_montserrat_16, theme::text()), LV_ALIGN_LEFT_MID, 12, -10);
            lv_obj_align(theme::label(b, c.world, &font_plane_14, theme::text_dim()), LV_ALIGN_LEFT_MID, 12, 11);
            lv_obj_align(theme::label(b, LV_SYMBOL_RIGHT, &lv_font_montserrat_16, theme::text_dim()), LV_ALIGN_RIGHT_MID, -10, 0);
            continue;
        }
        lv_obj_t *b = box(list, c.chaos[0] ? theme::accent() : quiet_frame());
        theme::label(b, c.name, &lv_font_montserrat_16, theme::text());
        lv_obj_t *l = theme::label(b, c.chaos[0] ? c.chaos : "A phenomenon: no chaos ability", &font_plane_16, c.chaos[0] ? theme::text() : theme::text_dim());
        lv_obj_set_width(l, 282);
        lv_obj_set_pos(l, 0, 24);
    }
    if (!five) foot(nullptr, "Put on the bottom", "When the chaos abilities are done", 8, 304, true, step_cb, sp);
}

// ---------------------------------------------------------------- the bounty

static lv_obj_t *line_box(int x, int y, int w, int h, bool now)
{
    lv_obj_t *r = box(s_page, now ? theme::accent() : quiet_frame());
    lv_obj_set_size(r, w, h);
    lv_obj_set_pos(r, x, y);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_set_style_border_width(r, now ? 3 : 1, 0);
    if (now) lv_obj_set_style_bg_color(r, lv_color_mix(theme::accent(), theme::surface(), 90), 0);
    return r;
}

static void caption(const char *t, int y) { lv_obj_set_pos(theme::label(s_page, t, &lv_font_montserrat_14, theme::text_dim()), 12, y); }

static void player_dot(lv_obj_t *r, int who)
{
    lv_obj_t *d = lv_obj_create(r);
    theme::plain(d);
    lv_obj_set_size(d, 14, 14);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(d, theme::player(session_game().player(who).color), 0);
    lv_obj_align(d, LV_ALIGN_LEFT_MID, 10, 0);
}

static void player_name(lv_obj_t *l, int w)
{
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, w, lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
}

static void build_claimed()
{
    const Game &g = session_game();
    const State &st = g.state();
    const int n = g.num_players(), cols = n > 4 ? 2 : 1, w = cols > 1 ? 148 : 304;
    char t[48];
    lv_obj_t *b = box(s_page, theme::accent());
    lv_obj_set_size(b, 304, 82);
    lv_obj_set_pos(b, 8, s_top);
    lv_obj_align(symbol(b, SYM_BOUNTY, theme::accent()), LV_ALIGN_LEFT_MID, 4, 0);
    snprintf(t, sizeof t, "%s collects", g.player(st.bounty_by).name);
    lv_obj_align(theme::label(b, t, &lv_font_montserrat_16, theme::text_dim()), LV_ALIGN_LEFT_MID, 46, -13);
    lv_obj_align(theme::label(b, BOUNTY_REWARDS[st.bounty_level - 1], &lv_font_montserrat_18, theme::text()), LV_ALIGN_LEFT_MID, 46, 12);
    caption("BOUNTIES CLAIMED", s_top + 96);
    for (int i = 0; i < n; i++) {
        lv_obj_t *r = line_box(8 + i % cols * 156, s_top + 118 + i / cols * 44, w, 40, false);
        player_dot(r, i);
        lv_obj_t *l = theme::label(r, g.player(i).name, cols > 1 ? &lv_font_montserrat_14 : &lv_font_montserrat_16, theme::text());
        player_name(l, cols > 1 ? 74 : 130);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 32, 0);
        const int won = st.bounties_won[i];
        if (!won) continue;
        if (cols == 1 && won <= 5) {
            for (int k = 0; k < won; k++) lv_obj_align(theme::label(r, ICON_STAR, &font_icons_16, theme::accent()), LV_ALIGN_RIGHT_MID, -10 - k * 22, 0);
            continue;
        }
        snprintf(t, sizeof t, "%d", won);
        lv_obj_align(theme::label(r, ICON_STAR, &font_icons_16, theme::accent()), LV_ALIGN_RIGHT_MID, won > 9 ? -26 : -18, 0);
        lv_obj_align(theme::label(r, t, &lv_font_montserrat_14, theme::text()), LV_ALIGN_RIGHT_MID, -6, 0);
    }
    if (turns_run() && s_top < 100) lv_obj_align(theme::label(s_page, "The next one shows up next turn.", &font_plane_14, theme::text_dim()), LV_ALIGN_TOP_MID, 0, 374);
    foot(nullptr, "Show the next bounty now", nullptr, 8, 304, false, bounty_next_cb);
}

static void build_bounty()
{
    const Game &g = session_game();
    const State &st = g.state();
    char t[96];
    if (st.bounty == BOUNTY_OFFERED) snprintf(t, sizeof t, "Bounty \xE2\x80\xA2 Level %d of %d", st.bounty_level, BOUNTY_LEVELS);
    else snprintf(t, sizeof t, st.bounty == BOUNTY_WAITING ? "Not started" : "Claimed");
    top(g.bounty() < 0 ? "Bounty" : BOUNTY_CARDS[g.bounty()].name, t);
    if (st.bounty == BOUNTY_CLAIMED) { build_claimed(); return; }
    const int gap = s_top < 100 ? 40 : 37;   // the reward lines, closer together below the tabs
    lv_obj_t *b = box(s_page, quiet_frame());
    lv_obj_set_pos(b, 8, s_top);
    if (st.bounty == BOUNTY_WAITING) {
        if (turns_run() && g.round() < BOUNTY_FIRST_ROUND)
            snprintf(t, sizeof t, "The first bounty shows up as turn %d begins.\n\nThis is turn %d.", BOUNTY_FIRST_ROUND, g.round());
        else snprintf(t, sizeof t, turns_run() ? "The first bounty shows up as the next turn begins." : "The first bounty shows up as the starting player's third turn begins.");
        wrap(theme::label(b, t, &font_plane_18, theme::text()), 282);
        foot(SYM_BOUNTY, "Show the first bounty now", nullptr, 8, 304, !turns_run(), bounty_next_cb);
        return;
    }
    lv_obj_t *l = theme::label(b, BOUNTY_CARDS[g.bounty()].text, &font_plane_18, theme::text());
    lv_obj_set_style_text_line_space(l, 2, 0);
    static const lv_font_t *const F[] = {&font_plane_18, &font_plane_16, &font_plane_14};
    for (const lv_font_t *f : F) {
        lv_obj_set_style_text_font(l, f, 0);
        wrap(l, 282);
        lv_obj_update_layout(b);
        if (lv_obj_get_height(b) <= 371 - s_top - 4 * gap) break;
    }
    int y = s_top + lv_obj_get_height(b) + (s_top < 100 ? 10 : 6);
    caption("REWARD", y);
    y += 21;
    for (int k = 0; k < BOUNTY_LEVELS; k++) {
        const bool now = k + 1 == st.bounty_level;
        lv_obj_t *r = line_box(8, y + k * gap, 304, gap - 4, now);
        snprintf(t, sizeof t, "%d", k + 1);
        lv_obj_align(theme::label(r, t, &lv_font_montserrat_16, now ? theme::text() : theme::text_dim()), LV_ALIGN_LEFT_MID, now ? 10 : 12, 0);
        lv_obj_align(theme::label(r, BOUNTY_REWARDS[k], &lv_font_montserrat_16, now ? theme::text() : theme::text_dim()), LV_ALIGN_LEFT_MID, now ? 36 : 38, 0);
    }
    if (turns_run()) {
        snprintf(t, sizeof t, "For %s, at the end step", ui_side_name(g.turn_player()));
        foot(SYM_BOUNTY, "Claim", t, 8, 304, true, claim_cb);
    } else if (st.bounty_level == BOUNTY_LEVELS) foot(SYM_BOUNTY, "Claim", nullptr, 8, 304, true, claim_cb);
    else {                            // without the turn tracker nothing says when a new turn begins
        foot(SYM_BOUNTY, "Claim", nullptr, 8, 148, true, claim_cb);
        foot(nullptr, "Unclaimed", "Next turn", 164, 148, false, bounty_next_cb);
    }
}

// ---------------------------------------------------------------- the schemes

static void build_schemes()
{
    const Game &g = session_game();
    const State &st = g.state();
    const bool tracker = session_settings().turns & TURNS_ON;
    const bool one = s_view == V_SCHEME;       // an ongoing one, tapped in the list
    const int pos = one ? s_pick : st.scheme_now, card = g.scheme_at(pos);
    int held = -1;
    for (int k = 0; k < st.schemes_held; k++) if (st.scheme_held[k] == pos) held = k;
    char t[64];
    if (card < 0) snprintf(t, sizeof t, st.scheme_pos ? "Abandoned" : "Not started");
    else snprintf(t, sizeof t, "%s \xE2\x80\xA2 %s", SCHEME_CARDS[card].ongoing ? "Ongoing scheme" : "Scheme", ui_side_name(held < 0 ? st.scheme_by : st.scheme_held_by[held]));
    if (one) { head(SCHEME_CARDS[card].name, t); s_top = 62; }
    else top(card < 0 ? "Schemes" : SCHEME_CARDS[card].name, t);

    lv_obj_t *list = new_list(s_page, s_top, 406 - s_top);
    lv_obj_t *l = theme::label(box(list, held < 0 ? quiet_frame() : theme::accent()),
                               card >= 0 ? SCHEME_CARDS[card].text : g.arch() >= 0 ? tracker ? "A scheme shows up as each of the archenemy's turns begins, for their first main phase."
                                                                                        : "Tap Next scheme as the archenemy's first main phase begins."
                               : !tracker ? "Tap Next scheme as a player's first main phase begins."
                               : "A scheme shows up as each turn begins. It is for the player whose turn it is, in their first main phase.", &font_plane_18, theme::text());
    lv_obj_set_style_text_line_space(l, 2, 0);
    bool any = false;
    for (int k = 0; !one && k < st.schemes_held; k++) {
        const int who = st.scheme_held_by[k];
        if (k == held || g.is_out(who)) continue;   // a player who is out takes theirs along
        if (!any) theme::label(list, "ONGOING", &lv_font_montserrat_14, theme::text_dim());
        any = true;
        lv_obj_t *r = theme::button(list, nullptr, 304, 40, ongoing_cb, (void *)(uintptr_t)st.scheme_held[k]);
        lv_obj_set_style_pad_all(r, 0, 0);
        player_dot(r, who);
        lv_obj_t *n = theme::label(r, SCHEME_CARDS[g.scheme_at(st.scheme_held[k])].name, &lv_font_montserrat_16, theme::text());
        lv_point_t sz;
        lv_txt_get_size(&sz, lv_label_get_text(n), &lv_font_montserrat_16, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (sz.x > 240) lv_obj_set_style_text_font(n, &lv_font_montserrat_14, 0);
        player_name(n, 240);
        lv_obj_align(n, LV_ALIGN_LEFT_MID, 32, 0);
        lv_obj_align(theme::label(r, LV_SYMBOL_RIGHT, &lv_font_montserrat_16, theme::text_dim()), LV_ALIGN_RIGHT_MID, -10, 0);
    }
    if (any) lv_obj_set_style_pad_row(list, 5, 0);
    static const lv_font_t *const F[] = {&font_plane_18, &font_plane_16, &font_plane_14};
    for (const lv_font_t *f : F) {
        lv_obj_set_style_text_font(l, f, 0);
        wrap(l, 282);
        lv_obj_update_layout(list);
        if (lv_obj_get_scroll_bottom(list) <= 0) break;
    }

    if (one) { foot(nullptr, "Abandon", "When the card says so", 8, 304, true, abandon_cb, pos); return; }
    const bool run = turns_run();
    if (held >= 0) foot(nullptr, "Abandon", nullptr, 8, 100, false, abandon_cb, pos);
    const int x = held >= 0 ? 114 : 8, w = 312 - x;
    if (run) foot(SYM_SCHEME, held >= 0 ? "Set another" : "Set another in motion", "If a card says so", x, w, false, scheme_next_cb);
    else foot(SYM_SCHEME, "Next scheme", g.arch() >= 0 ? "As the archenemy's turn begins" : "Asks whose turn it is", x, w, !tracker, scheme_next_cb);
}

static void build_who()
{
    const Game &g = session_game();
    if (s_kind == K_SCHEME) head("Whose turn is it?", "They set a scheme in motion");
    else if (g.bounty() < 0) return;
    else head("Who claimed it?", BOUNTY_CARDS[g.bounty()].name);
    const int n = g.num_players(), cols = n > 4 ? 2 : 1, w = cols > 1 ? 148 : 304;
    for (int i = 0, k = 0; i < n; i++) {
        if (g.teams() && (s_kind == K_SCHEME ? g.lead(i) != i : turns_run() && !g.has_turn(i))) continue;   // teams, or the players of the one whose turn it is
        lv_obj_t *b = theme::button(s_page, nullptr, w, 72, who_cb, (void *)(intptr_t)i);
        lv_obj_set_pos(b, 8 + k % cols * 156, 66 + k / cols * 80);
        k++;
        const lv_color_t c = theme::player(g.player(i).color);
        theme::fill(b, c);
        lv_obj_center(theme::label(b, s_kind == K_SCHEME ? ui_side_name(i) : g.player(i).name, cols > 1 ? &lv_font_montserrat_18 : &lv_font_montserrat_20, theme::outline() ? theme::text() : theme::on(c)));
    }
}

static void build()
{
    die_gone();
    if (s_tab >= tab_count()) s_tab = 0;
    s_kind = kind_of(s_tab);
    const bool first = !s_page;
    lv_obj_t *old = s_page;
    s_undo = nullptr;
    s_page = new_page(nullptr, back_cb);
    if (s_view == V_WHO) build_who();
    else if (s_kind == K_SCHEME) build_schemes();
    else if (s_kind == K_BOUNTY) build_bounty();
    else if (s_view == V_PLANE) build_plane();
    else build_reveal();
    if (undo_room()) {
        s_undo = theme::button(s_page, ICON_UNDO, 44, 44, undo_cb, nullptr);
        lv_obj_set_style_text_font(lv_obj_get_child(s_undo, 0), &font_icons_16, 0);
        lv_obj_align(s_undo, LV_ALIGN_TOP_RIGHT, -8, 8);
    }
    if (old) lv_obj_del_async(old);   // may be in one of its buttons
    if (first) ui_menu_cover();
}

// ---------------------------------------------------------------- "New plane", "New bounty", "Scheme of ..."

static void news_gone()
{
    if (!s_news) return;
    lv_obj_add_flag(s_news, LV_OBJ_FLAG_HIDDEN);
    ui_rot_dirty(s_news);
    lv_obj_del_async(s_news);
    s_news = nullptr;
}

static Kind    s_news_kind;
static uint8_t s_news_more;            // bit per Kind still to come: a new turn can bring several
static bool    s_news_first;           // the first plane

static void news_cb(lv_event_t *)
{
    const Kind kind = s_news_kind;
    ui_sound_click();
    ui_planes_open();
    if (s_page && s_kind != kind) { s_tab = (uint8_t)tab_of(kind); build(); }
}

static void news_next()
{
    news_gone();
    if (!s_news_more) return;
    const Game &g = session_game();
    const Kind kind = s_news_more & 1 << K_PLANE ? K_PLANE : s_news_more & 1 << K_SCHEME ? K_SCHEME : K_BOUNTY;
    s_news_more &= (uint8_t)~(1 << kind);
    const bool bounty = kind == K_BOUNTY, first = s_news_first;
    const int card = kind == K_SCHEME ? g.scheme() : bounty ? g.bounty() : g.plane(0);
    if (card < 0) return;
    char t[40];
    if (kind == K_SCHEME) snprintf(t, sizeof t, "Scheme of %s", ui_side_name(g.state().scheme_by));
    else snprintf(t, sizeof t, "%s", bounty ? "New bounty" : first ? "First plane" : plane_is_phenomenon(card) ? "Phenomenon" : g.planes_in_play() > 1 ? "New planes" : "New plane");
    s_news_kind = kind;
    lv_obj_t *const base = ui_game_base();     // horizontal solo view: turned with the game screen
    s_news = lv_btn_create(base ? base : lv_layer_top());
    lv_obj_add_event_cb(s_news, [](lv_event_t *e) {   // the game screen was built again
        if (lv_event_get_target(e) == s_news) { s_news = nullptr; s_news_more = 0; }
    }, LV_EVENT_DELETE, nullptr);
    theme::no_press_anim(s_news);
    lv_obj_set_size(s_news, 280, 56);
    lv_obj_align(s_news, LV_ALIGN_TOP_MID, 0, base ? 10 : 46);
    lv_obj_set_style_radius(s_news, theme::rad(14), 0);
    lv_obj_set_style_bg_color(s_news, theme::surface(), 0);
    lv_obj_set_style_border_width(s_news, 3, 0);
    lv_obj_set_style_border_color(s_news, theme::accent(), 0);
    lv_obj_set_style_shadow_width(s_news, 0, 0);
    lv_obj_set_style_pad_all(s_news, 6, 0);
    lv_obj_add_event_cb(s_news, news_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_align(symbol(s_news, bounty ? SYM_BOUNTY : kind == K_SCHEME ? SYM_SCHEME : SYM_WALK, theme::accent()), LV_ALIGN_LEFT_MID, bounty ? 0 : 2, 0);
    lv_obj_align(theme::label(s_news, t, &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_TOP_LEFT, 36, 0);
    lv_obj_t *l = theme::label(s_news, bounty ? BOUNTY_CARDS[card].name : kind == K_SCHEME ? SCHEME_CARDS[card].name : PLANE_CARDS[card].name, &font_plane_16, theme::text());
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, 226, 20);
    lv_obj_align(l, LV_ALIGN_BOTTOM_LEFT, 36, 0);
    ui_rot_dirty(s_news);
    s_news_until = lv_tick_get() + (s_news_more ? NEWS_NEXT_MS : NEWS_MS);
    ui_dim_wake();
}

void ui_planes_tick()
{
    const bool busy = ui_menu_is_open() || ui_title_is_open() || ui_start_is_open() || ui_pick_is_open() || ui_match_is_open() || ui_people_asks() || ui_kingdom_is_open() || link_waiting();
    if (s_news && busy) { news_gone(); s_news_more = 0; }
    else if (s_news && (int32_t)(s_news_until - lv_tick_get()) <= 0) news_next();
    if (s_page) {
        if (!any_cards()) { ui_planes_close(); return; }
        if (s_undo && !can_undo() && !s_dim) build();   // the name gets its room back
        return;
    }
    const Seen now = look();
    if (s_seen_ok && now == s_seen) return;
    if (busy && s_seen_ok) return;    // later
    const bool first = now.game != s_seen.game || !s_seen.sets, moved = memcmp(now.now, s_seen.now, sizeof now.now);
    const bool bounty = now.bounty == BOUNTY_OFFERED && (now.game != s_seen.game || s_seen.bounty != BOUNTY_OFFERED || now.bounty_pos != s_seen.bounty_pos);
    uint8_t what = 0;
    if (bounty && (s_seen.bounty != BOUNTY_CLAIMED || now.bounty_pos != s_seen.bounty_pos)) what |= 1 << K_BOUNTY;   // not when a claim was taken back
    if (now.sets && (first || moved)) what |= 1 << K_PLANE;
    if (now.scheme_now != SCHEME_NONE && (now.game != s_seen.game || (now.scheme_pos != s_seen.scheme_pos && now.turn >= s_seen.turn))) what |= 1 << K_SCHEME;   // not when a turn was taken back
    if (s_seen_ok && what) {
        s_news_more |= what;
        s_news_first = first;
        news_next();
    } else if (!any_cards()) news_gone();
    s_seen = now;
    s_seen_ok = true;
}

// ---------------------------------------------------------------- open, close

void ui_planes_refresh()
{
    if (!s_page) return;
    const Game &g = session_game();
    if (!any_cards()) { ui_planes_close(); return; }
    const Seen now = look();
    const uint32_t turn = (uint32_t)g.turn() * MAX_PLAYERS + (uint32_t)(g.turn_player() + 1);
    if (now == s_seen && turn == s_turn) { ui_menu_cover(); return; }
    if (!(now == s_seen)) s_view = V_PLANE;
    if (s_kind != K_PLANE || !now.same_planes(s_seen)) s_tab = (uint8_t)tab_of(s_kind);   // the bounty or schemes stay open
    s_chaos = -1;
    s_seen = now;
    s_turn = turn;
    build();
    ui_menu_cover();
}

void ui_planes_open()
{
    const Game &g = session_game();
    if (s_page || !any_cards()) return;
    ui_player_panel_close();
    news_gone();
    const Seen now = look();
    if (!(now == s_seen)) s_chaos = -1;
    s_seen = now;
    s_seen_ok = true;
    s_turn = (uint32_t)g.turn() * MAX_PLAYERS + (uint32_t)(g.turn_player() + 1);
    s_view = V_PLANE;
    s_news_more = 0;
    s_tab = (uint8_t)tab_of(g.archenemy() ? K_SCHEME : K_PLANE);   // the button has its symbol
    build();
}

void ui_planes_close()
{
    news_gone();
    if (!s_page) return;
    die_gone();
    lv_obj_del_async(s_page);
    s_page = s_undo = nullptr;
    s_chaos = -1;
    ui_menu_uncover();
}

bool ui_planes_is_open() { return s_page; }

// ---------------------------------------------------------------- card sets

static lv_obj_t *s_sets, *s_sets_lbl;
static void (*s_sets_done)();
static bool s_sets_schemes;          // of the scheme deck, else of the plane deck

static int     sets_n() { return s_sets_schemes ? SCHEME_SETS : PLANE_SETS; }
static uint8_t sets_on() { return s_sets_schemes ? session_scheme_sets() : session_plane_sets(); }
static int     set_size(int i) { return s_sets_schemes ? scheme_set_size(i) : plane_set_size(i); }

static void sets_count()
{
    int n = 0;
    for (int i = 0; i < sets_n(); i++) if (sets_on() >> i & 1) n += set_size(i);
    lv_label_set_text_fmt(s_sets_lbl, "%d cards in the deck", n);
}

static void sets_back_cb(lv_event_t *)
{
    ui_sound_click();
    lv_obj_del_async(s_sets);
    s_sets = nullptr;
    if (s_sets_done) s_sets_done();
}

static void set_cb(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target(e);
    const uint8_t bit = (uint8_t)(1 << (int)(uintptr_t)lv_event_get_user_data(e));
    const bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    const uint8_t sets = on ? sets_on() | bit : sets_on() & ~bit;
    if (!sets) {                      // one has to stay on
        lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_label_set_text(s_sets_lbl, "At least one set stays on");
        ui_sound_down();
        return;
    }
    if (s_sets_schemes) session_set_scheme_sets(sets);
    else session_set_plane_sets(sets);
    sets_count();
    ui_sound_click();
}

static void sets_open(bool schemes, void (*done)())
{
    if (s_sets) return;
    s_sets_schemes = schemes;
    s_sets_done = done;
    s_sets = new_page(schemes ? "Scheme card sets" : "Plane card sets", sets_back_cb);
    s_sets_lbl = theme::label(s_sets, "", &lv_font_montserrat_14, theme::text_dim());
    lv_obj_set_pos(s_sets_lbl, 10, 64);
    sets_count();
    for (int i = 0; i < sets_n(); i++) {
        lv_obj_t *r = box(s_sets, quiet_frame());
        lv_obj_set_size(r, 304, 56);
        lv_obj_set_pos(r, 8, 88 + i * 64);
        lv_obj_align(theme::label(r, schemes ? SCHEME_SET_NAMES[i] : PLANE_SET_NAMES[i], &lv_font_montserrat_16, theme::text()), LV_ALIGN_LEFT_MID, 2, -9);
        char t[16];
        snprintf(t, sizeof t, "%d cards", set_size(i));
        lv_obj_align(theme::label(r, t, &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_LEFT_MID, 2, 11);
        lv_obj_t *sw = lv_switch_create(r);
        touch_guard(sw);
        lv_obj_set_size(sw, 56, 30);
        lv_obj_set_style_bg_color(sw, theme::accent(), LV_PART_INDICATOR | LV_STATE_CHECKED);
        if (sets_on() >> i & 1) lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_add_event_cb(sw, set_cb, LV_EVENT_VALUE_CHANGED, (void *)(uintptr_t)i);
    }
}

void ui_plane_sets_open(void (*done)()) { sets_open(false, done); }
void ui_scheme_sets_open(void (*done)()) { sets_open(true, done); }
