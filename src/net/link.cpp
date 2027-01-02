// Linking boards: host / join logic. See link.h for the idea.
#include "link.h"
#include "wlan.h"
#include "../version.h"
#include "../game/people.h"
#include "../game/session.h"
#include "../game/storage.h"
#include <string.h>
#include <stddef.h>
#include <strings.h>
#include <stdio.h>

using namespace game;

// ---------------------------------------------------------------- packets

static constexpr uint16_t MAGIC   = 0x4B4C;   // "LK"
static constexpr uint8_t  VERSION = 2;   // 2: channel in every packet
enum : uint8_t { P_BEACON = 1, P_HELLO = 2, P_CMD = 3, P_COPY = 4, P_BYE = 5, P_PROBE = 6, P_MOVE = 7, P_PICK = 8, P_END = 9, P_RESULT = 10, P_AWAY = 11, P_VERSION = 12, P_KICK = 13 };

#pragma pack(push, 1)
struct Hdr {
    uint16_t magic;
    uint8_t  version;
    uint8_t  type;
    uint8_t  code;      // table code
    uint8_t  channel;   // the sender's channel (neighboring channels can be heard too)
    uint32_t from;      // sender's board id
};
struct Move { Hdr h; uint8_t to; };   // host: the table goes to this channel now
struct Pick {           // host, while "who goes first" runs (older firmware ignores it)
    Hdr      h;
    uint32_t id;
    uint16_t at;        // ms since it began
    uint8_t  players, target, steps, by;
};
struct Result {         // any board: who won (older firmware ignores it)
    Hdr      h;
    uint32_t game_id;
    uint8_t  winners;   // bit per player, 0 = a draw
};
struct Away {           // host: LinkAway of each player, while one is away (older firmware ignores it)
    Hdr      h;
    uint8_t  player[MAX_PLAYERS];
};
struct Kick { Hdr h; uint32_t id; };   // host: that board is out of the table (older firmware ignores it)
struct Ver {            // every board with each Hello or Beacon (older firmware ignores it). Never change what is in it: it has to
    Hdr      h;         // be understood by boards that can't link. Hdr::version doesn't count for it
    uint8_t  v[3];      // APP_VERSION
    uint8_t  game, parts;   // Game::VERSION, COPY_PARTS: boards link if both are the same, and Hdr::version
};
struct Beacon {         // host, once a second
    Hdr      h;
    uint32_t game_id;
    uint8_t  format, num_players;
    int16_t  start_life;
    uint8_t  seats_taken, boards;
    char     host_name[NAME_LEN];
    char     names[MAX_PLAYERS][NAME_LEN];
    uint8_t  colors[MAX_PLAYERS];
    int16_t  life[MAX_PLAYERS];
};
static_assert(sizeof(Beacon) <= 250, "beacon too big");
struct Hello {          // joined board, a few times a second until seated, then once a second
    Hdr     h;
    uint8_t want;       // LINK_W_*
    uint8_t mask;       // LINK_W_MANUAL: players picked on it
    char    name[NAME_LEN];   // board name ("" = default)
    uint8_t wifi_on;    // connected to Wi-Fi
    uint8_t wifi_want;  // channel its Wi-Fi network needs (0 = none, or it has it)
};
enum : uint8_t { C_CHANGE = 0, C_UNDO, C_NEW_GAME, C_RESTART, C_RULE, C_TURNS, C_PICK, C_MATCH };
struct Cmd {            // joined board -> host
    Hdr      h;
    uint16_t seq;       // per board, from 1
    uint32_t game_id;   // the game it was made in (C_CHANGE / C_UNDO)
    uint8_t  kind;
    Change   c;         // C_CHANGE. C_NEW_GAME: source = Setup::planes, with BOUNTY_BIT; player = Setup::schemes, stat = Setup::arch with Setup::mate in bits 4-7, delta = Setup::arch_life
    uint8_t  a, b;      // C_NEW_GAME: pack_setup(), players with Setup::open_roles in bit 6, roles in bit 7. C_MATCH: game::MatchStep, its arg. C_RULE: on. C_TURNS: Settings::turns
    int16_t  life;      // C_NEW_GAME: starting life
};
static constexpr uint8_t BOUNTY_BIT = 0x80;
static_assert(!(PLANE_SETS_ALL & BOUNTY_BIT), "plane sets take its bit");
static constexpr uint8_t POISON_PICKS[] = {0, POISON_OFF, 10, 15, 20};    // Setup::poison
static_assert((int)Mode::Count <= 8 && MATE_LAST < 16 && MAX_PLAYERS < 16, "too much for a Cmd");
static uint8_t pack_setup(const Setup &su)
{
    int k = (int)sizeof(POISON_PICKS) - 1;
    while (k && POISON_PICKS[k] != su.poison) k--;
    return (uint8_t)((su.cmd_dmg ? 1 : 0) | su.mode << 1 | k << 4 | (su.best_of_3 ? 0x80 : 0));
}
static Setup unpack_setup(const Cmd &p)
{
    Setup su;
    su.cmd_dmg = p.a & 1;
    su.mode = p.a >> 1 & 7;
    const uint8_t k = p.a >> 4 & 7;
    su.poison = k < sizeof(POISON_PICKS) ? POISON_PICKS[k] : 0;
    su.best_of_3 = p.a >> 7;
    su.life = p.life;
    su.planes = p.c.source & PLANE_SETS_ALL;
    su.bounty = (p.c.source & BOUNTY_BIT) != 0;
    su.schemes = p.c.player & SCHEME_SETS_ALL;
    su.mate = p.c.stat >> 4;
    su.open_roles = p.b >> 6 & 1;
    su.roles = p.b >> 7;
    su.arch = p.c.stat & 15;
    su.arch_life = p.c.delta;
    return su;
}
// Who sits where, inside every copy of the game.
struct Seat {
    uint32_t id;        // board id, 0 = free slot
    uint8_t  want;      // LINK_W_* the board asked for
    uint8_t  asked;     // LINK_W_MANUAL: the players it asked for
    uint8_t  mask;      // players the host gave it (0 = whole table)
    uint16_t acked;
    char     name[NAME_LEN];   // the board's name     // newest Cmd seq the host has applied from this board
};
struct Roster {
    Seat    slot[LINK_MAX_BOARDS];   // slot 0 = the host
    uint8_t turns;      // host's Settings::turns (shared by the table)
    uint8_t started;    // the host tapped Start game
};
struct CopyHdr {        // the whole game, in chunks
    Hdr      h;
    uint16_t copy_id;   // changes when the game does
    uint8_t  part, parts;
};
#pragma pack(pop)

static constexpr int PKT_MAX = 250;
static constexpr int CHUNK = PKT_MAX - (int)sizeof(CopyHdr);
static constexpr int COPY_SIZE = (int)(sizeof(Roster) + sizeof(State) + sizeof(History) + HISTORY_LEN);
static constexpr int COPY_PARTS = (COPY_SIZE + CHUNK - 1) / CHUNK;
static_assert(COPY_PARTS <= 16, "copy too big");

static constexpr uint32_t BEACON_MS = 1000, IDLE_COPY_MS = 1000, MIN_COPY_MS = 60, AGAIN_MS = 200;
static constexpr uint32_t HELLO_MS = 1000, JOIN_HELLO_MS = 250, RESEND_MS = 150;
static constexpr uint32_t HOST_LOST_MS = 3500, BOARD_GONE_MS = 10000, FOUND_GONE_MS = 6000;
static constexpr uint32_t PICK_MS = 100;    // host: repeats, for boards that missed one
static constexpr int      PENDING_MAX = 48;

// ---------------------------------------------------------------- state

static LinkStatus s_status = LinkStatus::Off;
static bool     s_radio = false;
static uint8_t  s_code = 0;
static uint32_t s_id = 0;
static uint8_t  s_events = 0;

// host
static Roster   s_roster;                 // also kept up to date on joined boards
static uint32_t s_seen[LINK_MAX_BOARDS];  // last packet from each slot
static bool     s_dirty = false;
static uint32_t s_last_copy = 0, s_last_beacon = 0;
static uint16_t s_copy_id = 0;
static uint32_t s_copy_sum = 0;           // checksum of the newest copy
static uint8_t  s_again = 0;              // copies still to repeat soon: a change that got lost on the air would wait a second

// who goes first
static LinkPick s_pick;
static uint8_t  s_pick_asker = 0;
static uint32_t s_pick_len = 0, s_last_pick = 0;   // host: how long to repeat it (0 = not running)

// who won: repeated for a while
static Result   s_result;
static uint8_t  s_result_left = 0;
static uint32_t s_last_result = 0;
static constexpr uint32_t RESULT_MS = 250;

// players whose board is away
static uint8_t  s_away[MAX_PLAYERS];      // LinkAway; joined board: as the host says
static uint8_t  s_gone[MAX_PLAYERS];      // host: Gone or Left, until the board is back, another one joins for the player, or a new game
static uint32_t s_gone_id[MAX_PLAYERS];   // ... and the board
static uint32_t s_gone_game = 0;
static uint8_t  s_new_slots = 0;          // host: boards that just joined, bits
static uint8_t  s_away_left = 0;          // host: times to tell it again soon
static uint32_t s_away_at = 0;            // last told (host), last heard (joined)
static uint32_t s_kicked_id[LINK_MAX_BOARDS], s_kicked_at[LINK_MAX_BOARDS];   // host: no seat until it stops asking
static bool     s_kicked = false;         // joined: the host sent it away
static bool     s_host_left = false;      // joined: the host said goodbye
static uint32_t s_took_at = 0;            // host: when it took over, 0 = it didn't
static constexpr uint32_t TOOK_MS = 15000;

