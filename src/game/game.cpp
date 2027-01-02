#include "game.h"
#include <string.h>
#include <stdio.h>

namespace game {

static constexpr int LIFE_MIN = -999, LIFE_MAX = 999;
static constexpr int COUNTER_MAX = 99;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

int counter_max(Stat s) { return s == Stat::Speed ? SPEED_MAX : COUNTER_MAX; }

int usual_life(const Setup &su)
{
    if (has_pairs(su)) return (su.cmd_dmg ? 60 : 30) + (team_size(su) - 2) * 15;
    if (su.mode == (uint8_t)Mode::Commander) return arch_on(su) ? 60 : 40;   // 60: all the archenemy's opponents together
    if (has_roles(su)) return 40;
    if (su.mode == (uint8_t)Mode::Archenemy || (is_custom(su) && su.schemes)) return arch_team(su) ? 60 : arch_on(su) ? 20 : 40;   // 40: everyone is one
    if (either_rules(su.mode)) return arch_team(su) ? 60 : su.cmd_dmg ? 40 : 20;
    return 20;
}

Sides custom_sides(const Setup &su)
{
    return has_roles(su) ? Sides::Roles : has_pairs(su) ? Sides::Teams : Sides::Free;
}

void set_custom_sides(Setup &su, Sides sides)
{
    if (sides == custom_sides(su)) return;
    su.mate = sides == Sides::Teams;
    su.roles = sides == Sides::Roles;
    if (su.roles) su.schemes = su.best_of_3 = 0;
    su.arch = su.schemes && sides == Sides::Free;
    su.life = (int16_t)usual_life(su);          // another kind of game
    su.arch_life = usual_arch_life(su);
}

void set_team_size(Setup &su, int size)
{
    if (size == team_size(su)) return;
    FollowLife f(su);
    su.mate = size == 3 ? MATE_3 : 1;
}

void set_custom_schemes(Setup &su, uint8_t scheme_sets)
{
    FollowLife f(su);
    if (scheme_sets && has_roles(su)) set_custom_sides(su, Sides::Free);
    su.schemes = scheme_sets;
    su.arch = su.schemes && custom_sides(su) == Sides::Free;
}

void set_custom_match(Setup &su, bool on)
{
    if (on && has_roles(su)) set_custom_sides(su, Sides::Free);
    su.best_of_3 = on;
}

int life_choice(const Setup &su, int i)
{
    static const uint8_t LIFE[6][3] = {{20, 30, 40}, {30, 40, 60}, {20, 30, 40}, {30, 45, 60}, {40, 60, 80}, {60, 75, 90}};
    return LIFE[has_pairs(su) ? 2 + (su.cmd_dmg ? 2 : 0) + team_size(su) - 2 : arch_team(su)][i];
}

Setup setup_for(Setup su, int players)
{
    if (has_roles(su)) su.schemes = 0;
    if (su.mode == (uint8_t)Mode::Archenemy && !su.schemes) su.schemes = SCHEME_SETS_ALL;
    if (su.mode == (uint8_t)Mode::Planechase && !su.planes) su.planes = PLANE_SETS_ALL;
    if (su.mode == (uint8_t)Mode::Bounty) su.bounty = 1;
    if (su.arch && !arch_on(su, players)) { FollowLife f(su); su.arch = 0; }
    return su;
}

void Game::new_game(const Setup &picked, int num_players, uint32_t game_id)
{
    memset(&s_, 0, sizeof(s_));
    s_.magic = MAGIC;
    s_.version = VERSION;
    s_.mode = picked.mode < (uint8_t)Mode::Count ? picked.mode : 0;
    s_.num_players = (uint8_t)clampi(num_players, players_min(picked), players_max(picked));
    const Setup su = setup_for(picked, s_.num_players);
    s_.format = (uint8_t)(su.cmd_dmg ? Format::Commander : Format::Standard);
    if (has_pairs(su)) s_.mate = su.mate >= 1 && su.mate <= MATE_LAST ? su.mate : 1;
    if (is_custom(su) && (su.poison == POISON_OFF || su.poison < 100)) s_.poison = su.poison;
    if (arch_on(su)) {
        s_.arch = su.arch <= s_.num_players ? su.arch : 1;
        s_.arch_life = (int16_t)(su.arch_life > 0 ? clampi(su.arch_life, 1, LIFE_MAX) : usual_arch_life(su));
    }
    if (has_roles(su)) {
        s_.kingdom = su.open_roles ? KINGDOM_PUBLIC : KINGDOM_SECRET;
        s_.arch_life = (int16_t)(su.arch_life > 0 ? clampi(su.arch_life, 1, LIFE_MAX) : KING_LIFE);
    }
    s_.start_life = (int16_t)(su.life > 0 ? clampi(su.life, 1, LIFE_MAX) : usual_life(su));
    s_.best_of_3 = su.best_of_3 && can_best_of_3(s_.mode, s_.num_players);
    clear_match();
    s_.plane_sets = su.planes & PLANE_SETS_ALL;
    s_.bounty = su.bounty ? BOUNTY_WAITING : BOUNTY_OFF;
    s_.scheme_sets = su.schemes & SCHEME_SETS_ALL;
    s_.cmd_dmg_hits_life = 1;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        s_.p[i].color = (uint8_t)(pairs() && i < s_.num_players ? lead(i) : i);   // a team has one color
        snprintf(s_.p[i].name, NAME_LEN, "Player %d", i + 1);
    }
    restart(game_id);
}

void Game::restart(uint32_t game_id)
{
    s_.game_id = game_id;
    s_.rev = 0;
    s_.roles_seen = s_.king_fell = 0;
    if (kingdom()) deal_roles(game_id, s_.num_players, s_.role);   // new ones
    for (int i = 0; i < MAX_PLAYERS; i++) {
        s_.p[i].life = (int16_t)start_life(i);
        s_.p[i].poison = 0;
        memset(s_.p[i].cmd_dmg, 0, sizeof(s_.p[i].cmd_dmg));
        memset(s_.p[i].ctr, 0, sizeof(s_.p[i].ctr));
        s_.p[i].dungeon = 0;
        s_.p[i].dungeons_done = 0;
    }
    s_.monarch = NOBODY;
    s_.initiative = NOBODY;
    s_.turn = 0;
    s_.turn_player = 0;
    s_.phase = (uint8_t)Phase::Playing;
    start_planes(s_.plane_sets);          // a newly shuffled deck
    start_bounty(bounty_on());
    start_schemes(s_.scheme_sets);
    reset_history();
}

