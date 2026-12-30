#include "kingdoms.h"

namespace game {

const RoleCard ROLE_CARDS[(int)Role::Count] = {
    {"King", "Be the last player standing. You may win together with the Knight."},
    {"Knight", "Protect the King. You win if you two are the last ones standing."},
    {"Bandit", "You win as soon as the King is out. There are two Bandits."},
    {"Assassin", "Be the last player standing. Everyone else has to go, the King too."},
    {"Usurper", "Deal the final blow to the King. You then become the King, with new life."},
};

void deal_roles(uint32_t seed, int players, uint8_t *role)
{
    static const Role ALL[KINGDOMS_MAX] = {Role::King, Role::Knight, Role::Bandit, Role::Bandit, Role::Assassin, Role::Usurper};
    for (int i = 0; i < players; i++) role[i] = (uint8_t)ALL[i];
    uint64_t x = (uint64_t)seed << 16 | 0x4B16;   // not the order of any deck
    for (int i = players - 1; i > 0; i--) {
        uint64_t z = (x += 0x9E3779B97F4A7C15ull);   // splitmix64
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        const int k = (int)((uint32_t)((z ^ (z >> 31)) >> 32) % (uint32_t)(i + 1));
        const uint8_t t = role[i]; role[i] = role[k]; role[k] = t;
    }
}

}  // namespace game