// joined board
static uint32_t s_host_id = 0, s_host_seen = 0, s_last_hello = 0, s_last_resend = 0;
static uint8_t  s_want = LINK_W_AUTO, s_want_mask = 0;   // this board (host or joined)
static uint8_t  s_have_mask = 0xFF;      // share last put on screen (0xFF = none yet)
static uint8_t  s_slot = 0;               // our slot in the roster (= history mark)
static uint16_t s_seq = 0;
static Cmd      s_pending[PENDING_MAX];
static int      s_pending_n = 0;
static uint16_t s_acked = 0;              // newest of our changes the host has confirmed
static bool     s_fresh = true;           // just joined: count on from what the host has
static uint8_t  s_buf[COPY_SIZE];         // copy being put together
static uint16_t s_buf_id = 0;
static uint16_t s_buf_have = 0;           // bit per part received
static bool     s_waiting = true;         // joined, but the host hasn't seated us yet

// firmware versions of the boards heard at this table
struct Heard { uint32_t id; LinkVersion v; };
static Heard    s_heard[LINK_MAX_BOARDS + 2];
static LinkRefused s_refused;            // host: a board that can't link asked to join
static uint32_t s_refused_at = 0;        // ... last, 0 = none
static bool     s_misfit = false;        // joined board: the host's copies are another version's
// Boards up to 01.39.00 don't tell their version. One that can't link never gets a game it understands, so
// it keeps asking as fast as a board that joins; the others slow down to HELLO_MS at once.
static uint32_t s_asks_since[LINK_MAX_BOARDS], s_asks_last[LINK_MAX_BOARDS];
static constexpr uint32_t ASKS_MS = 8000, ASKS_GAP_MS = 800;
static uint32_t s_misfit_at = 0;         // since when
static constexpr uint32_t REFUSED_MS = 3000;   // it stopped asking

// channel
static constexpr int      CHANNELS = 13;
static constexpr uint32_t HOP_MS = 120, PROBE_MS = 500, MOVE_GAP_MS = 10000;
static constexpr uint32_t SEEK_MS = 30000, SEEK_REST_MS = 60000;
static uint8_t  s_ch = 1;                 // the channel this board should be on
static bool     s_hopping = false;        // trying every channel
static uint32_t s_hop_at = 0, s_search_start = 0, s_last_move = 0;
static bool     s_search_wifi = false;    // Wi-Fi was connected when the search began
static bool     s_survey = false;         // host: listening for the least busy channel
static bool     s_survey_want = false;
static bool     s_wifi_was_on = false;    // host: Wi-Fi switch at the last tick
static uint8_t  s_wifi_on[LINK_MAX_BOARDS], s_wifi_want[LINK_MAX_BOARDS];   // host: from each board's Hello

// searching
static LinkGame s_found[8];
static int      s_found_n = 0;

static uint32_t now() { return storage_millis(); }

static void hdr(Hdr &h, uint8_t type)
{
    h.magic = MAGIC;
    h.version = VERSION;
    h.type = type;
    h.code = s_code;
    h.channel = s_ch;
    h.from = s_id;
}

// ---------------------------------------------------------------- firmware versions

static void my_version(uint8_t v[3])
{
    int a = 0, b = 0, c = 0;
    sscanf(APP_VERSION, "%d.%d.%d", &a, &b, &c);
    v[0] = (uint8_t)a; v[1] = (uint8_t)b; v[2] = (uint8_t)c;
}

static void send_version()
{
    Ver p{};
    hdr(p.h, P_VERSION);
    my_version(p.v);
    p.game = (uint8_t)Game::VERSION;
    p.parts = (uint8_t)COPY_PARTS;
    link_hw_send(&p, sizeof p);
}

static LinkVersion read_version(const Ver &p)
{
    LinkVersion out{};
    uint8_t me[3];
    my_version(me);
    const int d = memcmp(p.v, me, 3);
    out.cmp = (int8_t)(d > 0 ? 1 : d < 0 ? -1 : 0);
    out.no = p.h.version != VERSION || p.game != (uint8_t)Game::VERSION || p.parts != COPY_PARTS;
    snprintf(out.text, sizeof out.text, "%02u.%02u.%02u", p.v[0], p.v[1], p.v[2]);
    return out;
}

static LinkVersion *heard(uint32_t id)
{
    for (Heard &h : s_heard) if (id && h.id == id) return &h.v;
    return nullptr;
}

static void keep_version(uint32_t id, const LinkVersion &v)
{
    LinkVersion *at = heard(id);
    if (!at) {
        Heard *to = nullptr;
        for (Heard &h : s_heard) {       // a free place, or one of a board that left
            bool here = h.id && h.id == s_host_id;
            for (const Seat &st : s_roster.slot) here |= h.id && st.id == h.id;
            if (!here) { to = &h; break; }
        }
        if (!to) return;
        to->id = id;
        to->v = LinkVersion{};
        at = &to->v;
    }
    if (memcmp(at, &v, sizeof v)) { *at = v; s_events |= LINK_EV_STATUS; }
}

static void hear_version(const Ver &p)
{
    const LinkVersion v = read_version(p);
    if (s_status == LinkStatus::Searching) {
        for (int i = 0; i < s_found_n; i++)
            if (s_found[i].code == p.h.code && memcmp(&s_found[i].version, &v, sizeof v)) { s_found[i].version = v; s_events |= LINK_EV_FOUND; }
        return;
    }
    keep_version(p.h.from, v);
}

bool link_refused(LinkRefused *out)
{
    if (s_status != LinkStatus::Hosting || !s_refused_at) return false;
    *out = s_refused;
    return true;
}

static void misfit_copy()
{
    if (s_misfit) return;
    s_misfit = true;
    s_misfit_at = now();
}

bool link_host_misfit(LinkVersion *out)
{
    if (!link_is_client() || s_status == LinkStatus::Linked) return false;
    const LinkVersion *h = heard(s_host_id);
    if (!s_misfit && !(h && h->no)) return false;
    if (!h && now() - s_misfit_at < 2 * BEACON_MS + 500) return false;   // it may still tell its version
    if (h) *out = *h;
    else { *out = LinkVersion{}; out->cmp = -1; }   // doesn't tell its version: older than this
    out->no = true;
    return true;
}

static bool radio_on()
{
    if (session_settings().link_off) return false;   // Sync switched off
    if (!s_radio) {
        s_radio = link_hw_begin();
        s_ch = wlan_status() == WlanStatus::Connected ? (uint8_t)link_hw_channel() : 1;
        s_hopping = false;
    }
    if (!s_id) s_id = link_hw_id();
    return s_radio;
}

static void radio_off()
{
    if (s_radio) link_hw_end();
    s_radio = false;
}

static void set_status(LinkStatus st)
{
    if (st != s_status) { s_status = st; s_events |= LINK_EV_STATUS; }
}

static void save_role(uint8_t role)
{
    Settings &st = session_settings();
    st.link_role = role;
    st.link_code = s_code;
    st.link_want = s_want;
    st.link_mask = s_want_mask;
    session_settings_dirty();
    session_save_now();
}

// ---------------------------------------------------------------- channel

// Keeps the radio on the table's channel. While Wi-Fi uses it, the router
// decides, and a host takes the table along (routers sometimes change channel).
static void tune()
{
    int at = link_hw_channel();
    if (wlan_radio_busy()) {
        if (s_status == LinkStatus::Hosting && wlan_status() == WlanStatus::Connected && at > 0) s_ch = (uint8_t)at;
        return;
    }
    if (at != s_ch) link_hw_set_channel(s_ch);
}

static void send_probe()   // hosts answer with a beacon at once
{
    Hdr h;
    hdr(h, P_PROBE);
    link_hw_send(&h, sizeof h);
}

static void hop()
{
    if (wlan_radio_busy() || (int32_t)(now() - s_hop_at) < 0) return;
    for (int i = 0; i < CHANNELS; i++) {   // some channels are not allowed in some countries
        s_ch = (uint8_t)(s_ch % CHANNELS + 1);
        if (link_hw_set_channel(s_ch)) break;
    }
    send_probe();
    s_hop_at = now() + HOP_MS;
}

// Least busy of 1, 6 and 11 (the ones that don't overlap): every network heard
// counts by its strength and by how much it overlaps.
static int best_channel(int found)
{
    static const uint8_t PICK[3] = {1, 6, 11};
    int score[3] = {0, 0, 0}, best = 0;
    WlanNet n;
    for (int i = 0; i < found; i++) {
        if (!wlan_hw_scan_get(i, &n)) continue;
        int power = n.rssi + 95;
        if (power <= 0) continue;
        for (int k = 0; k < 3; k++) {
            int d = n.channel > PICK[k] ? n.channel - PICK[k] : PICK[k] - n.channel;
            if (d < 5) score[k] += power * (5 - d);
        }
    }
    for (int k = 1; k < 3; k++) if (score[k] < score[best]) best = k;
    return PICK[best];
}

static void end_survey()
{
    if (s_survey) wlan_hw_scan_free();
    s_survey = s_survey_want = false;
}

// Host: true while the radio is away listening (1 to 2 seconds).
static bool survey_tick()
{
    if (s_survey_want && !s_survey) {
        if (wlan_status() == WlanStatus::Connected || wlan_status() == WlanStatus::Connecting) { s_survey_want = false; return false; }   // Wi-Fi decides
        if (wlan_radio_busy()) return false;
        s_survey_want = false;
        for (int i = 1; i < LINK_MAX_BOARDS; i++) if (s_roster.slot[i].id && s_wifi_on[i]) return false;   // a board's router decides
        s_survey = wlan_hw_scan_start(0);
        if (!s_survey) return false;
    }
    if (!s_survey) return false;
    int n = wlan_hw_scan_poll();
    if (n == -1) return true;
    int ch = n >= 0 ? best_channel(n) : s_ch;
    end_survey();
    link_hw_set_channel(s_ch);       // boards that joined already are still here
    link_table_move(ch);
    link_hw_set_channel(s_ch);
    return false;
}

int link_wifi_rule()
{
    if (s_radio && s_survey) return LINK_CH_NONE;
    if (!s_radio || s_status == LinkStatus::Off || s_status == LinkStatus::Hosting) return 0;
    if (s_hopping) return LINK_CH_NONE;
    if (s_status == LinkStatus::Linked) return s_ch;
    if (s_status == LinkStatus::Searching) return s_search_wifi ? 0 : LINK_CH_NONE;
    return now() - s_host_seen > SEEK_MS ? 0 : s_ch;   // host gone for long: Wi-Fi may go its own way
}

