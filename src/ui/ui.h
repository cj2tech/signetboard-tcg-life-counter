#pragma once
// Life counter screens. All functions must run in LVGL context
// (event callbacks, LVGL timers, or between screen_lock()/screen_unlock()).
#include <lvgl.h>
#include "../game/game.h"

void ui_init();                        // builds the game screen from the saved session
void ui_touch_ready();                 // once, when the touch panel has been started
void ui_rebuild();                     // after player count / view mode changes
void ui_refresh_player(int player);    // after any change to one player
void ui_refresh_all();

// Sound feedback (respects the sound setting)
void ui_sound_up();
void ui_sound_down();
void ui_sound_click();
void ui_sound_monarch();   // fanfare: a new monarch
void ui_sound_out();
void ui_sound_initiative();   // bell chimes: someone took the initiative

// Panels
void ui_player_panel_open(int player, int rot_deg);
void ui_player_panel_open_dungeon(int player, int rot_deg);   // the dungeon screen (initiative button)
void ui_player_panel_refresh();        // no-op if closed
void ui_player_panel_close();
void ui_player_panel_tick();           // its "Hold to see your role"
void ui_apply_theme();                 // Settings::theme -> colors + LVGL theme (then ui_rebuild)
void ui_menu_open(int tab = -1);        // tab: index of the tab to show, -1 = the last used tool
const char *ui_menu_tab_name(int tab);
const char *ui_menu_tab_icon(int tab);   // for font_icons_24
void ui_menu_close();
void ui_menu_cover();                  // after a rebuild: no drawing of the game under the open menu (or plane page)
void ui_menu_uncover();                // the plane page closed
void ui_dice_build(lv_obj_t *tab);     // Menu > Dice: dice and coin flip
void ui_calc_build(lv_obj_t *tab);     // Menu > Calculator: sums applied to players
void ui_tools_close();
void ui_mana_build(lv_obj_t *tab);     // Menu > Mana: shared floating mana pool
void ui_mana_close();

// An area of w x h on screen whose content is turned by rot_deg (0/90/180/270,
// clockwise). Returns the container to build the content in, laid out upright:
// for 90/270 it is h wide and w tall. Rotated content is drawn as a cached
// image (rot_view.cpp): after changing anything inside it, call ui_rot_dirty().
lv_obj_t *ui_rotated_box(lv_obj_t *parent, int x, int y, int w, int h, int rot_deg);
void ui_rot_dirty(lv_obj_t *obj_inside);   // re-draws just that object's area
void ui_rot_turn(lv_obj_t *obj_inside, int rot_deg);   // a view made with 180: turns it to 0 or 180
void ui_rot_only(lv_obj_t *obj_inside);    // only re-draw this view (others are covered); nullptr = all
void ui_rebuild_async();               // ui_rebuild() after the current event finishes
bool ui_match_end();                    // best of 3: "End game" asks who won; false if there is no match
bool ui_match_is_open();               // one of its questions is on the screen
// "Who goes first" on the game screen, and on every linked board
void ui_pick_first_player();
void ui_pick_from_link();              // LINK_EV_PICK: the table picks
bool ui_pick_is_open();

// Planechase, Bounty and Archenemy (planes.cpp)
void ui_planes_open();                 // the plane everyone is on, the bounty that is up, the schemes
void ui_planes_close();
void ui_planes_refresh();              // the game changed; no-op if closed
void ui_planes_tick();                 // says so when the table moved to another plane, or a new bounty is up
bool ui_planes_is_open();
void ui_scheme_sets_open(void (*done)());
void ui_plane_sets_open(void (*done)());   // which cards are in the deck of the next game
// Kingdoms (kingdom.cpp)
void ui_kingdom_tick();                // opens and closes its pages: the roles, the King's fall, the end
void ui_kingdom_close();
bool ui_kingdom_is_open();
bool ui_kingdom_covers();              // and nothing of the game is in view
bool ui_role_ours(int player);         // this board may show their secret role
const char *ui_role_icon(game::Role r);   // for font_role_*
lv_color_t  ui_role_color(game::Role r);
bool ui_out_settled();                 // everyone who is out has been shown to be, with the red flash
void ui_undo_show();                   // the undo button on the game screen comes up
// The planar die from the Dice screen, in a box of its own on parent; done(face) when it has landed.
int  ui_planar_cost();                 // mana for the next roll this turn
void ui_planar_reset();                // free again
void ui_planar_roll(lv_obj_t *parent, void (*done)(int face));
void ui_planar_close();                // before the box is deleted

