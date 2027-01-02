// Link boards screens (Menu > Settings > Device > Link boards) and running
// the link. What the game screen shows is net_status.cpp; the link itself is net/link.cpp.
#include "ui.h"
#include "theme.h"
#include "touch_guard.h"
#include "../game/session.h"
#include "../net/link.h"
#include "../version.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

using namespace game;

enum Page : uint8_t { PG_NONE, PG_START, PG_HOST, PG_JOIN, PG_SEAT, PG_JOINED, PG_LOBBY, PG_WAIT };
static lv_obj_t *s_root, *s_body;   // full-screen page (join, pick players) and what is being filled
static lv_obj_t *s_tab;             // Menu > Settings > Sync tab while it exists
static Page      s_page = PG_NONE;
static uint8_t   s_pick_code;          // game picked on the Join page
static uint8_t   s_pick_mask;          // "pick this board's players" selection
enum Pick : uint8_t { PK_MENU, PK_FOCUS, PK_LIST };
static Pick      s_pick;               // PG_SEAT step: the choices, the one player for Focus mode, or up to four players
static bool      s_keep;               // hosting the game that was on: Start game keeps its scores

static void show(Page p);

// ---------------------------------------------------------------- helpers

static void close_cb(lv_event_t *) { ui_sound_click(); ui_link_close(); ui_menu_close(); }

static void back_cb(lv_event_t *)
{
    ui_sound_click();
    switch (s_page) {
    case PG_JOIN: link_stop(); show(PG_START); break;
    case PG_SEAT:
        if (s_pick != PK_MENU) { s_pick = PK_MENU; show(PG_SEAT); break; }   // back to the choices
        if (link_status() == LinkStatus::Hosting) show(link_started() ? PG_HOST : PG_LOBBY);
        else if (link_waiting()) show(PG_WAIT);
        else if (link_is_client()) show(PG_JOINED);
        else show(PG_JOIN);
        break;
    case PG_LOBBY: link_lobby_open(false); ui_link_close(); if (s_tab) show(PG_HOST); break;
    default: ui_link_close(); break;   // back to the menu
    }
}

static bool in_tab() { return s_tab && s_body == s_tab; }

