// The added power button (hal/power.h).
// - Pressed: locks (screen and touch off, the board stays awake and linked) and unlocks.
// - Held for 3 s: asks whether to go to sleep. The game stays in memory.
// - Asleep: held for 3 s it wakes up. A short press only says so.
// It can also lock by itself after a while without a touch.
// Unlock with (Tap or Both): touch stays on while locked and a tap unlocks.
// With Tap a press does not unlock, but holding still asks about sleep.
// Locked for a while (Settings > Device > Lock and sleep) it goes to sleep by
// itself, unless other boards are linked with it.
#include "ui.h"
#include "theme.h"
#include "../game/session.h"
#include "../game/storage.h"
#include "../hal/power.h"
#include "../hal/screen.h"
#include "../net/link.h"
#include "../net/update.h"
#include "../net/wlan.h"

static constexpr uint32_t TICK_MS = 20;
static constexpr uint32_t HOLD_MS = 3000;
static constexpr uint32_t HINT_MS = 2000;     // "Hold to wake"
static constexpr uint32_t DRAWN_MS = 80;      // light on once the new picture is on the panel
static constexpr uint32_t CLICK_MS = 250;     // the Sleep button's sound
static constexpr uint32_t REBOOT_MS = 600;    // "Rebooting..." long enough to be read

enum class State : uint8_t {
    On,
    Locked,
    Asleep,
    Hint,         // asleep, but showing "Hold to wake"
    Unlocking,    // drawn, the light comes on in a moment
};
static State     s_state;
static uint32_t  s_since;            // in s_state since
static uint32_t  s_down_at;
static bool      s_down;             // the button, two readings in a row
static bool      s_last;             // the reading before
static bool      s_done;             // this press has done its job: letting go does nothing more
static bool      s_ready;            // the button was seen up once, so a stuck one is ignored
static bool      s_was_asleep, s_ask_after;
static uint32_t  s_sleep_at;         // 0 = not going to sleep
static uint32_t  s_hint_end;
static bool      s_lit;
static bool      s_tapped;           // the locked screen, with Unlock with Tap or Both
static lv_obj_t *s_cover, *s_ask;
static void (*s_test)();             // the settings want to see a press

static void set_state(State s) { s_state = s; s_since = lv_tick_get(); }
bool ui_locked() { return s_state != State::On; }
void ui_power_test(void (*pressed)()) { s_test = pressed; }

static bool linked()
{
    const LinkStatus s = link_status();
    return s == LinkStatus::Linked || s == LinkStatus::Joining || (s == LinkStatus::Hosting && link_boards() > 1);
}

// ---------------------------------------------------------------- "Go to sleep?"

static void ask_close() { if (s_ask) { lv_obj_del_async(s_ask); s_ask = nullptr; } }

static void cancel_cb(lv_event_t *) { ui_sound_click(); ask_close(); }

static void sleep_cb(lv_event_t *)
{
    ui_sound_click();
    ask_close();
    s_sleep_at = lv_tick_get() + CLICK_MS;
    if (!s_sleep_at) s_sleep_at = 1;
}

