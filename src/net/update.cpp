// Firmware updates: see update.h for the idea.
//
// On GitHub, every release has two files: firmware.bin, and update.txt, made by
// tools/make_update.py:
//   01.28.00                      version
//   3315056                       size of firmware.bin in bytes
//   5f0c...                       its SHA-256
//   Pause the turn timer          what's new, one line per change
//   ...
// The release's tag is "v" + the version.
#include "update.h"
#include "link.h"
#include "wlan.h"
#include "../game/people.h"
#include "../game/session.h"
#include "../game/storage.h"
#include "../version.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr char INFO_URL[] = APP_REPO "/releases/latest/download/update.txt";
static constexpr char FILE_URL[] = APP_REPO "/releases/download/v%s/firmware.bin";
// Network of a sharing board: "LifeCounter-01.27.00-Mike". The password only
// keeps phones from wandering in; every board knows it. The 4 digit code is
// checked by the sharing board (update_hw.cpp).
static constexpr char SHARE_NAME[] = "LifeCounter-";
static constexpr char SHARE_PASS[] = "mtg-life-counter";
static constexpr uint32_t MIN_SIZE = 200000, MAX_SIZE = 0x640000;   // an app slot in default_16MB.csv
static constexpr uint32_t JOIN_MS = 12000, RESTART_MS = 1500, SHARE_MAX_MS = 15 * 60000;
static constexpr int      JOIN_TRIES = 3, SCANS_MISSED = 3;
// A lost download from GitHub: this many tries in a row that bring nothing new,
// and this long without Wi-Fi.
static constexpr int      RETRIES = 5;
static constexpr uint32_t RETRY_MS = 2000, WIFI_WAIT_MS = 60000;

enum class Want : uint8_t { None, Info, Url, Peer, Share };   // the job running or to be started
static Want         s_want = Want::None;
static bool         s_running = false;     // its job runs (else it still has to start)
static UpdateStatus s_status = UpdateStatus::Idle, s_before;   // s_before: back to this when cancelled
static uint32_t     s_at;                  // when this step began

static char     s_version[12], s_notes[1200];
static uint32_t s_size;
static uint8_t  s_sha[32];
static bool     s_same, s_none;
static UpdErr   s_err = UpdErr::None;

// Looking by itself (update_news_tick)
static constexpr uint32_t NEWS_SETTLE_MS = 4000, NEWS_AGAIN_MS = 15 * 60000, NEWS_EVERY_MS = 24 * 3600000;
static bool     s_quiet = false;           // the Info job is one of these
static char     s_news[12];                // saved, so it is known right after a restart
static uint32_t s_news_at;                 // the next one, if s_news_set
static bool     s_news_set = false;
static void     quiet_ended(bool ok);

static int      s_retries, s_reached;      // tries since the download last got further, and how far that was
static uint32_t s_retry_at, s_lost_at;
static bool     s_alone = false;           // the link is paused, so it can't take Wi-Fi away from a download

static bool     s_radio = false;           // Wi-Fi and the link are paused, the radio is ours
static bool     s_search = false, s_scanning = false;
static uint32_t s_scan_at;
struct Peer { UpdatePeer p; uint8_t channel, bssid[6], missed; };
static Peer     s_peers[PEERS_MAX];
static int      s_peers_n = 0;
static Peer     s_from;                    // the board being installed from
static bool     s_from_peer = false;       // what update_start() tries again
static int      s_join = 0;                // tries so far (0 = not begun)

static ShareStatus s_share = ShareStatus::Off;
static char     s_code[5], s_typed[5], s_name[12];

static bool installing()
{
    return s_status == UpdateStatus::Connecting || s_status == UpdateStatus::Downloading || s_status == UpdateStatus::Retrying ||
           s_status == UpdateStatus::Restarting;
}

static uint32_t now() { return storage_millis(); }

// "01.27.00" as one number, -1 if it isn't a version.
static int version_num(const char *v)
{
    int n = 0;
    for (int i = 0; i < 8; i++) {
        if (i % 3 == 2) { if (v[i] != '.') return -1; }
        else if (v[i] < '0' || v[i] > '9') return -1;
        else n = n * 10 + (v[i] - '0');
    }
    return v[8] ? -1 : n;
}

