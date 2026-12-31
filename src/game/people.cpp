#include "people.h"
#include "session.h"
#include "storage.h"
#include "../net/link.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

using namespace game;

namespace people {

struct Book {                 // key "people"
    uint16_t version;
    uint16_t next;            // pid for the next one
    Person   me;
    Person   p[MAX];
};
struct Chair { Seat s; uint32_t board; };
struct Now {                  // key "playing": the game that is on
    uint32_t game_id;
    Chair    seat[MAX_PLAYERS];
    Seat     last[MAX_PLAYERS];
    uint16_t counted[MAX_PLAYERS];   // who got the result, to take it back
    uint8_t  saved, winners, seen;
    uint8_t  version;
};
static constexpr uint16_t VERSION = 1;

static Book s_book;
static Now  s_now;
static char s_device[NAME_LEN];           // key "devname"
static bool s_dirty_book, s_dirty_now, s_dirty_dev;
static uint32_t s_gone[LINK_MAX_BOARDS];  // deleted during this game: not added again right away
static uint16_t s_later[LINK_MAX_BOARDS]; // "Decide later"
static uint32_t s_from_link;              // when a result came from another board

static void copy(char *dst, const char *src) { strncpy(dst, src, NAME_LEN - 1); dst[NAME_LEN - 1] = 0; }

void clean(char *dst, const char *src)
{
    while (*src == ' ') src++;
    copy(dst, src);
    for (int i = (int)strlen(dst) - 1; i >= 0 && dst[i] == ' '; i--) dst[i] = 0;
    if (!strcasecmp(dst, "Player")) dst[0] = 0;
}

static Person *find_pid(uint16_t pid)
{
    if (pid == ME) return &s_book.me;
    for (Person &p : s_book.p) if (pid && p.pid == pid) return &p;
    return nullptr;
}

static Person *find_board(uint32_t id)
{
    for (Person &p : s_book.p) for (uint32_t b : p.board) if (p.pid && b == id) return &p;
    return nullptr;
}

// ---------------------------------------------------------------- saving

void init()
{
    if (!storage_load("people", &s_book, sizeof s_book) || s_book.version != VERSION) {
        memset(&s_book, 0, sizeof s_book);
        s_book.version = VERSION;
        s_book.next = ME + 1;
        s_book.me.pid = ME;
    }
    if (!storage_load("devname", s_device, sizeof s_device)) s_device[0] = 0;
    s_device[NAME_LEN - 1] = 0;
    if (!storage_load("playing", &s_now, sizeof s_now) || s_now.version != VERSION) {
        memset(&s_now, 0, sizeof s_now);
        s_now.version = VERSION;
        s_now.last[0].pid = my_name()[0] ? ME : GUEST;
        s_now.game_id = session_game().state().game_id;
        const int p = session_settings().local_player;
        if (my_name()[0] && session_settings().link_role == LINK_ROLE_NONE) {   // a name set for sync before there were players
            s_now.seat[p].s.pid = ME;
            session_set_player_name(p, my_name());
        }
    }
}

bool dirty() { return s_dirty_book || s_dirty_now || s_dirty_dev; }

void save()
{
    if (s_dirty_book) storage_save("people", &s_book, sizeof s_book);
    if (s_dirty_now) storage_save("playing", &s_now, sizeof s_now);
    if (s_dirty_dev) storage_save("devname", s_device, sizeof s_device);
    forget();
}

void forget() { s_dirty_book = s_dirty_now = s_dirty_dev = false; }

static void touch(bool book = true)
{
    s_dirty_now = true;
    s_dirty_book |= book;
    session_save_soon();
}

// ---------------------------------------------------------------- you

static bool linked()
{
    return link_is_client() || link_status() == LinkStatus::Hosting;
}

// Someone's name changed: on their tile too. On a table the host does it (link.cpp).
static void show_name(int player)
{
    if (linked()) return;
    char t[NAME_LEN];
    const char *n = seat_name(player);
    if (!n[0]) { snprintf(t, sizeof t, "Player %d", player + 1); n = t; }
    session_set_player_name(player, n);
}
static void show_names() { for (int i = 0; i < session_game().num_players(); i++) if (s_now.seat[i].s.pid || s_now.seat[i].s.name[0]) show_name(i); }

const Person &me() { return s_book.me; }
const char *my_name() { return session_settings().board_name; }

void set_my_name(const char *name)
{
    char t[NAME_LEN];
    clean(t, name);
    const bool first = !my_name()[0] && t[0];
    copy(session_settings().board_name, t);
    session_settings_dirty();
    const int p = session_settings().local_player;
    if (first && !linked() && my_seat() < 0 && !s_now.seat[p].s.pid && !s_now.seat[p].s.name[0]) {
        s_now.seat[p].s.pid = ME;        // the game that is on shows it at once
        if (!s_now.last[p].pid && !s_now.last[p].name[0]) s_now.last[p].pid = ME;
    }
    if (my_seat() >= 0) show_name(my_seat());
    touch(false);
    session_save_now();
    link_name_changed();
}

const char *device_name() { return s_device; }

const char *device_shown()
{
    static char s[NAME_LEN];
    if (s_device[0]) return s_device;
    snprintf(s, sizeof s, "Board %04X", (unsigned)(link_hw_id() & 0xFFFF));
    return s;
}

void set_device_name(const char *name)
{
    clean(s_device, name);
    s_dirty_dev = true;
    session_save_now();
}

// ---------------------------------------------------------------- the others

int list(uint16_t *out)
{
    int n = 0;
    for (const Person &p : s_book.p) {
        if (!p.pid) continue;
        int i = n++;
        for (; i > 0; i--) {
            const Person *q = find_pid(out[i - 1]);
            const int c = strcasecmp(q->name, p.name);
            if (c < 0 || (!c && q->pid < p.pid)) break;
            out[i] = out[i - 1];
        }
        out[i] = p.pid;
    }
    return n;
}

const Person *get(uint16_t pid) { return find_pid(pid); }

uint16_t find(const char *name, uint16_t but)
{
    for (const Person &p : s_book.p) if (p.pid && p.pid != but && !strcasecmp(p.name, name)) return p.pid;
    return 0;
}

static Person *add_person(const char *name)
{
    for (Person &p : s_book.p) {
        if (p.pid) continue;
        memset(&p, 0, sizeof p);
        p.pid = s_book.next++;
        if (!s_book.next) s_book.next = ME + 1;
        copy(p.name, name);
        touch();
        return &p;
    }
    return nullptr;
}

uint16_t add(const char *name)
{
    char t[NAME_LEN];
    clean(t, name);
    const Person *p = t[0] ? add_person(t) : nullptr;
    return p ? p->pid : 0;
}

void rename(uint16_t pid, const char *name)
{
    Person *p = find_pid(pid);
    if (!p || pid == ME) return;
    char t[NAME_LEN];
    clean(t, name);
    if (!t[0]) {
        if (!p->theirs[0]) return;
        copy(t, p->theirs);
    }
    copy(p->name, t);
    p->edited = synced(*p) && strcmp(p->name, p->theirs);
    show_names();
    touch();
}

void remove(uint16_t pid)
{
    Person *p = find_pid(pid);
    if (!p || pid == ME) return;
    for (uint32_t b : p->board) for (uint32_t &g : s_gone) if (b && !g) { g = b; break; }
    for (int i = 0; i < MAX_PLAYERS; i++) {   // the name stays in the game that is on
        if (s_now.seat[i].s.pid == pid) { s_now.seat[i].s.pid = GUEST; copy(s_now.seat[i].s.name, p->name); }
        if (s_now.last[i].pid == pid) s_now.last[i] = {};
        if (s_now.counted[i] == pid) s_now.counted[i] = GUEST;
    }
    memset(p, 0, sizeof *p);
    touch();
}

static void sum(uint16_t &a, int b) { const int v = a + b; a = (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v); }

void merge(uint16_t keep, uint16_t gone, const char *name)
{
    Person *a = find_pid(keep), *b = find_pid(gone);
    if (!a || !b || a == b || keep == ME || gone == ME) return;
    char t[NAME_LEN];
    copy(t, name);
    sum(a->won, b->won); sum(a->lost, b->lost); sum(a->drawn, b->drawn);
    sum(a->beat, b->beat); sum(a->lost_to, b->lost_to);
    // The board they play on now goes first, so an old one makes room
    bool b_here = false;
    for (const Chair &c : s_now.seat) b_here |= c.s.pid == gone && c.board;
    uint32_t ids[2 * BOARDS];
    int n = 0;
    for (int k = 0; k < 2; k++) for (uint32_t id : (k == 0) == b_here ? b->board : a->board) if (id) ids[n++] = id;
    for (int i = 0; i < BOARDS; i++) a->board[i] = i < n ? ids[i] : 0;
    if (b->theirs[0] && (b_here || !a->theirs[0])) copy(a->theirs, b->theirs);
    copy(a->name, t);
    a->edited = synced(*a) && strcmp(a->name, a->theirs);
    a->asked = 0;
    int at = -1;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Chair &c = s_now.seat[i];
        if (s_now.last[i].pid == gone) s_now.last[i].pid = keep;
        if (s_now.counted[i] == gone) s_now.counted[i] = keep;
        if (c.s.pid != gone && c.s.pid != keep) continue;
        c.s.pid = keep;
        if (at >= 0) {                        // both were in the game: the one on their own board is them
            Chair &x = c.board ? s_now.seat[at] : c;
            x.s.pid = GUEST;
            copy(x.s.name, t);
            if (c.board) at = i;
        } else at = i;
    }
    bool twice = false;
    for (Seat &s : s_now.last) if (s.pid == keep) { if (twice) s = {}; twice = true; }
    memset(b, 0, sizeof *b);
    show_names();
    touch();
}

