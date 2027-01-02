#include "session.h"
#include "storage.h"
#include "people.h"
#include "../net/link.h"
#include <string.h>
#include <stddef.h>

using namespace game;

static constexpr uint32_t SETTINGS_MAGIC = 0x53455431;  // "SET1"
static constexpr uint32_t SAVE_DELAY_MS = 1500;

static Game     s_game;
static Setup    s_setup;
static Settings s_set;
static uint8_t  s_seating[MAX_PLAYERS + 1];   // per number of tiles
static DimSettings s_dim;
static LockSettings s_lock;
static uint8_t  s_solo;                       // a SoloTurn
static StatusSettings s_status;
static NewsSettings s_news;
static Setup    s_custom;             // the last custom game set up
static uint8_t  s_plane_sets = PLANE_SETS_ALL, s_scheme_sets = SCHEME_SETS_ALL;
static bool     s_dirty_game = false, s_dirty_set = false, s_dirty_seats = false, s_dirty_dim = false, s_dirty_lock = false, s_dirty_planes = false, s_dirty_schemes = false, s_dirty_custom = false, s_dirty_solo = false, s_dirty_status = false, s_dirty_news = false;
static uint32_t s_last_change = 0;

static void default_settings()
{
    memset(&s_set, 0, sizeof(s_set));
    s_set.magic = SETTINGS_MAGIC;
    s_set.view = (uint8_t)ViewMode::Table;
    s_set.local_player = 0;
    s_set.opponent = 1;
    s_set.sound = 1;
    s_set.volume = 60;
    s_set.brightness = 100;
}

static void clamp_players()
{
    int n = s_game.num_players();
    if (s_set.local_player >= n) s_set.local_player = 0;
    if (s_set.opponent >= n || (s_set.opponent == s_set.local_player && n > 1))
        s_set.opponent = (s_set.local_player + 1) % n;
}

static void touch_game() { s_dirty_game = true; s_last_change = storage_millis(); }

void session_init()
{
    storage_begin();
    bool set_ok = storage_load("set", &s_set, sizeof(s_set));
    if (!set_ok) {   // saved before the board name: same layout, 12 bytes shorter
        memset(&s_set, 0, sizeof(s_set));
        set_ok = storage_load("set", &s_set, offsetof(Settings, board_name));
    }
    if (!set_ok) {   // saved before the group byte: same layout, 4 bytes shorter
        memset(&s_set, 0, sizeof(s_set));
        set_ok = storage_load("set", &s_set, offsetof(Settings, group));
    }
    if (!set_ok) {   // settings saved before the theme byte: same layout, 4 bytes shorter
        memset(&s_set, 0, sizeof(s_set));
        set_ok = storage_load("set", &s_set, offsetof(Settings, theme));
    }
    if (!set_ok || s_set.magic != SETTINGS_MAGIC) default_settings();

    if (!storage_load("seats", s_seating, sizeof(s_seating))) memset(s_seating, 0, sizeof(s_seating));
    if (!storage_load("dim", &s_dim, sizeof(s_dim))) s_dim = {};
    if (!storage_load("lock", &s_lock, sizeof(s_lock))) s_lock = {};
    if (!storage_load("solo", &s_solo, sizeof(s_solo)) || s_solo > (uint8_t)SoloTurn::Right) s_solo = 0;
    if (!storage_load("status", &s_status, sizeof(s_status)) || s_status.outline > (uint8_t)MenuOutline::Both) s_status = {};
    if (!storage_load("news", &s_news, sizeof(s_news))) s_news = {};
    s_news.shown[8] = s_news.skip[8] = 0;
    if (!storage_load("planes", &s_plane_sets, 1) || !(s_plane_sets & PLANE_SETS_ALL)) s_plane_sets = PLANE_SETS_ALL;
    if (!storage_load("schemes", &s_scheme_sets, 1) || !(s_scheme_sets & SCHEME_SETS_ALL)) s_scheme_sets = SCHEME_SETS_ALL;

    if (!storage_load("custom", &s_custom, sizeof(s_custom)) || !is_custom(s_custom) || s_custom.life < 1 || s_custom.arch_life < 1) {
        s_custom = Setup();
        s_custom.mode = (uint8_t)Mode::Custom;
        s_custom.arch_life = usual_arch_life(s_custom);
    }

    bool ok = storage_load("state", &s_game.raw_state(), sizeof(State)) &&
              storage_load("hist", &s_game.raw_history(), sizeof(History)) && s_game.valid();
    if (!ok) {   // saved before game modes: the same without what State has after the players
        State &st = s_game.raw_state();
        memset(&st, 0, sizeof(st));
        ok = storage_load("state", &st, offsetof(State, mode)) && st.version == 3 &&
             storage_load("hist", &s_game.raw_history(), sizeof(History));
        if (ok) s_game.upgrade();
        ok = ok && s_game.valid();
    }
    if (!ok) {
        s_game.new_game(Setup(), 4, storage_random());
        s_dirty_game = true;
    }
    s_game.seal();
    s_setup = s_game.setup();
    if (s_setup.planes) s_setup.planes = s_plane_sets;
    if (s_setup.schemes) s_setup.schemes = s_scheme_sets;
    clamp_players();
    people::init();
}