void link_table_move(int channel)
{
    if (s_status != LinkStatus::Hosting || channel < 1 || channel > CHANNELS || channel == s_ch) return;
    Move m;
    hdr(m.h, P_MOVE);
    m.to = (uint8_t)channel;
    for (int i = 0; i < 4; i++) link_hw_send(&m, sizeof m);   // a board that misses it searches for us
    link_hw_flush();
    s_ch = (uint8_t)channel;
    s_last_move = now();
    s_dirty = true;
}

// Host without Wi-Fi: go to the channel a joined board's Wi-Fi needs, unless
// another board is already connected on this one.
static void move_for_boards()
{
    if (wlan_radio_busy() || (s_last_move && now() - s_last_move < MOVE_GAP_MS)) return;
    int want = 0;
    for (int i = 1; i < LINK_MAX_BOARDS; i++) {
        if (!s_roster.slot[i].id) continue;
        if (s_wifi_on[i]) return;
        if (!want && s_wifi_want[i] != s_ch) want = s_wifi_want[i];
    }
    if (want) link_table_move(want);
}

// ---------------------------------------------------------------- host

static int popcount8(uint8_t m) { return __builtin_popcount(m); }

// Players a board shows now, as a mask (0 = whole table).
static uint8_t shown_mask()
{
    const Settings &st = session_settings();
    int n = session_game().num_players();
    if (st.view == (uint8_t)ViewMode::Table) return 0;
    uint8_t list[MAX_PLAYERS];
    int k = session_view_players(list);
    if (k >= n) return 0;
    uint8_t m = 0;
    for (int i = 0; i < k; i++) m |= (uint8_t)(1 << list[i]);
    return m;
}

// Puts this board's share of the players on screen: 1 Single, 2 Duo, 3 Trio,
// 4 Quad, none or everyone: the whole table.
static void show_share(uint8_t mask)
{
    Settings &st = session_settings();
    int n = session_game().num_players();
    mask &= (uint8_t)((1 << n) - 1);
    int k = popcount8(mask);
    if (k >= n) { mask = 0; k = 0; }   // everyone = the whole table
    if (mask == s_have_mask) return;
    s_have_mask = mask;
    uint8_t list[MAX_PLAYERS];
    int cnt = 0, start = 0;
    for (int i = 0; i < n; i++)
        if ((mask & (1 << i)) && !(mask & (1 << ((i + n - 1) % n)))) { start = i; break; }
    for (int j = 0; j < n; j++) {
        int i = (start + j) % n;
        if (mask & (1 << i)) list[cnt++] = (uint8_t)i;
    }
    if (k == 0 || k >= n || k > 4) st.view = (uint8_t)ViewMode::Table;   // more than a Quad: the table view
    else {
        st.local_player = list[0];
        st.group = mask;
        if (k == 1) st.view = (uint8_t)ViewMode::Single;
        else if (k == 2) { st.view = (uint8_t)ViewMode::Double; st.opponent = list[1]; }
        else st.view = (uint8_t)(k == 3 ? ViewMode::Trio : ViewMode::Quad);
    }
    session_settings_dirty();
    s_events |= LINK_EV_REBUILD;
}

// Host: hand out the players. Boards that picked their own keep them (the
// first to ask wins); the rest are shared out in seat order between the
// boards on automatic, as evenly as possible with the smaller shares first
// (5 players on 2 boards: 2 + 3). More boards than players: one each.
static bool s_lobby_open = false;   // host: seating screen open (waiting boards count in the split)

// Host: the boards the players are split between. One that joins after Start game is
// not in it, so nobody's view changes, until the host shares out again or a new game.
static uint32_t s_split_ids[16];
static uint8_t  s_split_next = 0;
static uint32_t s_split_until = 0;       // hosting on after a restart: boards that come back until then are in it
static constexpr uint32_t SPLIT_BACK_MS = 120000;

static bool is_late(uint32_t id)
{
    if (s_status != LinkStatus::Hosting || id == s_id) return false;
    for (uint32_t k : s_split_ids) if (k == id) return false;
    return true;
}
// Players added to the game that is on, for a board that came late: the other boards keep theirs.
static uint32_t s_added_for[MAX_PLAYERS];
static uint8_t  s_added_moved = 0;       // bits: that board has picked other seats since
static uint8_t added_players(uint32_t id)
{
    uint8_t m = 0;
    for (int p = 0; p < MAX_PLAYERS; p++) if (id && s_added_for[p] == id) m |= (uint8_t)(1 << p);
    return m;
}
static void split_add(uint32_t id) { if (id && is_late(id)) s_split_ids[s_split_next++ % 16] = id; }
static void split_everyone()
{
    memset(s_split_ids, 0, sizeof s_split_ids);
    memset(s_added_for, 0, sizeof s_added_for);
    for (const Seat &st : s_roster.slot) split_add(st.id);
}

// The share of each board in a game with n players (0 = whole table).
// fresh: a game that is about to start, so boards that came late count too.
static void shares(int n, uint8_t *mask, bool fresh = false)
{
    uint8_t all = (uint8_t)((1 << n) - 1), taken = 0;
    int autos[LINK_MAX_BOARDS], k = 0;
    for (int i = 0; i < LINK_MAX_BOARDS; i++) {
        const Seat &st = s_roster.slot[i];
        mask[i] = 0;
        if (!st.id || (!fresh && is_late(st.id))) continue;
        if (st.want == LINK_W_MANUAL) { mask[i] = st.asked & all & (uint8_t)~taken; taken |= mask[i]; }
        else if (st.want == LINK_W_AUTO) autos[k++] = i;
    }
    const bool picked = taken != 0;
    if (!fresh) for (const Seat &st : s_roster.slot) taken |= added_players(st.id) & all;
    uint8_t free_players[MAX_PLAYERS];
    int f = 0;
    for (int i = 0; i < n; i++) if (!(taken & (1 << i))) free_players[f++] = (uint8_t)i;
    int at = 0;
    for (int j = 0; j < k; j++) {
        int size = f < k ? (j < f ? 1 : 0) : f / k + (j >= k - f % k ? 1 : 0);
        uint8_t m = 0;
        for (int c = 0; c < size && at < f; c++) m |= (uint8_t)(1 << free_players[at++]);
        if (k == 1 && !picked) m = 0;   // alone on automatic: the whole table
        mask[autos[j]] = m;
    }
    if (fresh) return;
    // Boards that came late: what they picked, or the players no board shows, or the whole table.
    uint8_t shown = taken;
    for (int j = 0; j < k; j++) shown |= mask[autos[j]] ? mask[autos[j]] : all;
    for (int i = 1; i < LINK_MAX_BOARDS; i++) {
        const Seat &st = s_roster.slot[i];
        if (!st.id || !is_late(st.id)) continue;
        if (const uint8_t own = added_players(st.id) & all & (uint8_t)~s_added_moved) { mask[i] = own; continue; }
        if (st.want == LINK_W_MANUAL) { mask[i] = st.asked & all & (uint8_t)~taken; taken |= mask[i]; }
        else if (st.want == LINK_W_AUTO) mask[i] = all & (uint8_t)~shown;
    }
}

static void split_players()
{
    uint8_t m[LINK_MAX_BOARDS];
    shares(session_game().num_players(), m);
    for (int i = 0; i < LINK_MAX_BOARDS; i++) {
        Seat &st = s_roster.slot[i];
        if (st.id && st.mask != m[i]) { st.mask = m[i]; s_dirty = true; }
    }
}

// A player that no board shows sees their role on the host.
uint8_t link_role_players(int n)
{
    const uint8_t all = (uint8_t)((1 << n) - 1);
    if (!link_is_client() && (s_status != LinkStatus::Hosting || link_boards() < 2)) return all;
    uint8_t m[LINK_MAX_BOARDS], left = all;
    shares(n, m);
    for (int i = 0; i < LINK_MAX_BOARDS; i++) {
        if (!s_roster.slot[i].id) continue;
        if (!m[i]) m[i] = all;       // the whole table
        left &= (uint8_t)~m[i];
    }
    return link_is_client() ? m[s_slot] : (uint8_t)(m[0] | left);
}

// Players this board will show in a game with n players, in seat order. 0: not
// linked to another board, so the view decides.
int link_view_players(int n, uint8_t *out, bool fresh)
{
    if (!link_is_client() && (s_status != LinkStatus::Hosting || link_boards() < 2)) return 0;
    uint8_t all[LINK_MAX_BOARDS];
    shares(n, all, fresh);
    const uint8_t m = link_is_client() && !fresh ? s_roster.slot[s_slot].mask : all[link_is_client() ? s_slot : 0];   // only the host knows who came late
    const int k = popcount8(m);
    int start = 0, cnt = 0;
    if (k == 0 || k >= n || k > 4) {   // the whole table
        for (int i = 0; i < n; i++) out[i] = (uint8_t)i;
        return n;
    }
    for (int i = 0; i < n; i++)
        if ((m & (1 << i)) && !(m & (1 << ((i + n - 1) % n)))) { start = i; break; }
    for (int j = 0; j < n; j++) if (m & (1 << (start + j) % n)) out[cnt++] = (uint8_t)((start + j) % n);
    return cnt;
}

static void copy_name(char *dst, const char *src)
{
    strncpy(dst, src, NAME_LEN - 1);
    dst[NAME_LEN - 1] = 0;
}

// A board's name counts unless it is empty or the default "Player".
static bool real_name(const char *n)
{
    while (*n == ' ') n++;
    return *n && strcasecmp(n, "Player") != 0;
}

