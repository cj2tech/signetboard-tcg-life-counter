#pragma once
// The running game plus device settings, and saving both to flash.
// Every change goes through here so it can be saved (and, in step 3,
// broadcast to linked devices).
#include "game.h"

// Saved values: Double is "Duo" on screen. Trio / Quad show 3 / 4 players
// (Settings::group) on one board, laid out like the whole table with that many.
enum class ViewMode : uint8_t { Single = 0, Double = 1, Table = 2, Trio = 3, Quad = 4 };

struct Settings {
    uint32_t magic;
    uint8_t  view;           // ViewMode
    uint8_t  local_player;   // the player this device belongs to (Single/Double views)
    uint8_t  opponent;       // the player shown across from them in Double view
    uint8_t  sound;          // 1 = button sounds on
    uint8_t  volume;         // 0..100
    uint8_t  brightness;     // 5..100
    uint8_t  undo_secs;      // how long the undo button stays up; 0 = default (5)
    uint8_t  turns;          // TURNS_* bits: turn tracker on, turn timer shown
    uint8_t  theme;          // theme::THEME_* (0 = Modern)
    uint8_t  link_role;      // LINK_ROLE_*: resumes the link after a restart
    uint8_t  link_code;      // table code hosted or joined
    uint8_t  link_want;      // LINK_W_*: players handed out by the host, none, or picked here
    uint8_t  group;          // Trio/Quad: bit per player shown (0 = local player and the next ones)
    uint8_t  link_mask;      // LINK_W_MANUAL: the players picked
    uint8_t  link_off;       // 1: Sync switched off (radio never starts)
    uint8_t  focus;          // Single view: also show the other players' life totals (was reserved, 0)
    char     board_name[12]; // your name, on this board and to the table ("" = none)
};

// Settings::turns: bits 0-2 switches, bits 3-7 alert interval in minutes (0 = default).
enum : uint8_t { TURNS_ON = 1, TURNS_TIMER = 2, TURNS_ALERT = 4, TURNS_MINS_SHIFT = 3 };
constexpr int TURN_ALERT_MINS_DEFAULT = 5;
inline int turn_alert_mins(const Settings &s) { int m = s.turns >> TURNS_MINS_SHIFT; return m ? m : TURN_ALERT_MINS_DEFAULT; }
inline void set_turn_alert_mins(Settings &s, int m) { s.turns = (uint8_t)((s.turns & 7) | ((m & 31) << TURNS_MINS_SHIFT)); }

enum : uint8_t { LINK_ROLE_NONE = 0, LINK_ROLE_HOST = 1, LINK_ROLE_CLIENT = 2 };

constexpr int UNDO_SECS_DEFAULT = 5;
inline int undo_secs(const Settings &s) { return s.undo_secs ? s.undo_secs : UNDO_SECS_DEFAULT; }

// Auto dim, saved apart from Settings so older versions still read those.
struct DimSettings {
    uint8_t on;       // 0 = off (default)
    uint8_t after5;   // seconds without a touch, in steps of 5; 0 = default (30 s)
};
constexpr int DIM_SECS_DEFAULT = 30;
inline int dim_secs(const DimSettings &d) { return d.after5 ? d.after5 * 5 : DIM_SECS_DEFAULT; }
const DimSettings &session_dim();
void session_set_dim(bool on, int secs);

// The added power button (ui/power_button.cpp), also saved apart from Settings.
struct LockSettings {
    uint8_t to_title;   // unlocking shows: 0 = what was on the screen (default), 1 = the title page
    uint8_t after15;    // minutes locked before it goes to sleep, in steps of 15; 0 = default (45), LOCK_NEVER
    uint8_t auto_mins;  // locks by itself after this many minutes without a touch; 0 = never (default)
    uint8_t seen : 1;   // the button was pressed once, so this board has one
    uint8_t with : 2;   // what unlocks, an UnlockWith
};
enum class UnlockWith : uint8_t { Button, Tap, Both };   // Button = default. Waking from sleep is always the button
inline bool unlock_tap(const LockSettings &l) { return l.with != (uint8_t)UnlockWith::Button; }
inline bool unlock_button(const LockSettings &l) { return l.with != (uint8_t)UnlockWith::Tap; }
constexpr uint8_t LOCK_NEVER = 255;
constexpr int LOCK_MINS_DEFAULT = 45;
inline int auto_lock_secs(const LockSettings &l) { return l.seen || unlock_tap(l) ? l.auto_mins * 60 : 0; }   // 0 = never, also when nothing could unlock it
inline int lock_sleep_mins(const LockSettings &l) { return l.after15 == LOCK_NEVER ? 0 : l.after15 ? l.after15 * 15 : LOCK_MINS_DEFAULT; }   // 0 = never
const LockSettings &session_lock();
void session_set_lock(bool to_title, int sleep_mins);   // 0 = never
void session_set_auto_lock(int mins);    // 0 = never
void session_set_unlock_with(UnlockWith w);
void session_button_seen();