Setup &session_setup() { return s_setup; }
Game &session_game() { return s_game; }

uint8_t session_plane_sets() { return s_plane_sets; }

void session_set_plane_sets(uint8_t sets)
{
    if (!(sets & PLANE_SETS_ALL)) return;
    s_plane_sets = sets;
    if (s_setup.planes) s_setup.planes = sets;   // the deck of the game that is on stays
    s_dirty_planes = true;
    s_last_change = storage_millis();
}

uint8_t session_scheme_sets() { return s_scheme_sets; }

void session_set_scheme_sets(uint8_t sets)
{
    if (!(sets & SCHEME_SETS_ALL)) return;
    s_scheme_sets = sets;
    if (s_setup.schemes) s_setup.schemes = sets;   // the deck of the game that is on stays
    s_dirty_schemes = true;
    s_last_change = storage_millis();
}

Setup session_custom()
{
    Setup su = s_custom;
    if (su.planes) su.planes = s_plane_sets;
    if (su.schemes) su.schemes = s_scheme_sets;
    return su;
}

void session_set_custom(const Setup &su)
{
    if (!is_custom(su) || !memcmp(&su, &s_custom, sizeof(su))) return;
    s_custom = su;
    s_dirty_custom = true;
    s_last_change = storage_millis();
}

int session_view_players(uint8_t *out, int players)
{
    const int n = players ? players : s_game.num_players();
    ViewMode v = (ViewMode)s_set.view;
    int want = v == ViewMode::Single ? 1 : v == ViewMode::Double ? 2 : v == ViewMode::Trio ? 3 : v == ViewMode::Quad ? 4 : n;
    if (n == 1) want = 1;
    if (want >= n) {   // the whole table (also Trio with 3 players and so on)
        for (int i = 0; i < n; i++) out[i] = (uint8_t)i;
        return n;
    }
    if (v == ViewMode::Single) { out[0] = s_set.local_player < n ? s_set.local_player : 0; return 1; }
    if (v == ViewMode::Double) {
        out[0] = s_set.local_player < n ? s_set.local_player : 0;
        out[1] = s_set.opponent < n && s_set.opponent != out[0] ? s_set.opponent : (uint8_t)((out[0] + 1) % n);
        return 2;
    }
    int cnt = 0;
    uint8_t g = s_set.group & (uint8_t)((1 << n) - 1);
    if (__builtin_popcount(g) == want) {
        int start = 0;   // seat order around the table, also when the group wraps past the last player
        for (int i = 0; i < n; i++)
            if ((g & (1 << i)) && !(g & (1 << ((i + n - 1) % n)))) { start = i; break; }
        for (int k = 0; k < n; k++) {
            int i = (start + k) % n;
            if (g & (1 << i)) out[cnt++] = (uint8_t)i;
        }
    } else {   // this board's player and the ones after them
        for (int i = 0; i < want; i++) out[cnt++] = (uint8_t)((s_set.local_player + i) % n);
    }
    return cnt;
}
Settings &session_settings() { return s_set; }

int session_seating(int tiles) { return tiles >= 0 && tiles <= MAX_PLAYERS ? s_seating[tiles] : 0; }

void session_set_seating(int tiles, int layout)
{
    if (tiles < 0 || tiles > MAX_PLAYERS || s_seating[tiles] == layout) return;
    s_seating[tiles] = (uint8_t)layout;
    s_dirty_seats = true;
    s_last_change = storage_millis();
}

