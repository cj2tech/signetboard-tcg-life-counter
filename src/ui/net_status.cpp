// What the game screen shows about Wi-Fi and sync (linked boards):
// - the outline around the menu button: its left half is Wi-Fi, its right half sync,
//   or one of them on both sides (session_outline; Auto: while the other one is off)
// - a banner at the top for a few seconds when something changes
// Gray players are in game_screen.cpp (ui_away_tick).
#include "ui.h"
#include "theme.h"
#include "../game/session.h"
#include "../net/link.h"
#include "../net/wlan.h"
#include "../hal/audio.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

enum Look : uint8_t { L_OFF, L_GOOD, L_BUSY, L_LOST, L_BAD, L_PAUSED };
static constexpr uint32_t FADE_MS = 500, FRAME_MS = 40, SWING_MS = 1600;

static lv_color_t look_color(Look l)
{
    switch (l) {
    case L_GOOD: return lv_color_hex(0x4ADE80);
    case L_LOST: return lv_color_hex(0xFFB020);
    case L_BAD:  return lv_color_hex(0xFF5C5C);
    case L_PAUSED: return lv_color_hex(0x8A94A3);
    default:     return lv_color_white();
    }
}

// 0..255 over FADE_MS, slow at both ends
static uint8_t ease(uint32_t ms)
{
    if (ms >= FADE_MS) return 255;
    const float k = (float)ms / FADE_MS;
    return (uint8_t)(255 * k * k * (3 - 2 * k));
}

// ---------------------------------------------------------------- outline

static constexpr int OW = 54, OH = 62;       // the menu button's D20 is 46 x 52
static constexpr int STEPS = 48;             // colors along a half, from the bottom point to the top one
struct Step { lv_color_t c; uint8_t a; };
struct Half {
    Look     look;
    uint32_t since;
    Step     from[STEPS], now[STEPS];        // as it was when the look changed, and on the screen
};
static Half      s_half[2];                  // Wi-Fi, sync
static uint8_t  *s_px, *s_cover, *s_step;    // the picture, and per pixel how much of it is outline and which step
static lv_img_dsc_t s_img;
static lv_obj_t *s_outline;