// ---------------------------------------------------------------- who sits where

void begin(const Seat *seats, int n)
{
    memset(s_now.seat, 0, sizeof s_now.seat);
    if (seats) {
        for (int i = 0; i < n; i++) s_now.last[i] = s_now.seat[i].s = seats[i];
        for (int i = n; i < MAX_PLAYERS; i++)     // kept for a bigger game, but nobody twice
            for (int k = 0; k < n; k++) if (s_now.last[i].pid && s_now.last[i].pid == seats[k].pid) s_now.last[i] = {};
        for (int i = 0; i < n; i++) show_name(i);
    }
    touch(false);
}

void last_seats(Seat *out)
{
    memcpy(out, s_now.last, sizeof s_now.last);
    for (int i = 0; i < MAX_PLAYERS; i++) if (out[i].pid && !find_pid(out[i].pid)) out[i] = {};
}

uint16_t seat(int i) { return i >= 0 && i < MAX_PLAYERS ? s_now.seat[i].s.pid : GUEST; }
int my_seat() { for (int i = 0; i < session_game().num_players(); i++) if (seat(i) == ME) return i; return -1; }

const char *seat_name(int i)
{
    const Chair &c = s_now.seat[i];
    if (c.s.pid == ME) return my_name();
    const Person *p = find_pid(c.s.pid);
    if (!p) return c.s.name;
    return c.board && p->theirs[0] ? p->theirs : p->name;
}