const DimSettings &session_dim() { return s_dim; }

void session_set_dim(bool on, int secs)
{
    s_dim.on = on;
    s_dim.after5 = (uint8_t)(secs / 5);
    s_dirty_dim = true;
    s_last_change = storage_millis();
}

const LockSettings &session_lock() { return s_lock; }

void session_set_lock(bool to_title, int sleep_mins)
{
    s_lock.to_title = to_title;
    s_lock.after15 = sleep_mins ? (uint8_t)(sleep_mins / 15) : LOCK_NEVER;
    s_dirty_lock = true;
    s_last_change = storage_millis();
}

void session_set_auto_lock(int mins)
{
    s_lock.auto_mins = (uint8_t)mins;
    s_dirty_lock = true;
    s_last_change = storage_millis();
}

void session_set_unlock_with(UnlockWith w)
{
    s_lock.with = (uint8_t)w;
    s_dirty_lock = true;
    s_last_change = storage_millis();
}

void session_button_seen()
{
    if (s_lock.seen) return;
    s_lock.seen = 1;
    s_dirty_lock = true;
    s_last_change = storage_millis();
}

SoloTurn session_solo_turn() { return (SoloTurn)s_solo; }

void session_set_solo_turn(SoloTurn t)
{
    if (s_solo == (uint8_t)t) return;
    s_solo = (uint8_t)t;
    s_dirty_solo = true;
    s_last_change = storage_millis();
}

MenuOutline session_outline() { return (MenuOutline)s_status.outline; }
bool session_status_on(uint8_t what) { return !(s_status.off & what); }

void session_set_outline(MenuOutline o)
{
    if (s_status.outline == (uint8_t)o) return;
    s_status.outline = (uint8_t)o;
    s_dirty_status = true;
    s_last_change = storage_millis();
}

void session_set_status(uint8_t what, bool on)
{
    s_status.off = (uint8_t)(on ? s_status.off & ~what : s_status.off | what);
    s_dirty_status = true;
    s_last_change = storage_millis();
}

const NewsSettings &session_news() { return s_news; }

void session_set_news(const NewsSettings &n)
{
    s_news = n;
    s_dirty_news = true;
    s_last_change = storage_millis();
}

int session_apply_from(const Change &c, uint8_t origin)
{
    s_game.set_origin(origin);
    int d = s_game.apply(c, storage_millis());
    if (d) touch_game();
    return d;
}

bool session_undo_from(uint8_t origin)
{
    bool ok = s_game.undo_from(origin);
    if (ok) touch_game();
    return ok;
}

// On a joined board these change the local copy at once and send the same
// change to the host; on the host they get broadcast.
int session_apply(const Change &c)
{
    int d = session_apply_from(c, link_origin());
    if (d) link_on_change(c);
    return d;
}

bool session_undo()   // this board's own newest change
{
    bool ok = session_undo_from(link_origin());
    if (ok) link_on_undo();
    return ok;
}

void session_settings_dirty() { s_dirty_set = true; }

void session_load_copy(const State &st, const History &h, const uint8_t *origins)
{
    const bool other = st.game_id != s_game.state().game_id;
    s_game.raw_state() = st;
    s_game.raw_history() = h;
    memcpy(s_game.raw_origins(), origins, HISTORY_LEN);
    if (other) s_setup = s_game.setup();
    s_game.seal();
    clamp_players();
    touch_game();
}

void session_new_game(const Setup &su, int players)
{
    session_set_custom(su);
    if (link_is_client()) { link_on_new_game(su, (uint8_t)players); return; }   // the host starts it
    bool hits = s_game.state().cmd_dmg_hits_life;
    char names[MAX_PLAYERS][NAME_LEN];
    for (int i = 0; i < MAX_PLAYERS; i++) memcpy(names[i], s_game.player(i).name, NAME_LEN);
    s_setup = su;
    s_game.new_game(su, players, storage_random());
    for (int i = 0; i < MAX_PLAYERS; i++) s_game.set_name(i, names[i]);   // keep names between games
    s_game.set_cmd_dmg_hits_life(hits);
    clamp_players();
    touch_game();
    s_dirty_set = true;
    link_share_out();       // boards that came late to the last game are in this one
    link_on_host_change();
}

