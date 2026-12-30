// The options of the game modes, on Settings > Game and on New Game's Custom page.
// Custom: a box for each thing it can mix in, which opens under its switch while it is on.
#include "ui.h"
#include "theme.h"
#include "touch_guard.h"
#include "../game/session.h"
#include <stdio.h>

using namespace game;

const char *const UI_SIDES[2] = {"Free for all", "Teams"};

// Both pages can be there at once, New Game over the menu: every control knows its own.
static ModeOptions s_page[2];
static int         s_at;                    // the page being built
static int         s_opened = -1;           // the switch that was just turned on, to bring its box into view
static lv_obj_t   *s_opened_box;

enum Opt { OPT_CMD, OPT_PLANES, OPT_SCHEMES, OPT_BOUNTY, OPT_ROLES, OPT_MATCH };
static void *user(int value) { return (void *)(intptr_t)(s_at << 8 | value); }
static ModeOptions &from(lv_event_t *e, int &value)
{
    const int u = (int)(intptr_t)lv_event_get_user_data(e);
    value = u & 0xFF;
    return s_page[u >> 8];
}

void ui_options_use(const ModeOptions &o) { s_at = o.new_game; s_page[s_at] = o; }

static void two(lv_obj_t *box, const char *a, const char *b, int on, lv_event_cb_t cb)
{
    lv_obj_t *r = ui_row(box, 46);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *k = theme::button(r, i ? b : a, 10, 46, cb, user(i));
        lv_obj_set_flex_grow(k, 1);
        lv_obj_set_style_text_font(lv_obj_get_child(k, 0), &lv_font_montserrat_16, 0);
        if (i == on) theme::set_fill(k, theme::accent());
    }
}

static void small(lv_obj_t *box, const char *t) { theme::label(box, t, &lv_font_montserrat_14, theme::text_dim()); }

// A row that opens a page: its name, then what is picked there.
static void opens(lv_obj_t *box, const char *name, const char *value, lv_event_cb_t cb)
{
    lv_obj_t *k = theme::button(box, nullptr, lv_pct(100), 46, cb, user(0));
    lv_obj_set_style_pad_all(k, 0, 0);
    lv_obj_align(theme::label(k, name, &lv_font_montserrat_16, theme::text()), LV_ALIGN_LEFT_MID, 12, 0);
    lv_obj_t *v = theme::label(k, "", &lv_font_montserrat_16, theme::text_dim());
    lv_label_set_text_fmt(v, "%s  " LV_SYMBOL_RIGHT, value);
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, -12, 0);
}

// ---------------------------------------------------------------- the card sets

static int s_sets_of;                       // the page that opened them
static void sets_done()
{
    ModeOptions &o = s_page[s_sets_of];
    if (o.su->planes) o.su->planes = session_plane_sets();
    if (o.su->schemes) o.su->schemes = session_scheme_sets();
    o.again();
}

static void sets_cb(lv_event_t *e, void (*open)(void (*)()))
{
    int v;
    s_sets_of = from(e, v).new_game;
    ui_sound_click();
    open(sets_done);
}

void ui_options_planes(lv_obj_t *box)
{
    char t[12];
    snprintf(t, sizeof t, "%d of %d", __builtin_popcount(session_plane_sets()), PLANE_SETS);
    opens(box, "Plane card sets", t, [](lv_event_t *e) { sets_cb(e, ui_plane_sets_open); });
}

void ui_options_schemes(lv_obj_t *box)
{
    char t[12];
    snprintf(t, sizeof t, "%d of %d", __builtin_popcount(session_scheme_sets()), SCHEME_SETS);
    opens(box, "Scheme card sets", t, [](lv_event_t *e) { sets_cb(e, ui_scheme_sets_open); });
}

// ---------------------------------------------------------------- Archenemy

// One player against the others, or everyone (Supervillain Rumble).
static void arch_kind_cb(lv_event_t *e)
{
    int everyone;
    ModeOptions &o = from(e, everyone);
    Setup &su = *o.su;
    ui_sound_click();
    if (!everyone == (su.arch != 0)) return;
    { FollowLife f(su); su.arch = !everyone; }
    if (su.arch) su.arch_life = usual_arch_life(su);
    o.again();
}

static void arch_who_cb(lv_event_t *e) { int v; ui_sound_click(); ui_arch_open(from(e, v).again); }

static void arch_life_cb(lv_event_t *e)
{
    int v;
    ModeOptions &o = from(e, v);
    ui_sound_click();
    o.life(&o.su->arch_life, "Archenemy's life");
}