static int compare(const char *v)
{
    int a = version_num(v), b = version_num(APP_VERSION);
    return a > b ? 1 : a == b ? 0 : -1;
}

// ---------------------------------------------------------------- update.txt

// Next line of the file, without \r\n; false at the end.
static bool next_line(const char *&p, char *out, int max)
{
    if (!*p) return false;
    int len = (int)strcspn(p, "\n"), n = len;
    if (n && p[n - 1] == '\r') n--;
    snprintf(out, max, "%.*s", n, p);
    p += len;
    if (*p) p++;
    return true;
}

static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static bool read_info(const char *p)
{
    char l[100];
    if (!next_line(p, l, sizeof l) || version_num(l) < 0) return false;
    strcpy(s_version, l);
    if (!next_line(p, l, sizeof l)) return false;
    char *end;
    unsigned long size = strtoul(l, &end, 10);
    if (*end || size < MIN_SIZE || size > MAX_SIZE) return false;
    s_size = (uint32_t)size;
    if (!next_line(p, l, sizeof l) || strlen(l) != 64) return false;
    for (int i = 0; i < 32; i++) {
        int a = hex(l[i * 2]), b = hex(l[i * 2 + 1]);
        if (a < 0 || b < 0) return false;
        s_sha[i] = (uint8_t)(a << 4 | b);
    }
    snprintf(s_notes, sizeof s_notes, "%s", p);
    return true;
}

// ---------------------------------------------------------------- the radio

// The radio stays on during both changes: starting it anew needs a big piece of
// the internal memory, which may not be free in one piece any more.
static void take_radio()
{
    if (s_radio) return;
    wlan_hw_radio(WLAN_R_UPDATE, true);
    link_pause(true);
    wlan_pause(true);
    s_radio = true;
}

static bool online() { return wlan_status() == WlanStatus::Connected; }

// For a download from GitHub: Wi-Fi stays, but the linked table has to wait.
static void alone(bool on)
{
    if (on == s_alone) return;
    s_alone = on;
    if (on) wlan_hw_radio(WLAN_R_UPDATE, true);   // also keeps the radio awake
    link_pause(on);
    if (!on) wlan_hw_radio(WLAN_R_UPDATE, false);
}

static void stop_scan()
{
    if (s_scanning) wlan_hw_scan_free();
    s_scanning = false;
}

static void give_radio()
{
    if (!s_radio) return;
    stop_scan();
    wlan_hw_disconnect();
    s_radio = false;
    wlan_pause(false);
    link_pause(false);
    wlan_tick();                           // Wi-Fi takes the radio back, if it is on
    wlan_hw_radio(WLAN_R_UPDATE, false);
}

// ---------------------------------------------------------------- boards sharing

static void peers_tick()
{
    if (!s_scanning) {
        if ((int32_t)(now() - s_scan_at) < 0) return;
        s_scanning = wlan_hw_radio(WLAN_R_UPDATE, true) && wlan_hw_scan_start(0);
        s_scan_at = now() + 2000;          // when it could not start
        return;
    }
    int n = wlan_hw_scan_poll();
    if (n == -1) return;
    for (int i = 0; i < s_peers_n; i++) s_peers[i].missed++;
    WlanNet w;
    constexpr int NAME = sizeof SHARE_NAME - 1;
    for (int i = 0; i < n; i++) {
        if (!wlan_hw_scan_get(i, &w) || strncmp(w.ssid, SHARE_NAME, NAME)) continue;
        const char *c = w.ssid + NAME;
        char v[9];
        snprintf(v, sizeof v, "%s", c);
        if (version_num(v) < 0 || c[8] != '-' || !c[9]) continue;
        int k = 0;
        while (k < s_peers_n && memcmp(s_peers[k].bssid, w.bssid, 6)) k++;
        if (k == PEERS_MAX) continue;
        if (k == s_peers_n) s_peers_n++;
        Peer &q = s_peers[k];
        snprintf(q.p.name, sizeof q.p.name, "%s", c + 9);
        strcpy(q.p.version, v);
        q.p.cmp = (int8_t)compare(v);
        q.channel = w.channel;
        memcpy(q.bssid, w.bssid, 6);
        q.missed = 0;
    }
    int k = 0;
    for (int i = 0; i < s_peers_n; i++) if (s_peers[i].missed < SCANS_MISSED) s_peers[k++] = s_peers[i];
    s_peers_n = k;
    stop_scan();
    s_scan_at = now() + 500;
}

