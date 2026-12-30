#pragma once
// Kingdoms: the roles, for five or six players. Plain data and logic, no UI.
// They are dealt from the game's id, like the decks (see planes.h), so linked
// boards agree. Who has which is in State::role: the Usurper and the King can swap.
#include <stdint.h>

namespace game {

enum class Role : uint8_t { King = 0, Knight, Bandit, Assassin, Usurper, Count };   // Usurper: with six players only
struct RoleCard { const char *name, *goal; };
extern const RoleCard ROLE_CARDS[(int)Role::Count];

constexpr int KINGDOMS_MIN = 5, KINGDOMS_MAX = 6;       // players
constexpr uint8_t KINGDOM_SECRET = 1, KINGDOM_PUBLIC = 2;   // State::kingdom, 0 = another mode
constexpr int KING_LIFE = 50;

void deal_roles(uint32_t seed, int players, uint8_t *role);

// Change::delta of Stat::Role.
enum RoleStep : int16_t {
    ROLE_SEEN = 1,                    // Change::player has looked at theirs. Not in the history
    ROLE_START,                       // everyone has: the King is known. source 1: and takes the first turn. Only that is in the history
    ROLE_USURP,                       // the King is out by the Usurper: they swap. source = who the King was
    ROLE_FELL,                        // the King is out by someone else
};

// How a game stands.
enum class Reign : uint8_t {
    Playing, WhoDidIt,                // WhoDidIt: the King is out, and it may have been the Usurper
    King, KingAndKnight, Bandits, Assassin,   // they won
};

}  // namespace game
