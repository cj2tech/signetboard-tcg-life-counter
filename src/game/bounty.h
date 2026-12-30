#pragma once
// Bounty: the shared bounties, their reward and who claimed them. Plain data
// and logic, no UI. Like the plane cards the deck is not stored: its order
// follows from the game's id (see planes.h).
#include <stdint.h>

namespace game {

struct BountyCard { const char *name, *text; };
constexpr int BOUNTY_COUNT = 12;
constexpr int BOUNTY_LEVELS = 4;
extern const BountyCard BOUNTY_CARDS[BOUNTY_COUNT];
extern const char *const BOUNTY_REWARDS[BOUNTY_LEVELS];   // the same for every bounty

// The pos-th bounty of a game. After the last one all are shuffled again.
int bounty_card(uint32_t seed, int pos);

// State::bounty
enum BountyState : uint8_t {
    BOUNTY_OFF = 0,
    BOUNTY_WAITING,                   // the first one comes with the starting player's third turn
    BOUNTY_OFFERED,
    BOUNTY_CLAIMED,                   // the next one comes with the next turn
};
constexpr int BOUNTY_FIRST_ROUND = 3;

// Change::delta of Stat::Bounty. Change::source = Game::bounty_mark() before
// it, so the same tap on two linked boards counts once.
enum BountyStep : int16_t {
    BOUNTY_CLAIM = 1,                 // Change::player collects the reward
    BOUNTY_NEXT,                      // unclaimed: a better reward. Else the next bounty shows up now
    BOUNTY_SETUP = 100,               // on or off: source = 1 or 0. Not in the history
};

}  // namespace game