// The player who has a board's name: the first one on it. On the host, you may
// have picked another seat before hosting; the others find that one by its name.
static int owner_of(int slot)
{
    const Seat &st = s_roster.slot[slot];
    const Game &g = session_game();
    const int n = g.num_players();
    const uint8_t m = st.mask & (uint8_t)((1 << n) - 1);
    if (slot == 0 && !link_is_client()) {
        const int me = people::my_seat();
        if (me >= 0 && (!m || m >> me & 1)) return me;
    } else if (slot == 0 && real_name(st.name)) {
        uint8_t others = 0;
        for (int i = 1; i < LINK_MAX_BOARDS; i++) if (s_roster.slot[i].id) others |= s_roster.slot[i].mask;
        for (int p = 0; p < n; p++) {
            if (m ? !(m >> p & 1) : others >> p & 1) continue;
            const char *nm = g.player(p).name;
            const size_t k = strlen(st.name) < NAME_LEN - 3 ? strlen(st.name) : NAME_LEN - 3;
            if (!strcmp(nm, st.name) || (!strncasecmp(nm, st.name, k) && nm[k] == ' ' && nm[k + 1] >= '1' && nm[k + 1] <= '8' && !nm[k + 2])) return p;
        }
    }
    return m ? __builtin_ctz(m) : -1;
}

// Host: players take the name of the board they are on, or the one picked for
// their seat before hosting. Others are "Player N"; a name on more than one player gets numbers: "Mike 1", "Mike 2".
static void apply_names()
{
    Game &g = session_game();
    int n = g.num_players();
    const char *base[MAX_PLAYERS];
    for (int p = 0; p < n; p++) base[p] = people::seat_name(p)[0] ? people::seat_name(p) : nullptr;
    for (int i = 0; i < LINK_MAX_BOARDS; i++) {
        const int p = s_roster.slot[i].id ? owner_of(i) : -1;
        if (p >= 0) base[p] = real_name(s_roster.slot[i].name) ? s_roster.slot[i].name : nullptr;
    }
    bool changed = false;
    for (int p = 0; p < n; p++) {
        char nm[NAME_LEN];
        if (!base[p]) snprintf(nm, sizeof nm, "Player %d", p + 1);
        else {
            int same = 0, idx = 0;
            for (int q = 0; q < n; q++)
                if (base[q] && !strcasecmp(base[q], base[p])) { same++; if (q < p) idx++; }
            if (same == 1) copy_name(nm, base[p]);
            else {   // keep room for the number
                char b[NAME_LEN];
                copy_name(b, base[p]);
                b[NAME_LEN - 3] = 0;
                snprintf(nm, sizeof nm, "%s %d", b, idx + 1);
            }
        }
        if (strcmp(nm, g.player(p).name)) { g.set_name(p, nm); changed = true; }
    }
    if (changed) { s_dirty = true; s_events |= LINK_EV_STATE; session_settings_dirty(); }
}

static void roster_host_self()
{
    s_roster.slot[0].id = s_id;
    copy_name(s_roster.slot[0].name, session_settings().board_name);
    s_roster.slot[0].want = s_want;        // the host picks its own players, like everyone
    s_roster.slot[0].asked = s_want_mask;
    s_roster.slot[0].acked = 0;
    s_roster.turns = session_settings().turns;
}

// Players boards picked for themselves (the seat picker grays these out).
static uint8_t seats_taken()
{
    uint8_t m = 0;
    for (int i = 0; i < LINK_MAX_BOARDS; i++)
        if (s_roster.slot[i].id && s_roster.slot[i].want == LINK_W_MANUAL) m |= s_roster.slot[i].mask;
    if (s_roster.started)    // shares stay as they are: whoever joins now can't be someone who plays on another board
        for (int i = 0; i < LINK_MAX_BOARDS; i++)
            if (s_roster.slot[i].id && s_roster.slot[i].want == LINK_W_AUTO) { const int p = owner_of(i); if (p >= 0) m |= (uint8_t)(1 << p); }
    return m;
}

// Another board shows this player too (one that came late can pick from someone's share).
static bool also_elsewhere(int sl, int p)
{
    for (int i = 0; i < LINK_MAX_BOARDS; i++)
        if (i != sl && s_roster.slot[i].id && s_roster.slot[i].mask >> p & 1 && (!i || now() - s_seen[i] <= HOST_LOST_MS)) return true;
    return false;
}

static void send_beacon()
{
    const Game &g = session_game();
    Beacon b{};
    hdr(b.h, P_BEACON);
    b.game_id = g.state().game_id;
    b.format = g.state().format;
    b.num_players = (uint8_t)g.num_players();
    b.start_life = g.state().start_life;
    b.seats_taken = seats_taken();
    b.boards = (uint8_t)link_boards();
    copy_name(b.host_name, people::device_shown());
    for (int i = 0; i < g.num_players(); i++) {
        memcpy(b.names[i], g.player(i).name, NAME_LEN);
        b.names[i][NAME_LEN - 1] = 0;
        b.colors[i] = g.player(i).color;
        b.life[i] = g.player(i).life;
    }
    link_hw_send(&b, sizeof(b));
    send_version();
    s_last_beacon = now();
}

static void send_copy()
{
    Game &g = session_game();
    roster_host_self();
    split_players();
    static uint8_t blob[COPY_SIZE];   // static: keeps the LVGL task stack small
    int o = 0;
    memcpy(blob + o, &s_roster, sizeof(Roster)); o += sizeof(Roster);
    memcpy(blob + o, &g.raw_state(), sizeof(State)); o += sizeof(State);
    memcpy(blob + o, &g.raw_history(), sizeof(History)); o += sizeof(History);
    memcpy(blob + o, g.raw_origins(), HISTORY_LEN);
    // The same game keeps its number, so a board can fill in parts it missed from a repeat.
    uint32_t sum = 2166136261u;
    for (int i = 0; i < COPY_SIZE; i++) sum = (sum ^ blob[i]) * 16777619u;
    if (sum != s_copy_sum) { s_copy_sum = sum; s_copy_id++; }
    uint8_t pkt[PKT_MAX];
    for (int part = 0; part < COPY_PARTS; part++) {
        CopyHdr *ch = (CopyHdr *)pkt;
        hdr(ch->h, P_COPY);
        ch->copy_id = s_copy_id;
        ch->part = (uint8_t)part;
        ch->parts = (uint8_t)COPY_PARTS;
        int len = COPY_SIZE - part * CHUNK;
        if (len > CHUNK) len = CHUNK;
        memcpy(pkt + sizeof(CopyHdr), blob + part * CHUNK, len);
        link_hw_send(pkt, (int)sizeof(CopyHdr) + len);
    }
    s_last_copy = now();
    if (s_dirty) s_again = 2;
    else if (s_again) s_again--;
    s_dirty = false;
}

static int slot_of(uint32_t id)
{
    for (int i = 1; i < LINK_MAX_BOARDS; i++) if (s_roster.slot[i].id == id) return i;
    return -1;
}

static uint8_t all_players() { return (uint8_t)((1 << session_game().num_players()) - 1); }

// Host: a board is out of the table. Its players stay marked.
static void board_out(int sl, LinkAway how)
{
    Seat &st = s_roster.slot[sl];
    if (s_roster.started)
        for (int p = 0; p < MAX_PLAYERS; p++)
            if ((st.mask & all_players() & (1 << p)) && !also_elsewhere(sl, p)) { s_gone[p] = (uint8_t)how; s_gone_id[p] = st.id; }
    s_gone_game = session_game().state().game_id;
    st.id = 0;
    s_dirty = true;
    s_events |= LINK_EV_STATUS;
}

static void send_away()
{
    Away p{};
    hdr(p.h, P_AWAY);
    memcpy(p.player, s_away, sizeof p.player);
    link_hw_send(&p, sizeof p);
    s_away_at = now();
    if (s_away_left) s_away_left--;
}

// Host: who is away now, and telling the others. After split_players().
static void away_tick()
{
    const uint32_t t = now();
    if (s_gone_game != session_game().state().game_id) memset(s_gone, 0, sizeof s_gone);
    uint8_t a[MAX_PLAYERS] = {};
    for (int i = 1; i < LINK_MAX_BOARDS; i++) {
        const Seat &st = s_roster.slot[i];
        if (!st.id) continue;
        for (int p = 0; p < MAX_PLAYERS; p++) {
            if (!(st.mask & all_players() & (1 << p))) continue;
            if (s_new_slots & (1 << i)) s_gone[p] = 0;
            if (s_roster.started && t - s_seen[i] > HOST_LOST_MS && !also_elsewhere(i, p)) a[p] = (uint8_t)LinkAway::Quiet;
        }
    }
    s_new_slots = 0;
    bool any = false;
    for (int p = 0; p < MAX_PLAYERS; p++) {
        if (s_gone[p]) a[p] = s_gone[p];
        any |= a[p] != 0;
    }
    if (memcmp(a, s_away, sizeof a)) { memcpy(s_away, a, sizeof a); s_away_left = 4; }
    if (link_boards() > 1 && ((s_away_left && t - s_away_at >= AGAIN_MS) || (any && t - s_away_at >= IDLE_COPY_MS))) send_away();
}

// Boards that joined after Start game and wait for the host's answer. They have no seat yet, so the others notice nothing.
struct Held { uint32_t id, since, seen; uint8_t want, mask; char name[NAME_LEN]; };
static Held     s_held[LINK_MAX_BOARDS];
static uint32_t s_let_in[16];             // they got one: no question when they come back
static uint8_t  s_let_next = 0;
static constexpr uint32_t HELD_MS = 500;  // by then it has told its version

static void held_drop(uint32_t id) { for (Held &h : s_held) if (h.id == id) h.id = 0; }

static bool hold(const Hello &p)
{
    if (!s_roster.started || !is_late(p.h.from) || session_game().roles_dealing() || (s_split_until && (int32_t)(s_split_until - now()) > 0)) return false;
    for (uint32_t id : s_let_in) if (id == p.h.from) return false;
    Held *at = nullptr;
    for (Held &h : s_held) if (h.id == p.h.from) at = &h;
    for (Held &h : s_held) if (!at && !h.id) { at = &h; h.id = p.h.from; h.since = now(); }
    if (!at) return true;
    at->want = p.want;
    at->mask = p.mask;
    copy_name(at->name, p.name);
    at->seen = now();
    return true;
}