// Turn numbers count seats: the same round and player with n + 1 of them.
static int turn_with_seat(int turn, int player, int n)
{
    if (turn < 1) return turn;
    const int round = (turn - 1) / n, pos = (turn - 1) % n;
    const int starter = (player - pos + n) % n;
    return round * (n + 1) + pos + (pos >= n - starter) + 1;
}

bool Game::add_player()
{
    if (!can_add_player()) return false;
    const int n = s_.num_players;
    if (!teams()) {
        s_.turn = (uint16_t)turn_with_seat(s_.turn, s_.turn_player, n);
        for (int i = 0; i < hist_.count; i++) {
            Entry &e = hist_.e[(hist_.head + HISTORY_LEN - 1 - i) % HISTORY_LEN];
            if (e.stat != (uint8_t)Stat::Turn) continue;
            const int before = turn_with_seat(e.after - e.delta, e.source, n);
            e.after = (int16_t)turn_with_seat(e.after, e.player, n);
            e.delta = (int16_t)(e.after - before);
        }
    }
    s_.num_players++;
    Player &p = s_.p[n];
    p.life = (int16_t)start_life(n);
    for (int i = 0; i < n && shares_life(); i++) if (same_team(i, n)) p.life = s_.p[i].life;
    snprintf(p.name, NAME_LEN, "Player %d", n + 1);
    s_.rev++;
    sealed_ = true;
    return true;
}

Setup Game::setup() const
{
    Setup su;
    su.mode = s_.mode;
    su.cmd_dmg = is_commander();
    su.best_of_3 = s_.best_of_3;
    su.planes = s_.plane_sets;
    su.bounty = bounty_on();
    su.schemes = s_.scheme_sets;
    su.life = s_.start_life;
    su.mate = s_.mate;
    su.arch = s_.arch;
    su.open_roles = s_.kingdom == KINGDOM_PUBLIC;
    su.roles = s_.kingdom && is_custom(su);
    su.poison = s_.poison;
    su.arch_life = s_.arch || s_.kingdom ? s_.arch_life : usual_arch_life(su);
    return su;
}

void Game::upgrade()
{
    s_.version = VERSION;
    s_.mode = (uint8_t)(is_commander() ? Mode::Commander : Mode::Standard);
    s_.best_of_3 = s_.mate = s_.arch = s_.poison = 0;
    s_.arch_life = 0;
    s_.kingdom = 0;
    start_planes(0);
    start_bounty(false);
    start_schemes(0);
    clear_match();
}

// ---------------------------------------------------------------- best of 3

void Game::clear_match()
{
    s_.wins[0] = s_.wins[1] = s_.games = 0;
    s_.phase = (uint8_t)Phase::Playing;
    s_.chooser = s_.last_chooser = NOBODY;
    s_.last_result = MATCH_DRAW;
}

bool Game::match_step(MatchStep step, uint8_t arg, uint32_t new_id)
{
    if (step == MatchStep::On || step == MatchStep::Off) {
        const bool on = step == MatchStep::On;
        if (on == (s_.best_of_3 != 0) || (on && !can_best_of_3(s_.mode, s_.num_players))) return false;
        s_.best_of_3 = on;
        clear_match();
        s_.rev++;
        return true;
    }
    if (!s_.best_of_3) return false;
    const Phase ph = phase();
    switch (step) {
    case MatchStep::Won:
        if (ph != Phase::Playing || arg > MATCH_DRAW) return false;
        s_.last_result = arg;
        s_.last_chooser = s_.chooser;
        if (s_.games < 255) s_.games++;
        if (arg != MATCH_DRAW) {       // after a draw the same player chooses again
            s_.wins[arg]++;
            s_.chooser = (uint8_t)(1 - arg);
        }
        s_.phase = (uint8_t)(arg != MATCH_DRAW && s_.wins[arg] >= 2 ? Phase::Over : Phase::WhoStarts);
        break;
    case MatchStep::Back:
        if (ph == Phase::Playing) return false;
        if (s_.last_result != MATCH_DRAW) s_.wins[s_.last_result]--;
        s_.games--;
        s_.chooser = s_.last_chooser;
        s_.phase = (uint8_t)Phase::Playing;
        break;
    case MatchStep::Next:
        if (ph != Phase::WhoStarts || arg > 1) return false;
        restart(new_id);
        break;
    case MatchStep::Again:
        clear_match();
        restart(new_id);
        break;
    default: return false;
    }
    s_.rev++;
    return true;
}

void Game::reset_history()
{
    memset(&hist_, 0, sizeof(hist_));
    sealed_ = true;
}

void Game::set_name(int i, const char *name)
{
    if (i < 0 || i >= MAX_PLAYERS || !name) return;
    strncpy(s_.p[i].name, name, NAME_LEN - 1);
    s_.p[i].name[NAME_LEN - 1] = 0;
}

int Game::side_size(int i) const
{
    int n = 0;
    for (int k = 0; k < s_.num_players; k++) n += same_team(k, i);
    return n;
}

bool Game::side_out(int i) const
{
    for (int k = 0; k < s_.num_players; k++) if (same_team(k, i) && !is_out(k)) return false;
    return true;
}

void Game::share_team(int player)
{
    if (!shares_life()) return;
    const Player &from = s_.p[player];
    for (int i = 0; i < s_.num_players; i++) {
        if (i == player || !same_team(i, player)) continue;
        Player &to = s_.p[i];
        to.life = from.life;
        if (!pairs()) continue;
        to.poison = from.poison;
        memcpy(to.cmd_dmg, from.cmd_dmg, sizeof(to.cmd_dmg));
    }
}

