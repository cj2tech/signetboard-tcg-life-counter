#pragma once
// Game state for the life counter. Plain C++ with no Arduino or LVGL
// dependency, so it can be unit tested on a PC and later shared with the
// ESP-NOW sync layer.
//
// Sync design (step 3): every change to the game goes through
// Game::apply(Change). A Change is small, fixed-size and deterministic, so a
// device can broadcast it and every linked device applies the same Change.
// State::rev counts applied changes and game_id identifies the game, so a
// device that missed packets can detect it and ask for a full State copy.
#include <stdint.h>
#include <stddef.h>
#include "dungeons.h"
#include "planes.h"
#include "bounty.h"
#include "schemes.h"
#include "kingdoms.h"

namespace game {

constexpr int MAX_PLAYERS      = 8;
constexpr int NAME_LEN         = 12;
constexpr int HISTORY_LEN      = 96;
constexpr int POISON_LETHAL    = 10;
constexpr int POISON_LETHAL_TEAM = 15;   // Two-Headed Giant, 5 more with teams of three
constexpr uint8_t POISON_OFF   = 255;    // Setup::poison: nobody loses to it
constexpr int CMD_DMG_LETHAL   = 21;
constexpr uint32_t MERGE_MS    = 1800;  // taps on the same counter within this window form one history entry

enum class Format : uint8_t { Standard = 0, Commander = 1 };   // Commander: commander damage counts

// The game mode. Its rules that can be switched are in Setup.
enum class Mode : uint8_t { Standard = 0, Commander = 1, TwoHeaded = 2, Kingdoms = 3, Archenemy = 4, Planechase = 5, Bounty = 6, Custom = 7, Count };

// What a new game starts with, besides the number of players.
struct Setup {
    uint8_t mode = (uint8_t)Mode::Commander;
    uint8_t cmd_dmg = 1;              // commander damage counts
    uint8_t best_of_3 = 0;            // Standard and Custom, with two players only
    uint8_t planes = 0;               // Planechase: bit per set of plane cards in the deck, 0 = another mode
    int16_t life = 40;
    uint8_t bounty = 0;               // 1: Bounty
    uint8_t schemes = 0;              // Archenemy: bit per set of schemes in the deck, 0 = another mode
    uint8_t mate = 0;                 // Two-Headed Giant: who plays with the first player, see team_bits() (0 = not picked yet)
    uint8_t arch = 0;                 // Archenemy: which player it is, from 1. 0 = everyone (Supervillain Rumble)
    int16_t arch_life = 40;           // the archenemy's or the King's starting life; life is for the others
    uint8_t open_roles = 0;           // Kingdoms: everyone sees every role
    uint8_t roles = 0;                // Custom only: the roles of Kingdoms are dealt
    uint8_t poison = 0;               // Custom only: this much is out. 0 = as usual, or POISON_OFF
    uint8_t unused = 0;
};
// Custom mixes the options of the other modes, with one of these. Teams: mate, Roles: roles.
enum class Sides : uint8_t { Free = 0, Teams = 1, Roles = 2, Count };
inline bool is_custom(const Setup &su) { return su.mode == (uint8_t)Mode::Custom; }
inline bool has_roles(const Setup &su) { return su.mode == (uint8_t)Mode::Kingdoms || (is_custom(su) && su.roles); }
inline bool has_pairs(const Setup &su) { return su.mode == (uint8_t)Mode::TwoHeaded || (is_custom(su) && su.mate && !su.roles); }
Sides custom_sides(const Setup &su);
void  set_custom_sides(Setup &su, Sides sides);
void  set_custom_schemes(Setup &su, uint8_t scheme_sets);   // Archenemy on: one player, or everyone in teams. 0 = off
void  set_custom_match(Setup &su, bool on);                  // best of 3. Kingdoms goes with neither of them
// One player against all the others: with three or more, not in teams of two and without roles. players 0 = not known yet.
inline bool arch_on(const Setup &su, int players = 0) { return su.schemes && su.arch && !has_pairs(su) && !has_roles(su) && (!players || players >= 3); }
// Teams of two or three: 1..3 = that player plays with the first one, from MATE_3 on two of the other five do.
constexpr uint8_t MATE_3 = 4, MATE_LAST = 13;
inline uint8_t team_bits(uint8_t mate)    // the first player's team
{
    if (mate < MATE_3) return (uint8_t)(1 | 1 << mate);
    int k = mate - MATE_3, a = 1;
    while (k >= 5 - a) k -= 5 - a++;
    return (uint8_t)(1 | 1 << a | 1 << (a + 1 + k));
}
inline int  team_size(const Setup &su) { return su.mate >= MATE_3 ? 3 : 2; }
void  set_team_size(Setup &su, int size);
inline int  usual_poison(const Setup &su) { return !has_pairs(su) ? POISON_LETHAL : POISON_LETHAL_TEAM + (team_size(su) - 2) * 5; }
// How many can play.
inline int players_min(const Setup &su) { return has_pairs(su) ? 2 * team_size(su) : has_roles(su) ? KINGDOMS_MIN : su.mode == (uint8_t)Mode::Archenemy ? 3 : 1; }
inline int players_max(const Setup &su) { return has_pairs(su) ? 2 * team_size(su) : has_roles(su) ? KINGDOMS_MAX : MAX_PLAYERS; }
inline bool players_fit(const Setup &su, int n) { return n >= players_min(su) && n <= players_max(su); }
// Modes that are played with or without commander rules, by Setup::cmd_dmg.
inline bool either_rules(uint8_t mode) { return mode >= (uint8_t)Mode::Archenemy && mode < (uint8_t)Mode::Count; }
// Then the others share one life total: with commander rules.
inline bool arch_team(const Setup &su, int players = 0) { return arch_on(su, players) && (su.mode == (uint8_t)Mode::Commander || (either_rules(su.mode) && su.cmd_dmg)); }
int   usual_life(const Setup &su);    // the starting life its mode and options usually have
int   life_choice(const Setup &su, int i);   // the three offered
inline int king_choice(int i) { return 40 + 10 * i; }   // Kingdoms, for the King
inline int16_t usual_arch_life(const Setup &su) { return has_roles(su) ? KING_LIFE : su.mode == (uint8_t)Mode::Commander || (either_rules(su.mode) && su.cmd_dmg) ? 60 : 40; }
Setup setup_for(Setup su, int players);      // without an archenemy when there are too few players, or without schemes in Kingdoms
// While this lives, options change; the starting life totals follow if they were the usual ones.
struct FollowLife {
    Setup &su; const bool usual, usual_arch;
    explicit FollowLife(Setup &s) : su(s), usual(s.life == usual_life(s)), usual_arch(s.arch_life == usual_arch_life(s)) {}
    ~FollowLife() { if (usual) su.life = (int16_t)usual_life(su); if (usual_arch) su.arch_life = usual_arch_life(su); }
};
// Two-Headed Giant: the first player of the team that player is in.
inline int team_lead(uint8_t mate, int player)
{
    const int first = team_bits(mate);
    if (first >> player & 1) return 0;
    int i = 1;
    while (first >> i & 1) i++;
    return i;
}
inline bool can_best_of_3(uint8_t mode, int players) { return (mode == (uint8_t)Mode::Standard || mode == (uint8_t)Mode::Custom) && players == 2; }

// Best of 3: where the match is. Between games every linked board asks the same.
enum class Phase : uint8_t { Playing = 0, WhoStarts = 1, Over = 2 };
enum class MatchStep : uint8_t {
    Won = 0,                          // the game is over: arg = the winner, or MATCH_DRAW
    Back,                             // that was wrong: on with the game
    Next,                             // the next game: arg = who starts
    Again,                            // a new match
    On, Off,                          // play the game that is on as a match, or not
};
constexpr uint8_t MATCH_DRAW = 2;

enum class Stat : uint8_t {
    Life = 0, Poison = 1, CmdDmg = 2,
    Monarch = 3, Initiative = 4,      // one holder at a time: delta > 0 takes it, < 0 gives it up
    // Per-player counters (Player::ctr), in this order:
    Rad = 5, Energy, Experience, Ticket, CmdTax, Storm, Clue, Food, Treasure, Speed,
    LastCounter = Speed,
    // Dungeon: Change.source = packed room to move to (dungeons.h). delta > 0
    // ventures there, or completes the dungeon when source is 0 and the
    // player is in the last room; delta < 0 with source 0 leaves it.
    Dungeon = 15,
    // Turn: Change.player = whose turn it becomes. delta > 0 passes the turn to
    // them (source 1: start over at turn 1); delta < 0 stops the turn tracker.
    // A team takes one turn together: it is kept as its first player's.
    Turn = 16,
    // Planechase, for the whole table: delta = PlaneStep, see planes.h.
    Plane = 17,
    // Bounty: delta = BountyStep, see bounty.h.
    Bounty = 18,
    // Archenemy: delta = SchemeStep, see schemes.h.
    Scheme = 19,
    // Kingdoms: delta = RoleStep, see kingdoms.h.
    Role = 20,
    Last = Role,
};
constexpr int FIRST_COUNTER = (int)Stat::Rad;
constexpr int NUM_COUNTERS  = (int)Stat::LastCounter - FIRST_COUNTER + 1;
constexpr uint8_t NOBODY    = 0xFF;   // no monarch / initiative holder
constexpr int SPEED_MAX     = 4;      // "Start your engines!" speed tops out at 4

inline bool is_counter(Stat s) { return (int)s >= FIRST_COUNTER && (int)s <= (int)Stat::LastCounter; }
inline bool is_holder(Stat s)  { return s == Stat::Monarch || s == Stat::Initiative; }
int counter_max(Stat s);

struct Player {
    int16_t life;
    uint8_t poison;
    uint8_t color;                    // index into the UI player palette
    uint8_t cmd_dmg[MAX_PLAYERS];     // commander damage taken, by source player
    uint8_t ctr[NUM_COUNTERS];        // rad, energy, ... (Stat::Rad + i)
    uint8_t dungeon;                  // where they are in a dungeon (dungeon_pack), 0 = none
    uint8_t dungeons_done;            // dungeons completed this game
    char    name[NAME_LEN];
};

struct State {
    uint32_t magic;
    uint16_t version;
    uint8_t  format;                  // Format
    uint8_t  num_players;             // 1..8
    int16_t  start_life;
    uint8_t  cmd_dmg_hits_life;       // 1: commander damage also lowers life (official rule)
    uint8_t  monarch;                 // player index or NOBODY
    uint8_t  initiative;              // player index or NOBODY
    uint8_t  turn_player;             // whose turn it is (valid while turn > 0)
    uint16_t turn;                    // turns so far, counting every seat's (also seats that are out); 0 = not started
    uint32_t game_id;                 // random per new game
    uint32_t rev;                     // number of changes applied (sync)
    Player   p[MAX_PLAYERS];
    // Version 4 (older saved games end here, see session_init())
    uint8_t  mode;                    // Mode
    uint8_t  best_of_3;               // 1: this game is part of a match
    uint8_t  wins[2];                 // games won, by player
    uint8_t  games;                   // games finished, draws too
    uint8_t  phase;                   // Phase
    uint8_t  chooser;                 // who says who starts the next game (they lost the last one), or NOBODY
    uint8_t  last_result;             // winner of the last game or MATCH_DRAW, and the chooser before it: for MatchStep::Back
    uint8_t  last_chooser;
    uint8_t  plane_sets;              // Planechase: Setup::planes
    uint8_t  plane_pos;               // next card, an index into plane_deck() like the ones below
    uint8_t  plane_now[PLANES_MAX];   // the cards in play, first ones first, or PLANE_NONE
    uint8_t  bounty;                  // BountyState
    uint8_t  bounty_pos;              // which one it is about, for bounty_card()
    uint8_t  bounty_level;            // its reward, 1..BOUNTY_LEVELS (0 before the first)
    uint8_t  bounty_early;            // shown by hand during a turn: the next turn doesn't raise it
    uint8_t  bounty_by;               // who claimed it (BOUNTY_CLAIMED)
    uint8_t  bounties_won[MAX_PLAYERS];
    uint8_t  scheme_sets;             // Archenemy: Setup::schemes
    uint8_t  scheme_pos;              // next scheme, an index into scheme_deck() like the ones below
    uint8_t  scheme_now;              // the newest one, or SCHEME_NONE. If it is ongoing it is in scheme_held too
    uint8_t  scheme_by;               // who set it in motion
    uint8_t  schemes_held;            // ongoing schemes, oldest first
    uint8_t  scheme_held[SCHEMES_MAX];
    uint8_t  scheme_held_by[SCHEMES_MAX];
    uint8_t  mate;                    // Setup::mate, 0 = no teams
    uint8_t  arch;                    // Setup::arch, 0 = nobody or everyone
    int16_t  arch_life;               // the archenemy's, or the King's
    uint8_t  kingdom;                 // KINGDOM_SECRET or KINGDOM_PUBLIC, 0 = another mode
    uint8_t  role[KINGDOMS_MAX];      // Role, by player
    uint8_t  roles_seen;              // bit per player who has looked at theirs, and:
    uint8_t  king_fell;               // the King was not beaten by the Usurper (counts while the King is out)
    uint8_t  poison;                  // Setup::poison
    uint8_t  spare[2];
};
constexpr uint8_t ROLES_STARTED = 0x80, ROLES_SWAPPED = 0x40;   // the King was named; the old King is known as the Usurper

// One requested change. delta is what the user asked for; the game may clamp it.
struct Change {
    uint8_t player;                   // who is changed
    uint8_t stat;                     // Stat
    uint8_t source;                   // CmdDmg: the attacking player
    int16_t delta;
};

// One history line, after clamping. Undo applies the exact inverse.
// Plane: source, hit_life and delta hold plane_pos and plane_now before it;
// after = the cards it went to (low byte, then the second or PLANE_NONE), -1 = none.
// Bounty: delta = the step, after = the card, then its reward level. hit_life =
// what the bounty was before it (bounty_pack()), also for turns: those move it on.
// Scheme: delta = the step, after = the card, hit_life = SCHEME_ABANDON: where it was in
// scheme_held (player = whose it was). t_ms = the scheme before it (scheme_pack()), also for turns.
// Role: hit_life 0 = ROLE_FELL, player = the King. Else ROLE_USURP: player = the new King, source = the old one, delta and
// after = what their life went up by. The old one keeps just under a lethal amount of poison and commander damage: hit_life
// (from 1, bit 7: they had swapped before) and t_ms (see spare()) = how much was over that.
struct Entry {
    uint8_t  player;
    uint8_t  stat;
    uint8_t  source;                  // CmdDmg: attacker. Monarch/Initiative/Turn: previous holder. Dungeon: previous room
    uint8_t  hit_life;                // CmdDmg entry also moved life by -delta. Dungeon: it completed one
    int16_t  delta;                   // applied delta (merged taps add up)
    int16_t  after;                   // value after the entry (Monarch/Initiative: new holder or -1, Dungeon: new room, Turn: new turn)
    uint32_t t_ms;                    // time of last merge (not saved meaningfully)
};

struct History {
    uint16_t count;                   // valid entries (<= HISTORY_LEN)
    uint16_t head;                    // index of next write
    Entry    e[HISTORY_LEN];
};

class Game {
public:
    // Starts a fresh game: num_players 1..8. life 0 = the mode's usual.
    void new_game(const Setup &su, int num_players, uint32_t game_id);
    // Same players and mode, everyone back to starting values. A match keeps its score.
    void restart(uint32_t game_id);
    // One more seat in the game that is on, after the last player: starting life, last in the round.
    // Not with fixed sides or roles, nor in a match.
    bool can_add_player() const { return s_.num_players < MAX_PLAYERS && !pairs() && !kingdom() && !s_.best_of_3; }
    bool add_player();