static int give_seat(uint32_t id)         // -1: the table is full
{
    int sl = -1;
    for (int i = LINK_MAX_BOARDS - 1; i > 0; i--) if (!s_roster.slot[i].id) sl = i;
    if (sl < 0) return -1;
    memset(&s_roster.slot[sl], 0, sizeof(Seat));
    s_roster.slot[sl].id = id;
    s_seen[sl] = now();
    s_asks_since[sl] = s_asks_last[sl] = now() ? now() : 1;
    s_new_slots |= (uint8_t)(1 << sl);
    if (!s_roster.started || session_game().roles_dealing() || (s_split_until && (int32_t)(s_split_until - now()) > 0)) split_add(id);
    for (int k = 0; k < MAX_PLAYERS; k++) if (s_gone[k] && s_gone_id[k] == id) s_gone[k] = 0;   // back
    s_dirty = true;
    s_events |= LINK_EV_STATUS;
    return sl;
}

static void held_seat(Seat &st, const Held &h)
{
    st.want = h.want;
    st.asked = h.mask;
    copy_name(st.name, h.name);
}

void link_admit(uint32_t board)
{
    for (Held &h : s_held) {
        if (!board || h.id != board) continue;
        const int sl = give_seat(board);
        if (sl > 0) held_seat(s_roster.slot[sl], h);
        s_let_in[s_let_next++ % 16] = board;
        h.id = 0;
    }
}

bool link_held(LinkBoard *out)
{
    if (s_status != LinkStatus::Hosting) return false;
    int sl = -1;
    for (int i = LINK_MAX_BOARDS - 1; i > 0; i--) if (!s_roster.slot[i].id) sl = i;
    if (sl < 0) return false;
    for (const Held &h : s_held) {
        if (!h.id || now() - h.since < HELD_MS || now() - h.seen > HOST_LOST_MS) continue;
        Seat &st = s_roster.slot[sl];     // as if it had this seat
        memset(&st, 0, sizeof st);
        st.id = h.id;
        held_seat(st, h);
        uint8_t m[LINK_MAX_BOARDS];
        shares(session_game().num_players(), m);
        st.id = 0;
        *out = LinkBoard{};
        out->id = h.id;
        out->want = h.want;
        out->mask = m[sl];
        out->player = -1;
        copy_name(out->name, h.name);
        return true;
    }
    return false;
}

static void send_kick(uint32_t id)
{
    Kick k;
    hdr(k.h, P_KICK);
    k.id = id;
    link_hw_send(&k, sizeof k);
}

// Older firmware doesn't know it was sent away and goes on asking.
static bool still_kicked(uint32_t id)
{
    for (int i = 0; i < LINK_MAX_BOARDS; i++) {
        if (s_kicked_id[i] != id) continue;
        if (now() - s_kicked_at[i] > BOARD_GONE_MS) { s_kicked_id[i] = 0; return false; }   // it joins again
        s_kicked_at[i] = now();
        send_kick(id);
        return true;
    }
    return false;
}

static void host_hello(const Hello &p)
{
    if (still_kicked(p.h.from)) return;
    int sl = slot_of(p.h.from);
    const LinkVersion *ver = heard(p.h.from);
    if (sl > 0 && !ver && s_asks_since[sl]) {
        if (now() - s_asks_last[sl] > ASKS_GAP_MS) s_asks_since[sl] = 0;   // it has the game
        else if (now() - s_asks_since[sl] > ASKS_MS) {
            LinkVersion old{};
            old.no = true;
            old.cmp = -1;
            keep_version(p.h.from, old);
            ver = heard(p.h.from);
        }
        s_asks_last[sl] = now();
    }
    if (ver && ver->no) {   // no seat for it: its players would be on no board
        if (sl > 0) { s_roster.slot[sl].id = 0; s_dirty = true; }
        if (!s_refused_at) s_events |= LINK_EV_STATUS;
        s_refused.version = *ver;
        s_refused.id = p.h.from;
        copy_name(s_refused.name, p.name);
        s_refused_at = now() ? now() : 1;
        return;
    }
    if (sl < 0) {
        if (hold(p)) return;
        held_drop(p.h.from);      // it needn't wait any more
        sl = give_seat(p.h.from);
        if (sl < 0) return;
    }
    Seat &st = s_roster.slot[sl];
    char nm[NAME_LEN];
    copy_name(nm, p.name);
    if (strcmp(nm, st.name)) { memcpy(st.name, nm, NAME_LEN); s_dirty = true; s_events |= LINK_EV_STATUS; }
    if (st.want != p.want || st.asked != p.mask) {
        const uint8_t own = added_players(st.id);
        if (p.want != LINK_W_MANUAL || p.mask != own) s_added_moved |= own;
        st.want = p.want;
        st.asked = p.mask;
        s_dirty = true;
        s_events |= LINK_EV_STATUS;
    }
    s_wifi_on[sl] = p.wifi_on;
    s_wifi_want[sl] = p.wifi_want;
    s_seen[sl] = now();
}

static void host_cmd(const Cmd &p)
{
    int sl = slot_of(p.h.from);
    if (sl < 0) return;
    s_seen[sl] = now();
    Seat &st = s_roster.slot[sl];
    if (p.seq != (uint16_t)(st.acked + 1)) {   // repeat of one we have, or one went missing: wait for the resend
        if (p.seq == st.acked) s_dirty = true;  // let it see the ack again
        return;
    }
    st.acked = p.seq;
    s_dirty = true;
    Game &g = session_game();
    bool same_game = p.game_id == g.state().game_id;
    uint8_t before_players = (uint8_t)g.num_players(), before_fmt = g.state().format, before_match = g.state().best_of_3;
    const bool before_planes = g.planechase(), before_bounty = g.bounty_on(), before_schemes = g.archenemy();
    uint32_t before_id = g.state().game_id;
    switch (p.kind) {
    case C_CHANGE:   if (same_game) session_apply_from(p.c, (uint8_t)sl); break;
    case C_UNDO:     if (same_game) session_undo_from((uint8_t)sl); break;
    case C_NEW_GAME: if (s_roster.started) session_new_game(unpack_setup(p), p.b & 15); break;   // in the lobby the host decides
    case C_RESTART:  if (s_roster.started) session_restart(); break;
    case C_MATCH:    if (same_game && s_roster.started) session_match_from((MatchStep)p.a, p.b, (uint8_t)sl); break;
    case C_RULE:     session_set_cmd_dmg_hits_life(p.a); break;
    case C_TURNS:    session_settings().turns = p.a; session_settings_changed(); break;
    case C_PICK:     if (!s_roster.started) break; s_pick_asker = (uint8_t)sl; s_events |= LINK_EV_PICK; break;
    }
    bool rebuild = g.num_players() != before_players || g.state().format != before_fmt || g.state().best_of_3 != before_match || g.planechase() != before_planes || g.bounty_on() != before_bounty || g.archenemy() != before_schemes || g.state().game_id != before_id;
    s_events |= rebuild ? (LINK_EV_REBUILD | LINK_EV_STATE) : LINK_EV_STATE;
    if (p.kind == C_TURNS) s_events |= LINK_EV_REBUILD;
}

static void send_result()
{
    hdr(s_result.h, P_RESULT);
    link_hw_send(&s_result, sizeof s_result);
    s_last_result = now();
    s_result_left--;
}

static void send_pick()
{
    Pick p{};
    hdr(p.h, P_PICK);
    p.id = s_pick.id;
    p.at = (uint16_t)(now() - s_pick.start_ms);
    p.players = s_pick.players;
    p.target = s_pick.target;
    p.steps = s_pick.steps;
    p.by = s_pick.by;
    link_hw_send(&p, sizeof p);
    s_last_pick = now();
}

static void host_tick()
{
    uint32_t t = now();
    if (s_pick_len && t - s_pick.start_ms >= s_pick_len) s_pick_len = 0;
    for (int i = 1; i < LINK_MAX_BOARDS; i++)
        if (s_roster.slot[i].id && t - s_seen[i] > BOARD_GONE_MS) board_out(i, LinkAway::Gone);   // switched off or walked away
    for (Held &h : s_held) if (h.id && t - h.seen > BOARD_GONE_MS) h.id = 0;
    if (s_roster.turns != session_settings().turns) s_dirty = true;
    if (s_wifi_was_on && !wlan_enabled()) s_survey_want = true;   // Wi-Fi switched off: free to pick again
    s_wifi_was_on = wlan_enabled();
    if (survey_tick()) return;
    move_for_boards();
    tune();
    roster_host_self();
    split_players();
    away_tick();
    apply_names();
    show_share(s_roster.slot[0].mask);
    if (t - s_last_beacon >= BEACON_MS) send_beacon();
    if (s_pick_len && t - s_last_pick >= PICK_MS) send_pick();
    if ((s_dirty && t - s_last_copy >= MIN_COPY_MS) || (s_again && t - s_last_copy >= AGAIN_MS) || t - s_last_copy >= IDLE_COPY_MS) send_copy();
}

// ---------------------------------------------------------------- joined board

static void send_hello()
{
    Hello p{};
    hdr(p.h, P_HELLO);
    p.want = s_want;
    p.mask = s_want_mask;
    copy_name(p.name, session_settings().board_name);
    p.wifi_on = wlan_status() == WlanStatus::Connected;
    p.wifi_want = (uint8_t)wlan_want_channel();
    send_version();        // first, so the host knows it when it sees the Hello
    link_hw_send(&p, sizeof(p));
    s_last_hello = now();
}

static void queue(Cmd &c)
{
    hdr(c.h, P_CMD);
    if (s_pending_n == PENDING_MAX) return;   // host gone for long; a gap in the numbers would block all later ones
    c.seq = ++s_seq;
    c.game_id = session_game().state().game_id;
    s_pending[s_pending_n++] = c;
    if (s_status == LinkStatus::Linked) link_hw_send(&c, sizeof(c));
}

static void resend()
{
    // In order, so the host can take them one after another.
    int n = s_pending_n < 8 ? s_pending_n : 8;
    for (int i = 0; i < n; i++) link_hw_send(&s_pending[i], sizeof(Cmd));
    s_last_resend = now();
}

