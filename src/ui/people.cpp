// Saved players: Tools > Players, a player's page, merging two of them, picking
// who sits in a seat, typing a name, and "Who won?". What is kept: game/people.cpp.
#include "ui.h"
#include "theme.h"
#include "touch_guard.h"
#include "../game/people.h"
#include "../game/session.h"
#include "../net/link.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

using namespace game;
using people::Person;

static lv_obj_t *s_tab;                  // Tools > Players while the menu is open
static lv_obj_t *s_page;                 // one page over everything
static void    (*s_back)();              // where its arrow goes
static uint16_t  s_pid, s_other;         // whose page it is, and who they are merged with

static void fill_tab();
static void show_person();
static void show_merge();

// ---------------------------------------------------------------- pieces

static void close_page()
{
    if (s_page) lv_obj_del(s_page);
    s_page = nullptr;
}

static void back_cb(lv_event_t *) { ui_sound_click(); s_back(); }

static lv_obj_t *page(const char *title, void (*back)())
{
    close_page();
    s_back = back;
    s_page = lv_obj_create(lv_layer_top());
    theme::plain(s_page);
    lv_obj_set_size(s_page, 320, 480);
    theme::screen_bg(s_page);
    lv_obj_set_style_bg_opa(s_page, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_page, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(theme::button(s_page, LV_SYMBOL_LEFT, 48, 44, back_cb, nullptr), LV_ALIGN_TOP_LEFT, 8, 8);
    lv_obj_align(theme::label(s_page, title, &lv_font_montserrat_20, theme::text()), LV_ALIGN_TOP_MID, 0, 18);
    return s_page;
}

// The rest of the page, scrolling when it is full.
static lv_obj_t *scroll_list(lv_obj_t *p, int y)
{
    lv_obj_t *l = lv_obj_create(p);
    theme::plain(l);
    lv_obj_set_pos(l, 8, y);
    lv_obj_set_size(l, 312, 480 - y);
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(l, 6, 0);
    lv_obj_set_style_pad_bottom(l, 8, 0);
    lv_obj_set_style_pad_right(l, 8, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(l, LV_DIR_VER);
    theme::scroll_page(l);
    return l;
}

static lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h)
{
    lv_obj_t *b = lv_obj_create(p);
    theme::plain(b);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, theme::rad(12), 0);
    lv_obj_set_style_bg_color(b, theme::surface_hi(), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    theme::trim(b);
    return b;
}

static void sync_icon(lv_obj_t *b, lv_obj_t *after, const Person &p)
{
    if (!people::synced(p)) return;
    lv_obj_t *t = theme::label(b, ICON_SYNC, &font_icons_16, theme::accent());
    lv_obj_update_layout(b);
    lv_obj_align_to(t, after, LV_ALIGN_OUT_RIGHT_MID, 8, 0);
}

static void record(char *t, size_t n, int w, int l, int d)
{
    if (d) snprintf(t, n, "%d W   %d L   %d D", w, l, d);
    else snprintf(t, n, "%d W   %d L", w, l);
}
static void record(char *t, size_t n, const Person &p) { record(t, n, p.won, p.lost, p.drawn); }

static void centered(lv_obj_t *l, int w)
{
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
}

static lv_obj_t *person_row(lv_obj_t *list, const Person &p, int h, bool rate, lv_event_cb_t cb)
{
    lv_obj_t *b = theme::button(list, nullptr, lv_pct(100), h, cb, (void *)(uintptr_t)p.pid);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_t *n = theme::label(b, p.name, &lv_font_montserrat_18, theme::text());
    lv_obj_align(n, LV_ALIGN_LEFT_MID, 12, -9);
    sync_icon(b, n, p);
    char t[40];
    record(t, sizeof t, p);
    lv_obj_align(theme::label(b, t, &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_LEFT_MID, 12, 12);
    if (rate && people::games(p)) {
        snprintf(t, sizeof t, "%d%%", people::win_rate(p));
        lv_obj_align(theme::label(b, t, &lv_font_montserrat_20, theme::text()), LV_ALIGN_RIGHT_MID, -34, 0);
    }
    lv_obj_align(theme::label(b, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_RIGHT_MID, -12, 0);
    return b;
}

static void red(lv_obj_t *b)
{
    theme::set_fill(b, lv_color_hex(0x9B1C1C));
    lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lv_color_white(), 0);
}

// ---------------------------------------------------------------- typing a name

static char      s_name[NAME_LEN];
static bool      s_shift;            // next letter is a capital
static bool      s_auto;             // shift was turned on by itself (first letter)
static bool      s_caps;             // caps lock: shift tapped twice
static lv_obj_t *s_letters[26];      // letter key labels, to show the case
static lv_obj_t *s_shift_btn, *s_field, *s_hint, *s_save_sw;
static const char *(*s_typed)(const char *name, bool save);   // Done: goes on and returns nullptr, or says what is wrong

static void keys_show()
{
    for (lv_obj_t *l : s_letters) {
        const uintptr_t k = (uintptr_t)lv_obj_get_user_data(l);
        const char t[2] = {(char)((s_shift || s_caps) ? k - 32 : k), 0};
        lv_label_set_text(l, t);
    }
    const bool on = s_shift || s_caps;
    theme::set_fill(s_shift_btn, on ? theme::accent() : theme::surface_hi());
    lv_obj_t *l = lv_obj_get_child(s_shift_btn, 0);
    lv_obj_set_style_text_color(l, on ? theme::on(theme::accent()) : theme::text(), 0);
    lv_label_set_text(l, s_caps ? LV_SYMBOL_UP LV_SYMBOL_UP : LV_SYMBOL_UP);
}

static void name_show() { lv_label_set_text_fmt(s_field, "%s|", s_name); }

// Keys: letters, 1 = backspace, 2 = clear, 3 = done, 4 = shift.
static void key_cb(lv_event_t *e)
{
    const uintptr_t k = (uintptr_t)lv_event_get_user_data(e);
    const int n = (int)strlen(s_name);
    ui_sound_click();
    if (k == 3) {
        char t[NAME_LEN];
        people::clean(t, s_name);
        const char *wrong = s_typed(t, !s_save_sw || lv_obj_has_state(s_save_sw, LV_STATE_CHECKED));
        if (!wrong) return;
        lv_label_set_text(s_hint, wrong);
        lv_obj_set_style_text_color(s_hint, theme::bad(), 0);
        return;
    }
    if (k == 4) {   // shift: once = next letter, again = caps lock, again = off
        // On by itself for the first letter: a tap turns it off, for a small letter.
        if (s_caps) { s_caps = false; s_shift = false; }
        else if (s_shift && s_auto) s_shift = false;
        else if (s_shift) { s_caps = true; s_shift = false; }
        else s_shift = true;
        s_auto = false;
        keys_show();
        return;
    }
    if (k == 1) { if (n) s_name[n - 1] = 0; if (n <= 1) s_shift = s_auto = true; }
    else if (k == 2) { s_name[0] = 0; s_shift = s_auto = true; }
    else if (n < NAME_LEN - 1) {
        char c = (char)k;
        if (c >= 'a' && c <= 'z' && (s_shift || s_caps)) c -= 32;
        if (!(c == ' ' && (n == 0 || s_name[n - 1] == ' '))) { s_name[n] = c; s_name[n + 1] = 0; }
        s_shift = s_auto = c == ' ';       // "Mike R"
    }
    keys_show();
    name_show();
}

static lv_obj_t *key(int x, int y, int w, const char *txt, uintptr_t k, bool accent = false)
{
    lv_obj_t *b = theme::button(s_page, nullptr, w, 50, key_cb, (void *)k);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_radius(b, theme::rad(6), 0);
    if (accent) theme::set_fill(b, theme::accent());
    lv_obj_center(theme::label(b, txt, &lv_font_montserrat_18, accent ? theme::on(theme::accent()) : theme::text()));
    return b;
}

// save: with the switch "Save as a profile"
static void type_name(const char *title, const char *hint, const char *now, bool save, const char *(*typed)(const char *, bool), void (*back)())
{
    s_typed = typed;
    snprintf(s_name, sizeof s_name, "%s", now);
    page(title, back);
    lv_obj_t *f = box(s_page, 8, 66, 304, 54);
    lv_obj_set_style_bg_color(f, theme::bg(), 0);
    lv_obj_set_style_border_width(f, 2, 0);
    lv_obj_set_style_border_color(f, theme::accent(), 0);
    s_field = theme::label(f, "", &lv_font_montserrat_24, theme::text());
    lv_obj_align(s_field, LV_ALIGN_LEFT_MID, 12, 0);
    s_save_sw = nullptr;
    if (save) {
        lv_obj_t *q = box(s_page, 8, 130, 304, 62);
        lv_obj_align(theme::label(q, "Save as a profile", &lv_font_montserrat_18, theme::text()), LV_ALIGN_LEFT_MID, 12, -11);
        lv_obj_align(theme::label(q, "Keeps the name and stats", &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_LEFT_MID, 12, 13);
        s_save_sw = lv_switch_create(q);
        touch_guard(s_save_sw);
        lv_obj_set_size(s_save_sw, 60, 32);
        lv_obj_align(s_save_sw, LV_ALIGN_RIGHT_MID, -12, 0);
        lv_obj_set_style_bg_color(s_save_sw, theme::accent(), LV_PART_INDICATOR | LV_STATE_CHECKED);
        lv_obj_add_state(s_save_sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(s_save_sw, [](lv_event_t *) { ui_sound_click(); }, LV_EVENT_VALUE_CHANGED, nullptr);
    }
    s_hint = theme::label(s_page, hint, &lv_font_montserrat_16, theme::text_dim());
    lv_label_set_long_mode(s_hint, LV_LABEL_LONG_WRAP);
    centered(s_hint, 296);
    lv_obj_set_pos(s_hint, 12, save ? 202 : 136);

    const int gap = 4, kw = 27, wide = 42;
    static const char *const ROWS[3] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
    s_caps = false;
    s_shift = s_auto = !s_name[0];
    for (int r = 0; r < 3; r++) {
        const int n = (int)strlen(ROWS[r]), x0 = (320 - n * (kw + gap) + gap) / 2;
        for (int i = 0; i < n; i++) {
            const char c = ROWS[r][i];
            lv_obj_t *l = lv_obj_get_child(key(x0 + i * (kw + gap), 260 + r * 54, kw, "", (uintptr_t)c), 0);
            lv_obj_set_user_data(l, (void *)(uintptr_t)c);
            s_letters[c - 'a'] = l;
        }
    }
    s_shift_btn = key(7, 368, wide, LV_SYMBOL_UP, 4);
    key(313 - wide, 368, wide, LV_SYMBOL_BACKSPACE, 1);
    key(7, 422, 60, "Clear", 2);
    key(71, 422, 148, "Space", ' ');
    key(223, 422, 90, LV_SYMBOL_OK " Done", 3, true);
    keys_show();
    name_show();
}

// ---------------------------------------------------------------- Tools > Players

static const char TAKEN[] = "You already have a player with that name. Add a letter to tell them apart.";
static const char FULL[] = "The list is full. Delete a player first.";

static void to_tab() { close_page(); fill_tab(); }

static void my_name_cb(lv_event_t *)
{
    ui_sound_click();
    type_name("Your name", "Shown on your life total, on this board and on linked boards.", people::my_name(), false,
              [](const char *n, bool) -> const char * {
                  people::set_my_name(n);
                  ui_sound_up();
                  ui_refresh_all();
                  ui_rebuild_async();
                  to_tab();
                  return nullptr;
              }, to_tab);
}

static void device_name_cb(lv_event_t *)
{
    ui_sound_click();
    type_name("Device name", "What others see when they look for a game you host. Leave it empty to use the board's own name.", people::device_name(), false,
              [](const char *n, bool) -> const char * {
                  people::set_device_name(n);
                  ui_sound_up();
                  to_tab();
                  return nullptr;
              }, to_tab);
}

static void new_player_cb(lv_event_t *)
{
    ui_sound_click();
    type_name("New player", "Pick them in a new game to count their wins and losses.", "", false,
              [](const char *n, bool) -> const char * {
                  if (!n[0]) return "Type a name first.";
                  if (people::find(n)) return TAKEN;
                  if (!people::add(n)) return FULL;
                  ui_sound_up();
                  to_tab();
                  return nullptr;
              }, to_tab);
}

static void person_cb(lv_event_t *e)
{
    ui_sound_click();
    s_pid = (uint16_t)(uintptr_t)lv_event_get_user_data(e);
    show_person();
}

static void name_row(lv_obj_t *s, const char *name, const char *hint, const char *val, bool set, lv_event_cb_t cb)
{
    lv_obj_t *b = theme::button(s, nullptr, lv_pct(100), 54, cb, nullptr);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_align(theme::label(b, name, &lv_font_montserrat_16, theme::text()), LV_ALIGN_LEFT_MID, 10, -10);
    lv_obj_align(theme::label(b, hint, &lv_font_montserrat_12, theme::text_dim()), LV_ALIGN_LEFT_MID, 10, 12);
    lv_obj_align(theme::label(b, val, &lv_font_montserrat_16, set ? theme::text() : theme::text_dim()), LV_ALIGN_RIGHT_MID, -34, 0);
    lv_obj_align(theme::label(b, LV_SYMBOL_EDIT, &lv_font_montserrat_16, theme::text_dim()), LV_ALIGN_RIGHT_MID, -10, 0);
}

static void fill_tab()
{
    if (!s_tab) return;
    const lv_coord_t y = lv_obj_get_scroll_y(s_tab);
    lv_obj_clean(s_tab);
    const Person &me = people::me();
    lv_obj_t *s = ui_section(s_tab, "YOUR PROFILE");
    lv_obj_t *r = ui_row(s, 70);
    const int v[3] = {me.won, me.lost, me.drawn};
    static const char *const T[3] = {"Wins", "Losses", "Draws"};
    for (int k = 0; k < 3; k++) {
        lv_obj_t *b = box(r, 0, 0, 10, 70);
        lv_obj_set_flex_grow(b, 1);
        char t[8];
        snprintf(t, sizeof t, "%d", v[k]);
        lv_obj_align(theme::label(b, t, &lv_font_montserrat_28, k == 0 ? theme::good() : k == 1 ? theme::bad() : theme::text()), LV_ALIGN_TOP_MID, 0, 8);
        lv_obj_align(theme::label(b, T[k], &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_BOTTOM_MID, 0, -7);
    }
    const char *mine = people::my_name();
    name_row(s, "Your name", "Shown on your life total", mine[0] ? mine : "Not set", mine[0], my_name_cb);
    name_row(s, "Device name", "Shown when you host", people::device_name()[0] ? people::device_name() : "Not set", people::device_name()[0], device_name_cb);
    s = ui_section(s_tab, "OTHER PLAYERS");
    theme::set_fill(theme::button(s, LV_SYMBOL_PLUS "  New player", lv_pct(100), 44, new_player_cb, nullptr), theme::accent());
    uint16_t id[people::MAX];
    const int n = people::list(id);
    for (int i = 0; i < n; i++) person_row(s, *people::get(id[i]), 50, true, person_cb);
    if (!n) {
        lv_obj_t *l = theme::label(s, "Nobody yet. Players you save in a new game, and people who link their own board, show up here.", &lv_font_montserrat_16, theme::text_dim());
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(l, lv_pct(100));
    }
    lv_obj_update_layout(s_tab);
    lv_obj_scroll_to_y(s_tab, y, LV_ANIM_OFF);
}

void ui_people_build(lv_obj_t *tab) { s_tab = tab; fill_tab(); }
void ui_people_tab_gone() { s_tab = nullptr; close_page(); }
void ui_people_close() { close_page(); }

// ---------------------------------------------------------------- one player

static void edit_name_cb(lv_event_t *)
{
    ui_sound_click();
    const Person *p = people::get(s_pid);
    if (!p) return;
    type_name("Edit name", people::synced(*p) ? "A name you type here stays, also when they rename their board. Leave it empty to follow their board." : "",
              p->name, false,
              [](const char *n, bool) -> const char * {
                  const Person *q = people::get(s_pid);
                  if (!n[0] && !(q && q->theirs[0])) return "Type a name first.";
                  if (n[0] && people::find(n, s_pid)) return "You already have a player with that name. Merge them if they are the same person.";
                  people::rename(s_pid, n);
                  ui_sound_up();
                  ui_refresh_all();
                  ui_rebuild_async();
                  show_person();
                  return nullptr;
              }, show_person);
}

static void merge_cb(lv_event_t *) { ui_sound_click(); show_merge(); }

static void delete_ask_cb(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_current_target(e);
    const bool yes = lv_msgbox_get_active_btn(m) == 0;
    lv_msgbox_close(m);
    if (!yes) return;
    people::remove(s_pid);
    ui_sound_down();
    to_tab();
}

static void delete_cb(lv_event_t *)
{
    ui_sound_click();
    const Person *p = people::get(s_pid);
    if (!p) return;
    char t[40];
    snprintf(t, sizeof t, "Delete %s?", p->name);
    ui_ask(t, "Their wins and losses are erased. Yours stay.", delete_ask_cb, nullptr);
}

static void show_person()
{
    const Person *q = people::get(s_pid);
    if (!q) { to_tab(); return; }
    const Person &p = *q;
    lv_obj_t *pg = page(p.name, to_tab);
    sync_icon(pg, lv_obj_get_child(pg, 1), p);
    char t[40];
    const int v[4] = {people::games(p), people::win_rate(p), p.won, p.lost};
    static const char *const T[4] = {"Games", "Win rate", "Wins", "Losses"};
    for (int k = 0; k < 4; k++) {
        lv_obj_t *b = box(pg, 8 + k % 2 * 156, 66 + k / 2 * 88, 148, 80);
        snprintf(t, sizeof t, k == 1 ? "%d%%" : "%d", v[k]);
        lv_obj_align(theme::label(b, t, &lv_font_montserrat_32, k == 2 ? theme::good() : k == 3 ? theme::bad() : theme::text()), LV_ALIGN_TOP_MID, 0, 10);
        lv_obj_align(theme::label(b, T[k], &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_BOTTOM_MID, 0, -8);
    }
    lv_obj_t *b = box(pg, 8, 242, 304, 96);
    snprintf(t, sizeof t, "You against %s", p.name);
    lv_obj_align(theme::label(b, t, &lv_font_montserrat_16, theme::text()), LV_ALIGN_TOP_MID, 0, 10);
    snprintf(t, sizeof t, "%d won, %d lost", p.beat, p.lost_to);
    lv_obj_align(theme::label(b, t, &lv_font_montserrat_28, theme::text()), LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_obj_set_pos(theme::button(pg, "Edit name", 148, 48, edit_name_cb, nullptr), 8, 350);
    lv_obj_t *m = theme::button(pg, "Merge", 148, 48, merge_cb, nullptr);
    lv_obj_set_pos(m, 164, 350);
    uint16_t id[people::MAX];
    if (people::list(id) < 2) { lv_obj_set_style_opa(m, LV_OPA_50, 0); lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE); }
    lv_obj_t *d = theme::button(pg, "Delete player", 304, 48, delete_cb, nullptr);
    lv_obj_set_pos(d, 8, 410);
    red(d);
}

// ---------------------------------------------------------------- merging two players

static void merge_go_cb(lv_event_t *e)
{
    const Person *a = people::get(s_pid), *b = people::get(s_other);
    if (!a || !b) return;
    char keep[NAME_LEN];
    snprintf(keep, sizeof keep, "%s", lv_event_get_user_data(e) ? b->name : a->name);
    people::merge(s_pid, s_other, keep);
    ui_sound_up();
    ui_refresh_all();
    ui_rebuild_async();
    show_person();
}

static void merge_with_cb(lv_event_t *e)
{
    ui_sound_click();
    s_other = (uint16_t)(uintptr_t)lv_event_get_user_data(e);
    const Person *a = people::get(s_pid), *b = people::get(s_other);
    if (!a || !b) return;
    lv_obj_t *pg = page("Same person?", show_merge);
    lv_obj_t *x = box(pg, 8, 66, 304, 118);
    char t[128];
    for (int i = 0; i < 2; i++) {
        const Person &p = i ? *b : *a;
        lv_obj_t *n = theme::label(x, p.name, &lv_font_montserrat_16, theme::text());
        lv_obj_set_pos(n, 12, 12 + i * 28);
        sync_icon(x, n, p);
        record(t, sizeof t, p);
        lv_obj_align(theme::label(x, t, &lv_font_montserrat_16, theme::text_dim()), LV_ALIGN_TOP_RIGHT, -12, 12 + i * 28);
    }
    lv_obj_align(theme::label(x, "Together", &lv_font_montserrat_18, theme::text()), LV_ALIGN_TOP_LEFT, 12, 80);
    record(t, sizeof t, a->won + b->won, a->lost + b->lost, a->drawn + b->drawn);
    lv_obj_align(theme::label(x, t, &lv_font_montserrat_18, theme::text()), LV_ALIGN_TOP_RIGHT, -12, 80);
    const bool same = !strcmp(a->name, b->name), sync = people::synced(*a) || people::synced(*b);
    snprintf(t, sizeof t, "%s\n\nMerging cannot be undone.", sync ? "Games from their own board count here too from now on." : "Their results are added together.");
    lv_obj_t *l = theme::label(pg, t, &lv_font_montserrat_16, theme::text_dim());
    centered(l, 296);
    lv_obj_set_pos(l, 12, 200);
    if (same) {
        lv_obj_t *q = theme::button(pg, "Merge", 304, 56, merge_go_cb, nullptr);
        lv_obj_set_pos(q, 8, 344);
        lv_obj_set_style_text_font(lv_obj_get_child(q, 0), &lv_font_montserrat_20, 0);
        theme::set_fill(q, theme::accent());
    } else {
        l = theme::label(pg, "Merge, and keep which name?", &lv_font_montserrat_16, theme::text());
        centered(l, 296);
        lv_obj_set_pos(l, 12, 314);
        for (int i = 0; i < 2; i++) {
            lv_obj_t *q = theme::button(pg, (i ? b : a)->name, 148, 56, merge_go_cb, (void *)(intptr_t)i);
            lv_obj_set_pos(q, 8 + i * 156, 344);
            theme::set_fill(q, theme::accent());
        }
    }
    lv_obj_set_pos(theme::button(pg, "Cancel", 304, 52, back_cb, nullptr), 8, 410);
}

static void show_merge()
{
    const Person *me = people::get(s_pid);
    if (!me) { to_tab(); return; }
    char t[32];
    snprintf(t, sizeof t, "Merge %s with", me->name);
    lv_obj_t *l = scroll_list(page(t, show_person), 66);
    uint16_t id[people::MAX];
    const int n = people::list(id);
    for (int same = 1; same >= 0; same--)            // the ones with the same name first
        for (int i = 0; i < n; i++) {
            const Person &p = *people::get(id[i]);
            if (p.pid != s_pid && !strcasecmp(p.name, me->name) == same) person_row(l, p, 54, false, merge_with_cb);
        }
}

// ---------------------------------------------------------------- who sits in a seat (start_screen.cpp)

static people::Seat *s_seats;            // of the game being set up
static int           s_seat, s_seat_n;
static void        (*s_seat_done)();

static void show_pick();

static void take_seat(uint16_t pid, const char *name)
{
    s_seats[s_seat] = {};
    s_seats[s_seat].pid = pid;
    snprintf(s_seats[s_seat].name, NAME_LEN, "%s", name);
    close_page();
    s_seat_done();
}

static void pick_cb(lv_event_t *e)
{
    ui_sound_click();
    take_seat((uint16_t)(uintptr_t)lv_event_get_user_data(e), "");
}

static void pick_new_cb(lv_event_t *)
{
    ui_sound_click();
    char t[24];
    snprintf(t, sizeof t, "Player %d's name", s_seat + 1);
    type_name(t, "", s_seats[s_seat].pid ? "" : s_seats[s_seat].name, true,
              [](const char *n, bool save) -> const char * {
                  if (!n[0]) return "Type a name first.";
                  uint16_t pid = people::GUEST;
                  if (save) {
                      if (people::find(n)) return TAKEN;
                      if (!(pid = people::add(n))) return FULL;
                  }
                  ui_sound_up();
                  take_seat(pid, pid ? "" : n);
                  return nullptr;
              }, show_pick);
}

static void show_pick()
{
    char t[24];
    snprintf(t, sizeof t, "Player %d", s_seat + 1);
    lv_obj_t *pg = page(t, [] { close_page(); s_seat_done(); });
    auto small = [&](const char *txt, int x, lv_event_cb_t cb) {
        lv_obj_t *b = theme::button(pg, txt, 148, 48, cb, nullptr);
        lv_obj_set_pos(b, x, 66);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_18, 0);
        return b;
    };
    small("Guest", 8, pick_cb);
    theme::set_fill(small(LV_SYMBOL_PLUS "  New player", 164, pick_new_cb), theme::accent());
    lv_obj_t *l = scroll_list(pg, 126);
    uint16_t id[people::MAX + 1] = {people::ME};
    const int n = 1 + people::list(id + 1);
    for (int i = 0; i < n; i++) {
        const Person &p = *people::get(id[i]);
        const char *name = i ? p.name : people::my_name()[0] ? people::my_name() : "You";
        int at = -1;
        for (int k = 0; k < s_seat_n; k++) if (s_seats[k].pid == id[i]) at = k;
        lv_obj_t *b = theme::button(l, nullptr, lv_pct(100), 50, pick_cb, (void *)(uintptr_t)id[i]);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_t *q = theme::label(b, name, &lv_font_montserrat_20, theme::text());
        lv_obj_align(q, LV_ALIGN_LEFT_MID, 14, 0);
        sync_icon(b, q, p);
        if (at < 0 && (i || !people::my_name()[0])) continue;
        if (at >= 0) snprintf(t, sizeof t, "Player %d", at + 1);
        lv_obj_align(theme::label(b, at < 0 ? "You" : t, &lv_font_montserrat_14, theme::text_dim()), LV_ALIGN_RIGHT_MID, -14, 0);
        if (at < 0 || at == s_seat) continue;
        lv_obj_set_style_opa(b, LV_OPA_50, 0);
        lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE);
    }
}

void ui_people_pick(int player, people::Seat *seats, int n, void (*done)())
{
    s_seat = player;
    s_seats = seats;
    s_seat_n = n;
    s_seat_done = done;
    show_pick();
}

// ---------------------------------------------------------------- over the game: who won, the same player?

static lv_obj_t *s_ask;                  // backdrop, nullptr when closed
static enum { ASK_WON, ASK_SAME } s_asks;
static uint32_t  s_ask_game;             // the game it is about
static people::Saved s_ask_saved;        // ... and its result when it opened
static void    (*s_go)(void *);          // the game was about to be ended: go on with that
static void     *s_go_user;
static uint16_t  s_same[2];

static uint8_t out_now()
{
    const Game &g = session_game();
    uint8_t m = 0;
    for (int i = 0; i < g.num_players(); i++) if (g.is_out(i)) m |= (uint8_t)(1 << i);
    return m;
}

static int sides()
{
    const Game &g = session_game();
    int n = 0;
    for (int i = 0; i < g.num_players(); i++) n += g.lead(i) == i;
    return n;
}

// Best of 3 and Kingdoms know who won by themselves.
static bool can_ask()
{
    const Game &g = session_game();
    return !g.state().best_of_3 && !g.kingdom() && sides() > 1 && people::any_saved();
}

static void ask_close()
{
    if (s_ask) lv_obj_del_async(s_ask);
    s_ask = nullptr;
}

static lv_obj_t *ask_box()
{
    ui_dim_wake();
    s_ask_game = session_game().state().game_id;
    s_ask_saved = people::saved();
    s_ask = lv_obj_create(lv_layer_top());
    theme::plain(s_ask);
    lv_obj_set_size(s_ask, 320, 480);
    lv_obj_set_style_bg_color(s_ask, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_ask, LV_OPA_60, 0);
    lv_obj_add_flag(s_ask, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *b = lv_obj_create(s_ask);
    theme::plain(b);
    lv_obj_set_size(b, 300, LV_SIZE_CONTENT);
    lv_obj_center(b);
    lv_obj_set_style_bg_color(b, theme::surface(), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, theme::rad(16), 0);
    lv_obj_set_style_border_width(b, 3, 0);
    lv_obj_set_style_border_color(b, theme::accent(), 0);
    lv_obj_set_style_pad_all(b, 12, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(b, 8, 0);
    lv_obj_set_style_pad_column(b, 8, 0);
    return b;
}

static void ask_text(lv_obj_t *b, const char *s, const lv_font_t *f, lv_color_t c)
{
    lv_obj_t *l = theme::label(b, s, f, c);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    centered(l, lv_pct(100));
}

enum : intptr_t { WON_DRAW = 0x100, WON_KEEP, WON_SKIP };   // or the players who won, as bits

static void won_cb(lv_event_t *e)
{
    const intptr_t w = (intptr_t)lv_event_get_user_data(e);
    void (*go)(void *) = s_go;
    ask_close();
    if (w == WON_KEEP) { ui_sound_click(); if (!go) people::seen(out_now(), false); return; }
    people::seen(out_now(), w == WON_SKIP);
    if (w == WON_SKIP) ui_sound_click();
    else {
        const uint8_t bits = w == WON_DRAW ? 0 : (uint8_t)w;
        people::record(bits);
        link_share_result(bits);
        ui_sound_up();
    }
    session_save_now();
    if (go) go(s_go_user);
}

static void won_show()
{
    const Game &g = session_game();
    lv_obj_t *b = ask_box();
    s_asks = ASK_WON;
    ask_text(b, "Who won?", &lv_font_montserrat_24, theme::text());
    ask_text(b, "Saved to everyone's stats", &lv_font_montserrat_14, theme::text_dim());
    const int k = sides();
    const bool teams = k < g.num_players();      // a button for each side, with all their names
    int left = k;
    for (int i = 0; i < g.num_players(); i++) {
        if (g.lead(i) != i) continue;
        char t[MAX_PLAYERS * (NAME_LEN + 2)] = "";
        intptr_t bits = 0;
        for (int p = 0; p < g.num_players(); p++) {
            if (!g.same_team(p, i)) continue;
            if (bits) strcat(t, ", ");
            strcat(t, g.player(p).name);
            bits |= 1 << p;
        }
        const bool wide = teams || (left-- == 1 && k % 2);        // two in a row, an odd one fills its own
        const lv_color_t c = theme::player(g.player(i).color);
        lv_obj_t *q = theme::button(b, t, wide ? 270 : 131, k > 4 ? 48 : 64, won_cb, (void *)bits);
        theme::fill(q, c);
        lv_obj_set_style_pad_all(q, 2, 0);
        lv_obj_t *l = lv_obj_get_child(q, 0);
        lv_obj_set_style_text_font(l, teams ? &lv_font_montserrat_16 : &lv_font_montserrat_18, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        centered(l, wide ? 256 : 123);
        lv_obj_set_style_text_color(l, theme::outline() ? theme::text() : theme::on(c), 0);
        if (g.sides_in() == 1 && !g.side_out(i)) {                       // the last one standing
            lv_obj_set_style_outline_width(q, 3, 0);
            lv_obj_set_style_outline_pad(q, 1, 0);
            lv_obj_set_style_outline_color(q, theme::text(), 0);
        }
    }
    theme::button(b, "Draw", 131, 46, won_cb, (void *)WON_DRAW);
    lv_obj_set_style_text_font(lv_obj_get_child(theme::button(b, "Keep playing", 131, 46, won_cb, (void *)WON_KEEP), 0), &lv_font_montserrat_16, 0);
    theme::button(b, "Don't save this game", 270, 46, won_cb, (void *)WON_SKIP);
}

// Before a game is ended, started over or replaced: asks who won it, then calls go.
bool ui_people_before(void (*go)(void *), void *user)
{
    const Game &g = session_game();
    bool played = false;
    for (int i = 0; i < g.num_players(); i++) played |= g.player(i).life != g.start_life(i) || g.is_out(i);
    if (s_ask || !played || !can_ask() || people::saved() != people::Saved::No || link_waiting()) return false;
    s_go = go;
    s_go_user = user;
    won_show();
    return true;
}

static void same_cb(lv_event_t *e)
{
    const int what = (int)(intptr_t)lv_event_get_user_data(e);
    ask_close();
    if (what) { ui_sound_click(); people::same_answer(s_same[0], s_same[1], what == 2); return; }
    const Person *p = people::get(s_same[1]);
    if (!p) return;
    char name[NAME_LEN];
    snprintf(name, sizeof name, "%s", p->name);
    people::merge(s_same[1], s_same[0], name);
    ui_sound_up();
}

static void same_show()
{
    const Person *p = people::get(s_same[0]), *o = people::get(s_same[1]);
    if (!p || !o) return;
    lv_obj_t *b = ask_box();
    s_asks = ASK_SAME;
    char t[128], r[40];
    ask_text(b, ICON_SYNC, &font_icons_24, theme::accent());
    snprintf(t, sizeof t, "Is this the same %s?", o->name);
    ask_text(b, t, &lv_font_montserrat_20, theme::text());
    record(r, sizeof r, *o);
    snprintf(t, sizeof t, "%s joined with their own board. You already have a profile called %s: %s", p->name, o->name, r);
    ask_text(b, t, &lv_font_montserrat_16, theme::text_dim());
    lv_obj_t *q = theme::button(b, "Yes, merge them", 270, 56, same_cb, nullptr);
    lv_obj_set_style_text_font(lv_obj_get_child(q, 0), &lv_font_montserrat_18, 0);
    theme::set_fill(q, theme::accent());
    theme::button(b, "No, someone else", 270, 50, same_cb, (void *)1);
    theme::button(b, "Decide later", 270, 50, same_cb, (void *)2);
}

bool ui_people_asks() { return s_ask; }

void ui_people_tick()
{
    people::tick();
    const uint8_t out = out_now();
    if ((people::seen_out() & ~out) && people::seen_out()) people::seen(people::seen_out() & out, false);   // back in: ask again the next time
    if (s_ask) {
        const bool other = session_game().state().game_id != s_ask_game;
        const bool answered = s_asks == ASK_WON && people::saved() != s_ask_saved;          // on a linked board
        const bool back = s_asks == ASK_WON && !s_go && session_game().sides_in() > 1;      // undone
        if (other || answered || back) ask_close();
        if (answered) people::seen(out, false);
        return;
    }
    if (lv_obj_get_child_cnt(lv_layer_top()) > 0) return;   // later, when nothing covers the game
    if (people::same_question(&s_same[0], &s_same[1])) { same_show(); return; }
    if (!can_ask() || session_game().sides_in() > 1 || !(out & ~people::seen_out()) || !ui_out_settled()) return;
    if (link_is_client() && link_status() != LinkStatus::Linked) return;   // host gone: the menu is needed
    if (people::saved() == people::Saved::Yes && link_boards() > 1 && !people::seen_out()) { people::seen(out, false); return; }   // answered on another board already
    s_go = nullptr;
    won_show();
}