    // Best of 3. False if it doesn't fit where the match is, like the same
    // answer from two linked boards. new_id: for the steps that start a game.
    bool match_step(MatchStep step, uint8_t arg, uint32_t new_id);

    // Applies a change, records history. Returns the delta actually applied
    // (0 if nothing changed). now_ms groups quick taps into one history entry.
    int apply(const Change &c, uint32_t now_ms);

    bool undo();                      // reverts the newest history entry
    // Linked boards: which board made each history entry (0 = this board when
    // not linked, else the link slot). undo_from() reverts that board's newest
    // entry; an older one only for plain numbers (life, poison, damage, counters).
    void set_origin(uint8_t o) { origin_now_ = o; }
    bool undo_from(uint8_t origin);
    bool can_undo_from(uint8_t origin) const { return newest_from(origin) >= 0; }
    uint8_t origin_at(int i) const;   // history order, like history_at()
    bool can_undo() const { return hist_.count > 0; }

    // History, newest first: i = 0 is the latest entry.
    int history_count() const { return hist_.count; }
    const Entry *history_at(int i) const;

    // Ends the merge window so the next tap starts a new history entry.
    void seal() { sealed_ = true; }

    const State &state() const { return s_; }
    const Player &player(int i) const { return s_.p[i]; }
    int  num_players() const { return s_.num_players; }
    Mode mode() const { return (Mode)s_.mode; }
    Setup setup() const;              // as this game was started
    Phase phase() const { return (Phase)s_.phase; }
    bool is_commander() const { return s_.format == (uint8_t)Format::Commander; }
    void set_name(int i, const char *name);
    void set_cmd_dmg_hits_life(bool on) { s_.cmd_dmg_hits_life = on; }