bool any_saved()
{
    for (int i = 0; i < session_game().num_players(); i++) if (seat(i)) return true;
    return false;
}

bool sync_seated(uint32_t board)
{
    for (const Chair &c : s_now.seat) if (c.board == board) return true;
    return false;
}

// A board's own player: one seat only.
static void claim(int player, uint16_t pid, uint32_t board)
{
    Chair &c = s_now.seat[player];
    if (c.s.pid == pid && c.board == board) return;
    for (Chair &o : s_now.seat) if (o.board == board || (pid && o.s.pid == pid)) o = {};
    c = {};
    c.s.pid = pid;
    c.board = board;
    touch(false);
}

// The person who plays on that board. Whoever has set a name there is saved.
static uint16_t person_on(const LinkBoard &b)
{
    if (b.self) return ME;
    char t[NAME_LEN];
    clean(t, b.name);
    Person *p = find_board(b.id);
    if (!p) {
        for (uint32_t g : s_gone) if (g == b.id) return GUEST;
        if (!t[0] || !(p = add_person(t))) return GUEST;
        p->board[0] = b.id;
        copy(p->theirs, t);
    } else if (t[0] && strcmp(t, p->theirs)) {
        copy(p->theirs, t);
        if (!p->edited) { copy(p->name, t); p->asked = 0; }
        else if (!strcmp(p->name, t)) p->edited = 0;
        touch();
    }
    return p->pid;
}

// ---------------------------------------------------------------- results

Saved saved() { return (Saved)s_now.saved; }
uint8_t seen_out() { return s_now.seen; }