// Covers the screen, then restarts the board. Everything is saved first, and a
// linked board finds its table again by itself (link_init).
void ui_reboot()
{
    lv_obj_t *c = lv_obj_create(lv_layer_sys());
    theme::plain(c);
    lv_obj_set_size(c, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_bg_color(c, theme::bg(), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(theme::label(c, "Rebooting...", &lv_font_montserrat_20, theme::text()));
    lv_timer_set_repeat_count(lv_timer_create([](lv_timer_t *) { session_save_now(); storage_restart(); }, REBOOT_MS, nullptr), 1);
}

static void reboot_cb(lv_event_t *)
{
    ui_sound_click();
    ask_close();
    if (!update_busy()) ui_reboot();      // one may have started behind this prompt
}

static const char *link_warning()
{
    if (!linked()) return nullptr;
    return link_status() == LinkStatus::Hosting ? "This device hosts the table. The others lose their host while it sleeps."
                                                : "This device leaves the table while it sleeps. The others keep playing.";
}

static void ask_open()
{
    if (s_ask) return;
    s_ask = lv_obj_create(lv_layer_sys());   // above an open menu or prompt, which stay as they are
    if (theme::scanlines()) lv_obj_move_to_index(s_ask, 0);
    theme::plain(s_ask);
    lv_obj_set_size(s_ask, 320, 480);
    lv_obj_set_style_bg_color(s_ask, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_ask, LV_OPA_60, 0);
    lv_obj_add_flag(s_ask, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *box = lv_obj_create(s_ask);
    theme::plain(box);
    lv_obj_set_size(box, 280, LV_SIZE_CONTENT);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, theme::surface(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, theme::rad(16), 0);
    lv_obj_set_style_pad_all(box, 16, 0);
    theme::trim(box);
    theme::no_gloss(box);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(box, 12, 0);

    theme::label(box, LV_SYMBOL_POWER, &lv_font_montserrat_24, theme::accent());
    theme::label(box, "Go to sleep?", &lv_font_montserrat_24, theme::text());
    const char *lines[2] = {"Your game stays as it is.\nHold the button for 3 seconds\nto wake it.", link_warning()};
    for (int i = 0; i < 2; i++) {
        if (!lines[i]) continue;
        lv_obj_t *t = theme::label(box, lines[i], &lv_font_montserrat_16, i ? theme::text_dim() : theme::text());
        lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(t, lv_pct(100));
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_t *b = theme::button(box, "Sleep", lv_pct(100), 52, sleep_cb, nullptr);
    theme::set_fill(b, theme::accent());
    if (lv_color_brightness(theme::accent()) > 160) lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lv_color_black(), 0);
    theme::button(box, "Reboot", lv_pct(100), 48, reboot_cb, nullptr);
    theme::button(box, "Cancel", lv_pct(100), 48, cancel_cb, nullptr);
    ui_dim_wake();
    ui_sound_click();
}

// ---------------------------------------------------------------- lock, sleep, wake

static void lock()
{
    ask_close();
    screen_set_brightness(0);
    if (!unlock_tap(session_lock())) power_touch(false);
    lv_indev_reset(nullptr, nullptr);     // a finger still on the screen does nothing more
    for (lv_indev_t *i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i)) lv_indev_wait_release(i);
    s_tapped = false;
    s_cover = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_cover);
    lv_obj_set_size(s_cover, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_bg_color(s_cover, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_cover, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_cover, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_cover, LV_OBJ_FLAG_CLICK_FOCUSABLE);   // an open list stays open
    lv_obj_add_event_cb(s_cover, [](lv_event_t *) { s_tapped = true; }, LV_EVENT_CLICKED, nullptr);
    set_state(State::Locked);
}

static void fall_asleep()
{
    if (s_state == State::On) lock();
    power_touch(false);                   // also when a tap unlocks
    session_save_now();                   // the battery may run empty meanwhile
    link_pause(true);
    wlan_pause(true);
    s_was_asleep = true;
    set_state(State::Asleep);
}

static void hint_show()
{
    lv_obj_t *box = lv_obj_create(s_cover);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_center(box);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(box, 14, 0);
    theme::label(box, LV_SYMBOL_POWER, &lv_font_montserrat_24, lv_color_white());
    theme::label(box, "Hold to wake", &lv_font_montserrat_24, lv_color_white());
    lv_obj_move_foreground(s_cover);      // above a message that came up meanwhile
    s_lit = false;
    s_hint_end = lv_tick_get() + HINT_MS;
    set_state(State::Hint);
}

static void hint_hide()
{
    screen_set_brightness(0);
    lv_obj_clean(s_cover);
}

static void unlock()
{
    screen_set_brightness(0);             // from "Hold to wake": no flash of the next picture
    power_touch(true);
    if (session_lock().to_title && !ui_title_is_open() && !update_busy()) ui_title_open();
    if (s_cover) lv_obj_del(s_cover);
    s_cover = nullptr;
    lv_indev_reset(nullptr, nullptr);
    ui_dim_wake();
    lv_refr_now(nullptr);
    set_state(State::Unlocking);
}

static void unlocked()
{
    screen_set_brightness(session_settings().brightness);
    set_state(State::On);
    if (s_was_asleep) {
        s_was_asleep = false;
        wlan_pause(false);
        link_pause(false);
        wlan_tick();                      // Wi-Fi comes back, if it is on
    }
    if (s_ask_after) ask_open();
    s_ask_after = false;
}

// ---------------------------------------------------------------- the button

static void pressed_short()
{
    if (s_state == State::On) { s_sleep_at = 0; lock(); }
    else if (s_state == State::Locked && unlock_button(session_lock())) unlock();
}

static void held()
{
    if (s_state == State::Asleep || s_state == State::Hint) unlock();
    else if (s_state == State::Locked) { s_ask_after = !update_busy(); unlock(); }
    else if (s_state == State::On && !update_busy()) ask_open();   // an update must not be cut off
}

static void tick_cb(lv_timer_t *)
{
    const uint32_t now = lv_tick_get();
    const bool read = power_button_down();
    if (read == s_last && read != s_down) {
        if (!s_ready) { s_down = read; if (!read) s_ready = true; }
        else {
            s_down = read;
            if (read) { s_down_at = now; s_done = false; session_button_seen(); if (s_test && s_state == State::On) { s_done = true; s_test(); } }
            else if (!s_done) pressed_short();
        }
    }
    if (!read && !s_down) s_ready = true;
    s_last = read;
    if (s_ready && s_down && !s_done && now - s_down_at >= HOLD_MS) { s_done = true; held(); }

    const uint32_t in_state = lv_tick_elaps(s_since);
    switch (s_state) {
    case State::On:
        if (s_sleep_at && (int32_t)(now - s_sleep_at) >= 0) { s_sleep_at = 0; if (!update_busy()) fall_asleep(); }
        else if (const int secs = auto_lock_secs(session_lock()); secs && !s_down && !update_busy()   // an update shows how far it is
                 && lv_disp_get_inactive_time(nullptr) >= (uint32_t)secs * 1000) lock();
        break;
    case State::Locked: {
        if (s_tapped && unlock_tap(session_lock())) { unlock(); break; }
        const uint32_t mins = lock_sleep_mins(session_lock());
        if (linked() || update_busy()) s_since = now;    // counts from when that is over
        else if (mins && session_lock().seen && in_state >= mins * 60000 && !s_down) fall_asleep();   // only the button wakes it
        break;
    }
    case State::Asleep:
        if (read || s_down || power_sleep()) hint_show();
        break;
    case State::Hint:
        if (!s_lit && in_state >= DRAWN_MS) { s_lit = true; screen_set_brightness(session_settings().brightness); }
        if (read || s_down) s_hint_end = now + HINT_MS;      // stays while held
        else if ((int32_t)(now - s_hint_end) >= 0) { hint_hide(); set_state(State::Asleep); }
        break;
    case State::Unlocking:
        if (in_state >= DRAWN_MS) unlocked();
        break;
    }
}

void ui_power_init()
{
    power_button_init();
    lv_timer_create(tick_cb, TICK_MS, nullptr);
}
