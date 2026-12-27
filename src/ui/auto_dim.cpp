// Auto dim: the light goes down when nobody has touched the screen for a while
// (Settings > Device > Screen). The first touch after that only brings the
// light back (user): a clear sheet over everything catches it.
#include "ui.h"
#include "../game/session.h"
#include "../hal/screen.h"

static constexpr int      DIM_PERCENT = 25;     // of the brightness that is set
static constexpr int      DIM_MIN = 5;          // the lowest the brightness slider goes
static constexpr uint32_t TICK_MS = 50;
static constexpr int      LOCK_WARN_S = 10;     // dimmed at least this long before auto lock
static constexpr int      FADE_TICKS = 12;      // 0.6 s down; back up at once

static lv_obj_t *s_sheet;  // over the dimmed screen
static int s_fade;        // 0 = full light .. FADE_TICKS = dimmed

static void sheet_add()
{
    s_sheet = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_sheet);
    lv_obj_set_size(s_sheet, LV_HOR_RES, LV_VER_RES);
    lv_obj_clear_flag(s_sheet, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_sheet, LV_OBJ_FLAG_CLICK_FOCUSABLE);   // an open list stays open
}

static void tick_cb(lv_timer_t *)
{
    if (ui_locked()) return;   // power_button.cpp has the light
    const DimSettings &d = session_dim();
    // Auto lock counts from the same touch: dim early enough to be a warning
    int after = dim_secs(d);
    if (const int lock = auto_lock_secs(session_lock())) after = LV_MIN(after, lock - LOCK_WARN_S);
    const bool dim = d.on && lv_disp_get_inactive_time(nullptr) >= (uint32_t)after * 1000;
    // Kept until the finger is lifted, so nothing below gets part of that touch
    if (s_sheet && !dim && !lv_obj_has_state(s_sheet, LV_STATE_PRESSED)) { lv_obj_del(s_sheet); s_sheet = nullptr; }
    const int fade = !dim ? 0 : LV_MIN(s_fade + 1, FADE_TICKS);
    if (fade == s_fade) return;   // also leaves the light alone during start-up
    s_fade = fade;
    if (fade == FADE_TICKS) sheet_add();
    const int full = session_settings().brightness;
    const int low = LV_MIN(full, LV_MAX(DIM_MIN, full * DIM_PERCENT / 100));
    screen_set_brightness(full - (full - low) * fade / FADE_TICKS);
}

void ui_dim_wake() { lv_disp_trig_activity(nullptr); }

void ui_dim_init() { lv_timer_create(tick_cb, TICK_MS, nullptr); }
