#pragma once
// Joining a Wi-Fi network: the switch, saved networks, scanning, and keeping
// the connection up. (Named wlan so it can't be mistaken for the core's WiFi.h.)
//
// Works together with linked boards (net/link.h). The board has one radio, on
// one channel at a time: a host's table follows its router's channel, and a
// joined board connects if its router is on the table's channel. If not, Wi-Fi
// is paused and connects by itself once the board leaves the table (or the
// table comes to that channel). link_wifi_rule() says what is allowed.
// All functions run in the LVGL task.
#include <stdint.h>

constexpr int WLAN_SSID_LEN = 33;    // 32 characters + 0
constexpr int WLAN_PASS_LEN = 65;    // 63 characters (64 for a raw key) + 0
constexpr int WLAN_MAX_SAVED = 5;    // the oldest makes room for a new one
constexpr int WLAN_MAX_FOUND = 15;   // the strongest ones; saved networks always stay in the list

enum class WlanStatus : uint8_t {
    Off,          // switched off
    Paused,       // on, but the table is on another channel, or boards are being searched for
    Idle,         // on, not connected (nothing saved, or no saved network in range)
    Connecting,
    Connected,
};
// Why it isn't connected. The numbers are the codes on the screen (W1 to W10) and in the wiki: don't change them.
enum class WlanError : uint8_t {
    None = 0,
    WrongPassword = 1,
    NotFound = 2,
    NoAnswer = 3,      // the router doesn't answer, or stopped to
    Refused = 4,       // the router says no
    NoAddress = 5,     // let in, but no IP address came
    Security = 6,      // a kind of security this board can't use
    OtherChannel = 7,  // not on the linked table's channel
    Radio = 8,         // the radio doesn't start, or can't look for networks
    Failed = 9,        // anything else, see wlan_reason()
    NotHeard = 10,     // no answer although its signal is strong: it can't hear this board
};

struct WlanNet {
    char   ssid[WLAN_SSID_LEN];
    int8_t rssi;       // dBm
    uint8_t channel;
    uint8_t bssid[6];  // the access point
    bool   secure;     // needs a password
    bool   supported;  // false: company sign-in (802.1X) or WEP, which this board can't join
    bool   saved;
};

void       wlan_init();              // after session_init() and link_init()
void       wlan_tick();              // call often (every 20-50 ms)
bool       wlan_enabled();
void       wlan_enable(bool on);     // saved
WlanStatus wlan_status();
WlanError  wlan_error();             // for wlan_ssid() (Radio: no network); None once a new attempt starts
int        wlan_reason();            // the Wi-Fi driver's own number for it, 0 = none
const char *wlan_ssid();             // network connected to, being joined, or that failed last ("" = none)
int        wlan_rssi();              // signal of the current connection, dBm
void       wlan_ip(char *buf, int n);   // "192.168.1.20" ("" when not connected)
int        wlan_bars(int rssi);      // 1..4

void       wlan_scan();              // look for networks (ignored while it can't)
bool       wlan_scanning();
bool       wlan_scan_done();         // at least one scan finished since switching on
int        wlan_found_count();       // strongest first, one entry per name
const WlanNet *wlan_found(int i);

// Join a network. pass = nullptr uses the saved password. It is saved once the
// connection works, so a mistyped password is never kept.
void       wlan_connect(const char *ssid, const char *pass, bool hidden = false);
bool       wlan_is_saved(const char *ssid);
int        wlan_saved_count();
void       wlan_forget(const char *ssid);

// For net/link.cpp:
void       wlan_pause(bool on);      // net/update.cpp needs the radio for itself
bool       wlan_radio_busy();        // connected, connecting or scanning: the channel can't be set
int        wlan_want_channel();      // channel a wanted network is on that the table is not on (0 = none)

enum : uint8_t { WLAN_EV_STATUS = 1, WLAN_EV_FOUND = 2 };
uint8_t    wlan_take_events();

// Radio, one per platform (wlan_hw.cpp on the board, the simulator has its own).
enum class WlanHw : uint8_t { Working, Connected, WrongPassword, NotFound, Lost };
bool   wlan_hw_begin();
void   wlan_hw_end();
enum : uint8_t { WLAN_R_WIFI = 1, WLAN_R_LINK = 2, WLAN_R_UPDATE = 4 };
bool   wlan_hw_radio(uint8_t who, bool on);  // the radio runs while Wi-Fi or the link needs it
int    wlan_hw_channel();
bool   wlan_hw_scan_start(int channel);      // 0 = all
int    wlan_hw_scan_poll();                  // -1 running, -2 failed, else networks found
bool   wlan_hw_scan_get(int i, WlanNet *out);
void   wlan_hw_scan_free();
void   wlan_hw_connect(const char *ssid, const char *pass, int channel, const uint8_t *bssid);   // 0, nullptr: look for it
void   wlan_hw_disconnect();
WlanHw wlan_hw_state();
WlanError wlan_hw_error();                   // why the attempt failed, or takes too long
int    wlan_hw_reason();
int    wlan_hw_rssi();
void   wlan_hw_ip(char *buf, int n);