// Saved players (people.cpp)
namespace people { struct Seat; }
void ui_people_build(lv_obj_t *tab);   // Menu > Tools > Players
void ui_people_tab_gone();             // the menu closed
void ui_people_close();                // its pages over everything
void ui_people_tick();                 // asks who won, or whether a board's player is someone you know
bool ui_people_asks();                 // one of its questions is on the screen
bool ui_people_before(void (*go)(void *), void *user);   // the game is about to end: asks who won first, then go(). false = nothing to ask
void ui_people_pick(int player, people::Seat *seats, int n, void (*done)());   // who sits there

// Link boards (link_screen.cpp)
void ui_link_init();                   // resumes a saved link; runs the link every 20 ms
void ui_link_open();                   // Link boards page (Sync tab, or over the menu)
void ui_link_build_tab(lv_obj_t *tab); // Menu > Settings > Sync
void ui_link_tab_gone();               // the menu closed
void ui_link_close();
// Wi-Fi (wifi_screen.cpp)
void ui_wifi_init();                   // after ui_link_init(); runs the connection every 50 ms
void ui_wifi_build_tab(lv_obj_t *tab); // Menu > Settings > Wi-Fi
void ui_wifi_tab_gone();               // the menu closed
void ui_wifi_close();

// Version, credits and updates from GitHub (update_screen.cpp)
void ui_update_init();                 // after ui_wifi_init(); looks for a new version by itself
bool ui_update_bar();                  // the title page has to tell about one
lv_obj_t *ui_update_bell(lv_obj_t *parent, const lv_font_t *font);   // a new version is there; nullptr = there is none
void ui_update_build_tab(lv_obj_t *tab);   // Menu > Settings > Update
void ui_about_open();                  // Settings > Device > About
void ui_update_tab_gone();             // the menu closed
enum class UpdatePage : uint8_t { GitHub, Get, Share };
void ui_update_open(UpdatePage p);     // opens the menu there
void ui_update_close();                // its pages over the menu
void ui_menu_open_wifi();              // the Wi-Fi tab
void ui_menu_open_update();            // the Update tab
void ui_menu_news();                   // a new version was found: bell on the Update tab

// Low battery warning (battery_warn.cpp)
void ui_battery_init();                // checks once a second
void ui_battery_badge();               // puts the badge back after a rebuild
int  ui_battery_percent();             // steady 0..100
lv_color_t ui_battery_color(int pct);  // red to yellow to green, a step per 10%

// Auto dim (auto_dim.cpp)
void ui_dim_init();
void ui_dim_wake();                    // full light again, for something worth seeing

// The added power button: lock, unlock, sleep (power_button.cpp)
void ui_power_init();
void ui_power_test(void (*pressed)());   // a press only calls this, no locking; nullptr = normal again
void ui_reboot();                          // saves everything and restarts the board
bool ui_locked();                      // screen and touch off, or asleep

const char *ui_link_status_text();     // "Hosting table 47", "Not linked", ...
bool ui_menu_is_open();
void ui_menu_open_game();              // Settings > Game
void ui_menu_open_sync();              // Settings > Sync
void ui_ask(const char *title, const char *text, lv_event_cb_t cb, void *user);   // Yes / Cancel box

// Title page (title_screen.cpp)
void ui_title_open();
void ui_title_close();
void ui_title_refresh();               // after a theme change; no-op if closed
void ui_title_update();                // linked boards changed the game: game details on Resume
void ui_title_news();                  // shows or removes the bar about a new version
lv_obj_t *ui_title_on_top();           // the page, if nothing covers it
void ui_title_hide(bool on);           // under the open menu: not drawn
bool ui_title_is_open();
bool ui_game_in_progress();            // something to resume or lose
void ui_end_game();                    // clears the game, leaves the table (a host ends it for everyone), title page