int Game::stat_value(int pl, Stat st, int source) const
{
    const Player &p = s_.p[pl];
    switch (st) {
    case Stat::Life:   return p.life;
    case Stat::Poison: return p.poison;
    case Stat::CmdDmg: return p.cmd_dmg[source];
    case Stat::Monarch:    return s_.monarch == NOBODY ? -1 : s_.monarch;
    case Stat::Initiative: return s_.initiative == NOBODY ? -1 : s_.initiative;
    default: break;
    }
    if (is_counter(st)) return p.ctr[(int)st - FIRST_COUNTER];
    return 0;
}

int Game::apply(const Change &c, uint32_t now_ms)
{
    if (c.player >= s_.num_players || c.delta == 0) return 0;
    Stat st = (Stat)c.stat;
    if (st == Stat::CmdDmg && (c.source >= s_.num_players || same_team(c.source, c.player))) return 0;
    if (c.stat > (uint8_t)Stat::Last) return 0;
    if (is_holder(st)) return apply_holder(c, st, now_ms);
    if (st == Stat::Dungeon) return apply_dungeon(c, now_ms);
    if (st == Stat::Turn) return apply_turn(c, now_ms);
    if (st == Stat::Plane) return apply_plane(c, now_ms);
    if (st == Stat::Bounty) return apply_bounty(c, now_ms);
    if (st == Stat::Scheme) return apply_scheme(c, now_ms);
    if (st == Stat::Role) return apply_role(c, now_ms);

    Player &p = s_.p[c.player];
    int applied = 0;
    bool hit_life = false;
    switch (st) {
    case Stat::Life: {
        int v = clampi(p.life + c.delta, LIFE_MIN, LIFE_MAX);
        applied = v - p.life;
        p.life = (int16_t)v;
        break;
    }
    case Stat::Poison: {
        int v = clampi(p.poison + c.delta, 0, COUNTER_MAX);
        applied = v - p.poison;
        p.poison = (uint8_t)v;
        break;
    }
    case Stat::CmdDmg: {
        int v = clampi(p.cmd_dmg[c.source] + c.delta, 0, COUNTER_MAX);
        applied = v - p.cmd_dmg[c.source];
        p.cmd_dmg[c.source] = (uint8_t)v;
        hit_life = s_.cmd_dmg_hits_life != 0;
        if (hit_life) p.life = (int16_t)clampi(p.life - applied, LIFE_MIN, LIFE_MAX);
        break;
    }
    default: {   // counters
        uint8_t &ctr = p.ctr[(int)st - FIRST_COUNTER];
        int v = clampi(ctr + c.delta, 0, counter_max(st));
        applied = v - ctr;
        ctr = (uint8_t)v;
        break;
    }
    }
    if (applied == 0) return 0;
    share_team(c.player);
    check_king();
    s_.rev++;

    // Merge quick repeated taps on the same counter into one entry.
    Entry *last = newest();
    if (!sealed_ && last && origin_at(0) == origin_now_ && last->player == c.player && last->stat == c.stat &&
        last->source == c.source && last->hit_life == (uint8_t)hit_life &&
        now_ms - last->t_ms < MERGE_MS) {
        last->delta = (int16_t)(last->delta + applied);
        last->after = (int16_t)stat_value(c.player, st, c.source);
        last->t_ms = now_ms;
        if (last->delta == 0) {   // e.g. +1 then -1: nothing left to remember
            hist_.count--;
            hist_.head = (uint16_t)((hist_.head + HISTORY_LEN - 1) % HISTORY_LEN);
            sealed_ = true;
        }
        return applied;
    }

    Entry e{};
    e.player = c.player;
    e.stat = c.stat;
    e.source = c.source;
    e.hit_life = hit_life;
    e.delta = (int16_t)applied;
    e.after = (int16_t)stat_value(c.player, st, c.source);
    e.t_ms = now_ms;
    push(e);
    sealed_ = false;
    return applied;
}

// Monarch / initiative: one holder. Taking it from someone else is one entry
// that remembers the previous holder, so undo gives it back.
int Game::apply_holder(const Change &c, Stat st, uint32_t now_ms)
{
    uint8_t &holder = (st == Stat::Monarch) ? s_.monarch : s_.initiative;
    uint8_t prev = holder;
    uint8_t next = c.delta > 0 ? c.player : (holder == c.player ? NOBODY : holder);
    if (next == prev) return 0;
    holder = next;
    s_.rev++;
    Entry e{};
    e.player = c.player;
    e.stat = c.stat;
    e.source = prev;
    e.delta = (int16_t)(c.delta > 0 ? 1 : -1);
    e.after = (int16_t)(next == NOBODY ? -1 : next);
    e.t_ms = now_ms;
    push(e);
    sealed_ = true;   // never merged
    return e.delta;
}

// Dungeon moves: one history entry each, never merged; undo goes back a room.
int Game::apply_dungeon(const Change &c, uint32_t now_ms)
{
    Player &p = s_.p[c.player];
    uint8_t from = p.dungeon, to = c.source;
    bool completed = false;
    if (c.delta > 0 && to == 0) {                  // finish the dungeon from its last room
        if (!dungeon_is_last(from)) return 0;
        completed = true;
    } else if (c.delta < 0) {                      // leave without finishing
        if (from == 0 || to != 0) return 0;
    } else if (!dungeon_can_move(from, to)) {
        return 0;
    }
    p.dungeon = to;
    if (completed && p.dungeons_done < COUNTER_MAX) p.dungeons_done++;
    s_.rev++;
    Entry e{};
    e.player = c.player;
    e.stat = c.stat;
    e.source = from;
    e.hit_life = completed;
    e.delta = (int16_t)(c.delta > 0 ? 1 : -1);
    e.after = to;
    e.t_ms = now_ms;
    push(e);
    sealed_ = true;
    return e.delta;
}