// The game screen when it shows one player (Single, Focus): upright, or for a board
// lying on its side. Also saved apart from Settings.
enum class SoloTurn : uint8_t { Upright, Left, Right };   // the way the board is turned
SoloTurn session_solo_turn();
void session_set_solo_turn(SoloTurn t);

// What the game screen shows about Wi-Fi and sync (ui/net_status.cpp). Also saved apart from Settings.
// Auto = default: a half each, or all of it for the one that is on.
enum class MenuOutline : uint8_t { Auto, Wifi, Sync, Off, Both };   // saved: until v01.39.02, 0 was Both
struct StatusSettings {
    uint8_t outline;     // a MenuOutline
    uint8_t off;         // STATUS_* switched off; 0 = all on (default)
};
enum : uint8_t { STATUS_BANNER = 1, STATUS_SOUNDS = 2, STATUS_GRAY = 4, STATUS_JOIN_POPUP = 8 };   // GRAY: players whose board is away
                                     // JOIN_POPUP off: a board that wants to join shows a notification with buttons
MenuOutline session_outline();
bool session_status_on(uint8_t what);
void session_set_outline(MenuOutline o);
void session_set_status(uint8_t what, bool on);

// Telling about a new version (ui/update_screen.cpp). Also saved apart from Settings.
struct NewsSettings {
    uint8_t off : 1, no_popup : 1;   // 1: no bar and bell, 1: no pop-up; both: doesn't look by itself (0 = default)
    char    shown[9];    // the pop-up was shown for this version
    char    skip[9];     // "Skip this version"
};
const NewsSettings &session_news();
void session_set_news(const NewsSettings &n);

// Players this board shows in its view, in seat order (Single: 1, Duo: 2, ...). Returns the count.
// players: as if the game had that many (0 = as many as it has).
int  session_view_players(uint8_t *out, int players = 0);

// Seating picked for that many tiles (ui/seats.h), kept on this board.
int  session_seating(int tiles);
void session_set_seating(int tiles, int layout);

void session_init();                 // loads the saved game or starts Commander, 4 players
game::Game &session_game();
game::Setup &session_setup();        // picked for the next new game; starts as what the game now has
uint8_t session_plane_sets();        // Planechase: card sets picked (bit per set, never 0), kept while it is off
void    session_set_plane_sets(uint8_t sets);
uint8_t session_scheme_sets();        // Archenemy: likewise
void    session_set_scheme_sets(uint8_t sets);
game::Setup session_custom();         // the last custom game set up, kept over a restart
void    session_set_custom(const game::Setup &su);   // ignored for other modes
Settings   &session_settings();

// Wrappers that also schedule a save.
int  session_apply(const game::Change &c);
bool session_undo();
void session_new_game(const game::Setup &su, int players);
void session_restart();              // back to starting life; a match keeps its score
bool session_add_player();          // one more in the game that is on. Not on a joined board
// Best of 3 (game::Game::match_step). Next also starts the turn tracker with that player.
void session_match(game::MatchStep step, uint8_t arg = 0);
void session_settings_changed();
void session_set_cmd_dmg_hits_life(bool on);

// For the link layer (net/link.cpp): changes made on other boards, tagged
// with that board's history mark, and the full copy a joined board gets from
// the host. These do not call back into the link layer.
int  session_apply_from(const game::Change &c, uint8_t origin);
bool session_undo_from(uint8_t origin);
void session_settings_dirty();   // settings changed by the link layer (saved, not sent)
void session_match_from(game::MatchStep step, uint8_t arg, uint8_t origin);
void session_load_copy(const game::State &st, const game::History &h, const uint8_t *origins);

void session_set_player_name(int player, const char *name);   // in the game that is on
void session_save_soon();            // something kept elsewhere changed (game/people.cpp)
void session_tick();                 // call often; saves ~1.5 s after the last change
void session_save_now();
void session_factory_reset();        // erases everything saved and restarts the board