// Starting a game (start_screen.cpp): how many players, starting life, who sits where, then who goes first
void ui_start_new(bool ask_mode = false);   // asks for the players and on, with the mode in session_setup() or after asking for it
void ui_start_players(int players, const game::Setup &su);   // straight to who sits where
void ui_start_host(void (*done)());    // mode, players and life of a game to host, then done()
void ui_arch_open(void (*done)());     // only picks the archenemy there
void ui_mode_open(void (*done)());     // only picks the mode in session_setup(), then done()
const char *ui_mode_name(const game::Setup &su);

// Rows of a settings page (menu.cpp)
lv_obj_t *ui_section(lv_obj_t *page, const char *title);   // a titled box around some of them
lv_obj_t *ui_row(lv_obj_t *parent, int h);
lv_obj_t *ui_dropdown(lv_obj_t *parent, int w, lv_event_cb_t cb);
lv_obj_t *ui_switch_row(lv_obj_t *tab, const char *text, bool on, lv_event_cb_t cb, int user);
// The options of the modes (mode_options.cpp). Say what they are for first.
struct ModeOptions {
    game::Setup *su;                       // what they change
    bool new_game;                         // New Game's page, else Settings > Game
    void (*again)();                       // builds the page again, after the event
    void (*match)(bool on);                // best of 3 was switched, or nullptr
    void (*life)(int16_t *life, const char *title);   // picks any number
    void (*hits)(bool on);                 // commander damage also lowers life
    bool hits_now;
};
void ui_options_use(const ModeOptions &o);
void ui_options_sides(lv_obj_t *box);      // Custom: free for all or teams
void ui_options_team_size(lv_obj_t *box);  // teams of two or three
void ui_options_custom(lv_obj_t *parent);  // Custom: a box for each option, open while it is on
void ui_options_show_opened();             // scrolls to the one just switched on
void ui_options_arch(lv_obj_t *box);
void ui_options_roles(lv_obj_t *box);
void ui_options_planes(lv_obj_t *box);
void ui_options_schemes(lv_obj_t *box);
const char *ui_side_name(int player);   // whose turn or scheme it is: the player, or "Players 1 & 2" for a team, "the others" against an archenemy
const char *ui_mode_text(const game::Setup &su);    // what it is, in a few words
void ui_view_open(void (*changed)());  // what this board shows: the view, whose it is, seating or how it is turned
const char *ui_view_name();            // "Solo", "Duo", ...
// Players picked for this linked board (in tile order): their seating, or Focus/Single for one of `players`.
void ui_start_link(const uint8_t *who, const uint8_t *colors, int count, int players, void (*done)());
bool ui_start_is_open();
void ui_start_close();
const lv_img_dsc_t *ui_menu_die();    // its picture (menu_die.cpp)
void ui_die_colors(uint32_t c[5]);    // the theme's dice: body, face, edge, ink, bottom of a fade (tools.cpp)
lv_point_t ui_menu_button_pos();
lv_obj_t *ui_menu_button();
lv_point_t ui_game_point(lv_point_t p);   // a touch, in ui_game_base() if the game screen is turned
// Hold the menu button: icons around it to slide to (quick_menu.cpp)
void ui_quick_open();
void ui_quick_close();                // opens nothing
bool ui_quick_is_open();
// Wi-Fi and sync on the game screen (net_status.cpp)
void ui_net_build(lv_obj_t *scr, lv_point_t menu);   // the outline around the menu button
lv_obj_t *ui_net_outline();       // nullptr without one
void ui_net_tick(bool covered);   // covered: something is over the game
void ui_net_joining(const char *title);   // banner: a board wants to join
int ui_link_ask_h();              // the notification with buttons (link_screen.cpp): banners go below it; 0 = none
void ui_net_picture(lv_obj_t *parent);   // Settings: which half is which
void ui_net_picture_refresh();    // ... after session_set_outline()
void ui_away_tick();              // players whose board is away turn gray (game_screen.cpp)
lv_obj_t *ui_game_base();         // horizontal solo view: holds the whole game screen, 480 x 320 (then ui_rot_dirty()
                                  // after changes, and ui_menu_button_pos() is in there); nullptr = not turned