// Turn passes: one history entry each; undo gives the turn back.
int Game::apply_turn(const Change &by, uint32_t now_ms)
{
    Change c = by;
    c.player = (uint8_t)lead(by.player);
    int before = s_.turn, after;
    if (c.delta < 0) {
        if (!before) return 0;
        after = 0;
    } else {
        // Counts seats, not just turns taken: passing over a player who is out
        // counts their seat too, so round() stays right with players missing.
        int n = sides(), seats = teams() ? c.player != s_.turn_player : (c.player + n - s_.turn_player) % n;
        after = c.source == 1 || !before ? 1 : before + (seats ? seats : n);
        if (after > 9999) return 0;
    }
    Entry e{};
    e.player = c.player;
    e.stat = c.stat;
    e.source = before ? s_.turn_player : NOBODY;
    e.delta = (int16_t)(after - before);
    e.after = (int16_t)after;
    if (!e.delta && s_.turn_player == c.player) return 0;
    e.hit_life = bounty_pack();
    s_.turn = (uint16_t)after;
    if (after) s_.turn_player = c.player;
    if (bounty_on() && before && after > before) {   // a new turn: a better reward, or the next bounty
        if (s_.bounty != BOUNTY_OFFERED) { if (s_.bounty == BOUNTY_CLAIMED || round() >= BOUNTY_FIRST_ROUND) next_bounty(false); }
        else if (s_.bounty_early) s_.bounty_early = 0;
        else if (s_.bounty_level < BOUNTY_LEVELS) s_.bounty_level++;
    }
    const uint32_t scheme_before = scheme_pack();
    if (after && (!s_.arch || c.player == arch()) && next_scheme(c.player)) e.t_ms = scheme_before;   // every turn begins with one, or only the archenemy's
    s_.rev++;
    push(e);
    sealed_ = true;
    return e.delta ? e.delta : 1;
}

// ---------------------------------------------------------------- Planechase

// Shuffles and turns up the first plane. A phenomenon on top goes to the bottom.
void Game::start_planes(uint8_t sets)
{
    s_.plane_sets = sets;
    s_.plane_pos = 0;
    memset(s_.plane_now, PLANE_NONE, sizeof(s_.plane_now));
    if (sets) plane_ahead(1, true, s_.plane_now, 1, &s_.plane_pos);
}

// Goes through the deck from the top, past the cards in play. at = where the
// cards are (with only_planes the planes among them), pos = the top after it.
int Game::plane_ahead(int want, bool only_planes, uint8_t *at, int max, uint8_t *pos) const
{
    const uint8_t *order;
    const int size = plane_deck(s_.game_id, s_.plane_sets, &order);
    int n = 0, i = s_.plane_pos;
    for (int tries = 0; tries < size && n < want; tries++, i = (i + 1) % size) {
        if (memchr(s_.plane_now, i, sizeof(s_.plane_now))) continue;
        if (only_planes && plane_is_phenomenon(order[i])) continue;
        if (n < max) at[n] = (uint8_t)i;
        n++;
    }
    if (pos) *pos = (uint8_t)i;
    return n < max ? n : max;
}

int Game::plane_reveal(int want, bool only_planes, uint8_t *cards, int max) const
{
    const uint8_t *order;
    plane_deck(s_.game_id, s_.plane_sets, &order);
    const int n = plane_ahead(want, only_planes, cards, max, nullptr);
    for (int i = 0; i < n; i++) cards[i] = order[cards[i]];
    return n;
}

int Game::plane(int k) const
{
    if (!planechase() || k < 0 || k >= PLANES_MAX || s_.plane_now[k] == PLANE_NONE) return -1;
    const uint8_t *order;
    return s_.plane_now[k] < plane_deck(s_.game_id, s_.plane_sets, &order) ? order[s_.plane_now[k]] : -1;
}

int Game::planes_in_play() const
{
    int k = 0;
    while (plane(k) >= 0) k++;
    return k;
}

int Game::plane_deck_size() const
{
    const uint8_t *order;
    return plane_deck(s_.game_id, s_.plane_sets, &order);
}

int Game::apply_plane(const Change &c, uint32_t now_ms)
{
    if (c.delta == PLANE_SETUP) {
        const uint8_t sets = c.source & PLANE_SETS_ALL;
        if (sets == s_.plane_sets || (!sets && mode() == Mode::Planechase)) return 0;
        // Undo needs the deck these were made with.
        for (int i = hist_.count - 1; i >= 0; i--) if (history_at(i)->stat == (uint8_t)Stat::Plane) remove_at(i);
        start_planes(sets);
        s_.rev++;
        return 1;
    }
    if (!planechase() || c.source != s_.plane_pos) return 0;   // both of two linked boards tapped it
    uint8_t before[PLANES_MAX], at[5], pos = s_.plane_pos;
    memcpy(before, s_.plane_now, sizeof(before));
    const int held = planes_in_play();
    bool to_plane = true;
    int n = 0;
    if (c.delta == PLANE_ADD) {
        if (held >= PLANES_MAX || !plane_ahead(1, true, at, 1, &pos)) return 0;
        s_.plane_now[held] = at[0];
        n = 1;
    } else if (c.delta == PLANE_BOTTOM_1 || c.delta == PLANE_BOTTOM_3 || c.delta == PLANE_BOTTOM_PLANE) {
        plane_ahead(c.delta == PLANE_BOTTOM_3 ? 3 : 1, c.delta == PLANE_BOTTOM_PLANE, at, 1, &pos);
        to_plane = false;
    } else {                              // away from every plane: those go to the bottom first
        const int pick = c.delta - PLANE_PICK;
        if (c.delta < PLANE_WALK || pick > 4) return 0;
        memset(s_.plane_now, PLANE_NONE, sizeof(s_.plane_now));
        const int want = pick >= 0 ? 5 : c.delta == PLANE_MERGE ? 2 : 1;
        n = plane_ahead(want, c.delta != PLANE_WALK, at, 5, &pos);
        if (n <= (pick > 0 ? pick : 0)) { memcpy(s_.plane_now, before, sizeof(before)); return 0; }
        if (pick >= 0) { at[0] = at[pick]; n = 1; }
        for (int i = 0; i < n; i++) s_.plane_now[i] = at[i];
    }
    Entry e{};
    e.player = c.player;
    e.stat = c.stat;
    e.source = s_.plane_pos;
    e.hit_life = before[0];
    e.delta = (int16_t)(before[1] | before[2] << 8);
    const uint8_t *order;
    plane_deck(s_.game_id, s_.plane_sets, &order);
    e.after = to_plane ? (int16_t)(order[at[0]] | (n > 1 ? order[at[1]] : PLANE_NONE) << 8) : (int16_t)-1;
    e.t_ms = now_ms;
    s_.plane_pos = pos;
    s_.rev++;
    push(e);
    sealed_ = true;
    return 1;
}

