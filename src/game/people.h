#pragma once
// Saved players (Tools > Players): their names and results, and who sits where
// in the game that is on. Kept on this board under their own keys, apart from
// Settings and the game, so older versions still read those. No UI.
//
// Linked boards know each other by board id (net/link.cpp), so someone who
// renames their board stays the same player here. Every board keeps its own list.
#include "game.h"

namespace people {

constexpr int MAX = 40, BOARDS = 3;
constexpr uint16_t GUEST = 0, ME = 1;    // pids. Saved players have 2 and up

struct Person {
    uint16_t pid;                        // stays the same, never given out again. 0 = free
    char     name[game::NAME_LEN];
    char     theirs[game::NAME_LEN];     // sync players: the name set on their own board
    uint32_t board[BOARDS];              // the boards they play on, 0 = none
    uint16_t won, lost, drawn;
    uint16_t beat, lost_to;              // you against them: games you won, games they won
    uint8_t  edited;                     // the name was typed here, so it doesn't follow their board
    uint8_t  asked;                      // someone else than the player with the same name
};
inline bool synced(const Person &p) { return p.board[0]; }
inline int  games(const Person &p) { return p.won + p.lost + p.drawn; }
inline int  win_rate(const Person &p) { const int g = games(p); return g ? (p.won * 100 + g / 2) / g : 0; }

// Who sits in a seat. Names that aren't saved have pid GUEST; "" = "Player N".
struct Seat {
    uint16_t pid;
    char     name[game::NAME_LEN];
};

void init();                             // from session_init(), once the game is loaded
bool dirty();
void save();
void forget();                           // factory reset: nothing is saved again

// You: Settings::board_name is your name, on this board and to the table.
const Person &me();                      // its name is not used
const char *my_name();                   // "" = none
void        set_my_name(const char *name);
const char *device_name();               // the one you set, "" = none
const char *device_shown();              // what other boards see: that one, or "Board 2C91" from the board's id
void        set_device_name(const char *name);

// The others
int  list(uint16_t *out);                // pids by name, returns how many
const Person *get(uint16_t pid);         // nullptr = gone. ME works too
uint16_t find(const char *name, uint16_t but = 0);   // someone with that name, 0 = nobody
uint16_t add(const char *name);          // 0 = full
void rename(uint16_t pid, const char *name);         // sync players: "" follows their board again
void remove(uint16_t pid);
void merge(uint16_t keep, uint16_t gone, const char *name);   // their results are added together

// Cleans a typed or received name: no spaces around it, "" for "Player".
void clean(char *dst, const char *src);

// The game that is on
void begin(const Seat *seats, int n);    // before a new game on this board alone; nullptr = nobody known yet (linked)
void last_seats(Seat *out);              // MAX_PLAYERS seats of the last game begun on this board alone
uint16_t    seat(int player);            // pid
int         my_seat();                   // -1 = not in the game
const char *seat_name(int player);       // "" = none. For the table: the name a sync player has set
bool        any_saved();                 // you or a saved player is in the game
bool        sync_seated(uint32_t board);

enum class Saved : uint8_t { No, Yes, Skipped };
Saved   saved();                         // the result of this game
uint8_t seen_out();                      // players out when it was asked for
void    seen(uint8_t out, bool skip);    // don't ask again for them; skip: this game doesn't count
void    record(uint8_t winners);         // bit per player, 0 = a draw. Again for the same game: replaces it
void    record_from_link(uint32_t game_id, uint8_t winners);

void tick();                             // call often: linked boards, matches, a new game
// A board has joined whose player has the name of someone saved: the same person?
bool same_question(uint16_t *sync, uint16_t *other);
void same_answer(uint16_t sync, uint16_t other, bool later);   // no, or ask in the next game

}  // namespace people