static void client_copy_done()
{
    static Roster r;   // static: keeps the LVGL task stack small
    static State st;
    static History h;
    static uint8_t origins[HISTORY_LEN];
    int o = 0;
    memcpy(&r, s_buf + o, sizeof(Roster)); o += sizeof(Roster);
    memcpy(&st, s_buf + o, sizeof(State)); o += sizeof(State);
    memcpy(&h, s_buf + o, sizeof(History)); o += sizeof(History);
    memcpy(origins, s_buf + o, HISTORY_LEN);
    if (st.magic != Game::MAGIC || st.version != Game::VERSION || st.num_players < 1 || st.num_players > MAX_PLAYERS) {
        if (st.magic == Game::MAGIC && st.version != Game::VERSION) misfit_copy();
        return;
    }
    s_misfit = false;

    int sl = -1;
    for (int i = 1; i < LINK_MAX_BOARDS; i++) if (r.slot[i].id == s_id) sl = i;
    if (memcmp(&r, &s_roster, sizeof(Roster))) s_events |= LINK_EV_STATUS;   // boards came, went or got other players
    s_roster = r;
    if (sl < 0) {   // not seated (yet, or the host forgot us): keep asking
        if (s_status == LinkStatus::Linked) set_status(LinkStatus::Joining);
        return;
    }

    Game &g = session_game();
    Settings &set = session_settings();
    bool first = s_status != LinkStatus::Linked;
    if (st.num_players != g.num_players()) s_have_mask = 0xFF;   // shares change with the player count
    bool rebuild = first || st.num_players != g.num_players() || st.format != g.state().format || st.best_of_3 != g.state().best_of_3 || (st.plane_sets != 0) != g.planechase() || (st.bounty != 0) != g.bounty_on() || (st.scheme_sets != 0) != g.archenemy() ||
                   st.game_id != g.state().game_id || r.turns != set.turns;
    s_slot = (uint8_t)sl;

    // Drop what the host has applied. The host only takes the next number, so
    // when it counts from somewhere else (we joined again, it restarted, or it
    // gave our seat away meanwhile) ours start over behind its count.
    uint16_t acked = r.slot[sl].acked;
    if (s_fresh || (int16_t)(acked - s_acked) < 0 || (int16_t)(s_seq - acked) < 0) {
        s_seq = acked;
        for (int i = 0; i < s_pending_n; i++) s_pending[i].seq = ++s_seq;
        s_fresh = false;
    }
    s_acked = acked;
    int keep = 0;
    for (int i = 0; i < s_pending_n; i++)
        if ((int16_t)(s_pending[i].seq - acked) > 0) s_pending[keep++] = s_pending[i];
    s_pending_n = keep;

    // Same as what we show (the usual case when idle): leave it alone, so
    // nothing gets redrawn or saved for no reason.
    bool same = !s_pending_n && !memcmp(&st, &g.raw_state(), sizeof(State)) &&
                !memcmp(&h, &g.raw_history(), sizeof(History)) && !memcmp(origins, g.raw_origins(), HISTORY_LEN);
    if (!same) {
        session_load_copy(st, h, origins);
        for (int i = 0; i < s_pending_n; i++) {   // our changes still on the way
            const Cmd &c = s_pending[i];
            if (c.game_id != st.game_id) continue;   // made in the game before: the host skips it too
            if (c.kind == C_CHANGE) session_apply_from(c.c, s_slot);
            else if (c.kind == C_UNDO) session_undo_from(s_slot);
        }
    }

    // Our share of the players. Picked players another board had first are gone.
    uint8_t mine = r.slot[sl].mask;
    const bool current = r.slot[sl].want == s_want && (s_want != LINK_W_MANUAL || r.slot[sl].asked == s_want_mask);
    if (current && s_want == LINK_W_MANUAL) {
        const uint8_t here = s_want_mask & (uint8_t)((1 << st.num_players) - 1);
        if (!here) {   // a smaller game without any of them: back to sharing the players out
            s_want = LINK_W_AUTO;
            s_want_mask = 0;
            save_role(LINK_ROLE_CLIENT);
            send_hello();
        } else if (mine != here) {
            s_events |= LINK_EV_SEAT_LOST;
            s_want_mask = mine;
            if (!mine) s_want = LINK_W_CENTER;
            save_role(LINK_ROLE_CLIENT);
        }
    }
    if (r.started && current) show_share(mine);   // the game is on: show our players
    bool waiting = !r.started;   // the host hasn't started the game yet
    if (waiting != s_waiting) { s_waiting = waiting; s_events |= LINK_EV_STATUS; }
    if (first || set.turns != r.turns) {
        set.turns = r.turns;
        session_settings_dirty();
        session_save_now();
    }
    if (!same || rebuild) s_events |= rebuild ? (LINK_EV_REBUILD | LINK_EV_STATE) : LINK_EV_STATE;
    set_status(LinkStatus::Linked);
}

static void client_copy_part(const uint8_t *pkt, int len)
{
    const CopyHdr *ch = (const CopyHdr *)pkt;
    if (ch->parts != COPY_PARTS) { misfit_copy(); return; }   // other firmware version
    if (ch->part >= COPY_PARTS) return;
    if (ch->copy_id != s_buf_id) { s_buf_id = ch->copy_id; s_buf_have = 0; }
    int n = len - (int)sizeof(CopyHdr);
    int at = ch->part * CHUNK;
    if (n <= 0 || at + n > COPY_SIZE) return;
    memcpy(s_buf + at, pkt + sizeof(CopyHdr), n);
    s_buf_have |= (uint16_t)(1 << ch->part);
    if (s_buf_have == (uint16_t)((1 << COPY_PARTS) - 1)) {
        s_buf_have = 0;
        client_copy_done();
    }
}

static void client_pick(const Pick &p)
{
    if (p.id == s_pick.id || p.players < 2 || p.players > MAX_PLAYERS || p.target >= p.players || !p.steps) return;
    s_pick.id = p.id;
    s_pick.start_ms = now() - p.at;
    s_pick.players = p.players;
    s_pick.target = p.target;
    s_pick.steps = p.steps;
    s_pick.by = p.by;
    s_events |= LINK_EV_PICK;
}

static void client_tick()
{
    uint32_t t = now();
    if (s_status == LinkStatus::Linked && t - s_host_seen > HOST_LOST_MS) set_status(LinkStatus::Lost);
    // Host quiet: it may be on another channel now. Try them all for a while,
    // then rest (Wi-Fi can come back meanwhile) and try again without Wi-Fi.
    uint32_t quiet = t - s_host_seen;
    bool wifi = wlan_status() == WlanStatus::Connected;
    uint32_t from = s_status == LinkStatus::Joining ? 1500 : wifi ? 8000 : HOST_LOST_MS;
    s_hopping = s_status != LinkStatus::Linked && quiet > from && !(wifi && quiet > from + SEEK_MS) &&
                (quiet - from) % (SEEK_MS + SEEK_REST_MS) < SEEK_MS;
    if (s_hopping) { hop(); return; }
    tune();
    uint32_t every = s_status == LinkStatus::Linked ? HELLO_MS : JOIN_HELLO_MS;
    if (t - s_last_hello >= every) send_hello();
    if (s_pending_n && s_status == LinkStatus::Linked && t - s_last_resend >= RESEND_MS) resend();
}

// ---------------------------------------------------------------- searching

static void found_beacon(const Beacon &b)
{
    int i = 0;
    while (i < s_found_n && s_found[i].code != b.h.code) i++;
    if (i == s_found_n) {
        if (s_found_n == 8) return;
        s_found_n++;
        memset(&s_found[i], 0, sizeof s_found[i]);
        s_events |= LINK_EV_FOUND;
    }
    LinkGame &f = s_found[i];
    LinkGame old = f;
    f.code = b.h.code;
    f.channel = b.h.channel;
    f.format = b.format;
    f.num_players = b.num_players;
    f.start_life = b.start_life;
    f.seats_taken = b.seats_taken;
    f.boards = b.boards;
    memcpy(f.host_name, b.host_name, NAME_LEN);
    f.host_name[NAME_LEN - 1] = 0;
    memcpy(f.names, b.names, sizeof(f.names));
    for (int k = 0; k < MAX_PLAYERS; k++) f.names[k][NAME_LEN - 1] = 0;
    memcpy(f.colors, b.colors, sizeof(f.colors));
    memcpy(f.life, b.life, sizeof(f.life));
    f.seen_ms = now();
    old.seen_ms = f.seen_ms;
    if (memcmp(&old, &f, sizeof(f))) s_events |= LINK_EV_FOUND;
}

static void search_tick()
{
    uint32_t t = now();
    for (int i = 0; i < s_found_n; i++)
        if (t - s_found[i].seen_ms > FOUND_GONE_MS) {
            s_found[i] = s_found[--s_found_n];
            i--;
            s_events |= LINK_EV_FOUND;
        }
    // On Wi-Fi: first look on this channel only (the usual case, everyone on
    // the same router), so the connection can stay up.
    uint32_t on = t - s_search_start;
    s_hopping = !(s_search_wifi && (on < 2000 || (s_found_n && on < 10000)));
    if (s_hopping) { s_search_wifi = false; hop(); }
    else if ((int32_t)(t - s_hop_at) >= 0) { send_probe(); s_hop_at = t + PROBE_MS; }
}

// ---------------------------------------------------------------- public

static void reset_all()
{
    memset(s_added_for, 0, sizeof s_added_for);
    memset(s_split_ids, 0, sizeof s_split_ids);
    s_split_until = 0;
    memset(&s_roster, 0, sizeof(s_roster));
    memset(s_seen, 0, sizeof(s_seen));
    s_pending_n = 0;
    s_seq = s_acked = 0;
    s_copy_id = (uint16_t)storage_random();   // not one a board has parts of from before a restart
    s_copy_sum = 0;
    s_fresh = true;
    s_buf_have = 0;
    s_slot = 0;
    s_host_id = 0;
    s_found_n = 0;
    memset(&s_pick, 0, sizeof s_pick);
    s_pick_len = 0;
    s_result_left = 0;
    memset(s_away, 0, sizeof s_away);
    memset(s_gone, 0, sizeof s_gone);
    s_new_slots = s_away_left = 0;
    s_host_left = s_kicked = false;
    memset(s_kicked_id, 0, sizeof s_kicked_id);
    memset(s_held, 0, sizeof s_held);
    memset(s_let_in, 0, sizeof s_let_in);
    memset(s_wifi_on, 0, sizeof s_wifi_on);
    memset(s_heard, 0, sizeof s_heard);
    s_misfit = false;
    s_refused_at = 0;
    memset(s_wifi_want, 0, sizeof s_wifi_want);
}