// Status pages (not linked, hosting, joined) fill the Sync tab; joining
// (games found, picking players) opens full screen over the menu.
static lv_obj_t *page(const char *title)
{
    bool status = s_page == PG_START || s_page == PG_HOST || s_page == PG_JOINED;
    if (status && s_tab) {
        if (s_root) { lv_obj_del(s_root); s_root = nullptr; }
        lv_obj_clean(s_tab);
        s_body = s_tab;
        return s_tab;
    }
    if (s_root) lv_obj_del(s_root);
    s_root = lv_obj_create(lv_layer_top());
    theme::plain(s_root);
    lv_obj_set_size(s_root, 320, 480);
    lv_obj_set_style_bg_color(s_root, theme::surface(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    theme::trim(s_root);
    theme::no_gloss(s_root);
    lv_obj_t *head = lv_obj_create(s_root);
    theme::plain(head);
    lv_obj_set_size(head, 320, 48);
    lv_obj_t *b = theme::button(head, LV_SYMBOL_LEFT, 52, 38, back_cb, nullptr);
    lv_obj_align(b, LV_ALIGN_LEFT_MID, 6, 0);
    lv_obj_t *t = theme::label(head, title, &lv_font_montserrat_20, theme::text());
    lv_obj_align(t, LV_ALIGN_CENTER, 0, 0);
    lv_obj_t *x = theme::button(head, LV_SYMBOL_CLOSE, 52, 38, close_cb, nullptr);
    lv_obj_align(x, LV_ALIGN_RIGHT_MID, -6, 0);

    s_body = lv_obj_create(s_root);
    theme::plain(s_body);
    lv_obj_set_size(s_body, 320, 432);
    lv_obj_set_pos(s_body, 0, 48);
    lv_obj_set_style_pad_all(s_body, 10, 0);
    lv_obj_set_style_pad_row(s_body, 8, 0);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(s_body, LV_DIR_VER);
    theme::scroll_page(s_body);
    return s_body;
}

static lv_obj_t *text(lv_obj_t *p, const char *t, const lv_font_t *f, lv_color_t c)
{
    lv_obj_t *l = theme::label(p, t, f, c);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, lv_pct(100));
    return l;
}

static void section(lv_obj_t *p, const char *t)
{
    lv_obj_t *l = theme::label(p, t, &lv_font_montserrat_14, theme::text_dim());
    lv_obj_set_style_pad_top(l, 6, 0);
}

// Tall button: big symbol on the left, title and a smaller line beside it.
static lv_obj_t *big_btn(lv_obj_t *p, const char *icon, const char *title, const char *sub, int h, bool accent,
                         lv_event_cb_t cb, void *user = nullptr)
{
    // Icon, then title over subtitle, centered as a block; grows to fit the text.
    lv_obj_t *b = theme::button(p, nullptr, lv_pct(100), LV_SIZE_CONTENT, cb, user);
    lv_obj_set_style_min_height(b, h, 0);
    lv_obj_set_style_pad_ver(b, 10, 0);
    lv_obj_set_style_pad_hor(b, 12, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(b, 12, 0);
    if (accent) theme::set_fill(b, theme::accent());
    lv_color_t tc = accent ? theme::on(theme::accent()) : theme::text();
    lv_obj_t *l = theme::label(b, icon, &lv_font_montserrat_32, tc);
    lv_obj_set_width(l, 38);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *col = lv_obj_create(b);
    theme::plain(col);
    lv_obj_clear_flag(col, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(col, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(col, 2, 0);
    theme::label(col, title, &lv_font_montserrat_22, tc);
    l = theme::label(col, sub, &lv_font_montserrat_14, tc);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_opa(l, LV_OPA_80, 0);
    lv_obj_update_layout(b);
    if (lv_obj_get_height(b) <= h) lv_obj_set_height(b, h);   // a fixed height centers short text; it stays at the top otherwise
    return b;
}

// Theme number fonts sit at different heights in their line: shift the label so
// the digits themselves are centered on the line it is aligned to.
static int digits_dy(const lv_font_t *f)
{
    lv_font_glyph_dsc_t g;
    int lh = lv_font_get_line_height(f);
    int bh = lv_font_get_glyph_dsc(f, &g, '0', 0) ? g.box_h : lh;
    return theme::digit_bottom_gap(f) + bh / 2 - lh / 2;
}

// Theme number font for a table code: the biggest that fits w x h (digits),
// so wide or tall theme fonts (Arcade) come out the same size as the others.
static const lv_font_t *code_font(int px, int w, int h)
{
    static const int SIZES[] = {64, 48, 40, 36, 32, 28, 24};
    for (int sz : SIZES) {
        if (sz > px) continue;
        const lv_font_t *f = theme::num_font(sz);
        lv_point_t d;
        lv_txt_get_size(&d, "88", f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_font_glyph_dsc_t g;
        int gh = lv_font_get_glyph_dsc(f, &g, '0', 0) ? g.box_h : d.y;
        if (d.x <= w && gh <= h) return f;
    }
    return theme::num_font(24);
}

// Full-width button with a smaller label, so long text keeps a margin.
static lv_obj_t *wide_btn(lv_obj_t *p, const char *txt, lv_event_cb_t cb)
{
    lv_obj_t *b = theme::button(p, txt, lv_pct(100), 44, cb, nullptr);
    lv_obj_t *l = lv_obj_get_child(b, 0);
    if (l) lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    return b;
}

static lv_obj_t *card(lv_obj_t *p, int h)
{
    lv_obj_t *c = lv_obj_create(p);
    theme::plain(c);
    lv_obj_set_size(c, lv_pct(100), h);
    lv_obj_set_style_bg_color(c, theme::surface_hi(), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(c, theme::rad(10), 0);
    theme::trim(c);
    return c;
}

static lv_obj_t *dot(lv_obj_t *p, lv_color_t c, int s)
{
    lv_obj_t *d = lv_obj_create(p);
    theme::plain(d);
    lv_obj_set_size(d, s, s);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(d, c, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    return d;
}

static lv_obj_t *two_buttons(lv_obj_t *p, const char *l, lv_event_cb_t lcb, const char *r, lv_event_cb_t rcb)
{
    if (in_tab()) return theme::button(p, l, lv_pct(100), 48, lcb, nullptr);   // the menu has its own close
    lv_obj_t *row = lv_obj_create(p);
    theme::plain(row);
    lv_obj_set_size(row, lv_pct(100), 48);
    lv_obj_t *a = theme::button(row, l, 150, 48, lcb, nullptr);
    lv_obj_align(a, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *b = theme::button(row, r, 130, 48, rcb, nullptr);
    theme::set_fill(b, theme::accent());
    lv_obj_align(b, LV_ALIGN_RIGHT_MID, 0, 0);
    return row;
}

static void code_card(lv_obj_t *p, const char *line1, const char *line2)
{
    lv_obj_t *c = card(p, 74);
    char code[4];
    snprintf(code, sizeof code, "%d", link_code());
    const lv_font_t *cf = code_font(48, 66, 36);
    lv_obj_t *n = theme::label(c, code, cf, theme::accent());
    lv_obj_align(n, LV_ALIGN_RIGHT_MID, -16, digits_dy(cf));
    lv_obj_update_layout(n);
    int tw = 300 - 14 - 16 - 10 - lv_obj_get_width(n);   // text left of the code, never under it
    lv_obj_t *l = theme::label(c, line1, &lv_font_montserrat_16, theme::text_dim());
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, tw);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 14, -12);
    l = theme::label(c, line2, &lv_font_montserrat_14, theme::text_dim());
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, tw);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 14, 12);
}

// ---------------------------------------------------------------- pages

static void host(bool keep)
{
    ui_sound_up();
    s_keep = keep;
    link_host_start();
    s_pick_mask = 0;
    s_pick = PK_MENU;
    show(PG_SEAT);
}
static void host_cb(lv_event_t *) { host(true); }

// Host new game: players and life total first, then like hosting the game that is on.
static void host_new() { ui_start_host([] { host(false); }); }
static void host_new_ask_cb(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_current_target(e);
    bool yes = lv_msgbox_get_active_btn(m) == 0;
    lv_msgbox_close(m);
    if (yes) host_new();
}
static void host_new_cb(lv_event_t *)
{
    ui_sound_click();
    if (ui_people_before([](void *) { host_new(); }, nullptr)) return;   // who won the one that is on?
    if (ui_game_in_progress()) ui_ask("Host new game?", "The current game is lost.", host_new_ask_cb, nullptr);
    else host_new();
}

// Hosting already: the same boards play another game.
static void again_ask_cb(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_current_target(e);
    bool yes = lv_msgbox_get_active_btn(m) == 0;
    lv_msgbox_close(m);
    if (yes) ui_start_new();
}
static void again_cb(lv_event_t *)
{
    ui_sound_click();
    if (ui_people_before([](void *) { ui_start_new(); }, nullptr)) return;
    ui_ask("Start new game?", "The current game is lost on every linked board.", again_ask_cb, nullptr);
}

static void my_players_cb(lv_event_t *) { ui_sound_click(); s_pick_mask = 0; s_pick = PK_MENU; show(PG_SEAT); }
static void join_cb(lv_event_t *) { ui_sound_click(); link_search_start(); show(PG_JOIN); }
static void done_cb(lv_event_t *) { ui_sound_click(); ui_link_close(); ui_menu_close(); }
static void stop_cb(lv_event_t *) { ui_sound_down(); link_stop(); show(PG_START); }
static void take_over_cb(lv_event_t *) { ui_sound_up(); link_take_over(); show(PG_HOST); }
static void lobby_cb(lv_event_t *) { ui_sound_click(); link_lobby_open(true); show(PG_LOBBY); }

static void sync_sw_cb(lv_event_t *e)
{
    bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    ui_sound_click();
    link_enable(on);
    lv_async_call([](void *) { show(PG_START); }, nullptr);   // this switch is rebuilt
}

// Top of the Sync tab: the switch.
static void sync_header(lv_obj_t *b)
{
    if (!in_tab()) return;
    lv_obj_t *r = lv_obj_create(b);
    theme::plain(r);
    lv_obj_set_size(r, lv_pct(100), 40);
    lv_obj_t *l = theme::label(r, LV_SYMBOL_REFRESH "  Sync", &lv_font_montserrat_18, theme::text());
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *sw = lv_switch_create(r);
    touch_guard(sw);
    lv_obj_set_size(sw, 56, 30);
    lv_obj_set_style_bg_color(sw, theme::accent(), LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (link_enabled()) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(sw, sync_sw_cb, LV_EVENT_VALUE_CHANGED, nullptr);
}

static void build_start()
{
    lv_obj_t *b = page("Link boards");
    sync_header(b);
    if (!link_enabled()) {
        text(b, "Sync is off, which saves battery. Turn it on to link boards.",
             &lv_font_montserrat_16, theme::text_dim());
        return;
    }
    text(b, "One game on up to 8 boards.\nNo Wi-Fi network needed.", &lv_font_montserrat_16, theme::text());
    big_btn(b, LV_SYMBOL_PLUS, "Host new game", "Pick players and life first", 72, true, host_new_cb);
    if (ui_game_in_progress())
        big_btn(b, LV_SYMBOL_REFRESH, "Host this game", "Others join it as it is now", 72, false, host_cb);
    big_btn(b, LV_SYMBOL_DOWNLOAD, "Join a game", "Find a board that is hosting", 72, false, join_cb);
    section(b, "STATUS");
    text(b, "Not linked", &lv_font_montserrat_18, theme::text_dim());
}

// "Player 1, Player 2" or "Whole table"; with the view name for a share.
static void share_text(char *buf, size_t n, uint8_t mask, bool self)
{
    const Game &g = session_game();
    int k = __builtin_popcount(mask);
    if (!mask || k >= g.num_players()) { snprintf(buf, n, "Whole table"); return; }
    static const char *const VIEWS[5] = {"", "Solo", "Duo", "Trio", "Quad"};
    int o = 0;
    if (k == 1 && self) o = snprintf(buf, n, "%s: ", session_settings().focus ? "Focus" : "Solo");
    else if (k > 1) o = snprintf(buf, n, "%s: ", k <= 4 ? VIEWS[k] : "");   // one player on another board: Solo or Focus isn't known here
    bool first = true;
    for (int i = 0; i < g.num_players() && o < (int)n; i++)
        if (mask & (1 << i)) {
            const char *nm = g.player(i).name;
            int num;
            char shortn[8];
            if (sscanf(nm, "Player %d", &num) == 1) { snprintf(shortn, sizeof shortn, "P%d", num); nm = shortn; }
            o += snprintf(buf + o, n - o, "%s%s", first ? "" : ", ", nm);
            first = false;
        }
}

static lv_color_t kick_red() { return lv_color_hex(0x9B1C1C); }
static void kick(uint32_t id);
static void row_kick_cb(lv_event_t *e) { kick((uint32_t)(uintptr_t)lv_event_get_user_data(e)); }

static void board_rows(lv_obj_t *b)
{
    const Game &g = session_game();
    char buf[64];
    for (int i = 0; i < link_board_count(); i++) {
        LinkBoard lb;
        if (!link_board(i, &lb)) break;
        lv_obj_t *r = card(b, 58);
        // the players' colors, then which board, then what it shows
        const bool can_kick = link_status() == LinkStatus::Hosting && !lb.self;
        const int left = can_kick ? 64 : 12;      // the kick button is there
        int x = left;
        for (int p = 0; p < g.num_players(); p++)
            if (lb.mask & (1 << p)) {
                lv_obj_t *d = dot(r, theme::player(g.player(p).color), 12);
                lv_obj_align(d, LV_ALIGN_TOP_LEFT, x, 10);
                x += 15;
            }
        if (!lb.mask) {
            lv_obj_t *l = theme::label(r, LV_SYMBOL_EYE_OPEN, &lv_font_montserrat_14, theme::text_dim());
            lv_obj_align(l, LV_ALIGN_TOP_LEFT, left, 6);
            x += 22;
        }
        bool named = lb.name[0] && strcasecmp(lb.name, "Player");
        if (named) snprintf(buf, sizeof buf, "%s%s", lb.name, lb.self ? " (this board)" : lb.host ? " (host)" : "");
        else if (lb.self) snprintf(buf, sizeof buf, "This board");
        else snprintf(buf, sizeof buf, "Board %d%s", lb.number, lb.host ? " (host)" : "");
        lv_obj_t *l = theme::label(r, buf, &lv_font_montserrat_16, theme::text());
        lv_obj_align(l, LV_ALIGN_TOP_LEFT, x + 4, 6);
        l = theme::label(r, lb.want == LINK_W_AUTO ? "Auto" : lb.want == LINK_W_CENTER ? "Spectating" : "Picked",
                         &lv_font_montserrat_14, lb.want == LINK_W_AUTO ? theme::good() : theme::text_dim());
        lv_obj_align(l, LV_ALIGN_TOP_RIGHT, -12, 8);
        if (can_kick) {
            lv_obj_t *k = theme::button(r, ICON_KICK, 46, 46, row_kick_cb, (void *)(uintptr_t)lb.id);
            theme::set_fill(k, kick_red());
            lv_obj_set_style_text_font(lv_obj_get_child(k, 0), &font_kick_38, 0);
            lv_obj_set_style_text_color(lv_obj_get_child(k, 0), lv_color_white(), 0);
            lv_obj_align(k, LV_ALIGN_LEFT_MID, 6, 0);
        }
        share_text(buf, sizeof buf, lb.mask, lb.self);
        l = theme::label(r, buf, &lv_font_montserrat_14, theme::text_dim());
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_width(l, 282 - left);
        lv_obj_align(l, LV_ALIGN_BOTTOM_LEFT, left, -6);
    }
}


static void build_host()
{
    lv_obj_t *b = page("Hosting");
    sync_header(b);
    code_card(b, "Table code", "Others pick it to join");
    char buf[48];
    snprintf(buf, sizeof buf, "BOARDS  (%d linked)", link_boards());
    section(b, buf);
    board_rows(b);
    if (!link_started()) {
        lv_obj_t *sb = theme::button(b, "Lobby: start the game", lv_pct(100), 48, lobby_cb, nullptr);
        theme::set_fill(sb, theme::accent());
    } else {
        theme::set_fill(wide_btn(b, "New game", again_cb), theme::accent());
    }
    wide_btn(b, "Change seating", my_players_cb);
    two_buttons(b, "Stop hosting", stop_cb, "Done", done_cb);
}

static void joiner_popup(const LinkVersion &host);
static void game_cb(lv_event_t *e)
{
    const LinkGame *f = link_found((int)(uintptr_t)lv_event_get_user_data(e));
    if (!f) return;
    ui_sound_click();
    if (f->version.no) {   // ask all the same, so the host hears about it
        const LinkVersion v = f->version;
        link_join(f->code, LINK_W_AUTO);
        joiner_popup(v);
        return;
    }
    s_pick_code = f->code;
    s_pick_mask = 0;
    s_pick = PK_MENU;
    show(PG_SEAT);
}

static void build_join()
{
    lv_obj_t *b = page("Join a game");
    lv_obj_t *r = lv_obj_create(b);
    theme::plain(r);
    lv_obj_set_size(r, lv_pct(100), 40);
    lv_obj_t *sp = lv_spinner_create(r, 1000, 60);
    lv_obj_set_size(sp, 30, 30);
    lv_obj_set_style_arc_width(sp, 4, 0);
    lv_obj_set_style_arc_width(sp, 4, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(sp, theme::surface_hi(), 0);
    lv_obj_set_style_arc_color(sp, theme::accent(), LV_PART_INDICATOR);
    lv_obj_align(sp, LV_ALIGN_LEFT_MID, 2, 0);
    lv_obj_t *l = theme::label(r, "Looking for games nearby...", &lv_font_montserrat_16, theme::text());
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 44, 0);
    if (!link_found_count()) {
        text(b, "On the other board, open Settings > Sync and host a game.", &lv_font_montserrat_14, theme::text_dim());
        return;
    }
    section(b, "GAMES FOUND");
    for (int i = 0; i < link_found_count(); i++) {
        const LinkGame *f = link_found(i);
        lv_obj_t *c = theme::button(b, nullptr, lv_pct(100), 78, game_cb, (void *)(uintptr_t)i);
        char buf[40];
        snprintf(buf, sizeof buf, "%d", f->code);
        const lv_font_t *cf = code_font(40, 56, 30);
        lv_obj_t *t = theme::label(c, buf, cf, theme::accent());
        lv_obj_align(t, LV_ALIGN_LEFT_MID, 10, digits_dy(cf));
        lv_obj_update_layout(t);
        const int tx = LV_MAX(74, 10 + lv_obj_get_width(t) + 14);   // wide theme digits push the text over
        if (f->format == (uint8_t)Format::Commander) snprintf(buf, sizeof buf, "Commander, %d life", f->start_life);
        else snprintf(buf, sizeof buf, "%d life", f->start_life);
        t = theme::label(c, buf, &lv_font_montserrat_18, theme::text());
        lv_obj_align(t, LV_ALIGN_TOP_LEFT, tx, 8);
        snprintf(buf, sizeof buf, "Host: %s", f->host_name);
        t = theme::label(c, buf, &lv_font_montserrat_14, theme::text_dim());
        lv_obj_align(t, LV_ALIGN_TOP_LEFT, tx, 32);
        const bool no = f->version.no;
        if (no) {
            snprintf(buf, sizeof buf, "Can't link, it has %s", f->version.text);
            t = theme::label(c, buf, &lv_font_montserrat_14, theme::bad());
            lv_obj_align(t, LV_ALIGN_TOP_LEFT, tx, 50);
            continue;
        }
        snprintf(buf, sizeof buf, "%d player%s, %d board%s linked", f->num_players, f->num_players == 1 ? "" : "s",
                 f->boards, f->boards == 1 ? "" : "s");
        t = theme::label(c, buf, &lv_font_montserrat_14, theme::text_dim());
        lv_obj_align(t, LV_ALIGN_TOP_LEFT, tx, 50);
    }
    text(b, "Pick the code shown on the host board.", &lv_font_montserrat_14, theme::text_dim());
}


// The player picker: while joining it picks for the game found; once
// hosting or joined it changes this board's players.
static bool picking_own() { return link_status() == LinkStatus::Hosting || link_is_client(); }

static uint32_t s_seat_then;      // host: this board waits for the seating that is being picked

static void choose(uint8_t want, uint8_t mask)
{
    ui_sound_up();
    if (picking_own()) link_set_players(want, mask);
    else link_join(s_pick_code, want, mask);
    link_admit(s_seat_then);
    s_seat_then = 0;
    if (link_status() == LinkStatus::Hosting) show(link_started() ? PG_HOST : PG_LOBBY);
    else if (link_waiting()) show(PG_WAIT);
    else { ui_link_close(); ui_menu_close(); }
}

static void join_auto_cb(lv_event_t *) { choose(LINK_W_AUTO, 0); }
static void join_center_cb(lv_event_t *) { choose(LINK_W_CENTER, 0); }
static void set_focus(uint8_t on)
{
    if (session_settings().focus == on) return;
    session_settings().focus = on;
    session_settings_changed();
}
static void picked_done() { choose(LINK_W_MANUAL, s_pick_mask); }
static void next_cb(lv_event_t *);
// Focus mode: one player here, with the others' life totals above.
static void focus_cb(lv_event_t *) { ui_sound_click(); s_pick_mask = 0; s_pick = PK_FOCUS; show(PG_SEAT); }
static void list_cb(lv_event_t *) { ui_sound_click(); s_pick_mask = 0; s_pick = PK_LIST; show(PG_SEAT); }
static void focus_tile_cb(lv_event_t *e)
{
    set_focus(1);
    choose(LINK_W_MANUAL, (uint8_t)(1 << (int)(uintptr_t)lv_event_get_user_data(e)));
}

static LinkGame s_own;   // the picker's data from this board's own game

static const LinkGame *picked()
{
    if (picking_own()) {
        const Game &g = session_game();
        memset(&s_own, 0, sizeof s_own);
        s_own.code = link_code();
        s_own.num_players = (uint8_t)g.num_players();
        for (int i = 0; i < g.num_players(); i++) {
            memcpy(s_own.names[i], g.player(i).name, NAME_LEN);
            s_own.colors[i] = g.player(i).color;
            s_own.life[i] = g.player(i).life;
        }
        LinkBoard lb;   // players other boards picked for themselves
        for (int i = 0; link_board(i, &lb); i++)
            if (!lb.self && lb.want == LINK_W_MANUAL) s_own.seats_taken |= lb.mask;
        return &s_own;
    }
    for (int i = 0; i < link_found_count(); i++)
        if (link_found(i)->code == s_pick_code) return link_found(i);
    return nullptr;
}

static void pick_tile_cb(lv_event_t *e)
{
    int i = (int)(uintptr_t)lv_event_get_user_data(e);
    uint8_t m = s_pick_mask ^ (uint8_t)(1 << i);
    if (__builtin_popcount(m) > 4) return;   // Quad is the most on one board
    s_pick_mask = m;
    ui_sound_click();
    lv_coord_t y = lv_obj_get_scroll_y(s_body);
    show(PG_SEAT);
    lv_obj_scroll_to_y(s_body, y, LV_ANIM_OFF);
}

// Small drawing of Focus mode in a button's icon: three totals over one big tile.
static void focus_icon(lv_obj_t *btn)
{
    lv_obj_t *ic = lv_obj_get_child(btn, 0);
    lv_obj_set_height(ic, 38);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *o = lv_obj_create(ic);
        theme::plain(o);
        lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(o, i < 3 ? 10 : 34, i < 3 ? 9 : 26);
        lv_obj_set_pos(o, i < 3 ? 2 + i * 12 : 2, i < 3 ? 0 : 12);
        lv_obj_set_style_radius(o, theme::rad(i < 3 ? 2 : 4), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(o, theme::text(), 0);
    }
}

// On to how the picked players sit, or Focus or Solo for one player.
static void next_cb(lv_event_t *)
{
    const LinkGame *f = picked();
    if (!f || !s_pick_mask) return;
    ui_sound_click();
    const int n = f->num_players;
    if (n < 2) { picked_done(); return; }
    uint8_t who[MAX_PLAYERS];     // the same order as link_view_players()
    int start = 0, cnt = 0;
    for (int i = 0; i < n; i++)
        if ((s_pick_mask & (1 << i)) && !(s_pick_mask & (1 << ((i + n - 1) % n)))) { start = i; break; }
    for (int j = 0; j < n; j++)
        if (s_pick_mask & (1 << (start + j) % n)) who[cnt++] = (uint8_t)((start + j) % n);
    ui_start_link(who, f->colors, cnt, n, picked_done);
}

static void build_seat()
{
    const LinkGame *f = picked();
    char buf[48];
    snprintf(buf, sizeof buf, "Table %d", s_pick_code);
    lv_obj_t *b = page(picking_own() ? "Seating" : buf);
    if (!f) {
        text(b, "That game is gone. Go back and pick another one.", &lv_font_montserrat_16, theme::text_dim());
        return;
    }
    int n = f->num_players, rows = (n + 1) / 2;
    if (s_pick == PK_MENU) {
        text(b, "Which players are at this board?", &lv_font_montserrat_18, theme::text());
        big_btn(b, LV_SYMBOL_SHUFFLE, "Auto seating", "Split the players evenly between the boards", 72, true, join_auto_cb);
        if (n > 1)
            focus_icon(big_btn(b, "", "Focus mode", "One player, plus the others' life totals", 72, false, focus_cb));
        big_btn(b, LV_SYMBOL_EYE_OPEN, "Spectate", "Just show the whole table, like a center screen", 72, false, join_center_cb);
        big_btn(b, LV_SYMBOL_LIST, "Pick seats", "Choose who is at this board, up to 4", 72, false, list_cb);
        return;
    }
    text(b, s_pick == PK_FOCUS ? "Which player is at this board?" : "Which players are at this board?", &lv_font_montserrat_18, theme::text());
    text(b, s_pick == PK_FOCUS ? "The other players' life totals show above." : "Pick up to 4.", &lv_font_montserrat_14, theme::text_dim());
    int th = 58;
    lv_obj_t *grid = lv_obj_create(b);
    theme::plain(grid);
    lv_obj_set_size(grid, lv_pct(100), rows * (th + 8) - 8);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(grid, 8, 0);
    s_pick_mask &= (uint8_t)~f->seats_taken;
    for (int i = 0; i < n; i++) {
        bool taken = f->seats_taken & (1 << i), on = s_pick_mask & (1 << i);
        lv_obj_t *t = lv_obj_create(grid);
        theme::plain(t);
        lv_obj_set_size(t, n == 1 ? 300 : 146, th);
        lv_obj_set_style_radius(t, theme::rad(12), 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
        lv_color_t pc = theme::player(f->colors[i]);
        theme::fill(t, taken ? theme::player_dark(f->colors[i]) : pc);
        if (on) {
            lv_obj_set_style_border_color(t, theme::active_frame(), 0);
            lv_obj_set_style_border_width(t, 4, 0);
        } else if (!taken) {
            lv_obj_set_style_bg_opa(t, theme::outline() ? LV_OPA_COVER : LV_OPA_50, 0);
        }
        lv_color_t tc = taken ? theme::text_dim() : theme::outline() ? theme::num_color(pc) : theme::on(pc);
        lv_obj_t *l = theme::label(t, f->names[i], &lv_font_montserrat_16, tc);
        lv_obj_align(l, LV_ALIGN_CENTER, 0, -11);   // centered pair: borders (outline themes) keep it centered
        lv_obj_t *s2 = theme::label(t, taken ? "Taken" : on ? LV_SYMBOL_OK "  This board" : s_pick == PK_FOCUS ? "Tap to choose" : "Tap to add",
                                    &lv_font_montserrat_14, tc);
        lv_obj_align(s2, LV_ALIGN_CENTER, 0, 12);
        if (!taken) {
            lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
            touch_guard(t);
            lv_obj_add_event_cb(t, s_pick == PK_FOCUS ? focus_tile_cb : pick_tile_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        }
    }
    if (s_pick == PK_FOCUS) return;   // tapping the player is the choice
    int k = __builtin_popcount(s_pick_mask);
    lv_obj_t *jb = theme::button(b, k ? "Next" : "Pick seats above", lv_pct(100), 48, next_cb, nullptr);
    if (k) theme::set_fill(jb, theme::accent());
    else lv_obj_set_style_text_color(jb, theme::text_dim(), 0);
}

static void leave_cb(lv_event_t *)
{
    ui_sound_down();
    link_stop();
    if (s_tab) show(PG_START);
    else ui_link_close();
}

static void build_joined()
{
    LinkStatus ls = link_status();
    char buf[64];
    snprintf(buf, sizeof buf, "Table %d", link_code());
    lv_obj_t *b = page(buf);
    if (ls == LinkStatus::Joining) {
        lv_obj_t *r = lv_obj_create(b);
        theme::plain(r);
        lv_obj_set_size(r, lv_pct(100), 40);
        lv_obj_t *sp = lv_spinner_create(r, 1000, 60);
        lv_obj_set_size(sp, 30, 30);
        lv_obj_set_style_arc_width(sp, 4, 0);
        lv_obj_set_style_arc_width(sp, 4, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(sp, theme::surface_hi(), 0);
        lv_obj_set_style_arc_color(sp, theme::accent(), LV_PART_INDICATOR);
        lv_obj_align(sp, LV_ALIGN_LEFT_MID, 2, 0);
        lv_obj_t *l = theme::label(r, "Joining...", &lv_font_montserrat_18, theme::text());
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 44, 0);
        text(b, "Keep the host board on and close by.", &lv_font_montserrat_14, theme::text_dim());
        two_buttons(b, "Cancel", leave_cb, "Close", done_cb);
        return;
    }
    sync_header(b);
    code_card(b, ls == LinkStatus::Lost ? LV_SYMBOL_WARNING "  Host lost" : LV_SYMBOL_REFRESH "  Linked",
              ls == LinkStatus::Lost ? "Reconnecting..." : "Joined this table");
    snprintf(buf, sizeof buf, "BOARDS  (%d linked)", link_boards());
    section(b, buf);
    board_rows(b);
    wide_btn(b, "Change seating", my_players_cb);
    if (ls == LinkStatus::Lost) {
        text(b, "If the host board is off for good, this board can host the game instead. "
                "The others then find it on their own.", &lv_font_montserrat_14, theme::text_dim());
        big_btn(b, LV_SYMBOL_REFRESH, "Host it here", "Keep playing with the scores on this board", 80, true, take_over_cb);
    }
    two_buttons(b, "Leave table", leave_cb, "Done", done_cb);
}

// ---------------------------------------------------------------- lobby (host)

static void start_cb(lv_event_t *)
{
    bool first = !link_started();
    link_lobby_start();
    ui_link_close();
    ui_menu_close();
    ui_title_close();
    ui_sound_up();
    if (first && !s_keep) {   // a fresh start for everyone, then who goes first
        session_restart();
        ui_refresh_all();
        if (session_game().num_players() > 1) ui_pick_first_player();
    }
}

static void build_lobby()
{
    lv_obj_t *b = page("Lobby");
    code_card(b, "Table code", "Join it from Sync");
    char buf[64];
    int nb = link_board_count();
    snprintf(buf, sizeof buf, "BOARDS  (%d)", nb);
    section(b, buf);
    board_rows(b);
    text(b, nb < 2 ? "Waiting for boards to join. Each one picks its players." :
                     "Each board picks its own players. They wait until you start.", &lv_font_montserrat_14, theme::text_dim());
    wide_btn(b, "Change seating", my_players_cb);
    bool first = !link_started();
    lv_obj_t *st = theme::button(b, "Start game", lv_pct(100), 52, start_cb, nullptr);
    theme::set_fill(st, theme::accent());
    if (first) text(b, s_keep ? "The game goes on with the scores it has." : "Every board starts the new game, then picks who goes first.",
                    &lv_font_montserrat_14, theme::text_dim());
}

// ---------------------------------------------------------------- waiting (joined board)

static void build_wait()
{
    char buf[48];
    snprintf(buf, sizeof buf, "Table %d", link_code() ? link_code() : s_pick_code);
    lv_obj_t *b = page(buf);
    lv_obj_t *c = card(b, 150);
    lv_obj_t *l = theme::label(c, "This is", &lv_font_montserrat_18, theme::text_dim());
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 14);
    int num = link_my_number();
    const bool held = !num && link_started();   // joined a game that is on
    if (num) snprintf(buf, sizeof buf, "Board %d", num);
    else snprintf(buf, sizeof buf, held ? "a new board" : "Board ?");
    l = theme::label(c, buf, &lv_font_montserrat_32, theme::accent());
    lv_obj_align(l, LV_ALIGN_CENTER, 0, 4);
    l = theme::label(c, held ? "The host picks your seat" : "The host sees this number", &lv_font_montserrat_14, theme::text_dim());
    lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_obj_t *r = lv_obj_create(b);
    theme::plain(r);
    lv_obj_set_size(r, lv_pct(100), 44);
    lv_obj_t *sp = lv_spinner_create(r, 1000, 60);
    lv_obj_set_size(sp, 30, 30);
    lv_obj_set_style_arc_width(sp, 4, 0);
    lv_obj_set_style_arc_width(sp, 4, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(sp, theme::surface_hi(), 0);
    lv_obj_set_style_arc_color(sp, theme::accent(), LV_PART_INDICATOR);
    lv_obj_align(sp, LV_ALIGN_LEFT_MID, 2, 0);
    const char *msg = held ? "Waiting for the host" : link_status() == LinkStatus::Joining ? "Joining..." : "Waiting for the host to start";
    l = theme::label(r, msg, &lv_font_montserrat_18, theme::text());
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 44, 0);
    char sh[64];
    LinkBoard me;
    for (int i = 0; link_board(i, &me); i++)
        if (me.self) {
            share_text(sh, sizeof sh, me.mask, true);
            char line[80];
            snprintf(line, sizeof line, "This board: %s", sh);
            text(b, line, &lv_font_montserrat_16, theme::text());
        }
    wide_btn(b, "Change seating", my_players_cb);
    theme::button(b, "Leave table", lv_pct(100), 44, leave_cb, nullptr);
}

static void show(Page p)
{
    s_page = p;
    switch (p) {
    case PG_START:  build_start(); break;
    case PG_HOST:   build_host(); break;
    case PG_JOIN:   build_join(); break;
    case PG_SEAT:   build_seat(); break;
    case PG_JOINED: build_joined(); break;
    case PG_LOBBY:  build_lobby(); break;
    case PG_WAIT:   build_wait(); break;
    default: break;
    }
}

void ui_link_open()
{
    switch (link_status()) {
    case LinkStatus::Hosting:   show(PG_HOST); break;
    case LinkStatus::Searching: show(PG_JOIN); break;
    case LinkStatus::Off:       show(PG_START); break;
    default:                    show(PG_JOINED); break;
    }
}

void ui_link_close()
{
    if (!s_root) return;
    if (s_page == PG_JOIN || s_page == PG_SEAT) {   // closed without joining
        if (link_status() == LinkStatus::Searching) link_stop();
    }
    lv_obj_del(s_root);
    s_root = nullptr;
    s_body = nullptr;
    s_page = PG_NONE;
}

void ui_link_build_tab(lv_obj_t *tab)
{
    s_tab = tab;
    s_page = PG_NONE;
    if (link_status() == LinkStatus::Searching) link_stop();
    ui_link_open();
}

void ui_link_tab_gone()
{
    if (s_body == s_tab) { s_body = nullptr; if (!s_root) s_page = PG_NONE; }
    s_tab = nullptr;
}

const char *ui_link_status_text()
{
    static char buf[40];
    switch (link_status()) {
    case LinkStatus::Hosting: snprintf(buf, sizeof buf, "Hosting table %d", link_code()); break;
    case LinkStatus::Joining: snprintf(buf, sizeof buf, "Joining table %d", link_code()); break;
    case LinkStatus::Linked:  snprintf(buf, sizeof buf, "Linked, table %d", link_code()); break;
    case LinkStatus::Lost:    snprintf(buf, sizeof buf, "Host lost"); break;
    default:                  snprintf(buf, sizeof buf, "Not linked"); break;
    }
    return buf;
}

// ---------------------------------------------------------------- versions that can't link

// A box over everything. The board with the older version gets the ways to
// update, the other one can send its version.
static lv_obj_t *s_pop;
static bool      s_pop_join;       // it is about the host this board wanted to join
static bool      s_pop_lost;       // it is about the host this board lost
static bool      s_pop_new;        // it is about a board that wants to join

static void pop_close() { if (s_pop) lv_obj_del(s_pop); s_pop = nullptr; }

static void pop_leave()            // a board that can't join: stop asking
{
    const bool join = s_pop_join;
    pop_close();
    if (!join) return;
    const bool list = s_page == PG_JOIN;
    link_stop();
    if (list) { link_search_start(); show(PG_JOIN); }
    else if (s_page == PG_WAIT) ui_link_close();
}
static void pop_dismiss_cb(lv_event_t *) { ui_sound_click(); pop_leave(); }
static void pop_go_cb(lv_event_t *e)
{
    ui_sound_click();
    const int to = (int)(uintptr_t)lv_event_get_user_data(e);
    pop_leave();
    ui_link_close();
    if (to < 0) ui_menu_open_wifi();
    else ui_update_open((UpdatePage)to);
}

static void pop_button(lv_obj_t *c, const char *t, int to, bool main)
{
    lv_obj_t *b = theme::button(c, t, lv_pct(100), 44, pop_go_cb, (void *)(intptr_t)to);
    lv_obj_t *l = lv_obj_get_child(b, 0);
    if (l) lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
    if (!main) return;
    theme::set_fill(b, theme::accent());
    if (l) lv_obj_set_style_text_color(l, theme::on(theme::accent()), 0);
}

// The empty box
static lv_obj_t *pop_box()
{
    pop_close();
    s_pop_join = s_pop_lost = s_pop_new = false;
    s_pop = lv_obj_create(lv_layer_top());
    theme::plain(s_pop);
    lv_obj_set_size(s_pop, 320, 480);
    lv_obj_set_style_bg_color(s_pop, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_pop, LV_OPA_70, 0);
    lv_obj_add_flag(s_pop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *c = lv_obj_create(s_pop);
    theme::plain(c);
    lv_obj_set_size(c, 292, LV_SIZE_CONTENT);
    lv_obj_center(c);
    lv_obj_set_style_bg_color(c, theme::surface(), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(c, theme::rad(14), 0);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_style_border_color(c, theme::accent(), 0);
    lv_obj_set_style_pad_all(c, 14, 0);
    lv_obj_set_style_pad_row(c, 8, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    return c;
}

// other: the other board's version, older or newer than this one
static void popup(bool join, bool old, const char *body, const char *whose, const char *other)
{
    lv_obj_t *c = pop_box();
    ui_sound_down();
    s_pop_join = join;
    lv_obj_t *head = lv_obj_create(c);
    theme::plain(head);
    lv_obj_set_size(head, lv_pct(100), 46);
    lv_obj_t *l = theme::label(head, old ? "Old firmware\nversion" : "Not compatible", &lv_font_montserrat_20, theme::text());
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    for (int i = 0; i < 4; i++) {   // the signs of Factory Reset: left red, left white, right red, right white
        lv_obj_t *im = lv_img_create(head);
        lv_img_set_src(im, i & 1 ? &img_warn_white : &img_warn_red);
        lv_obj_set_style_img_recolor(im, i & 1 ? lv_color_white() : lv_color_hex(0xE8202A), 0);
        lv_obj_set_style_img_recolor_opa(im, LV_OPA_COVER, 0);
        lv_obj_align(im, i < 2 ? LV_ALIGN_LEFT_MID : LV_ALIGN_RIGHT_MID, 0, 0);
    }
    text(c, body, &lv_font_montserrat_16, theme::text());
    lv_color_t good = theme::good();
    if (lv_color_brightness(theme::surface()) > 150) good = lv_color_mix(good, lv_color_black(), LV_OPA_60);   // too pale on light themes
    char v[48];            // on lines of their own: text wraps at their dots
    snprintf(v, sizeof v, "%s version: %s", whose, other);
    l = text(c, v, &lv_font_montserrat_16, old ? good : theme::bad());
    lv_obj_set_style_pad_top(l, 6, 0);
    l = text(c, "Your version: " APP_VERSION, &lv_font_montserrat_16, old ? theme::bad() : good);
    lv_obj_set_style_pad_bottom(l, 6, 0);
    if (old) {
        pop_button(c, LV_SYMBOL_LOOP "  Get from another board", (int)UpdatePage::Get, true);
        pop_button(c, LV_SYMBOL_DOWNLOAD "  Update from GitHub", (int)UpdatePage::GitHub, false);
        pop_button(c, LV_SYMBOL_WIFI "  Wi-Fi settings", -1, false);
    } else pop_button(c, LV_SYMBOL_UPLOAD "  Send update", (int)UpdatePage::Share, true);
    lv_obj_t *d = theme::button(c, "Dismiss", lv_pct(100), 44, pop_dismiss_cb, nullptr);
    l = lv_obj_get_child(d, 0);
    if (l) lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
}

static constexpr const char *SILENT = "01.36.00 or older";   // it can't link and doesn't tell its version

static void joiner_popup(const LinkVersion &host)
{
    popup(true, host.cmp > 0, host.cmp > 0 ? "Update to join this game."
          : "The host's version is not compatible with Sync Play and your version. Please have them update.",
          "Host", host.text[0] ? host.text : SILENT);
}

static void host_popup(const LinkRefused &r)
{
    char who[32], t[200];
    if (r.name[0] && strcasecmp(r.name, "Player")) snprintf(who, sizeof who, "%s (Board %04X)", r.name, (unsigned)(r.id & 0xFFFF));
    else snprintf(who, sizeof who, "Board %04X", (unsigned)(r.id & 0xFFFF));
    if (r.version.cmp > 0) snprintf(t, sizeof t, "Update so %s can join.", who);
    else snprintf(t, sizeof t, "%s can't join. Their version is not compatible with Sync Play and your version. Please have them update.", who);
    popup(false, r.version.cmp > 0, t, "Their", r.version.text[0] ? r.version.text : SILENT);
}

// ---------------------------------------------------------------- the host is gone

static void lost_host_cb(lv_event_t *)
{
    pop_close();
    ui_sound_up();
    link_take_over();
    if (in_tab()) show(PG_HOST);
}
static void lost_wait_cb(lv_event_t *) { ui_sound_click(); pop_close(); }
static void lost_leave_cb(lv_event_t *e) { pop_close(); leave_cb(e); }

// In the middle of a game, once each time the host goes. Goes away by itself when there is a host again.
static void lost_tick()
{
    static bool told;
    const LinkAway host = link_host_away();
    if (host == LinkAway::No) {
        told = false;
        if (s_pop && s_pop_lost) pop_close();
        return;
    }
    if (told || s_pop || host == LinkAway::Quiet || !link_started() || link_waiting() || ui_title_is_open()) return;
    told = true;
    lv_obj_t *c = pop_box();       // net_status.cpp plays the sound
    s_pop_lost = true;
    lv_obj_t *l = text(c, host == LinkAway::Left ? "Host left the table" : "Host disconnected", &lv_font_montserrat_20, theme::text());
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    text(c, "This board can host the game instead. Other boards find it on their own.", &lv_font_montserrat_16, theme::text());
    big_btn(c, LV_SYMBOL_REFRESH, "Host it here", "Keep playing with the scores on this board", 80, true, lost_host_cb);
    theme::button(c, "Keep waiting", lv_pct(100), 44, lost_wait_cb, nullptr);
    theme::button(c, "Leave table", lv_pct(100), 44, lost_leave_cb, nullptr);
}

// ---------------------------------------------------------------- host: a new board in a game that is on

static uint32_t s_new_id;          // the board the pop-up is about
static void new_ok_cb(lv_event_t *) { ui_sound_up(); pop_close(); link_admit(s_new_id); }
static void new_players_cb(lv_event_t *e) { pop_close(); s_seat_then = s_new_id; my_players_cb(e); }
static void new_share_cb(lv_event_t *) { ui_sound_up(); pop_close(); link_share_out(); }
static void kick(uint32_t board) { ui_sound_down(); link_kick(board); }   // the page it is on follows LINK_EV_STATUS
static void new_kick_cb(lv_event_t *) { pop_close(); kick(s_new_id); }
static void new_player_cb(lv_event_t *) { ui_sound_up(); pop_close(); link_add_player(s_new_id); }

static const char *new_title(const LinkBoard &lb)
{
    static char t[48];
    if (lb.name[0] && strcasecmp(lb.name, "Player")) snprintf(t, sizeof t, "%s wants to join", lb.name);
    else snprintf(t, sizeof t, "A board wants to join");
    return t;
}

static void joined_popup(const LinkBoard &lb)
{
    char t[96], sh[64];
    lv_obj_t *c = pop_box();
    s_pop_new = true;
    lv_obj_align(c, LV_ALIGN_CENTER, 0, 18);   // the banner fits above it
    ui_sound_up();
    lv_obj_t *l = text(c, new_title(lb), &lv_font_montserrat_20, theme::text());
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    section(c, "THEIR BOARD WILL SHOW");
    share_text(sh, sizeof sh, lb.mask, false);
    text(c, sh, &lv_font_montserrat_16, theme::text());
    text(c, "It waits until you choose.", &lv_font_montserrat_16, theme::text());
    const Game &g = session_game();
    const bool add = g.can_add_player();
    s_new_id = lb.id;
    if (add) {
        snprintf(t, sizeof t, "Player %d joins this game with %d life", g.num_players() + 1, g.start_life(g.num_players()));
        big_btn(c, LV_SYMBOL_PLUS, "Add a player", t, 80, true, new_player_cb);
    }
    wide_btn(c, LV_SYMBOL_SHUFFLE "  Auto seating", new_share_cb);
    wide_btn(c, "Change seating", new_players_cb);
    lv_obj_t *row = lv_obj_create(c);
    theme::plain(row);
    lv_obj_set_size(row, lv_pct(100), 44);
    lv_obj_t *kb = wide_btn(row, "Kick board", new_kick_cb), *ok = wide_btn(row, "OK", new_ok_cb);
    lv_obj_set_width(kb, lv_pct(48));
    lv_obj_set_width(ok, lv_pct(48));
    lv_obj_align(ok, LV_ALIGN_TOP_RIGHT, 0, 0);
    theme::set_fill(kb, kick_red());
    lv_obj_set_style_text_color(lv_obj_get_child(kb, 0), lv_color_white(), 0);
    if (!add) theme::set_fill(ok, theme::accent());
}

// The same question as a notification (Settings > Device): the game goes on below it.
static constexpr int ASK_H = 64;
static lv_obj_t *s_ask;
static uint32_t  s_ask_id, s_more_id;   // s_more_id: its pop-up was asked for

int ui_link_ask_h() { return s_ask ? ASK_H + 6 : 0; }

static void ask_close()
{
    if (!s_ask) return;
    lv_obj_del(s_ask);
    if (ui_game_base()) ui_rot_dirty(ui_game_base());
}
static void ask_more_cb(lv_event_t *) { ui_sound_click(); s_more_id = s_ask_id; }   // joined_tick() opens it
static void ask_kick_cb(lv_event_t *) { ask_close(); kick(s_ask_id); }
static void ask_ok_cb(lv_event_t *) { ui_sound_up(); ask_close(); link_share_out(); }

static void ask_open(const LinkBoard &lb, lv_obj_t *parent)
{
    if (s_ask_id != lb.id) ui_sound_up();    // not again after a page that was open
    s_ask_id = lb.id;
    s_ask = lv_obj_create(parent);
    lv_obj_add_event_cb(s_ask, [](lv_event_t *) { s_ask = nullptr; }, LV_EVENT_DELETE, nullptr);
    theme::plain(s_ask);                     // looks like the banner (net_status.cpp)
    lv_obj_add_flag(s_ask, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_ask, 308, ASK_H);
    lv_obj_align(s_ask, LV_ALIGN_TOP_MID, 0, 10);
    lv_obj_set_style_radius(s_ask, 12, 0);
    lv_obj_set_style_bg_color(s_ask, lv_color_hex(0x0F171E), 0);
    lv_obj_set_style_bg_opa(s_ask, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ask, 2, 0);
    lv_obj_set_style_border_color(s_ask, lv_color_hex(0xFFB020), 0);
    lv_obj_t *l = theme::label(s_ask, new_title(lb), &lv_font_montserrat_16, lv_color_white());
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, 128, 40);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 12, 0);
    static const struct { const char *icon; uint32_t color; const lv_font_t *font; lv_event_cb_t cb; } B[] = {
        {"\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2", 0x39414F, &lv_font_montserrat_20, ask_more_cb},
        {ICON_KICK, 0x9B1C1C, &font_kick_38, ask_kick_cb},
        {LV_SYMBOL_OK, 0x15803D, &lv_font_montserrat_20, ask_ok_cb}};
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = theme::button(s_ask, B[i].icon, 48, 48, B[i].cb, nullptr);
        theme::set_fill(b, lv_color_hex(B[i].color));
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), B[i].font, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lv_color_white(), 0);
        lv_obj_align(b, LV_ALIGN_RIGHT_MID, -6 - (2 - i) * 54, 0);
    }
    if (ui_game_base()) ui_rot_dirty(ui_game_base());
}

// Joined board: the host sent it away.
static void kicked_popup()
{
    link_stop();
    if (in_tab()) show(PG_START);
    else ui_link_close();
    lv_obj_t *c = pop_box();
    lv_obj_t *l = text(c, "Removed from the table", &lv_font_montserrat_20, theme::text());
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    text(c, "The host took this board off the table.", &lv_font_montserrat_16, theme::text());
    theme::set_fill(wide_btn(c, "OK", lost_wait_cb), theme::accent());
}

// Host: a board that joins after Start game waits for the answer. The question goes when that board does.
static void joined_tick()
{
    LinkBoard b;
    const bool held = link_held(&b);
    if (s_pop && s_pop_new && (!held || b.id != s_new_id)) pop_close();
    if (!held) s_ask_id = s_more_id = 0;
    const bool busy = s_pop || (s_root && s_page != PG_HOST) || ui_title_is_open() || ui_start_is_open() || ui_pick_is_open() || ui_match_is_open()
                      || ui_people_asks() || ui_planes_is_open() || ui_kingdom_is_open() || ui_quick_is_open();
    lv_obj_t *const at = ui_game_base() && !s_root && !ui_menu_is_open() ? ui_game_base() : lv_layer_top();
    if (!held || busy || b.id != s_ask_id || b.id == s_more_id || (s_ask && lv_obj_get_parent(s_ask) != at)) ask_close();
    if (!held || busy) return;
    s_seat_then = 0;
    if (!session_status_on(STATUS_JOIN_POPUP) && s_more_id != b.id) {
        if (!s_ask) ask_open(b, at);
        return;
    }
    if (s_more_id != b.id) ui_net_joining(new_title(b));
    s_more_id = 0;                   // back from Change seating: the notification again
    joined_popup(b);
}

static void versions_tick()
{
    static uint32_t told[LINK_MAX_BOARDS];   // host: once for each board at this table
    static uint8_t  next, table;
    if (table != link_code()) { table = link_code(); memset(told, 0, sizeof told); }
    if (s_pop) {
        if (s_pop_join && link_status() == LinkStatus::Linked) { pop_close(); return; }   // the host has been updated
        if (lv_obj_get_child(lv_layer_top(), -1) != s_pop) lv_obj_move_foreground(s_pop);
        return;
    }
    if (ui_title_is_open()) return;
    LinkVersion host;
    if (link_host_misfit(&host)) { joiner_popup(host); return; }
    LinkRefused r;
    if (!link_refused(&r)) return;
    for (uint32_t id : told) if (id == r.id) return;
    told[next++ % LINK_MAX_BOARDS] = r.id;
    host_popup(r);
}

// ---------------------------------------------------------------- tick

static void link_timer_cb(lv_timer_t *)
{
    link_tick();
    uint8_t ev = link_take_events();
    if (ev & LINK_EV_ENDED) { ui_end_game(); return; }
    if (link_kicked()) { kicked_popup(); ev |= link_take_events(); }
    bool pick = ev & LINK_EV_PICK;   // last, on top of what the rest changes
    if (ev & LINK_EV_REBUILD) {
        ui_player_panel_close();
        ui_rebuild();
    } else if (ev & LINK_EV_STATE) {
        ui_refresh_all();
    }
    if (ev & LINK_EV_SEAT_LOST) ui_sound_down();
    // Open link page: follow what happens (boards joining, games found, joined)
    if (ev & (LINK_EV_REBUILD | LINK_EV_STATE)) ui_title_update();
    // Joined but not seated: the waiting screen stays up. After a restart the title page
    // comes first, and Resume leads here.
    if (link_waiting() && !ui_title_is_open() && s_page != PG_WAIT && s_page != PG_JOIN && s_page != PG_SEAT) { ui_menu_close(); show(PG_WAIT); ev = 0; }
    if (s_body) {
        if (s_page == PG_WAIT && link_is_client() && !link_waiting()) {
            ui_link_close();   // seated: straight to the game
            ui_title_close();
            ui_menu_close();
            ui_sound_up();
        } else if ((s_page == PG_HOST && (ev & (LINK_EV_STATUS | LINK_EV_STATE))) ||
                   (s_page == PG_LOBBY && (ev & (LINK_EV_STATUS | LINK_EV_STATE))) ||
                   (s_page == PG_WAIT && (ev & LINK_EV_STATUS)) ||
                   (s_page == PG_JOIN && (ev & LINK_EV_FOUND)) ||
                   (s_page == PG_SEAT && !ui_start_is_open() && (ev & (LINK_EV_FOUND | LINK_EV_STATUS))) ||
                   (s_page == PG_JOINED && (ev & LINK_EV_STATUS))) {
            lv_coord_t y = s_body ? lv_obj_get_scroll_y(s_body) : 0;
            show(s_page);
            if (s_body) lv_obj_scroll_to_y(s_body, y, LV_ANIM_OFF);
        }
    }
    if (pick) ui_pick_from_link();
    lost_tick();
    joined_tick();
    versions_tick();
    ui_away_tick();
    ui_net_tick(s_root || ui_quick_is_open() || ui_menu_is_open() || ui_title_is_open() || ui_start_is_open() || ui_pick_is_open() || ui_match_is_open()
                || ui_people_asks() || ui_planes_is_open() || ui_kingdom_is_open());   // would cover the pick's banner
}

void ui_link_init()
{
    link_init();
    lv_timer_create(link_timer_cb, 20, nullptr);
}
