#pragma once
// Archenemy: the scheme cards and the shuffled deck of a game. Plain data and
// logic, no UI. In a Supervillain Rumble every player sets schemes in motion;
// the whole table shares one deck. Like the plane cards the deck is not stored:
// its order follows from the game's id (see planes.h).
#include <stdint.h>

namespace game {

struct SchemeCard {
    const char *name;
    uint8_t     set;                  // index into SCHEME_SET_NAMES: the first one it was in
    bool        ongoing;              // stays until it is abandoned
    const char *text;                 // rules text, with the symbols of font_plane_*
};
extern const SchemeCard SCHEME_CARDS[];
extern const int SCHEME_COUNT;        // less than SCHEME_NONE

constexpr int     SCHEME_SETS     = 4;
constexpr uint8_t SCHEME_SETS_ALL = (1 << SCHEME_SETS) - 1;
constexpr uint8_t SCHEME_NONE     = 0xFF;
constexpr int     SCHEMES_MAX     = 12;   // ongoing schemes at the same time, of all players
extern const char *const SCHEME_SET_NAMES[SCHEME_SETS];

int scheme_set_size(int set);             // cards in it

// The deck of the sets in that mask, shuffled: its size, and order[i] = card.
// Schemes that are done go to the bottom: they keep their place and the deck goes around.
int scheme_deck(uint32_t seed, uint8_t sets, const uint8_t **order);

// Change::delta of Stat::Scheme.
enum SchemeStep : int16_t {
    SCHEME_NEXT = 1,                  // Change::player sets the next one in motion. source = State::scheme_pos before it, so the same tap on two linked boards counts once
    SCHEME_SETUP = 100,               // on or off: source = the sets, 0 = off. Not in the history
    SCHEME_ABANDON = 200,             // ... + its place in the deck: an ongoing one is over
};

}  // namespace game