// ---------------------------------------------------------------- Bounty

void Game::start_bounty(bool on)
{
    s_.bounty = on ? BOUNTY_WAITING : BOUNTY_OFF;
    s_.bounty_pos = s_.bounty_level = s_.bounty_early = s_.bounty_by = 0;
    memset(s_.bounties_won, 0, sizeof(s_.bounties_won));
}

void Game::next_bounty(bool early)
{
    if (s_.bounty == BOUNTY_CLAIMED) s_.bounty_pos++;
    s_.bounty = BOUNTY_OFFERED;
    s_.bounty_level = 1;
    s_.bounty_early = early;
}

// Everything a turn or a step changes, in a byte. bounty_pos and the scores
// follow from what came after it. 0 = off.
uint8_t Game::bounty_pack() const
{
    if (!bounty_on()) return 0;
    return (uint8_t)(s_.bounty | (s_.bounty_level ? s_.bounty_level - 1 : 0) << 2 | s_.bounty_by << 4 | s_.bounty_early << 7);
}

void Game::bounty_unpack(uint8_t before)
{
    const uint8_t was = before & 3;
    if (!was || !bounty_on()) return;
    if (was == BOUNTY_CLAIMED && s_.bounty == BOUNTY_OFFERED) s_.bounty_pos--;
    if (was == BOUNTY_OFFERED && s_.bounty == BOUNTY_CLAIMED && s_.bounties_won[s_.bounty_by]) s_.bounties_won[s_.bounty_by]--;
    s_.bounty = was;
    s_.bounty_level = was == BOUNTY_WAITING ? 0 : (uint8_t)((before >> 2 & 3) + 1);
    s_.bounty_by = before >> 4 & 7;
    s_.bounty_early = before >> 7;
}

int Game::apply_bounty(const Change &c, uint32_t now_ms)
{
    if (c.delta == BOUNTY_SETUP) {
        if ((c.source != 0) == bounty_on() || (!c.source && mode() == Mode::Bounty)) return 0;
        // Undo must not bring back bounties of before.
        for (int i = hist_.count - 1; i >= 0; i--) {
            Entry *e = const_cast<Entry *>(history_at(i));
            if (e->stat == (uint8_t)Stat::Bounty) remove_at(i);
            else if (e->stat == (uint8_t)Stat::Turn) e->hit_life = 0;
        }
        start_bounty(c.source != 0);
        s_.rev++;
        return 1;
    }
    if (!bounty_on() || c.source != bounty_mark()) return 0;   // both of two linked boards tapped it
    Entry e{};
    e.hit_life = bounty_pack();
    if (c.delta == BOUNTY_CLAIM) {
        if (s_.bounty != BOUNTY_OFFERED) return 0;
        s_.bounty = BOUNTY_CLAIMED;
        s_.bounty_by = c.player;
        s_.bounty_early = 0;
        if (s_.bounties_won[c.player] < 255) s_.bounties_won[c.player]++;
    } else if (c.delta == BOUNTY_NEXT) {
        if (s_.bounty != BOUNTY_OFFERED) next_bounty(s_.turn != 0);
        else if (s_.bounty_level < BOUNTY_LEVELS) s_.bounty_level++;
        else return 0;
    } else return 0;
    e.player = c.player;
    e.stat = c.stat;
    e.delta = c.delta;
    e.after = (int16_t)(bounty() | s_.bounty_level << 8);
    e.t_ms = now_ms;
    s_.rev++;
    push(e);
    sealed_ = true;
    return 1;
}

// ---------------------------------------------------------------- Archenemy

void Game::start_schemes(uint8_t sets)
{
    s_.scheme_sets = sets;
    s_.scheme_pos = s_.scheme_by = s_.schemes_held = 0;
    s_.scheme_now = SCHEME_NONE;
    memset(s_.scheme_held, 0, sizeof(s_.scheme_held));
    memset(s_.scheme_held_by, 0, sizeof(s_.scheme_held_by));
}

int Game::scheme_at(int pos) const
{
    if (!archenemy()) return -1;
    const uint8_t *order;
    return pos < scheme_deck(s_.game_id, s_.scheme_sets, &order) ? order[pos] : -1;
}

// The next card of the deck that is not still in play. False: nothing left.
bool Game::next_scheme(int player)
{
    if (!archenemy()) return false;
    const uint8_t *order;
    const int size = scheme_deck(s_.game_id, s_.scheme_sets, &order);
    int i = s_.scheme_pos;
    for (int tries = 0; tries < size; tries++, i = (i + 1) % size) {
        const bool ongoing = SCHEME_CARDS[order[i]].ongoing;
        if (memchr(s_.scheme_held, i, s_.schemes_held) || (ongoing && s_.schemes_held >= SCHEMES_MAX)) continue;
        s_.scheme_now = (uint8_t)i;
        s_.scheme_by = (uint8_t)player;
        s_.scheme_pos = (uint8_t)((i + 1) % size);
        if (ongoing) {
            s_.scheme_held[s_.schemes_held] = (uint8_t)i;
            s_.scheme_held_by[s_.schemes_held++] = (uint8_t)player;
        }
        return true;
    }
    return false;
}

// What a new scheme replaces, for undo. 0 = there was no new one.
uint32_t Game::scheme_pack() const { return 1u << 24 | (uint32_t)s_.scheme_by << 16 | (uint32_t)s_.scheme_now << 8 | s_.scheme_pos; }

void Game::scheme_unpack(uint32_t before)
{
    if (!before || !archenemy()) return;
    if (s_.schemes_held && s_.scheme_held[s_.schemes_held - 1] == s_.scheme_now) {   // it was an ongoing one
        s_.schemes_held--;
        s_.scheme_held[s_.schemes_held] = s_.scheme_held_by[s_.schemes_held] = 0;
    }
    s_.scheme_pos = (uint8_t)before;
    s_.scheme_now = (uint8_t)(before >> 8);
    s_.scheme_by = (uint8_t)(before >> 16);
}