bool session_add_player()
{
    if (link_is_client() || !s_game.add_player()) return false;
    touch_game();
    link_on_host_change();
    return true;
}

void session_restart()
{
    if (link_is_client()) { link_on_restart(); return; }
    s_game.restart(storage_random());
    touch_game();
    link_on_host_change();
}

void session_match_from(MatchStep step, uint8_t arg, uint8_t origin)
{
    if (!s_game.match_step(step, arg, storage_random())) return;
    if (step == MatchStep::Next && (s_set.turns & TURNS_ON)) {
        s_game.set_origin(origin);
        s_game.apply(Change{arg, (uint8_t)Stat::Turn, 1, 1}, storage_millis());
    }
    touch_game();
    link_on_host_change();
}

void session_match(MatchStep step, uint8_t arg)
{
    if (link_is_client()) { link_on_match((uint8_t)step, arg); return; }   // the host does it
    session_match_from(step, arg, link_origin());
}

void session_settings_changed()
{
    clamp_players();
    s_dirty_set = true;
    s_last_change = storage_millis();
    link_on_settings();
}

void session_set_cmd_dmg_hits_life(bool on)
{
    s_game.set_cmd_dmg_hits_life(on);
    touch_game();
    link_on_rule(on);
}

void session_set_player_name(int player, const char *name)
{
    if (!strcmp(s_game.player(player).name, name)) return;
    s_game.set_name(player, name);
    touch_game();
    link_on_host_change();
}

void session_save_soon() { s_last_change = storage_millis(); }

void session_save_now()
{
    people::save();
    if (s_dirty_game) {
        storage_save("state", &s_game.raw_state(), sizeof(State));
        storage_save("hist", &s_game.raw_history(), sizeof(History));
        s_dirty_game = false;
    }
    if (s_dirty_set) {
        storage_save("set", &s_set, sizeof(s_set));
        s_dirty_set = false;
    }
    if (s_dirty_seats) {
        storage_save("seats", s_seating, sizeof(s_seating));
        s_dirty_seats = false;
    }
    if (s_dirty_dim) {
        storage_save("dim", &s_dim, sizeof(s_dim));
        s_dirty_dim = false;
    }
    if (s_dirty_lock) {
        storage_save("lock", &s_lock, sizeof(s_lock));
        s_dirty_lock = false;
    }
    if (s_dirty_solo) {
        storage_save("solo", &s_solo, sizeof(s_solo));
        s_dirty_solo = false;
    }
    if (s_dirty_status) {
        storage_save("status", &s_status, sizeof(s_status));
        s_dirty_status = false;
    }
    if (s_dirty_news) {
        storage_save("news", &s_news, sizeof(s_news));
        s_dirty_news = false;
    }
    if (s_dirty_planes) {
        storage_save("planes", &s_plane_sets, 1);
        s_dirty_planes = false;
    }
    if (s_dirty_schemes) {
        storage_save("schemes", &s_scheme_sets, 1);
        s_dirty_schemes = false;
    }
    if (s_dirty_custom) {
        storage_save("custom", &s_custom, sizeof(s_custom));
        s_dirty_custom = false;
    }
}

// Leaves the table, erases the saved game and settings, and restarts: the
// board then comes up like a new one (session_init() finds nothing saved).
void session_factory_reset()
{
    link_stop();
    s_dirty_game = s_dirty_set = s_dirty_seats = s_dirty_dim = s_dirty_lock = s_dirty_planes = s_dirty_schemes = s_dirty_custom = s_dirty_solo = s_dirty_status = s_dirty_news = false;   // nothing may be saved again on the way out
    people::forget();
    char news[12];                         // the version waiting on GitHub stays known (update.cpp)
    const bool keep = storage_load(NEWS_KEY, news, sizeof news);
    storage_erase();
    if (keep) storage_save(NEWS_KEY, news, sizeof news);
    storage_restart();
}

void session_tick()
{
    if ((s_dirty_game || s_dirty_set || s_dirty_seats || s_dirty_dim || s_dirty_lock || s_dirty_planes || s_dirty_schemes || s_dirty_custom || s_dirty_solo || s_dirty_status || s_dirty_news || people::dirty()) && storage_millis() - s_last_change > SAVE_DELAY_MS) session_save_now();
}