// Joining the sharing board's network; true once connected.
static bool join_tick()
{
    WlanHw st = s_join ? wlan_hw_state() : WlanHw::Lost;
    if (st == WlanHw::Connected) return true;
    if (st == WlanHw::Working && now() - s_at < JOIN_MS) return false;
    if (s_join == JOIN_TRIES) {
        wlan_hw_disconnect();
        s_want = Want::None;
        s_status = UpdateStatus::Failed;
        s_err = UpdErr::NoBoard;
        return false;
    }
    if (s_join && now() - s_at < 1000) return false;   // lost at once: a short breath
    if (s_join) wlan_hw_disconnect();
    s_join++;
    s_at = now();
    char ssid[WLAN_SSID_LEN];
    snprintf(ssid, sizeof ssid, "%s%s-%s", SHARE_NAME, s_from.p.version, s_from.p.name);
    if (wlan_hw_radio(WLAN_R_UPDATE, true)) wlan_hw_connect(ssid, SHARE_PASS, s_from.channel, s_from.bssid);
    return false;
}

// ---------------------------------------------------------------- jobs

static void begin_job()
{
    char buf[160];
    switch (s_want) {
    case Want::Info:
        s_running = update_hw_info(INFO_URL);
        break;
    case Want::Url:
        alone(true);
        snprintf(buf, sizeof buf, FILE_URL, s_version);
        s_running = update_hw_install_url(buf, s_size, s_sha);
        break;
    case Want::Peer:
        if (!join_tick()) return;
        s_running = update_hw_install_peer(s_from.p.version, s_typed);
        break;
    case Want::Share: {
        static const uint8_t CH[3] = {1, 6, 11};
        snprintf(buf, sizeof buf, "%s%s-%s", SHARE_NAME, APP_VERSION, s_name);
        s_running = update_hw_share(buf, SHARE_PASS, CH[storage_random() % 3], APP_VERSION, s_code);
        s_at = now();
        break;
    }
    default: return;
    }
    if (s_running) return;
    if (s_quiet) { s_want = Want::None; quiet_ended(false); return; }
    if (s_want == Want::Share) s_share = ShareStatus::Failed;   // could not even start
    else s_status = s_want == Want::Info ? UpdateStatus::CheckFailed : UpdateStatus::Failed;
    s_err = UpdErr::Memory;
    s_want = Want::None;
}

// A download that lost its connection. True: it is tried again.
static bool retry()
{
    if (s_err != UpdErr::Stalled && s_err != UpdErr::NoInternet && s_err != UpdErr::Busy && s_err != UpdErr::WifiLost) return false;
    if (update_hw_percent() > s_reached) { s_reached = update_hw_percent(); s_retries = 0; }
    if (++s_retries > RETRIES) return false;
    s_status = UpdateStatus::Retrying;
    s_lost_at = now();
    s_retry_at = now() + RETRY_MS * s_retries;
    return true;
}

static void retry_tick()
{
    if (!online()) {
        s_err = UpdErr::WifiLost;
        if (now() - s_lost_at > WIFI_WAIT_MS) s_status = UpdateStatus::Failed;
        else if ((int32_t)(now() + RETRY_MS - s_retry_at) > 0) s_retry_at = now() + RETRY_MS;   // let it settle once it is back
    } else if ((int32_t)(now() - s_retry_at) >= 0) {
        s_status = UpdateStatus::Downloading;
        s_want = Want::Url;
    }
}

static void news_next(uint32_t ms) { s_news_at = now() + ms; s_news_set = true; }

// update.txt was read: what it says holds until the next time.
static void news_found()
{
    const char *v = compare(s_version) > 0 ? s_version : "";
    if (strcmp(update_news(), v)) {
        snprintf(s_news, sizeof s_news, "%s", v);
        storage_save(NEWS_KEY, s_news, sizeof s_news);
    }
    news_next(NEWS_EVERY_MS);
}

static void quiet_ended(bool ok)
{
    s_quiet = false;
    if (ok && read_info(update_hw_text())) news_found();
    else news_next(NEWS_AGAIN_MS);
}

