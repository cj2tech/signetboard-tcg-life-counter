#pragma once
// Firmware updates, from the project's GitHub releases or from another board.
// The new version goes to the other half of the flash and is checked before the
// board switches to it, so a failed or interrupted update leaves the current
// version running. A new version that crashes while starting is undone too
// (update_hw.cpp).
// All functions run in the LVGL task.
#include <stdint.h>

enum class UpdateStatus : uint8_t {
    Idle,          // nothing checked yet
    Checking,
    UpToDate,      // update_start() reinstalls it if update_can_reinstall()
    Available,     // update_version(), update_notes(), update_size()
    Connecting,    // to the board picked
    WrongCode,     // that board refused the code; update_from_peer() again
    Downloading,   // update_percent()
    Retrying,      // from GitHub: the connection was lost; goes on by itself when it is back
    Restarting,    // installed; the board restarts in a moment
    CheckFailed,   // update_error() and update_none_published() say why
    Failed,        // update_error() says why; update_start() tries again
};

// Why something failed. The numbers are shown ("Error U1") and in the wiki
// (Updating), so keep them.
enum class UpdErr : uint8_t {
    None = 0,
    WifiLost = 1,
    Stalled = 2,       // on Wi-Fi, but the connection to GitHub stopped
    NoInternet = 3,
    Blocked = 4,       // something else answers for GitHub: a sign-in page, a filter
    Busy = 5,          // GitHub answers with an error
    NotFound = 6,
    Changed = 7,       // not the size that update.txt says
    Damaged = 8,
    Storage = 9,       // writing to the flash
    Memory = 10,
    WentBack = 11,     // the new version crashed, see update_went_back()
    NoBoard = 12,      // board to board: could not connect
    BoardLost = 13,
};
// These leave the part that arrived in place, to go on from there later.
inline bool update_err_resumes(UpdErr e) { return e != UpdErr::NotFound && e != UpdErr::Changed && e != UpdErr::Damaged && e != UpdErr::Storage; }

void         update_tick();        // call often (every 100 ms)
void         update_check();       // needs Wi-Fi
void         update_start(bool over = false);   // download and install the version found; goes on from update_partial() if not over
void         update_cancel();      // stops a download
void         update_leave();       // the update pages were closed: stops everything, forgets what was found
UpdateStatus update_status();
bool         update_busy();        // checking, installing or sharing: the board must stay awake
const char  *update_version();     // the version found, "01.28.00"
const char  *update_notes();       // what's new, one line per change
uint32_t     update_size();        // bytes
int          update_percent();
UpdErr       update_error();
int          update_partial();     // percent that is here already of the version found, 0 = none. Gone after a restart
bool         update_waiting();     // downloading, but without a connection at the moment
bool         update_went_back();   // the newest version crashed while starting, so the one before runs
bool         update_can_reinstall();    // GitHub has exactly the version this board runs
// Looks on GitHub by itself: soon after Wi-Fi connects, then once a day. Nothing shows
// while it does, and a failed try is only made again later. Call often; may: now is a good time.
void         update_news_tick(bool may);
const char  *update_news();        // the newer version GitHub has ("" = none known), kept over a restart; update_notes() is empty until the next look
bool         update_none_published();   // GitHub was reached, but there is no release (or the repository is private)

// Board to board, no Wi-Fi network needed: one board shares the version it runs
// and a 4 digit code. Others nearby find it, and get it once its code is typed
// there: the sharing board checks the code before it sends anything. The sharing
// board opens a small Wi-Fi network of its own for this. Meanwhile both leave
// their Wi-Fi network and the linked table; they come back by themselves.
constexpr int PEERS_MAX = 5;
struct UpdatePeer { char name[12]; char version[12]; int8_t cmp; };   // cmp: 1 newer than ours, 0 the same (can be reinstalled), -1 older
enum class ShareStatus : uint8_t { Off, Waiting, Sending, Sent, Failed };

void         share_start();
void         share_stop();
ShareStatus  share_status();
const char  *share_code();         // "4071"
const char  *share_name();         // what the other board calls this one: the board's name, or "Board 52"
int          share_percent();
void         peers_search(bool on);
int          peers_count();
const UpdatePeer *peers_get(int i);
const UpdatePeer *peers_pick(int i);        // this one; keeps it while its code is typed
void         update_from_peer(const char *code);   // the one picked; then update_status() and update_percent()

// The slow part, in a task of its own (update_hw.cpp on the board, the
// simulator has its own). One job at a time.
enum class UpdJob : uint8_t { None, Working, Done, Failed };
bool        update_hw_info(const char *url);                     // reads a small text file
bool        update_hw_install_url(const char *url, uint32_t size, const uint8_t sha256[32]);
bool        update_hw_install_peer(const char *version, const char *code);   // from the board whose network we joined
bool        update_hw_share(const char *ssid, const char *pass, int channel, const char *version, const char *code);   // opens the network too
void        update_hw_stop();        // asks the job to end; it has when update_hw_state() is not Working
UpdJob      update_hw_state();
int         update_hw_percent();     // -1: board to board, the code has not been accepted yet
int         update_hw_http();        // info: the web server's answer (404 = not there), 0 = not reached; from a board: 403 = wrong code
const char *update_hw_text();        // info: the file
UpdErr      update_hw_error();       // of the last job
int         update_hw_partial(uint32_t size, const uint8_t sha256[32]);   // percent of this file that is here (0 = none); install_url goes on from there
void        update_hw_forget();      // drops that part
bool        update_hw_went_back();
void        update_hw_radio_off();   // after sharing
void        update_boot_ok();        // the version that runs works: keep it
