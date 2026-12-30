#pragma once
// Planechase: the plane cards and the shuffled deck of a game. Plain data and
// logic, no UI. The deck is not stored: its order follows from the game's id,
// so every linked board has the same one and each new game a new one.
#include <stdint.h>

namespace game {

struct PlaneCard {
    const char *name, *world;         // world "": a phenomenon
    uint8_t     set;                  // index into PLANE_SET_NAMES
    const char *text, *chaos;         // rules text, with the symbols of font_plane_*
};
extern const PlaneCard PLANE_CARDS[];
extern const int PLANE_COUNT;         // less than PLANE_NONE

constexpr int     PLANE_SETS     = 5;
constexpr uint8_t PLANE_SETS_ALL = (1 << PLANE_SETS) - 1;
constexpr uint8_t PLANE_NONE     = 0xFF;
constexpr int     PLANES_MAX     = 3;     // planes in play at the same time
extern const char *const PLANE_SET_NAMES[PLANE_SETS];

inline bool plane_is_phenomenon(int card) { return !PLANE_CARDS[card].world[0]; }
int plane_set_size(int set);              // cards in it

// The deck of the sets in that mask, shuffled: its size, and order[i] = card.
// Cards that go to the bottom keep their place and the deck goes around.
int plane_deck(uint32_t seed, uint8_t sets, const uint8_t **order);

// What can be done (Change::delta of Stat::Plane; Change::source = State::plane_pos
// before it, so the same tap on two linked boards counts once).
enum PlaneStep : int16_t {
    PLANE_WALK = 1,                   // away from every plane, to the next card
    PLANE_MERGE,                      // Spatial Merging: to the next two planes
    PLANE_ADD,                        // Norn's Seedcore: also to the next plane
    PLANE_BOTTOM_1,                   // the top card goes to the bottom
    PLANE_BOTTOM_3,                   // the top three do
    PLANE_BOTTOM_PLANE,               // everything up to the next plane does
    PLANE_PICK,                       // ... + 4: Interplanar Tunnel, to one of the next five planes
    PLANE_SETUP = 100,                // Planechase on or off: source = the sets, 0 = off. Not in the history
};

// A few cards do something with the deck: the step their button does, 0 = none.
int plane_special(int card);

}  // namespace game