int Game::apply_scheme(const Change &by, uint32_t now_ms)
{
    (void)now_ms;
    Change c = by;
    if (s_.arch) c.player = (uint8_t)arch();   // all schemes are theirs
    if (c.delta == SCHEME_SETUP) {
        if (s_.arch || kingdom()) return 0;    // the game is about them, or about the roles
        const uint8_t sets = c.source & SCHEME_SETS_ALL;
        if (sets == s_.scheme_sets || (!sets && mode() == Mode::Archenemy)) return 0;
        // Undo needs the deck these were made with.
        for (int i = hist_.count - 1; i >= 0; i--) {
            Entry *e = const_cast<Entry *>(history_at(i));
            if (e->stat == (uint8_t)Stat::Scheme) remove_at(i);
            else if (e->stat == (uint8_t)Stat::Turn) e->t_ms = 0;
        }
        start_schemes(sets);
        s_.rev++;
        return 1;
    }
    if (!archenemy()) return 0;
    Entry e{};
    e.player = c.player;
    e.stat = c.stat;
    e.delta = c.delta;
    e.t_ms = scheme_pack();
    if (c.delta == SCHEME_NEXT) {
        if (c.source != s_.scheme_pos || !next_scheme(c.player)) return 0;   // both of two linked boards tapped it
        e.after = (int16_t)scheme();
    } else {
        const int at = c.delta - SCHEME_ABANDON;
        int k = 0;
        while (k < s_.schemes_held && s_.scheme_held[k] != at) k++;
        if (k == s_.schemes_held) return 0;
        e.player = s_.scheme_held_by[k];
        e.hit_life = (uint8_t)k;
        e.after = (int16_t)scheme_at(at);
        const int last = --s_.schemes_held;
        memmove(s_.scheme_held + k, s_.scheme_held + k + 1, (size_t)(last - k));
        memmove(s_.scheme_held_by + k, s_.scheme_held_by + k + 1, (size_t)(last - k));
        s_.scheme_held[last] = s_.scheme_held_by[last] = 0;
        if (s_.scheme_now == at) s_.scheme_now = SCHEME_NONE;
    }
    s_.rev++;
    push(e);
    sealed_ = true;
    return 1;
}

// ---------------------------------------------------------------- Kingdoms

int Game::has_role(Role r) const
{
    for (int i = 0; kingdom() && i < s_.num_players; i++) if (role(i) == r) return i;
    return -1;
}

Reign Game::reign() const
{
    if (!kingdom()) return Reign::Playing;
    int in = 0, last = 0;
    bool knight = false;
    for (int i = 0; i < s_.num_players; i++) {
        if (is_out(i)) continue;
        in++;
        last = i;
        knight |= role(i) == Role::Knight;
    }
    if (is_out(has_role(Role::King))) {
        const int u = has_role(Role::Usurper);
        if (in == 1 && role(last) == Role::Assassin) return Reign::Assassin;
        return u >= 0 && !is_out(u) && !s_.king_fell ? Reign::WhoDidIt : Reign::Bandits;
    }
    return in == 1 ? Reign::King : in == 2 && knight ? Reign::KingAndKnight : Reign::Playing;
}

void Game::swap_roles(int a, int b)
{
    const uint8_t t = s_.role[a];
    s_.role[a] = s_.role[b];
    s_.role[b] = t;
}

void Game::check_king() { if (s_.king_fell && !is_out(has_role(Role::King))) s_.king_fell = 0; }

// Commander damage over 20 from each of the five others, for undo: 0..79 each in Entry::t_ms.
static constexpr uint32_t SPARE_BASE = 80;
static_assert(COUNTER_MAX - (CMD_DMG_LETHAL - 1) < (int)SPARE_BASE && COUNTER_MAX - POISON_LETHAL + 2 < 0x80, "too much for an Entry");

int Game::apply_role(const Change &c, uint32_t now_ms)
{
    if (!kingdom()) return 0;
    switch (c.delta) {
    case ROLE_SEEN:
        if (!roles_dealing() || (s_.roles_seen & 1 << c.player)) return 0;
        s_.roles_seen |= (uint8_t)(1 << c.player);
        s_.rev++;
        return 1;
    case ROLE_START:
        if (!roles_dealing()) return 0;
        s_.roles_seen |= ROLES_STARTED;
        s_.rev++;
        if (c.source) apply_turn(Change{(uint8_t)has_role(Role::King), (uint8_t)Stat::Turn, 1, 1}, now_ms);
        return 1;
    case ROLE_USURP: case ROLE_FELL: break;
    default: return 0;
    }
    const int king = has_role(Role::King), next = has_role(Role::Usurper);
    if (reign() != Reign::WhoDidIt || c.source != king) return 0;   // both of two linked boards tapped it
    Entry e{};
    e.stat = c.stat;
    e.source = (uint8_t)king;
    if (c.delta == ROLE_FELL) {
        s_.king_fell = 1;
        e.player = (uint8_t)king;
        e.delta = -1;
    } else {
        Player &p = s_.p[next], &old = s_.p[king];
        e.player = (uint8_t)next;
        e.delta = (int16_t)(s_.arch_life - p.life);
        e.after = (int16_t)(1 - old.life);
        p.life = s_.arch_life;
        old.life = 1;
        const int over = clampi(old.poison - (poison_lethal() - 1), 0, COUNTER_MAX);
        old.poison = (uint8_t)(old.poison - over);
        e.hit_life = (uint8_t)(1 + over + (s_.roles_seen & ROLES_SWAPPED ? 0x80 : 0));
        for (int i = s_.num_players - 1; i >= 0; i--) {
            if (i == king) continue;
            const int o = clampi(old.cmd_dmg[i] - (CMD_DMG_LETHAL - 1), 0, COUNTER_MAX);
            old.cmd_dmg[i] = (uint8_t)(old.cmd_dmg[i] - o);
            e.t_ms = e.t_ms * SPARE_BASE + (uint32_t)o;
        }
        swap_roles(next, king);
        s_.roles_seen |= ROLES_SWAPPED;
    }
    s_.rev++;
    push(e);
    sealed_ = true;
    return 1;
}