void seen(uint8_t out, bool skip)
{
    s_now.seen = out;
    if (skip && saved() == Saved::No) s_now.saved = (uint8_t)Saved::Skipped;
    touch(false);
}

static void count(int by)
{
    const Game &g = session_game();
    const uint8_t w = s_now.winners;
    int my = -1;
    for (int i = 0; i < g.num_players(); i++) {
        Person *p = find_pid(s_now.counted[i]);
        if (!p) continue;
        if (p == &s_book.me) my = i;
        sum(!w ? p->drawn : w >> i & 1 ? p->won : p->lost, by);
    }
    for (int i = 0; my >= 0 && w && i < g.num_players(); i++) {
        Person *p = find_pid(s_now.counted[i]);
        if (!p || i == my || g.same_team(i, my) || (w >> i & 1) == (w >> my & 1)) continue;
        sum(w >> my & 1 ? p->beat : p->lost_to, by);
    }
}

static void take_back()
{
    if (saved() != Saved::Yes) return;
    count(-1);
    s_now.saved = (uint8_t)Saved::No;
    touch();
}

void record(uint8_t winners)
{
    if (saved() == Saved::Yes && s_now.winners == winners) return;
    take_back();
    s_now.winners = winners;
    for (int i = 0; i < MAX_PLAYERS; i++) s_now.counted[i] = i < session_game().num_players() ? seat(i) : GUEST;
    count(1);
    s_now.saved = (uint8_t)Saved::Yes;
    touch();
}

void record_from_link(uint32_t game_id, uint8_t winners)
{
    if (game_id != session_game().state().game_id || saved() == Saved::Skipped) return;
    tick();                                   // everyone is in their seat
    if (saved() == Saved::Yes && storage_millis() - s_from_link < 4000) return;   // repeats, and two answers at once
    s_from_link = storage_millis();
    record(winners);
}

// ---------------------------------------------------------------- tick

void tick()
{
    const Game &g = session_game();
    const State &st = g.state();
    if (st.game_id != s_now.game_id) {
        s_now.game_id = st.game_id;
        s_now.saved = s_now.winners = s_now.seen = 0;
        if (link_is_client()) memset(s_now.seat, 0, sizeof s_now.seat);   // the host's game
        memset(s_gone, 0, sizeof s_gone);
        memset(s_later, 0, sizeof s_later);
        s_from_link = storage_millis() - 10000;
        touch(false);
    }
    const bool joined = link_status() == LinkStatus::Linked;
    if (link_started() && (joined || (link_status() == LinkStatus::Hosting && link_boards() > 1))) {
        LinkBoard b;
        for (int i = 0; link_board(i, &b); i++) if (b.player >= 0) claim(b.player, person_on(b), b.id);
    }
    if (st.best_of_3) {                       // the match knows: also when the result is changed
        if (g.phase() == Phase::Playing) take_back();
        else if (any_saved()) record(st.last_result == MATCH_DRAW ? 0 : (uint8_t)(1 << st.last_result));
    } else if (g.kingdom() && (g.reign() == Reign::Playing || g.reign() == Reign::WhoDidIt)) take_back();   // undone
}

bool same_question(uint16_t *sync, uint16_t *other)
{
    for (const Chair &c : s_now.seat) {
        const Person *p = c.board && c.s.pid != ME ? find_pid(c.s.pid) : nullptr;
        if (!p || p->asked) continue;
        bool later = false;
        for (uint16_t l : s_later) later |= l == p->pid;
        if (later) continue;
        for (const Person &o : s_book.p) {
            if (!o.pid || o.pid == p->pid || strcasecmp(o.name, p->name)) continue;
            bool here = false;                // on another board in this game: two people
            for (const Chair &d : s_now.seat) here |= d.board && d.s.pid == o.pid;
            if (here) continue;
            *sync = p->pid;
            *other = o.pid;
            return true;
        }
    }
    return false;
}

void same_answer(uint16_t sync, uint16_t other, bool later)
{
    if (later) { for (uint16_t &l : s_later) if (!l) { l = sync; break; } return; }
    Person *p = find_pid(sync), *o = find_pid(other);
    if (p) p->asked = 1;
    if (o && synced(*o)) o->asked = 1;
    touch();
}

}  // namespace people