static const char *others_name(const Setup &su) { return arch_team(su) ? "Team's life" : "The others' life"; }
static void others_life_cb(lv_event_t *e)
{
    int v;
    ModeOptions &o = from(e, v);
    ui_sound_click();
    o.life(&o.su->life, others_name(*o.su));
}

// One player or everyone, then who it is (New Game asks that later), their life and the others'.
void ui_options_arch(lv_obj_t *box)
{
    const Setup &su = *s_page[s_at].su;
    const bool one = su.arch != 0;
    two(box, "One player", "Everyone", !one, arch_kind_cb);
    small(box, one ? "One player with schemes and extra\nlife, against all the others" : "Supervillain Rumble: a scheme for\neveryone, on their own turn");
    if (!one) return;
    if (!s_at) opens(box, "Archenemy", session_game().player((su.arch - 1) % MAX_PLAYERS).name, arch_who_cb);
    char t[8];
    snprintf(t, sizeof t, "%d", su.arch_life);
    opens(box, "Archenemy's life", t, arch_life_cb);
    snprintf(t, sizeof t, "%d", su.life);
    opens(box, others_name(su), t, others_life_cb);
}

// ---------------------------------------------------------------- Kingdoms

static void roles_cb(lv_event_t *e)
{
    int open;
    ModeOptions &o = from(e, open);
    ui_sound_click();
    o.su->open_roles = (uint8_t)open;
    o.again();
}

static void king_life_cb(lv_event_t *e)
{
    int i;
    ModeOptions &o = from(e, i);
    ui_sound_click();
    if (i > 2) { o.life(&o.su->arch_life, "The King's life"); return; }
    o.su->arch_life = (int16_t)king_choice(i);
    o.again();
}

// Secret or public roles, and the King's life (New Game asks that with the others' life).
void ui_options_roles(lv_obj_t *box)
{
    const Setup &su = *s_page[s_at].su;
    theme::label(box, "Roles", &lv_font_montserrat_16, theme::text());
    two(box, "Secret", "Public", su.open_roles, roles_cb);
    small(box, su.open_roles ? "Everyone sees every role." : "Only you see your role.\nThe King is known.");
    if (s_at) return;
    theme::label(box, "The King's starting life", &lv_font_montserrat_16, theme::text());
    lv_obj_t *r = ui_row(box, 50);
    bool usual = false;
    for (int i = 0; i < 4; i++) {
        const bool on = i < 3 ? su.arch_life == king_choice(i) : !usual;
        usual |= on;
        char t[8] = "Custom";
        if (i < 3 || on) snprintf(t, sizeof t, "%d", i < 3 ? king_choice(i) : su.arch_life);
        lv_obj_t *q = theme::button(r, t, 10, 46, king_life_cb, user(i));
        lv_obj_set_style_pad_hor(q, 0, 0);
        lv_obj_set_style_text_font(lv_obj_get_child(q, 0), i < 3 ? &lv_font_montserrat_20 : &lv_font_montserrat_18, 0);
        lv_obj_set_flex_grow(q, i < 3 ? 2 : 3);
        if (on) theme::set_fill(q, theme::accent());
    }
}

// ---------------------------------------------------------------- Custom

static void sides_cb(lv_event_t *e)
{
    int to;
    ModeOptions &o = from(e, to);
    ui_sound_click();
    if ((Sides)to == Sides::Free && has_roles(*o.su)) return;       // Kingdoms is free for all already
    set_custom_sides(*o.su, (Sides)to);
    o.again();
}

void ui_options_sides(lv_obj_t *box)
{
    const int now = custom_sides(*s_page[s_at].su) == Sides::Teams;
    two(box, UI_SIDES[0], UI_SIDES[1], now, sides_cb);
    if (now) ui_options_team_size(box);
    else small(box, "Everyone for themselves");
}

static void size_cb(lv_event_t *e)
{
    int three;
    ModeOptions &o = from(e, three);
    ui_sound_click();
    set_team_size(*o.su, 2 + three);
    o.again();
}

void ui_options_team_size(lv_obj_t *box)
{
    const Setup &su = *s_page[s_at].su;
    const int n = team_size(su);
    two(box, "Teams of two", "Teams of three", n - 2, size_cb);
    char t[56] = "";
    if (is_custom(su)) snprintf(t, sizeof t, "%d players, each team shares its life", 2 * n);
    else snprintf(t, sizeof t, "%d players. A team is out at %d poison", 2 * n, usual_poison(su));
    small(box, t);
}

// How much poison is out.
static const uint8_t POISON[4] = {POISON_OFF, 10, 15, 20};
static void poison_cb(lv_event_t *e)
{
    int v;
    Setup &su = *from(e, v).su;
    const uint8_t p = POISON[lv_dropdown_get_selected(lv_event_get_target(e)) & 3];
    su.poison = p == usual_poison(su) ? 0 : p;       // then it follows the teams
    ui_sound_click();
    from(e, v).again();
}