    // Two sides that take turns: the teams of Two-Headed Giant (pairs, or three each), or an archenemy and the
    // others. Without them everyone is their own side. Pairs have the same life, poison
    // and commander damage, an archenemy's opponents the same life in Commander: a
    // change to one goes to all.
    bool teams() const { return s_.mate || s_.arch; }
    bool pairs() const { return s_.mate != 0; }
    int  arch() const { return s_.arch - 1; }   // the archenemy, or -1
    int  starter() const { return s_.arch ? arch() : has_role(Role::King); }   // who always goes first, or -1
    int  lead(int i) const { return s_.mate ? team_lead(s_.mate, i) : !s_.arch || i == arch() ? i : arch() ? 0 : 1; }   // first player on i's side
    bool same_team(int a, int b) const { return lead(a) == lead(b); }
    int  side_size(int i) const;
    bool side_out(int i) const;       // everyone on i's side is
    bool shares_life() const { return s_.mate || (s_.arch && (mode() == Mode::Commander || (either_rules(s_.mode) && is_commander()))); }
    int  start_life(int i) const { return i == arch() || i == has_role(Role::King) ? s_.arch_life : s_.start_life; }
    int  sides() const { return teams() ? 2 : s_.num_players; }

    // Lethal: life <= 0, 10+ poison (15+ for a team of two, 20+ for three, or as picked in Custom), or 21+ commander damage from one source.
    int  poison_lethal() const { return s_.poison == POISON_OFF ? 1000 : s_.poison ? s_.poison : !pairs() ? POISON_LETHAL : s_.mate < MATE_3 ? POISON_LETHAL_TEAM : POISON_LETHAL_TEAM + 5; }
    bool poison_counts() const { return s_.poison != POISON_OFF; }
    bool is_out(int i) const;
    int  sides_in() const;            // how many players (or sides) are not out
    int  max_cmd_dmg(int i) const;    // highest commander damage taken from one source
    int  counter(int i, Stat st) const { return s_.p[i].ctr[(int)st - FIRST_COUNTER]; }
    int  monarch() const { return s_.monarch == NOBODY ? -1 : s_.monarch; }
    int  initiative() const { return s_.initiative == NOBODY ? -1 : s_.initiative; }
    // Turns: whose turn it is (-1 = not started), turn count and round (1 = everyone's first turn).
    int  turn_player() const { return s_.turn ? s_.turn_player : -1; }
    bool has_turn(int i) const { return s_.turn && same_team(i, s_.turn_player) && (!is_out(i) || side_out(i)); }   // the whole side has it
    int  turn() const { return s_.turn; }
    int  round() const { return s_.turn ? round_of(s_.turn) : 0; }
    int  round_of(int turn) const { return (turn - 1) / sides() + 1; }
    // Planechase: cards in play (k = 0..PLANES_MAX-1, -1 = no more) and the ones
    // on top of the deck: the next `want`, or up to the want-th plane.
    bool planechase() const { return s_.plane_sets != 0; }
    int  plane(int k) const;
    int  planes_in_play() const;
    int  plane_deck_size() const;
    int  plane_reveal(int want, bool only_planes, uint8_t *cards, int max) const;   // returns how many
    // Bounty: the card (-1 = none yet), and what a linked board's tap was about.
    bool bounty_on() const { return s_.bounty != BOUNTY_OFF; }
    int  bounty() const { return s_.bounty >= BOUNTY_OFFERED ? bounty_card(s_.game_id, s_.bounty_pos) : -1; }
    // Archenemy: the newest scheme's card (-1 = none), and the ongoing ones (k = 0..schemes_held-1).
    bool archenemy() const { return s_.scheme_sets != 0; }
    int  scheme() const { return scheme_at(s_.scheme_now); }
    int  scheme_at(int pos) const;
    // Kingdoms: who has which role, and which ones everyone may see.
    bool kingdom() const { return s_.kingdom != 0; }
    Role role(int i) const { return (Role)s_.role[i]; }
    int  has_role(Role r) const;      // the first player with it, or -1
    bool role_known(int i) const { return s_.kingdom == KINGDOM_PUBLIC || (s_.kingdom && ((role(i) == Role::King && (s_.roles_seen & ROLES_STARTED)) || (role(i) == Role::Usurper && (s_.roles_seen & ROLES_SWAPPED)))); }
    bool roles_dealing() const { return s_.kingdom == KINGDOM_SECRET && !(s_.roles_seen & ROLES_STARTED); }   // the players are looking at theirs
    bool roles_all_seen() const { return (s_.roles_seen & ((1 << s_.num_players) - 1)) == (1 << s_.num_players) - 1; }
    Reign reign() const;
    uint8_t bounty_mark() const { return (uint8_t)(s_.bounty_pos << 4 | s_.bounty << 2 | (s_.bounty_level & 3)); }
    int  next_turn_player() const;    // next player after the current one who is still in