int Game::next_turn_player() const
{
    if (!s_.turn && starter() >= 0) return starter();
    int n = s_.num_players, cur = s_.turn ? s_.turn_player : n - 1;
    for (int k = 1; k <= n; k++) {
        int i = (cur + k) % n;
        if (!is_out(i) && !(teams() && s_.turn && k < n && same_team(i, cur))) return lead(i);
    }
    return (cur + 1) % n;
}

bool Game::undo()
{
    Entry *e = newest();
    if (!e) return false;
    Player &p = s_.p[e->player];
    switch ((Stat)e->stat) {
    case Stat::Life:   p.life = (int16_t)(p.life - e->delta); break;
    case Stat::Poison: p.poison = (uint8_t)(p.poison - e->delta); break;
    case Stat::CmdDmg:
        p.cmd_dmg[e->source] = (uint8_t)(p.cmd_dmg[e->source] - e->delta);
        if (e->hit_life) p.life = (int16_t)(p.life + e->delta);
        break;
    case Stat::Monarch:    s_.monarch = e->source; break;
    case Stat::Initiative: s_.initiative = e->source; break;
    case Stat::Turn:
        s_.turn = (uint16_t)(e->after - e->delta);
        if (e->source != NOBODY) s_.turn_player = e->source;
        bounty_unpack(e->hit_life);
        scheme_unpack(e->t_ms);
        break;
    case Stat::Scheme:
        if (e->delta == SCHEME_NEXT) { scheme_unpack(e->t_ms); break; }
        if (s_.schemes_held < SCHEMES_MAX && e->hit_life <= s_.schemes_held) {   // back to its place
            const int k = e->hit_life, n = s_.schemes_held++ - k;
            memmove(s_.scheme_held + k + 1, s_.scheme_held + k, (size_t)n);
            memmove(s_.scheme_held_by + k + 1, s_.scheme_held_by + k, (size_t)n);
            s_.scheme_held[k] = (uint8_t)(e->delta - SCHEME_ABANDON);
            s_.scheme_held_by[k] = e->player;
            s_.scheme_now = (uint8_t)(e->t_ms >> 8);
        }
        break;
    case Stat::Bounty: bounty_unpack(e->hit_life); break;
    case Stat::Role:
        s_.king_fell = 0;
        if (e->hit_life) {
            Player &old = s_.p[e->source];
            p.life = (int16_t)(p.life - e->delta);
            old.life = (int16_t)(old.life - e->after);
            old.poison = (uint8_t)(old.poison + (e->hit_life & 0x7F) - 1);
            uint32_t over = e->t_ms;
            for (int i = 0; i < s_.num_players; i++) {
                if (i == e->source) continue;
                old.cmd_dmg[i] = (uint8_t)(old.cmd_dmg[i] + over % SPARE_BASE);
                over /= SPARE_BASE;
            }
            swap_roles(e->player, e->source);
            if (!(e->hit_life & 0x80)) s_.roles_seen &= (uint8_t)~ROLES_SWAPPED;
        }
        break;
    case Stat::Dungeon:
        p.dungeon = e->source;
        if (e->hit_life && p.dungeons_done) p.dungeons_done--;
        break;
    case Stat::Plane:
        s_.plane_pos = e->source;
        s_.plane_now[0] = e->hit_life;
        s_.plane_now[1] = (uint8_t)(e->delta & 0xFF);
        s_.plane_now[2] = (uint8_t)(e->delta >> 8 & 0xFF);
        break;
    default:
        if (is_counter((Stat)e->stat)) p.ctr[e->stat - FIRST_COUNTER] = (uint8_t)(p.ctr[e->stat - FIRST_COUNTER] - e->delta);
        break;
    }
    share_team(e->player);
    check_king();
    hist_.count--;
    hist_.head = (uint16_t)((hist_.head + HISTORY_LEN - 1) % HISTORY_LEN);
    s_.rev++;
    sealed_ = true;
    return true;
}

uint8_t Game::origin_at(int i) const
{
    if (i < 0 || i >= hist_.count) return 0;
    return origin_[((int)hist_.head - 1 - i + HISTORY_LEN * 2) % HISTORY_LEN];
}

int Game::newest_from(uint8_t origin) const
{
    for (int i = 0; i < hist_.count; i++) {
        if (origin_at(i) != origin) continue;
        if (i == 0) return 0;
        Stat st = (Stat)history_at(i)->stat;
        bool plain = st == Stat::Life || st == Stat::Poison || st == Stat::CmdDmg || is_counter(st);
        return plain ? i : -1;   // a turn, holder or dungeon step can only be undone while newest
    }
    return -1;
}

void Game::remove_at(int i)
{
    // Move every newer entry one slot back, then drop the newest slot.
    for (int k = i; k > 0; k--) {
        int to = ((int)hist_.head - 1 - k + HISTORY_LEN * 2) % HISTORY_LEN;
        int from = (to + 1) % HISTORY_LEN;
        hist_.e[to] = hist_.e[from];
        origin_[to] = origin_[from];
    }
    hist_.count--;
    hist_.head = (uint16_t)((hist_.head + HISTORY_LEN - 1) % HISTORY_LEN);
}

bool Game::undo_from(uint8_t origin)
{
    int i = newest_from(origin);
    if (i < 0) return false;
    if (i == 0) return undo();
    // An older plain number: revert just its amount. These add up in any
    // order, so the later entries stay right.
    const Entry e = *history_at(i);
    Player &p = s_.p[e.player];
    switch ((Stat)e.stat) {
    case Stat::Life:   p.life = (int16_t)(p.life - e.delta); break;
    case Stat::Poison: p.poison = (uint8_t)clampi(p.poison - e.delta, 0, 255); break;
    case Stat::CmdDmg:
        p.cmd_dmg[e.source] = (uint8_t)clampi(p.cmd_dmg[e.source] - e.delta, 0, 255);
        if (e.hit_life) p.life = (int16_t)(p.life + e.delta);
        break;
    default: {
        uint8_t &c = p.ctr[e.stat - FIRST_COUNTER];
        c = (uint8_t)clampi(c - e.delta, 0, counter_max((Stat)e.stat));
        break;
    }
    }
    share_team(e.player);
    check_king();
    remove_at(i);
    s_.rev++;
    sealed_ = true;
    return true;
}

