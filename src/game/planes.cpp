#include "planes.h"
#include <string.h>

namespace game {

const char *const PLANE_SET_NAMES[PLANE_SETS] = {"Planechase (2009)", "Planechase 2012", "Promo planes", "March of the Machine", "Doctor Who"};

int plane_set_size(int set)
{
    int n = 0;
    for (int i = 0; i < PLANE_COUNT; i++) n += PLANE_CARDS[i].set == set;
    return n;
}

int plane_deck(uint32_t seed, uint8_t sets, const uint8_t **order)
{
    static uint8_t  deck[PLANE_NONE];     // the last one asked for: usually the same
    static uint32_t of_seed;
    static uint8_t  of_sets;
    static int      size;
    if (sets != of_sets || seed != of_seed) {
        size = 0;
        for (int i = 0; i < PLANE_COUNT; i++) if (sets >> PLANE_CARDS[i].set & 1) deck[size++] = (uint8_t)i;
        uint64_t x = seed;
        auto rnd = [&](uint32_t n) {      // splitmix64
            uint64_t z = (x += 0x9E3779B97F4A7C15ull);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            return (uint32_t)((z ^ (z >> 31)) >> 32) % n;
        };
        for (int i = size - 1; i > 0; i--) {
            const int k = (int)rnd((uint32_t)i + 1);
            const uint8_t t = deck[i]; deck[i] = deck[k]; deck[k] = t;
        }
        of_seed = seed;
        of_sets = sets;
    }
    *order = deck;
    return size;
}

int plane_special(int card)
{
    static const struct { const char *name; uint8_t step; } S[] = {
        {"Spatial Merging", PLANE_MERGE}, {"Interplanar Tunnel", PLANE_PICK}, {"Norn's Seedcore", PLANE_ADD},
        {"Stairs to Infinity", PLANE_BOTTOM_1}, {"Pools of Becoming", PLANE_BOTTOM_3}, {"The Fertile Lands of Saulvinia", PLANE_BOTTOM_PLANE},
    };
    for (const auto &s : S) if (!strcmp(PLANE_CARDS[card].name, s.name)) return s.step;
    return 0;
}

}  // namespace game