    // Raw access for saving/loading and full-state sync.
    State   &raw_state() { return s_; }
    History &raw_history() { return hist_; }
    uint8_t *raw_origins() { return origin_; }   // by ring slot, like History::e (not saved)
    void     upgrade();               // a saved State of version 3
    bool     valid() const;           // sanity check after loading
    void     reset_history();

    static constexpr uint32_t MAGIC   = 0x4D544731;  // "MTG1"
    static constexpr uint16_t VERSION = 4;   // 2: counters, monarch, initiative. 3: dungeons. 4: game modes, best of 3, Planechase, Bounty, Archenemy, teams, Kingdoms

private:
    void   clear_match();
    void   share_team(int player);    // to the others on their side, after a change to player
    void   start_planes(uint8_t sets);
    int    plane_ahead(int want, bool only_planes, uint8_t *at, int max, uint8_t *pos) const;
    int    apply_plane(const Change &c, uint32_t now_ms);
    void   start_bounty(bool on);
    void   next_bounty(bool early);
    uint8_t bounty_pack() const;
    void   bounty_unpack(uint8_t before);
    int    apply_bounty(const Change &c, uint32_t now_ms);
    void   start_schemes(uint8_t sets);
    bool   next_scheme(int player);
    uint32_t scheme_pack() const;
    void   scheme_unpack(uint32_t before);
    int    apply_scheme(const Change &c, uint32_t now_ms);
    void   swap_roles(int a, int b);
    int    apply_role(const Change &c, uint32_t now_ms);
    void   check_king();                // back in: how they were beaten doesn't count any more
    Entry *newest();
    void   push(const Entry &e);
    int    stat_value(int player, Stat st, int source) const;
    int    apply_holder(const Change &c, Stat st, uint32_t now_ms);
    int    apply_dungeon(const Change &c, uint32_t now_ms);
    int    apply_turn(const Change &c, uint32_t now_ms);

    int    newest_from(uint8_t origin) const;   // history index, -1 = none
    void   remove_at(int i);                    // drops one entry, keeps the order

    State   s_{};
    History hist_{};
    uint8_t origin_[HISTORY_LEN]{};
    uint8_t origin_now_ = 0;
    bool    sealed_ = true;
};

}  // namespace game