static void option_cb(lv_event_t *e)
{
    const bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    int what;
    ModeOptions &o = from(e, what);
    Setup &su = *o.su;
    ui_sound_click();
    {
        FollowLife f(su);
        switch (what) {
        case OPT_CMD:     su.cmd_dmg = on; break;
        case OPT_PLANES:  su.planes = on ? session_plane_sets() : 0; break;
        case OPT_SCHEMES: set_custom_schemes(su, on ? session_scheme_sets() : 0); break;
        case OPT_BOUNTY:  su.bounty = on; break;
        case OPT_ROLES:   set_custom_sides(su, on ? Sides::Roles : Sides::Free); break;
        default:          set_custom_match(su, on); break;
        }
    }
    if (what == OPT_MATCH && o.match) o.match(on);
    s_opened = on ? what : -1;
    o.again();
}

static void hits_cb(lv_event_t *e)
{
    int v;
    from(e, v).hits(lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED));
}

static lv_obj_t *card(lv_obj_t *parent, bool on)
{
    lv_obj_t *box = lv_obj_create(parent);
    theme::plain(box);
    lv_obj_set_size(box, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(box, 6, 0);
    lv_obj_set_style_pad_hor(box, 8, 0);
    lv_obj_set_style_pad_bottom(box, on ? 9 : 0, 0);
    lv_obj_set_style_radius(box, theme::rad(10), 0);
    lv_obj_set_style_bg_color(box, theme::surface(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_color(box, on ? theme::accent() : theme::surface(), 0);
    return box;
}

static void poison_row(lv_obj_t *parent)
{
    const Setup &su = *s_page[s_at].su;
    const int now = su.poison ? su.poison : usual_poison(su);
    lv_obj_t *r = ui_row(card(parent, false), 48);
    theme::label(r, "Death from Poison", &lv_font_montserrat_16, theme::text());
    lv_obj_t *d = lv_dropdown_create(r);
    touch_guard(d);
    theme::dropdown_text(d);
    lv_dropdown_set_options(d, "Off\n10\n15\n20");
    lv_dropdown_set_selected(d, now == POISON_OFF ? 0 : now / 5 - 1);
    lv_obj_set_width(d, 100);
    lv_obj_set_style_bg_color(d, theme::surface_hi(), 0);
    lv_obj_set_style_text_color(d, theme::text(), 0);
    lv_obj_set_style_border_width(d, 0, 0);
    theme::trim(d);
    lv_obj_add_event_cb(d, poison_cb, LV_EVENT_VALUE_CHANGED, user(0));
}

// Its box, with only the switch in it while it is off.
static lv_obj_t *option(lv_obj_t *parent, const char *name, bool on, Opt what)
{
    lv_obj_t *box = card(parent, on);
    ui_switch_row(box, name, on, option_cb, (int)(intptr_t)user(what));
    if (on && s_opened == what) s_opened_box = box;
    return box;
}

void ui_options_custom(lv_obj_t *parent)
{
    const ModeOptions &o = s_page[s_at];
    const Setup &su = *o.su;
    const bool pairs = has_pairs(su), kings = has_roles(su);
    s_opened_box = nullptr;
    lv_obj_t *b = option(parent, "Commander damage", su.cmd_dmg, OPT_CMD);
    if (su.cmd_dmg) ui_switch_row(b, "Also lowers life", o.hits_now, hits_cb, (int)(intptr_t)user(0));
    poison_row(parent);
    b = option(parent, "Planechase", su.planes, OPT_PLANES);
    if (su.planes) ui_options_planes(b);
    b = option(parent, "Archenemy", su.schemes, OPT_SCHEMES);
    if (su.schemes) {
        if (pairs) small(b, "Both teams have schemes");
        else ui_options_arch(b);
        ui_options_schemes(b);
    }
    b = option(parent, "Bounty", su.bounty, OPT_BOUNTY);
    if (su.bounty) small(b, "From the starting player's third turn.\nThe reward grows until it is claimed.");
    if (pairs) return;
    b = option(parent, "Kingdoms (5-6 players)", kings, OPT_ROLES);
    if (kings) ui_options_roles(b);
    b = option(parent, "Best of 3", su.best_of_3, OPT_MATCH);
    if (su.best_of_3) small(b, "The first to win two games");
}

void ui_options_show_opened()
{
    if (s_opened >= 0 && s_opened_box) lv_obj_scroll_to_view_recursive(s_opened_box, LV_ANIM_OFF);
    s_opened = -1;
    s_opened_box = nullptr;
}