const Entry *Game::history_at(int i) const
{
    if (i < 0 || i >= hist_.count) return nullptr;
    int idx = ((int)hist_.head - 1 - i + HISTORY_LEN * 2) % HISTORY_LEN;
    return &hist_.e[idx];
}

Entry *Game::newest()
{
    return const_cast<Entry *>(history_at(0));
}

void Game::push(const Entry &e)
{
    hist_.e[hist_.head] = e;
    origin_[hist_.head] = origin_now_;
    hist_.head = (uint16_t)((hist_.head + 1) % HISTORY_LEN);
    if (hist_.count < HISTORY_LEN) hist_.count++;
}

int Game::max_cmd_dmg(int i) const
{
    int m = 0;
    for (int s = 0; s < s_.num_players; s++)
        if (s_.p[i].cmd_dmg[s] > m) m = s_.p[i].cmd_dmg[s];
    return m;
}

bool Game::is_out(int i) const
{
    const Player &p = s_.p[i];
    if (p.life <= 0 || p.poison >= poison_lethal()) return true;
    return is_commander() && max_cmd_dmg(i) >= CMD_DMG_LETHAL;
}

int Game::sides_in() const
{
    int k = 0;
    for (int i = 0; i < s_.num_players; i++) k += lead(i) == i && !side_out(i);
    return k;
}

bool Game::valid() const
{
    if (s_.magic != MAGIC || s_.version != VERSION) return false;
    if (s_.num_players < 1 || s_.num_players > MAX_PLAYERS) return false;
    if (s_.mode >= (uint8_t)Mode::Count || s_.phase > (uint8_t)Phase::Over || s_.wins[0] > 2 || s_.wins[1] > 2 ||
        s_.last_result > MATCH_DRAW || (s_.best_of_3 && s_.num_players != 2)) return false;
    if (s_.phase && !s_.games) return false;
    if (has_pairs(setup()) != (s_.mate != 0) || s_.mate > MATE_LAST || (s_.poison && (!is_custom(setup()) || (s_.poison != POISON_OFF && s_.poison > COUNTER_MAX)))) return false;
    if (!players_fit(setup(), s_.num_players) || (s_.mode == (uint8_t)Mode::Archenemy && !s_.scheme_sets) || (s_.mode == (uint8_t)Mode::Planechase && !s_.plane_sets) || (s_.mode == (uint8_t)Mode::Bounty && !bounty_on())) return false;
    if (s_.arch && (s_.mate || s_.arch > s_.num_players || s_.num_players < 3 || !s_.scheme_sets || s_.arch_life < 1)) return false;
    for (int i = 0; shares_life() && i < s_.num_players; i++) {
        const Player &a = s_.p[i], &b = s_.p[lead(i)];
        if (a.life != b.life || (pairs() && (a.poison != b.poison || memcmp(a.cmd_dmg, b.cmd_dmg, sizeof(a.cmd_dmg))))) return false;
    }
    if (has_roles(setup()) != (s_.kingdom != 0) || (s_.kingdom && s_.mate) || s_.kingdom > KINGDOM_PUBLIC) return false;
    if (kingdom()) {
        if (s_.num_players < KINGDOMS_MIN || s_.num_players > KINGDOMS_MAX || s_.arch_life < 1 || s_.scheme_sets) return false;
        uint8_t dealt[KINGDOMS_MAX];
        int left[(int)Role::Count] = {};
        deal_roles(s_.game_id, s_.num_players, dealt);
        for (int i = 0; i < s_.num_players; i++) {
            if (s_.role[i] >= (uint8_t)Role::Count) return false;
            left[dealt[i]]++;
            left[s_.role[i]]--;
        }
        for (int k : left) if (k) return false;
    }
    if (s_.plane_sets > PLANE_SETS_ALL || (s_.plane_sets && (s_.plane_pos >= plane_deck_size() || plane(0) < 0))) return false;
    if (s_.bounty > BOUNTY_CLAIMED || s_.bounty_level > BOUNTY_LEVELS || (s_.bounty >= BOUNTY_OFFERED && !s_.bounty_level) ||
        s_.bounty_early > 1 || s_.bounty_by >= MAX_PLAYERS) return false;
    if (s_.scheme_sets > SCHEME_SETS_ALL || s_.schemes_held > SCHEMES_MAX || s_.scheme_by >= MAX_PLAYERS) return false;
    if (archenemy()) {
        if (scheme_at(s_.scheme_pos) < 0 || (s_.scheme_now != SCHEME_NONE && scheme() < 0)) return false;
        for (int i = 0; i < s_.schemes_held; i++) if (scheme_at(s_.scheme_held[i]) < 0 || s_.scheme_held_by[i] >= MAX_PLAYERS) return false;
    }
    if (hist_.count > HISTORY_LEN || hist_.head >= HISTORY_LEN) return false;
    if ((s_.monarch != NOBODY && s_.monarch >= s_.num_players) ||
        (s_.initiative != NOBODY && s_.initiative >= s_.num_players)) return false;
    if (s_.turn && s_.turn_player >= s_.num_players) return false;
    for (int i = 0; i < hist_.count; i++) {
        const Entry *e = history_at(i);
        if (e->player >= MAX_PLAYERS || e->stat > (uint8_t)Stat::Last) return false;
        if (e->stat == (uint8_t)Stat::Dungeon || e->stat == (uint8_t)Stat::Plane) continue;     // source is a room or a card there
        bool may_be_nobody = is_holder((Stat)e->stat) || e->stat == (uint8_t)Stat::Turn;
        if (e->source >= MAX_PLAYERS && !(may_be_nobody && e->source == NOBODY)) return false;
    }
    return true;
}

}  // namespace game