void link_init()
{
    const Settings &st = session_settings();
    if (st.link_off) { s_events |= LINK_EV_STATUS; return; }
    if (st.link_role == LINK_ROLE_HOST && st.link_code) {   // pick up after a restart
        s_code = st.link_code;
        s_want = st.link_want;
        s_want_mask = st.link_mask;
        if (radio_on()) {
            reset_all();
            s_survey_want = true;
            s_roster.started = 1;   // the game was on: boards that come back go straight in
            s_split_until = (now() + SPLIT_BACK_MS) | 1;
            set_status(LinkStatus::Hosting);
            s_dirty = true;
        }
    } else if (st.link_role == LINK_ROLE_CLIENT && st.link_code) {
        link_join(st.link_code, st.link_want, st.link_mask);
    }
    s_events |= LINK_EV_STATUS;
}

void link_host_start()
{
    if (!radio_on()) return;
    reset_all();
    s_survey_want = true;
    s_code = (uint8_t)(10 + storage_random() % 90);
    s_want = LINK_W_AUTO;
    s_want_mask = 0;
    s_have_mask = 0xFF;
    s_roster.started = 0;   // boards wait in the lobby until Start game
    s_lobby_open = true;
    // This board's changes keep mark 0; joined boards get 1..7.
    memset(session_game().raw_origins(), 0, HISTORY_LEN);
    set_status(LinkStatus::Hosting);
    roster_host_self();     // the lobby lists this board at once
    split_players();
    s_dirty = true;
    s_last_beacon = now() - BEACON_MS;
    save_role(LINK_ROLE_HOST);
}

void link_search_start()
{
    if (s_status == LinkStatus::Hosting || link_is_client()) return;
    if (!radio_on()) return;
    s_found_n = 0;
    s_search_start = s_hop_at = now();
    s_search_wifi = wlan_status() == WlanStatus::Connected;
    s_hopping = !s_search_wifi;
    set_status(LinkStatus::Searching);
}

void link_join(uint8_t code, uint8_t want, uint8_t mask)
{
    if (!radio_on()) return;
    for (int i = 0; i < s_found_n; i++) if (s_found[i].code == code) s_ch = s_found[i].channel;
    s_hopping = false;
    reset_all();
    s_code = code;
    s_waiting = true;
    s_want = want > LINK_W_MANUAL ? LINK_W_AUTO : want;
    s_want_mask = s_want == LINK_W_MANUAL ? mask : 0;
    s_have_mask = 0xFF;
    s_host_seen = now();
    s_last_hello = 0;
    set_status(LinkStatus::Joining);
    save_role(LINK_ROLE_CLIENT);
    send_hello();
}

void link_take_over()
{
    if (!link_is_client()) return;
    uint8_t code = s_code;
    // Our marks become the host's mark 0; the others' changes can no longer be undone from their boards.
    uint8_t *o = session_game().raw_origins();
    for (int i = 0; i < HISTORY_LEN; i++) o[i] = o[i] == s_slot ? 0 : 0xFE;
    uint32_t ids[LINK_MAX_BOARDS];       // they come back, the old host maybe too
    for (int i = 0; i < LINK_MAX_BOARDS; i++) ids[i] = s_roster.slot[i].id;
    reset_all();
    s_code = code;
    s_hopping = false;
    s_have_mask = 0xFF;
    s_roster.started = 1;
    set_status(LinkStatus::Hosting);
    for (uint32_t id : ids) split_add(id);
    s_dirty = true;
    s_last_beacon = now() - BEACON_MS;
    save_role(LINK_ROLE_HOST);
    s_took_at = now() | 1;
}

// Two boards took over at the same moment: the one with the higher id joins the other.
static void yield_to(const Beacon &b)
{
    if (!s_took_at || now() - s_took_at > TOOK_MS || b.h.from > s_id || b.game_id != session_game().state().game_id) return;
    const uint8_t code = s_code;
    reset_all();
    s_code = code;
    s_ch = b.h.channel;
    s_hopping = false;
    s_waiting = true;
    s_have_mask = 0xFF;
    s_host_seen = now();
    s_last_hello = 0;
    set_status(LinkStatus::Joining);
    save_role(LINK_ROLE_CLIENT);
    send_hello();
}

void link_end_table()
{
    if (s_status == LinkStatus::Hosting && s_radio) {
        Hdr h;
        hdr(h, P_END);
        for (int i = 0; i < 4; i++) link_hw_send(&h, sizeof h);   // a board that misses all of them shows "Host lost"
        link_hw_flush();
    }
    link_stop();
}

void link_stop()
{
    const bool was = s_status == LinkStatus::Hosting || link_is_client();
    if (s_radio && s_status != LinkStatus::Off && s_status != LinkStatus::Searching) {
        Hdr h;
        hdr(h, P_BYE);
        for (int i = 0; i < 3; i++) link_hw_send(&h, sizeof(h));   // a table that misses it waits 10 s for this board
        link_hw_flush();
    }
    end_survey();
    radio_off();
    reset_all();
    s_code = 0;
    s_lobby_open = false;
    s_want = LINK_W_AUTO;
    s_want_mask = 0;
    s_have_mask = 0xFF;
    memset(session_game().raw_origins(), 0, HISTORY_LEN);   // every change is this board's again
    if (was && session_settings().view != (uint8_t)ViewMode::Table) {   // on its own again: everyone, not just its share
        session_settings().view = (uint8_t)ViewMode::Table;
        session_settings_dirty();
        s_events |= LINK_EV_REBUILD;
    }
    set_status(LinkStatus::Off);
    save_role(LINK_ROLE_NONE);
}

void link_tick()
{
    if (!s_radio) return;
    uint8_t pkt[PKT_MAX];
    int len;
    while ((len = link_hw_recv(pkt, sizeof(pkt))) > 0) {
        if (len < (int)sizeof(Hdr)) continue;
        const Hdr *h = (const Hdr *)pkt;
        if (h->magic != MAGIC || (h->version != VERSION && h->type != P_VERSION) || h->from == s_id) continue;
        if (h->type == P_VERSION) {
            if (len >= (int)sizeof(Ver) && (s_status == LinkStatus::Searching || h->code == s_code)) hear_version(*(const Ver *)pkt);
            continue;
        }
        if (s_status == LinkStatus::Searching) {
            if (h->type == P_BEACON && len >= (int)sizeof(Beacon)) found_beacon(*(const Beacon *)pkt);
            continue;
        }
        if (s_status == LinkStatus::Hosting && h->type == P_PROBE && (!h->code || h->code == s_code)) {
            if (now() - s_last_beacon > 60) send_beacon();   // someone looks for a table on this channel
            continue;
        }
        if (h->code != s_code) continue;
        if (h->type == P_RESULT) {
            if (len < (int)sizeof(Result) || !s_roster.started) continue;
            bool known = false;
            for (const Seat &st : s_roster.slot) known |= st.id == h->from;
            const Result r = *(const Result *)pkt;
            if (known) people::record_from_link(r.game_id, r.winners);
            continue;
        }
        if (s_status == LinkStatus::Hosting) {
            if (h->type == P_HELLO && len >= (int)sizeof(Hello)) host_hello(*(const Hello *)pkt);
            else if (h->type == P_CMD && len >= (int)sizeof(Cmd)) host_cmd(*(const Cmd *)pkt);
            else if (h->type == P_BYE) {
                int sl = slot_of(h->from);
                if (sl > 0) board_out(sl, LinkAway::Left);
                held_drop(h->from);
                for (uint32_t &id : s_kicked_id) if (id == h->from) id = 0;   // it has left: it may join again
            } else if (h->type == P_BEACON && len >= (int)sizeof(Beacon)) yield_to(*(const Beacon *)pkt);
        } else if (link_is_client()) {
            if (h->type == P_PICK && len >= (int)sizeof(Pick)) {
                if (h->from == s_host_id) client_pick(*(const Pick *)pkt);
            } else if (h->type == P_KICK && len >= (int)sizeof(Kick)) {
                if (h->from == s_host_id && ((const Kick *)pkt)->id == s_id) s_kicked = true;
            } else if (h->type == P_END) {
                if (h->from == s_host_id) s_events |= LINK_EV_ENDED;
            } else if (h->type == P_BYE) {
                if (h->from == s_host_id && s_status == LinkStatus::Linked) { s_host_left = true; set_status(LinkStatus::Lost); }
            } else if (h->type == P_AWAY && len >= (int)sizeof(Away)) {
                if (h->from != s_host_id) continue;
                memcpy(s_away, ((const Away *)pkt)->player, sizeof s_away);
                s_away_at = now();
            } else if (h->type == P_MOVE && len >= (int)sizeof(Move)) {
                s_ch = ((const Move *)pkt)->to;
                s_host_seen = now();
            } else if (h->type == P_BEACON || h->type == P_COPY) {
                s_ch = h->channel;
                s_hopping = false;
                if (s_host_id != h->from) { s_host_id = h->from; s_buf_have = 0; }   // a new host (took over)
                s_host_seen = now();
                s_host_left = false;
                if (s_status == LinkStatus::Lost) set_status(LinkStatus::Linked);
                if (h->type == P_COPY) client_copy_part(pkt, len);
            }
        }
    }
    if (s_result_left && !s_hopping && now() - s_last_result >= RESULT_MS) send_result();
    if (s_refused_at && now() - s_refused_at > REFUSED_MS) { s_refused_at = 0; s_events |= LINK_EV_STATUS; }
    switch (s_status) {
    case LinkStatus::Hosting:   host_tick(); break;
    case LinkStatus::Searching: search_tick(); break;
    case LinkStatus::Joining: case LinkStatus::Linked: case LinkStatus::Lost: client_tick(); break;
    default: break;
    }
}