static void job_ended(bool ok)
{
    Want w = s_want;
    s_want = Want::None;
    s_running = false;
    if (s_quiet) { quiet_ended(ok); return; }
    s_err = update_hw_error();
    if (!ok && (w == Want::Info || w == Want::Url) && !online() && update_err_resumes(s_err)) s_err = UpdErr::WifiLost;
    switch (w) {
    case Want::Info:
        s_none = update_hw_http() == 404;
        if (ok && !read_info(update_hw_text())) { ok = false; s_err = UpdErr::Busy; }
        if (!ok) { s_status = UpdateStatus::CheckFailed; break; }
        s_same = compare(s_version) == 0;
        news_found();
        s_status = compare(s_version) > 0 ? UpdateStatus::Available : UpdateStatus::UpToDate;
        break;
    case Want::Url:
        if (!ok && retry()) break;
        [[fallthrough]];
    case Want::Peer:
        s_status = ok ? UpdateStatus::Restarting : w == Want::Peer && update_hw_http() == 403 ? UpdateStatus::WrongCode : UpdateStatus::Failed;
        s_at = now();
        if (ok) session_save_now();
        break;
    case Want::Share:
        s_share = ok ? ShareStatus::Sent : ShareStatus::Failed;
        update_hw_radio_off();
        give_radio();
        break;
    default: break;
    }
}

// Drops the current job. It may need a moment to end; the next one waits for it.
static void drop_job()
{
    if (s_running) update_hw_stop();
    if (s_want == Want::Peer) wlan_hw_disconnect();
    s_want = Want::None;
    s_running = false;
    if (s_quiet) { s_quiet = false; news_next(NEWS_AGAIN_MS); }
}

void update_tick()
{
    if (s_status == UpdateStatus::Restarting) {
        if (now() - s_at > RESTART_MS) { session_save_now(); storage_restart(); }
        return;
    }
    UpdJob j = update_hw_state();
    if (s_running) {
        if (j == UpdJob::Working) {
            if (s_want == Want::Share) {
                s_share = update_hw_percent() < 0 ? ShareStatus::Waiting : ShareStatus::Sending;
                if (s_share == ShareStatus::Waiting && now() - s_at > SHARE_MAX_MS) update_hw_stop();   // forgotten: save the battery
            }
            if (s_want == Want::Peer && update_hw_percent() >= 0) s_status = UpdateStatus::Downloading;
            return;
        }
        job_ended(j == UpdJob::Done);
        return;
    }
    if (j == UpdJob::Working) return;      // a dropped one is still ending
    if (s_status == UpdateStatus::Retrying) retry_tick();
    if (s_alone && !installing()) alone(false);
    // Here and not in the button's callback: changing the radio needs a lot of stack.
    if (s_search || s_want == Want::Share) take_radio();
    if (s_want != Want::None) { begin_job(); return; }
    if (s_search) { if (s_status != UpdateStatus::WrongCode) peers_tick(); return; }
    if (s_radio && s_share == ShareStatus::Off) { update_hw_radio_off(); give_radio(); }
}

// ---------------------------------------------------------------- public

bool update_busy() { return s_radio || s_alone || (s_want != Want::None && !s_quiet) || installing(); }

void update_news_tick(bool may)
{
    if (!online()) {                       // a new connection: look soon, unless that was done today
        if (!s_news_set || (int32_t)(s_news_at - now()) < (int32_t)NEWS_SETTLE_MS) news_next(NEWS_SETTLE_MS);
        return;
    }
    if (!may || !s_news_set || (int32_t)(now() - s_news_at) < 0) return;
    if (s_status != UpdateStatus::Idle || s_want != Want::None || s_running || s_search || s_radio || s_alone ||
        s_share != ShareStatus::Off || update_hw_state() == UpdJob::Working) return;
    s_quiet = true;
    s_want = Want::Info;
}

const char *update_news()
{
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        if (!storage_load(NEWS_KEY, s_news, sizeof s_news) || compare(s_news) <= 0) s_news[0] = 0;   // updated since
    }
    return s_news;
}

void update_check()
{
    if (s_quiet) s_quiet = false;          // it is looking already: now for the page
    else if (s_want != Want::None || installing()) return;
    s_none = false;
    s_status = UpdateStatus::Checking;
    s_from_peer = false;
    s_want = Want::Info;
}

