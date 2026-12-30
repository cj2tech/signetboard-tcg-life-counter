#include "schemes.h"

namespace game {

const char *const SCHEME_SET_NAMES[SCHEME_SETS] = {"Archenemy", "Promos", "Nicol Bolas", "Duskmourn"};

int scheme_set_size(int set)
{
    int n = 0;
    for (int i = 0; i < SCHEME_COUNT; i++) n += SCHEME_CARDS[i].set == set;
    return n;
}

int scheme_deck(uint32_t seed, uint8_t sets, const uint8_t **order)
{
    static uint8_t  deck[SCHEME_NONE];    // the last one asked for: usually the same
    static uint32_t of_seed;
    static uint8_t  of_sets;
    static int      size;
    if (sets != of_sets || seed != of_seed) {
        size = 0;
        for (int i = 0; i < SCHEME_COUNT; i++) if (sets >> SCHEME_CARDS[i].set & 1) deck[size++] = (uint8_t)i;
        uint64_t x = (uint64_t)seed << 16 | 0x5C4E;   // not the planes' or the bounties' order
        for (int i = size - 1; i > 0; i--) {
            uint64_t z = (x += 0x9E3779B97F4A7C15ull);   // splitmix64
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            const int k = (int)((uint32_t)((z ^ (z >> 31)) >> 32) % (uint32_t)(i + 1));
            const uint8_t t = deck[i]; deck[i] = deck[k]; deck[k] = t;
        }
        of_seed = seed;
        of_sets = sets;
    }
    *order = deck;
    return size;
}

}  // namespace game