static uint8_t *big_alloc(size_t n)
{
#ifdef ESP_PLATFORM
    if (void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return (uint8_t *)p;   // not from the small internal memory
#endif
    return (uint8_t *)lv_mem_alloc(n);
}

// Where the outline is: a hexagon around the die, 4 px wide, its points up and down.
static bool shape()
{
    if (s_cover) return true;
    uint8_t *m = big_alloc(2 * OW * OH);
    if (!m) return false;
    static constexpr float C = 0.8660254f, T = 0.5773503f, R = 28.5f;   // R: middle of the line, to a corner
    for (int j = 0; j < OH; j++)
        for (int i = 0; i < OW; i++) {
            const float x = fabsf(i + 0.5f - OW / 2.0f), y = j + 0.5f - OH / 2.0f;
            const float d = fabsf(fmaxf(x, x * 0.5f + fabsf(y) * C) - R * C);
            const float in = LV_CLAMP(0.0f, 2.5f - d, 1.0f);
            const float s = y > x * T ? x / (R * C) : y < -x * T ? 3 - x / (R * C) : 1.5f - y / R;   // 0..3: three sides
            m[j * OW + i] = (uint8_t)(in * 255);
            m[OW * OH + j * OW + i] = (uint8_t)LV_CLAMP(0, (int)(s * STEPS / 3), STEPS - 1);
        }
    s_cover = m;
    s_step = m + OW * OH;
    return true;
}

static void draw(uint8_t *px, const Step *left, const Step *right)
{
    for (int k = 0; k < OW * OH; k++) {
        const Step &s = (k % OW < OW / 2 ? left : right)[s_step[k]];
        memcpy(px, &s.c, sizeof s.c);
        px[sizeof s.c] = (uint8_t)(s_cover[k] * s.a / 255);
        px += LV_IMG_PX_SIZE_ALPHA_BYTE;
    }
}

static void as_img(lv_img_dsc_t &img, const uint8_t *px)
{
    img.header.always_zero = 0;
    img.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
    img.header.w = OW;
    img.header.h = OH;
    img.data_size = OW * OH * LV_IMG_PX_SIZE_ALPHA_BYTE;
    img.data = px;
}

// Connecting: a light swings between the two points.
static lv_color_t step_color(Look l, int i, uint32_t now)
{
    const lv_color_t c = look_color(l);
    if (l != L_BUSY) return c;
    const float at = 0.5f - 0.5f * cosf(2 * (float)M_PI * (now % SWING_MS) / SWING_MS);
    const float k = 1.35f * (1 - fabsf((i + 0.5f) / STEPS - at) / 0.34f);
    return lv_color_mix(c, lv_color_hex(0x39424F), (uint8_t)(255 * LV_CLAMP(0.0f, k, 1.0f)));
}

static void half_set(Half &h, Look l, uint32_t now)
{
    if (l == h.look) return;
    memcpy(h.from, h.now, sizeof h.from);
    h.look = l;
    h.since = now;
}

// What a side shows, 0 = left, 1 = right. True = sync, false = Wi-Fi.
static Look s_wifi, s_sync;                  // now
static bool side_sync(int side)
{
    switch (session_outline()) {
    case MenuOutline::Wifi: return false;
    case MenuOutline::Sync: return true;
    case MenuOutline::Auto: if ((s_wifi == L_OFF) != (s_sync == L_OFF)) return s_wifi == L_OFF; break;
    default: break;
    }
    return side;
}

static bool half_tick(Half &h, uint32_t now)     // true: it looks different
{
    const uint32_t ms = now - h.since;
    if (ms > FADE_MS + 2 * FRAME_MS && h.look != L_BUSY && h.now[0].a == (h.look == L_OFF ? 0 : 255)) return false;
    const uint8_t k = ease(ms);
    bool changed = false;
    for (int i = 0; i < STEPS; i++) {
        const Step f = h.from[i];
        Step s;
        if (h.look == L_OFF) s = {f.c, (uint8_t)(f.a * (255 - k) / 255)};
        else {
            s.c = step_color(h.look, i, now);
            if (f.a) s.c = lv_color_mix(s.c, f.c, k);
            s.a = (uint8_t)(f.a + (255 - f.a) * k / 255);
        }
        changed |= s.c.full != h.now[i].c.full || s.a != h.now[i].a;
        h.now[i] = s;
    }
    return changed;
}

// While the game screen is made: over the tiles, under the buttons.
void ui_net_build(lv_obj_t *scr, lv_point_t menu)
{
    if (!shape()) return;
    if (!s_px) {
        s_px = big_alloc(OW * OH * LV_IMG_PX_SIZE_ALPHA_BYTE);
        if (!s_px) return;
        draw(s_px, s_half[0].now, s_half[1].now);
        as_img(s_img, s_px);
    }
    s_outline = lv_img_create(scr);
    lv_obj_add_event_cb(s_outline, [](lv_event_t *) { s_outline = nullptr; }, LV_EVENT_DELETE, nullptr);
    lv_obj_clear_flag(s_outline, LV_OBJ_FLAG_CLICKABLE);
    lv_img_set_src(s_outline, &s_img);
    lv_obj_set_pos(s_outline, menu.x - OW / 2, menu.y - OH / 2);
}

lv_obj_t *ui_net_outline() { return s_outline; }

static void outline_tick(uint32_t now)
{
    static uint32_t last;
    if (!s_px || now - last < FRAME_MS) return;
    last = now;
    const bool a = half_tick(s_half[0], now), b = half_tick(s_half[1], now);
    if (!a && !b) return;
    draw(s_px, s_half[0].now, s_half[1].now);
    lv_img_cache_invalidate_src(&s_img);
    if (!s_outline) return;
    lv_obj_invalidate(s_outline);
    ui_rot_dirty(s_outline);
}

// Settings: the menu button with a name on each half.
static uint8_t     *s_pic_px;
static lv_img_dsc_t s_pic_img;
static lv_obj_t    *s_pic, *s_pic_line[2], *s_pic_name[2];

static lv_obj_t    *s_pic_text;
static uint32_t     s_pic_at;                // Auto: its animation started

static void pic_name(int side, bool sync)
{
    const char *const t = sync ? LV_SYMBOL_REFRESH "  Sync" : LV_SYMBOL_WIFI "  Wi-Fi";
    if (strcmp(lv_label_get_text(s_pic_name[side]), t)) lv_label_set_text(s_pic_name[side], t);
}

static void pic_draw(uint8_t left, uint8_t right)
{
    Step s[2][STEPS];
    for (int i = 0; i < STEPS; i++) { s[0][i] = {look_color(L_GOOD), left}; s[1][i] = {look_color(L_GOOD), right}; }
    draw(s_pic_px, s[0], s[1]);
    lv_img_cache_invalidate_src(&s_pic_img);
    lv_obj_invalidate(s_pic);
}

// Auto, by example: only Wi-Fi is on, then both, then only sync. A side that changes fades out and in.
static void pic_tick(uint32_t now)
{
    static constexpr uint32_t CASE_MS = 3000;
    static const struct { bool sync[2]; const char *text; } CASES[3] = {
        {{false, false}, "Only Wi-Fi is on"}, {{false, true}, "Both are on"}, {{true, true}, "Only sync is on"}};
    static uint32_t last;
    if (!s_pic || session_outline() != MenuOutline::Auto || now - last < FRAME_MS) return;
    last = now;
    const uint32_t ms = (now - s_pic_at) % CASE_MS;
    const int at = (now - s_pic_at) / CASE_MS % 3, before = (at + 2) % 3;
    if (ms > 2 * FADE_MS + 2 * FRAME_MS) return;         // it just stands there
    const bool out = ms < FADE_MS;
    const uint8_t k = out ? 255 - ease(ms) : ease(ms - FADE_MS);
    uint8_t opa[2];
    for (int i = 0; i < 2; i++) {
        opa[i] = CASES[at].sync[i] == CASES[before].sync[i] ? 255 : k;
        pic_name(i, CASES[out ? before : at].sync[i]);
        lv_obj_set_style_text_opa(s_pic_name[i], opa[i], 0);
        lv_obj_set_style_bg_opa(s_pic_line[i], opa[i], 0);
    }
    pic_draw(opa[0], opa[1]);
    lv_label_set_text_static(s_pic_text, CASES[out ? before : at].text);
    lv_obj_set_style_text_opa(s_pic_text, k, 0);
}

static void show(lv_obj_t *o, bool on)
{
    if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

void ui_net_picture_refresh()
{
    if (!s_pic) return;
    const MenuOutline o = session_outline();
    for (int i = 0; i < 2; i++) {
        pic_name(i, o == MenuOutline::Sync || (o == MenuOutline::Both && i));      // one of them: on both sides
        lv_obj_set_style_text_opa(s_pic_name[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_opa(s_pic_line[i], LV_OPA_COVER, 0);
        show(s_pic_name[i], o != MenuOutline::Off);
        show(s_pic_line[i], o != MenuOutline::Off);
    }
    pic_draw(255, 255);
    show(s_pic, o != MenuOutline::Off);
    show(s_pic_text, o == MenuOutline::Auto);
    s_pic_at = lv_tick_get() - FADE_MS;              // fades in with the first case
}

void ui_net_picture(lv_obj_t *parent)
{
    lv_obj_t *box = lv_obj_create(parent);
    theme::plain(box);
    lv_obj_set_size(box, lv_pct(100), OH + 8);
    if (!shape()) return;
    if (!s_pic_px) {
        s_pic_px = big_alloc(OW * OH * LV_IMG_PX_SIZE_ALPHA_BYTE);
        if (!s_pic_px) return;
        as_img(s_pic_img, s_pic_px);
    }
    lv_obj_t *o = s_pic = lv_img_create(box);
    lv_obj_add_event_cb(o, [](lv_event_t *e) { if (s_pic == lv_event_get_target(e)) s_pic = nullptr; }, LV_EVENT_DELETE, nullptr);
    lv_img_set_src(o, &s_pic_img);
    lv_obj_center(o);
    o = lv_img_create(box);
    lv_img_set_src(o, ui_menu_die());
    lv_obj_center(o);
    for (int i = 0; i < 2; i++) {
        const int side = i ? 1 : -1;
        o = s_pic_line[i] = lv_obj_create(box);              // the line to its half
        theme::plain(o);
        lv_obj_set_size(o, 24, 2);
        lv_obj_set_style_bg_color(o, theme::text_dim(), 0);
        lv_obj_align(o, LV_ALIGN_CENTER, side * (OW / 2 + 4 + 12), 0);
        o = s_pic_name[i] = theme::label(box, "", &lv_font_montserrat_16, theme::text());
        lv_obj_align(o, i ? LV_ALIGN_LEFT_MID : LV_ALIGN_RIGHT_MID, lv_pct(side * 50), 0);
        lv_obj_set_style_translate_x(o, side * (OW / 2 + 34), 0);
    }
    s_pic_text = theme::label(parent, "", &lv_font_montserrat_14, theme::text_dim());
    lv_obj_set_width(s_pic_text, lv_pct(100));
    lv_obj_set_style_text_align(s_pic_text, LV_TEXT_ALIGN_CENTER, 0);
    ui_net_picture_refresh();
}

// ---------------------------------------------------------------- how it is going

// Wi-Fi tries again and again while its network is away: that stays "lost" until it is back.
static char s_ssid[WLAN_SSID_LEN];       // the network it is, or was last, connected to
static Look wifi_look(uint32_t now)
{
    static Look look = L_OFF;
    static WlanStatus st = WlanStatus::Off;
    static uint32_t since;
    const WlanStatus s = wlan_status();
    if (s != st) { st = s; since = now; }
    const uint32_t ms = now - since;
    const char *const name = wlan_ssid();
    switch (s) {
    case WlanStatus::Off:       look = L_OFF; break;
    case WlanStatus::Connected:
        look = L_GOOD;
        if (strcmp(s_ssid, name)) snprintf(s_ssid, sizeof s_ssid, "%s", name);
        break;
    case WlanStatus::Connecting:
        if ((look == L_LOST || look == L_BAD) && (!*name || !strcmp(name, s_ssid))) break;
        if (look != L_GOOD || ms > 1500) look = L_BUSY;     // a short break is not worth a word
        if (look == L_BUSY && *name) snprintf(s_ssid, sizeof s_ssid, "%s", name);
        break;
    case WlanStatus::Paused:    if (ms > 1500) look = L_PAUSED; break;
    case WlanStatus::Idle:
        if (wlan_error() == WlanError::WrongPassword) look = L_BAD;
        else if (ms > 4000) look = wlan_saved_count() ? L_LOST : L_OFF;     // no network picked yet: nothing to show
        break;
    }
    return look;
}

static Look sync_look()
{
    switch (link_status()) {
    case LinkStatus::Hosting:
    case LinkStatus::Linked:  return L_GOOD;
    case LinkStatus::Joining: return L_BUSY;
    case LinkStatus::Lost:    return link_host_away() == LinkAway::Quiet ? L_LOST : L_BAD;
    default:                  return link_enabled() ? L_PAUSED : L_OFF;     // on, but not at a table
    }
}

// Sync on the outline: the table, and for a moment the other boards that come and go.
static Look     s_event = L_OFF;         // L_BUSY: someone joined or is back, L_BAD: gone
static uint32_t s_event_at;
static int      s_boards;                // linked boards, as last told
// Hosting, and nobody is here yet or any more.
static bool alone() { return link_status() == LinkStatus::Hosting && (link_boards() < 2 || s_boards < 2); }
static void event(Look l, uint32_t now) { s_event = l == L_GOOD ? L_BUSY : l; s_event_at = now; }

static Look sync_outline(Look l, uint32_t now)
{
    if (l != L_GOOD) { s_event = L_OFF; return l; }
    for (int i = 0; i < session_game().num_players(); i++) if (link_away(i) == LinkAway::Quiet) return L_LOST;
    if (s_event != L_OFF && now - s_event_at >= (s_event == L_BUSY ? SWING_MS : 4000)) s_event = L_OFF;
    return s_event != L_OFF ? s_event : alone() ? L_PAUSED : l;
}

// ---------------------------------------------------------------- banner

static constexpr uint32_t SHOW_MS = 4000, MIN_MS = 1800;   // MIN_MS: if another one waits
static constexpr int BAN_W = 284, BAN_H = 52;
enum About : uint8_t { A_NONE, A_WIFI, A_SYNC, A_PLAYERS };
struct Msg { About about; Look look; uint8_t who; char title[48], text[48]; };
static Msg       s_wait[4];               // to come
static int       s_waits;
static Msg       s_msg, s_old;            // on the screen, and the one it replaces
static uint32_t  s_msg_at;
static uint8_t   s_ban_opa;
static uint8_t   s_ban_from;              // s_ban_opa when s_msg came
static uint32_t  s_gone_at;               // fading out since, 0 = no
static lv_obj_t *s_ban, *s_ban_title, *s_ban_text;

static Msg *say(About about, Look look, const char *title, uint8_t who = 0)
{
    Msg *m = nullptr;
    for (int i = 0; i < s_waits; i++) if (s_wait[i].about == about && s_wait[i].who == who) m = &s_wait[i];
    if (!m) {
        if (s_waits == 4) memmove(s_wait, s_wait + 1, --s_waits * sizeof(Msg));
        m = &s_wait[s_waits++];
    }
    m->about = about;
    m->look = look;
    m->who = who;
    snprintf(m->title, sizeof m->title, "%s", title);
    m->text[0] = 0;
    return m;
}

static void banner_hide()
{
    s_waits = 0;
    s_msg.about = s_old.about = A_NONE;
    s_ban_opa = 0;
    s_gone_at = 0;
    if (s_ban && !lv_obj_has_flag(s_ban, LV_OBJ_FLAG_HIDDEN)) { lv_obj_add_flag(s_ban, LV_OBJ_FLAG_HIDDEN); ui_rot_dirty(s_ban); }
}

static void banner_make(lv_obj_t *base)
{
    s_ban = lv_obj_create(base ? base : lv_layer_sys());
    if (!base && theme::scanlines()) lv_obj_move_to_index(s_ban, 0);
    lv_obj_add_event_cb(s_ban, [](lv_event_t *) { s_ban = nullptr; }, LV_EVENT_DELETE, nullptr);
    theme::plain(s_ban);
    lv_obj_clear_flag(s_ban, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_ban, BAN_W, BAN_H);
    lv_obj_align(s_ban, LV_ALIGN_TOP_MID, 0, 10);
    lv_obj_set_style_radius(s_ban, 12, 0);
    lv_obj_set_style_bg_color(s_ban, lv_color_hex(0x0F171E), 0);
    lv_obj_set_style_bg_opa(s_ban, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ban, 2, 0);
    s_ban_title = theme::label(s_ban, "", &lv_font_montserrat_16, lv_color_white());
    s_ban_text = theme::label(s_ban, "", &lv_font_montserrat_14, lv_color_hex(0xC8D0DA));
    for (int i = 0; i < 2; i++) {
        lv_obj_t *const l = i ? s_ban_text : s_ban_title;
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_size(l, BAN_W - 2 * 14 - 4, l == s_ban_title ? 20 : 18);
        lv_obj_set_pos(l, 14, l == s_ban_title ? 4 : 25);
    }
}

static void banner_tick(uint32_t now)
{
    static uint32_t last;
    if (now - last < FRAME_MS) return;
    last = now;
    if (s_waits && (!s_msg.about || s_gone_at || now - s_msg_at >= MIN_MS || (s_wait[0].about == s_msg.about && s_wait[0].who == s_msg.who))) {
        s_old = s_msg;
        if (s_gone_at) s_old.about = A_NONE;
        s_msg = s_wait[0];
        memmove(s_wait, s_wait + 1, --s_waits * sizeof(Msg));
        s_msg_at = now;
        s_ban_from = s_ban_opa;
        s_gone_at = 0;
    }
    if (!s_msg.about) return;
    const uint32_t ms = now - s_msg_at;
    if (!s_gone_at && !s_waits && ms >= SHOW_MS) s_gone_at = now ? now : 1;
    if (!s_gone_at && ms > FADE_MS + 2 * FRAME_MS && s_ban && s_ban_opa == 255) return;    // it just stands there

    // One message turns into the next: the frame's color, and the words out and in
    const uint8_t k = ease(ms);
    const bool swap = s_old.about != A_NONE;
    const Msg &m = swap && k < 128 ? s_old : s_msg;
    const uint8_t words = !swap ? 255 : k < 128 ? 255 - 2 * k : 2 * (k - 128) + 1;
    s_ban_opa = s_gone_at ? 255 - ease(now - s_gone_at) : (uint8_t)(s_ban_from + (255 - s_ban_from) * k / 255);
    if (s_gone_at && !s_ban_opa) { banner_hide(); return; }
    if (!s_ban) banner_make(ui_game_base());
    if (strcmp(lv_label_get_text(s_ban_title), m.title)) lv_label_set_text(s_ban_title, m.title);
    if (strcmp(lv_label_get_text(s_ban_text), m.text)) lv_label_set_text(s_ban_text, m.text);
    lv_obj_set_style_text_color(s_ban_title, look_color(m.look), 0);
    lv_obj_set_style_text_opa(s_ban_title, words, 0);
    lv_obj_set_style_text_opa(s_ban_text, words, 0);
    lv_obj_set_style_border_color(s_ban, swap ? lv_color_mix(look_color(s_msg.look), look_color(s_old.look), k) : look_color(s_msg.look), 0);
    lv_obj_set_y(s_ban, 10 + ui_link_ask_h());
    lv_obj_set_style_opa(s_ban, s_ban_opa, 0);
    lv_obj_clear_flag(s_ban, LV_OBJ_FLAG_HIDDEN);
    if (ui_game_base()) { lv_obj_update_layout(s_ban); ui_rot_dirty(s_ban); }
}

// ---------------------------------------------------------------- what to say

// One sound for everything that changed in this tick; getting worse after "lost" stays silent.
static Look s_sound = L_OFF;
static void sound(Look l, Look before = L_OFF)
{
    if (l == L_GOOD && s_sound == L_OFF) s_sound = l;
    else if ((l == L_LOST || l == L_BAD) && before != L_LOST && before != L_BAD) s_sound = L_BAD;
}

static const char *boards_text()
{
    static char t[32];
    const int n = link_boards();
    snprintf(t, sizeof t, "Table %d, %d board%s", link_code(), n, n == 1 ? "" : "s");
    return t;
}

void ui_net_joining(const char *title)
{
    snprintf(say(A_SYNC, L_LOST, title)->text, sizeof s_msg.text, "Waiting for your answer");
}

static void wifi_say(Look l)
{
    char t[48];
    Msg *m;
    switch (l) {
    case L_GOOD: m = say(A_WIFI, l, "Wi-Fi connected"); snprintf(m->text, sizeof m->text, "%s", s_ssid); break;
    case L_BUSY: m = say(A_WIFI, l, "Connecting to Wi-Fi..."); snprintf(m->text, sizeof m->text, "%s", s_ssid); break;
    case L_LOST:
        m = say(A_WIFI, l, "Wi-Fi lost");
        if (s_ssid[0]) snprintf(m->text, sizeof m->text, "Looking for %s...", s_ssid);
        else snprintf(m->text, sizeof m->text, "No saved network in range");
        break;
    case L_BAD:
        snprintf(t, sizeof t, "Wrong Wi-Fi password");
        m = say(A_WIFI, l, t);
        snprintf(m->text, sizeof m->text, "Check it in Settings, Wi-Fi");
        break;
    case L_PAUSED:
        m = say(A_WIFI, l, "Wi-Fi paused");
        snprintf(m->text, sizeof m->text, link_status() == LinkStatus::Linked ? "Back when you leave the table" : "Linked boards need the radio now");
        break;
    default: break;
    }
}

// "Player 3", "Players 3 & 4", "Ann & Bo", "3 players"
static void who_text(char *t, size_t n, uint8_t who)
{
    const game::Game &g = session_game();
    int p[2], k = 0, num;
    for (int i = 0; i < g.num_players(); i++) if (who >> i & 1) { if (k < 2) p[k] = i; k++; }
    if (k == 1) snprintf(t, n, "%s", g.player(p[0]).name);
    else if (k == 2) {
        const char *a = g.player(p[0]).name, *b = g.player(p[1]).name;
        if (sscanf(a, "Player %d", &num) == 1 && sscanf(b, "Player %d", &num) == 1) snprintf(t, n, "Players %s & %s", a + 7, b + 7);
        else snprintf(t, n, "%s & %s", a, b);
    } else snprintf(t, n, "%d players", k);
}

static void players_say(LinkAway to, uint8_t who)
{
    char w[32], t[48];
    who_text(w, sizeof w, who);
    const bool many = who & (who - 1);
    const Look look = to == LinkAway::No ? L_GOOD : to == LinkAway::Quiet ? L_LOST : L_BAD;
    snprintf(t, sizeof t, to == LinkAway::No ? many ? "%s are back" : "%s is back" : to == LinkAway::Quiet ? "%s lost connection"
                        : to == LinkAway::Gone ? "%s disconnected" : "%s left the table", w);
    Msg *m = say(A_PLAYERS, look, t, who);
    const int n = link_boards();
    if (to == LinkAway::No) snprintf(m->text, sizeof m->text, "%s", boards_text());
    else if (to == LinkAway::Quiet) snprintf(m->text, sizeof m->text, "Reconnecting...");
    else if (to == LinkAway::Gone) snprintf(m->text, sizeof m->text, "Their board is off or too far away");
    else if (n < 2) snprintf(m->text, sizeof m->text, "No other boards linked");
    else snprintf(m->text, sizeof m->text, "%d boards still linked", n);
}

static void sync_say(Look l, bool again)
{
    Msg *m;
    const LinkAway host = link_host_away();
    switch (l) {
    case L_GOOD: m = say(A_SYNC, alone() ? L_PAUSED : l, again ? "Connected again" : link_status() == LinkStatus::Hosting ? "Hosting" : "Connected");
                 if (alone()) snprintf(m->text, sizeof m->text, "Table %d, waiting for other boards", link_code());
                 else snprintf(m->text, sizeof m->text, "%s", boards_text());
                 break;
    case L_BUSY: m = say(A_SYNC, l, "Connecting..."); snprintf(m->text, sizeof m->text, "Joining table %d", link_code()); break;
    case L_LOST: m = say(A_SYNC, l, "Host lost"); snprintf(m->text, sizeof m->text, "Reconnecting to table %d...", link_code()); break;
    case L_BAD:  m = say(A_SYNC, l, host == LinkAway::Left ? "Host left the table" : "Host disconnected");
                 snprintf(m->text, sizeof m->text, "Settings, Sync: Host it here"); break;
    default: break;
    }
}

// Linked boards that come and go, and their players.
static void sync_tick(uint32_t now)
{
    static Look     told = L_OFF;
    static uint32_t game;
    static LinkAway away[game::MAX_PLAYERS];
    static uint32_t boards_at, players_at;
    const Look l = sync_look();
    if (l != told) {
        const bool again = l == L_GOOD && (told == L_LOST || told == L_BAD);
        sound(l, told);
        told = l;
        if ((l == L_PAUSED || l == L_OFF) && s_msg.about > A_WIFI) banner_hide();   // left the table: no more news from it
        s_boards = link_boards();
        sync_say(l, again);
        for (int i = 0; i < game::MAX_PLAYERS; i++) away[i] = link_away(i);
        return;
    }
    if (l != L_GOOD) return;
    const int n = session_game().num_players();
    if (game != session_game().state().game_id) {        // a new game: everyone is in it again
        game = session_game().state().game_id;
        for (int i = 0; i < game::MAX_PLAYERS; i++) away[i] = link_away(i);
    }
    uint8_t who[4] = {0, 0, 0, 0};                        // players whose state changed, by what it is now
    for (int i = 0; i < n; i++) {
        const LinkAway a = link_away(i);
        if (a != away[i]) { sound(a == LinkAway::No ? L_GOOD : L_BAD, away[i] == LinkAway::No ? L_OFF : L_BAD); away[i] = a; who[(int)a] |= (uint8_t)(1 << i); }
    }
    for (int i = 0; i < 4; i++) if (who[i]) {
        players_say((LinkAway)i, who[i]);
        players_at = now;
        event(i == (int)LinkAway::No ? L_GOOD : L_BAD, now);
    }
    // Other boards: someone joined, or one without players of its own is gone. What is said about players comes first.
    const int b = link_boards();
    if (b == s_boards) { boards_at = now; return; }
    if (now - boards_at < 1200) return;
    if (!players_at || now - players_at > 3000) {
        Msg *m = say(A_SYNC, b > s_boards ? L_GOOD : L_BAD, b > s_boards ? "A board joined" : "A board left");
        snprintf(m->text, sizeof m->text, "%s", boards_text());
        sound(m->look);
        event(m->look, now);
    }
    s_boards = b;
}

void ui_net_tick(bool covered)
{
    const uint32_t now = lv_tick_get();
    static Look wifi_told = L_OFF;
    const Look w = wifi_look(now);
    const Look y = sync_outline(sync_look(), now);
    s_wifi = w;
    s_sync = y;
    for (int i = 0; i < 2; i++) half_set(s_half[i], session_outline() == MenuOutline::Off ? L_OFF : side_sync(i) ? y : w, now);
    outline_tick(now);
    pic_tick(now);

    static lv_obj_t *base;                   // the turned game screen takes its banner along
    if (base != ui_game_base()) {
        if (s_ban) lv_obj_del(s_ban);
        base = ui_game_base();
    }
    if (covered) { banner_hide(); return; }      // told once the game is in view again
    if (w != wifi_told) { sound(w, wifi_told); wifi_told = w; wifi_say(w); }
    sync_tick(now);
    if (!session_status_on(STATUS_SOUNDS)) s_sound = L_OFF;
    if (s_sound == L_GOOD) audio_linked();
    else if (s_sound != L_OFF) audio_lost();
    s_sound = L_OFF;
    if (session_status_on(STATUS_BANNER)) banner_tick(now);
    else banner_hide();
}