LinkStatus link_status() { return s_status; }
bool link_is_client()
{
    return s_status == LinkStatus::Joining || s_status == LinkStatus::Linked || s_status == LinkStatus::Lost;
}
uint8_t link_code() { return s_status == LinkStatus::Off || s_status == LinkStatus::Searching ? 0 : s_code; }

int link_boards()
{
    if (s_status == LinkStatus::Off || s_status == LinkStatus::Searching) return 1;
    int n = 0;
    for (int i = 0; i < LINK_MAX_BOARDS; i++) if (s_roster.slot[i].id) n++;
    if (s_status == LinkStatus::Hosting && !s_roster.slot[0].id) n++;   // the host itself before its first copy
    return n;
}

int link_board_count()
{
    int n = 0;
    for (int i = 0; i < LINK_MAX_BOARDS; i++) if (s_roster.slot[i].id) n++;
    return n;
}

bool link_board(int i, LinkBoard *out)
{
    for (int k = 0; k < LINK_MAX_BOARDS; k++) {
        if (!s_roster.slot[k].id) continue;
        if (i-- == 0) {
            out->self = s_roster.slot[k].id == s_id;
            out->host = k == 0;
            out->want = s_roster.slot[k].want;
            out->mask = s_roster.slot[k].mask;
            out->number = (uint8_t)(k + 1);
            out->id = s_roster.slot[k].id;
            out->player = (int8_t)owner_of(k);
            copy_name(out->name, s_roster.slot[k].name);
            out->seated = s_roster.started;
            return true;
        }
    }
    return false;
}

uint8_t link_want() { return s_want; }

LinkAway link_host_away()
{
    if (s_status != LinkStatus::Lost) return LinkAway::No;
    return s_host_left ? LinkAway::Left : now() - s_host_seen > BOARD_GONE_MS ? LinkAway::Gone : LinkAway::Quiet;
}

LinkAway link_away(int player)
{
    if (player < 0 || player >= MAX_PLAYERS || !s_roster.started) return LinkAway::No;
    if (s_status == LinkStatus::Lost) {       // without the host, nobody on another board can be reached
        for (int i = 0; i < LINK_MAX_BOARDS; i++)
            if (i != s_slot && s_roster.slot[i].id && (s_roster.slot[i].mask & all_players() & (1 << player)))
                return i && link_host_away() == LinkAway::Left ? LinkAway::Gone : link_host_away();
        return LinkAway::No;
    }
    if (s_status != LinkStatus::Hosting && !(s_status == LinkStatus::Linked && now() - s_away_at < HOST_LOST_MS)) return LinkAway::No;
    return s_away[player] <= (uint8_t)LinkAway::Left ? (LinkAway)s_away[player] : LinkAway::No;
}

// ---------------------------------------------------------------- host lobby

bool link_started() { return s_roster.started; }
// Host lost in the middle of a game: not waiting, the game stays on the screen (Sync offers "Host it here").
bool link_waiting() { return link_is_client() && (s_waiting || (s_status != LinkStatus::Linked && s_status != LinkStatus::Lost)); }
uint8_t link_my_number()
{
    if (s_status == LinkStatus::Hosting) return 1;
    return s_slot ? (uint8_t)(s_slot + 1) : 0;
}

void link_lobby_open(bool open) { s_lobby_open = open; }

void link_lobby_start()
{
    if (s_status != LinkStatus::Hosting) return;
    s_roster.started = 1;
    split_everyone();
    s_lobby_open = false;
    s_dirty = true;
    s_events |= LINK_EV_STATUS;
}

void link_share_out()
{
    if (s_status != LinkStatus::Hosting) return;
    for (const Held &h : s_held) link_admit(h.id);
    split_everyone();
    split_players();
    s_dirty = true;
    s_events |= LINK_EV_STATUS;
}

void link_kick(uint32_t board)
{
    const int sl = slot_of(board);
    bool here = sl > 0;
    for (const Held &h : s_held) here |= h.id == board;
    if (s_status != LinkStatus::Hosting || !board || !here) return;
    held_drop(board);
    for (uint32_t &id : s_let_in) if (id == board) id = 0;        // the host is asked again if it comes back
    for (uint32_t &id : s_split_ids) if (id == board) id = 0;
    int k = 0;
    while (k < LINK_MAX_BOARDS - 1 && s_kicked_id[k]) k++;
    s_kicked_id[k] = board;
    s_kicked_at[k] = now();
    for (int i = 0; i < 3; i++) send_kick(board);   // and again each time it asks for a seat
    if (sl > 0) s_roster.slot[sl].id = 0;
    s_dirty = true;
    s_events |= LINK_EV_STATUS;
}

bool link_kicked() { const bool k = s_kicked; s_kicked = false; return k; }

bool link_add_player(uint32_t board)
{
    if (s_status != LinkStatus::Hosting || !session_add_player()) return false;
    link_admit(board);
    const int p = session_game().num_players() - 1;
    s_added_for[p] = board;
    s_added_moved &= (uint8_t)~(1 << p);
    split_players();
    s_events |= LINK_EV_STATUS | LINK_EV_REBUILD;
    return true;
}

void link_set_players(uint8_t want, uint8_t mask)
{
    s_want = want > LINK_W_MANUAL ? LINK_W_AUTO : want;
    s_want_mask = s_want == LINK_W_MANUAL ? mask : 0;
    s_have_mask = 0xFF;
    if (s_status == LinkStatus::Hosting) { roster_host_self(); if (s_want == LINK_W_AUTO) split_everyone(); split_players(); s_dirty = true; save_role(LINK_ROLE_HOST); }
    else if (link_is_client()) { save_role(LINK_ROLE_CLIENT); send_hello(); }
    s_events |= LINK_EV_STATUS;
}

void link_auto_split() { link_set_players(LINK_W_AUTO, 0); }

void link_pause(bool on)
{
    static bool was = false;
    if (on) {
        if (!s_radio) return;
        was = true;
        end_survey();
        radio_off();
    } else if (was) {
        was = false;
        uint8_t ch = s_ch;
        if (!radio_on()) return;
        if (wlan_status() != WlanStatus::Connected) s_ch = ch;   // the table was here
        s_host_seen = now();
        s_dirty = true;
    }
}

bool link_enabled() { return !session_settings().link_off; }

void link_enable(bool on)
{
    if (!on) link_stop();   // also turns the radio off
    session_settings().link_off = on ? 0 : 1;
    session_settings_dirty();
    session_save_now();
    s_events |= LINK_EV_STATUS;
}

void link_name_changed()
{
    if (s_status == LinkStatus::Hosting) s_dirty = true;   // names are worked out on the next tick
    else if (link_is_client()) send_hello();
}

// ---------------------------------------------------------------- who goes first

const LinkPick &link_pick() { return s_pick; }
uint8_t link_pick_asker() { return s_pick_asker; }

bool link_ask_pick()
{
    if (s_status != LinkStatus::Linked) return false;
    Cmd p{};
    p.kind = C_PICK;
    queue(p);
    return true;
}

void link_share_pick(const LinkPick &p, uint32_t length_ms)
{
    s_pick = p;
    s_pick_len = 0;
    if (s_status != LinkStatus::Hosting) return;
    s_pick_len = length_ms;
    if (s_radio) send_pick();
}

void link_share_result(uint8_t winners)
{
    if (!s_radio || (s_status != LinkStatus::Hosting && s_status != LinkStatus::Linked)) return;
    s_result = Result{};
    s_result.game_id = session_game().state().game_id;
    s_result.winners = winners;
    s_result_left = 10;
    for (int i = 0; i < 3; i++) send_result();   // a new game may follow at once
}

int link_found_count() { return s_found_n; }
const LinkGame *link_found(int i) { return i >= 0 && i < s_found_n ? &s_found[i] : nullptr; }
uint8_t link_origin() { return link_is_client() ? s_slot : 0; }

uint8_t link_take_events()
{
    uint8_t e = s_events;
    s_events = 0;
    return e;
}

// ---------------------------------------------------------------- session hooks

void link_on_change(const Change &c)
{
    if (s_status == LinkStatus::Hosting) { s_dirty = true; return; }
    if (!link_is_client()) return;
    Cmd p{};
    p.kind = C_CHANGE;
    p.c = c;
    queue(p);
}

void link_on_undo()
{
    if (s_status == LinkStatus::Hosting) { s_dirty = true; return; }
    if (!link_is_client()) return;
    Cmd p{};
    p.kind = C_UNDO;
    queue(p);
}

void link_on_new_game(const Setup &su, uint8_t players)
{
    Cmd p{};
    p.kind = C_NEW_GAME;
    p.a = pack_setup(su);
    p.b = (uint8_t)(players | (su.open_roles ? 0x40 : 0) | (su.roles ? 0x80 : 0));
    p.life = su.life;
    p.c.source = (uint8_t)(su.planes | (su.bounty ? BOUNTY_BIT : 0));
    p.c.player = su.schemes;
    p.c.stat = (uint8_t)(su.arch | su.mate << 4);
    p.c.delta = su.arch_life;
    queue(p);
}

void link_on_match(uint8_t step, uint8_t arg)
{
    Cmd p{};
    p.kind = C_MATCH;
    p.a = step;
    p.b = arg;
    queue(p);
}

void link_on_restart()
{
    Cmd p{};
    p.kind = C_RESTART;
    queue(p);
}

void link_on_rule(bool on)
{
    if (s_status == LinkStatus::Hosting) { s_dirty = true; return; }
    if (!link_is_client()) return;
    Cmd p{};
    p.kind = C_RULE;
    p.a = on;
    queue(p);
}

void link_on_settings()
{
    if (s_status == LinkStatus::Hosting) { s_dirty = true; return; }
    if (!link_is_client()) return;
    // A view or "This device is" picked here (Change view) just changes this board's screen; the host seats players.
    const Settings &set = session_settings();
    if (set.turns == s_roster.turns) return;
    Cmd p{};
    p.kind = C_TURNS;
    p.a = session_settings().turns;
    s_roster.turns = p.a;   // don't send it again
    queue(p);
}

void link_on_host_change()
{
    if (s_status == LinkStatus::Hosting) s_dirty = true;
}
