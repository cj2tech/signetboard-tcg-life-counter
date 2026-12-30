#include "bounty.h"

namespace game {

const BountyCard BOUNTY_CARDS[BOUNTY_COUNT] = {
    {"Eriana, Wrecking Ball", "At the beginning of your end step, if you committed a crime this turn, collect your reward. (Targeting opponents, anything they control, and/or cards in their graveyards is a crime.)"},
    {"Frankie The Fang", "At the beginning of your end step, if the player with the most life or tied for most life as the turn began was dealt combat damage this turn, collect your reward."},
    {"Gorra Tash and Silas", "At the beginning of your end step, if all opponents were dealt combat damage this turn, collect your reward."},
    {"Lord Fajjal", "At the beginning of your end step, if a land card was put into your graveyard from anywhere this turn, collect your reward."},
    {"Lyssa, Sterling Collector", "At the beginning of your end step, if the player with the most cards in hand or tied for most cards as the turn began was dealt combat damage this turn, collect your reward."},
    {"Miron Tillas Jr.", "At the beginning of your end step, if the nearest opponent to your left as the turn began was dealt combat damage this turn, collect your reward."},
    {"The Outsider", "At the beginning of your end step, if you cast a spell from anywhere other than your hand this turn, collect your reward."},
    {"Paq, Fleeting Filcher", "At the beginning of your end step, if there are four or more card types among cards in your graveyard, collect your reward."},
    {"Rissa \"Blades\" Lee", "At the beginning of your end step, if you cast an instant or sorcery spell this turn while you had two or more instant and/or sorcery cards in your graveyard, collect your reward."},
    {"Sleepy Sovka", "At the beginning of your end step, if you cast no spells this turn, collect your reward."},
    {"Squeakers the Sly", "At the beginning of your end step, if a legendary creature you controlled attacked alone this turn, collect your reward."},
    {"Vara Beth Hannifer", "At the beginning of your end step, if the nearest opponent to your right as the turn began was dealt combat damage this turn, collect your reward."},
};

const char *const BOUNTY_REWARDS[BOUNTY_LEVELS] = {"1 Treasure", "2 Treasures", "2 Treasures or a card", "2 Treasures and a card"};

static void shuffle(uint32_t seed, int round, uint8_t *deck)
{
    uint64_t x = (uint64_t)seed << 8 | (uint8_t)(round + 1);
    for (int i = 0; i < BOUNTY_COUNT; i++) deck[i] = (uint8_t)i;
    for (int i = BOUNTY_COUNT - 1; i > 0; i--) {
        uint64_t z = (x += 0x9E3779B97F4A7C15ull);   // splitmix64
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        const int k = (int)((uint32_t)((z ^ (z >> 31)) >> 32) % (uint32_t)(i + 1));
        const uint8_t t = deck[i]; deck[i] = deck[k]; deck[k] = t;
    }
}

int bounty_card(uint32_t seed, int pos)
{
    uint8_t deck[BOUNTY_COUNT];
    shuffle(seed, pos / BOUNTY_COUNT, deck);
    return deck[pos % BOUNTY_COUNT];
}

}  // namespace game