static void install()
{
    // Right after a wrong code the network is still joined.
    s_join = s_from_peer && s_status == UpdateStatus::WrongCode && wlan_hw_state() == WlanHw::Connected ? 1 : 0;
    s_status = s_from_peer ? UpdateStatus::Connecting : UpdateStatus::Downloading;
    s_want = s_from_peer ? Want::Peer : Want::Url;
    if (s_from_peer) stop_scan();
}

void update_start(bool over)
{
    if (s_want != Want::None || installing()) return;
    if (s_status != UpdateStatus::Failed) {
        if (s_status != UpdateStatus::Available && !update_can_reinstall()) return;
        s_before = s_status;
        s_from_peer = false;
    }
    if (over) update_hw_forget();
    s_retries = 0;
    s_reached = -1;
    install();
}

const UpdatePeer *peers_pick(int i)
{
    if (!s_search || installing() || i < 0 || i >= s_peers_n || s_peers[i].p.cmp < 0) return nullptr;
    s_from = s_peers[i];
    return &s_from.p;
}

void update_from_peer(const char *code)
{
    if (!s_search || s_want != Want::None || installing()) return;
    snprintf(s_typed, sizeof s_typed, "%s", code);
    strcpy(s_version, s_from.p.version);
    s_from_peer = true;
    s_before = UpdateStatus::Idle;
    install();
}

void update_cancel()
{
    if (!installing() || s_status == UpdateStatus::Restarting) return;
    if (s_running && update_hw_state() == UpdJob::Done) return;   // too late: installed
    drop_job();
    update_hw_forget();
    s_status = s_before;
}

void update_leave()
{
    if (s_status == UpdateStatus::Restarting) return;
    if (s_running && installing() && update_hw_state() == UpdJob::Done) return;
    const bool cut = installing();
    if (!s_quiet) drop_job();
    if (cut) update_hw_forget();           // a failed one stays, to go on after a look at the Wi-Fi settings
    s_status = UpdateStatus::Idle;
    s_share = ShareStatus::Off;
    s_search = false;
    s_peers_n = 0;
    stop_scan();
}

UpdateStatus update_status() { return s_status; }
const char *update_version() { return s_version; }
const char *update_notes() { return s_notes; }
uint32_t update_size() { return s_size; }
int  update_percent()
{
    bool shown = (s_running && s_status == UpdateStatus::Downloading) || s_status == UpdateStatus::Retrying || s_status == UpdateStatus::Failed;
    int p = shown ? update_hw_percent() : s_status == UpdateStatus::Downloading ? update_partial() : 0;
    return p < 0 ? 0 : p;
}
UpdErr update_error() { return s_err; }
int  update_partial() { return s_from_peer || !s_size ? 0 : update_hw_partial(s_size, s_sha); }
bool update_waiting() { return s_status == UpdateStatus::Retrying || (s_status == UpdateStatus::Downloading && !s_from_peer && !online()); }
bool update_went_back() { return update_hw_went_back(); }
bool update_can_reinstall() { return s_status == UpdateStatus::UpToDate && s_same; }
bool update_none_published() { return s_none; }

void share_start()
{
    if (s_quiet) drop_job();
    if (s_want != Want::None || installing()) return;
    snprintf(s_code, sizeof s_code, "%04u", (unsigned)(storage_random() % 10000));
    snprintf(s_name, sizeof s_name, "%s", people::device_shown());
    s_share = ShareStatus::Waiting;
    s_want = Want::Share;
}

void share_stop()
{
    if (s_want == Want::Share) drop_job();
    s_share = ShareStatus::Off;            // update_tick() gives the radio back
}

ShareStatus share_status() { return s_share; }
const char *share_code() { return s_code; }
const char *share_name() { return s_name; }
int share_percent()
{
    int p = s_running && s_want == Want::Share ? update_hw_percent() : 0;
    return p < 0 ? 0 : p;
}

void peers_search(bool on)
{
    if (on == s_search || (on && installing())) return;
    if (on && s_quiet) drop_job();
    s_search = on;
    s_peers_n = 0;
    if (on) s_scan_at = now();
    else stop_scan();
}

int peers_count() { return s_peers_n; }
const UpdatePeer *peers_get(int i) { return i >= 0 && i < s_peers_n ? &s_peers[i].p : nullptr; }
