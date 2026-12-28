/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * The way into an online match, and its result (European build; only with PS3_NET_LAN, online.cpp).
 * In the main menu also without it: QUICK ONLINE ACTION is "quick", and triangle says how it stands with the server. While online play is off,
 * triangle once more switches it on (settings.ini) and starts the game again.
 *
 * TM_ONLINE_GO=quick            into a room that waits for players, or a room of our own whose match starts by itself as soon as two are there
 * TM_ONLINE_GO=host             a room of our own; its host starts the match
 * TM_ONLINE_GO=join:10.77.x.y   into the room of the player with this address (the launcher has it from the server's list)
 * The title's own menus are used, by pressing buttons as a player does (as replay.cpp does): MULTI-PLAYER, LAN, the list. Esc or circle gives up.
 * On the results page N or triangle looks for a new random match: out of the room and "quick" again. The room that was left is not taken for a while.
 *
 * Results: online.txt beside the exe, one line for each match that ended with two or more players there: date time|map|mode|name:kills:deaths;...
 * The launcher sends it to the account service (server/community.py).
 *
 * The places in the title's memory are of BCES01400, checked with two copies.
 */
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <thread>
#include "ppu_recomp.h"
#include "np_vlan.h"
#include "perf_panel.h"
#include "rsx_live_draw.h"
#include "../launcher/version.h"

#ifdef TM_TITLE_BCES01400
extern "C" { extern int (*g_rsx_window_key_hook)(int key); extern void (*cellPad_taken_hook)(uint32_t port, uint16_t* button); int cellPad_keyboard_active(void); const char* cellPad_key_name(const char* action);
             int tm_menu_mouse_focus(void); void tm_menu_mouse_page(char* name, int size); extern volatile int tm_match_loaded; }

bool tm_game_restart(const char* const (*settings)[2], int n, const char* go);      /* game_menu.cpp */
bool tm_replay_covered();      /* replay.cpp: a page of ours lies over the picture */
std::atomic<bool> tm_online_lone{ false }; std::atomic<uint32_t> tm_online_lone_ip{ 0 }; std::atomic<uint64_t> tm_online_lone_at{ 0 };      /* alone in a room of a random match, and another one who is (online_people.cpp tells and hears it) */
extern uint64_t tm_online_seen[16];      /* online.cpp */
namespace {
constexpr uint32_t COUNT = 0x014F3A74u, SORT = 0x014F3A78u /* put the list in order */, LIST = 0x014F3A7Cu, SIZE = 0x1E8u, G_PLAYERS = 0x20u, G_MAX = 0x24u, G_STATE = 0x3Cu, G_LOCKED = 0x54u, G_IP = 0xA0u;      /* the games found */
constexpr uint32_t ROOM = 0x01626980u, R_STATE = 0x76u, R_PLAYERS = 0x7Au;                                    /* what the host says about his room */
constexpr uint32_t R_MODE = 0x01624B05u, R_MAP = 0x01624B07u, NAMES = 0x01667B8Cu, SCORES = 0x015CEB94u, ME = 0x015416D4u;
constexpr uint32_t CROSS = 0x4000, CIRCLE = 0x2000, TRIANGLE = 0x1000, UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80;
constexpr uint32_t STAGING = 2;
enum Want { NOTHING, QUICK, HOST, JOIN, LEAVE /* given up: back to the main menu */ };

double now() { static LARGE_INTEGER f; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER t; QueryPerformanceCounter(&t); return (double)t.QuadPart / (double)f.QuadPart; }
double chance(double most) { static std::mt19937 r{ std::random_device{}() }; return std::uniform_real_distribution<double>(0, most)(r); }

std::atomic<int> s_want{ NOTHING }; uint32_t s_target /* the host's address, JOIN */, s_here /* the one whose room was taken */;
std::atomic<bool> s_auto{ false } /* the match of our room starts by itself */, s_results{ false } /* the results page is open */, s_swallow{ false };
std::atomic<int> s_say{ 0 }, s_left{ 0 }; std::atomic<double> s_say_until{ 0 }; enum { SILENT, LOOKING, OPENING, JOINING, ALONE, STARTS, GONE, NO_SERVER, STUCK, AGAIN, ASKING, CONNECTED, OLD, OFF_ASKING, OFF, OFF_QUICK, OFF_DOWN };
std::atomic<bool> s_lan{ false } /* PS3_NET_LAN */, s_main{ false } /* the main menu is in front */, s_quick{ false } /* asked for by QUICK ONLINE ACTION */; std::atomic<double> s_asked{ 0 };
std::atomic<double> s_starting{ 0 };      /* since when Start is being chosen for the player, 0 = not */
bool s_leaving, s_creating, s_mine /* our room's settings are done */; double s_began, s_alone; std::map<uint32_t, double> s_not;      /* rooms not to be taken, until when */
void say(int what, double seconds = 1e9) { s_say_until = now() + seconds; s_say = what; }
void go(int want) { fprintf(stderr, "[go] %s\n", want == QUICK ? "looking for a match" : want == HOST ? "a room of our own" : want == JOIN ? "into a room" : want == LEAVE ? "given up: to the main menu" : "done"); s_began = now(); s_want = want; }
void stop(int what, double seconds = 6) { go(NOTHING); s_auto = false; s_leaving = false; if (what) say(what, seconds); else s_say = SILENT; }

void press(uint16_t* b, uint32_t k)
{
    static const struct { uint32_t k; int at; } force[] = { { RIGHT, 8 }, { LEFT, 9 }, { UP, 10 }, { DOWN, 11 }, { TRIANGLE, 12 }, { CIRCLE, 13 }, { CROSS, 14 } };
    b[2] = (uint16_t)(k & 255); b[3] = (uint16_t)(k >> 8); for (const auto& f : force) if (f.k == k) b[f.at] = 255;
}
uint32_t me() { uint8_t ip[4]; np_vlan_ip(ip, 0); return (uint32_t)ip[0] << 24 | ip[1] << 16 | ip[2] << 8 | ip[3]; }

/* How it stands with the server: words() goes on from ASKING. While online play is off nothing is connected; the server is only asked whether it is there. */
std::string server() { const char* e = getenv("TM_ONLINE_SERVER"); return e && *e ? e : SCRAPYARD_SERVER; }
bool answers()
{
    std::string host = server(), port = "36100"; if (const size_t c = host.rfind(':'); c != std::string::npos) { port = host.substr(c + 1); host.resize(c); }
    WSADATA w; if (WSAStartup(MAKEWORD(2, 2), &w)) return false; addrinfo want = {}, *all = nullptr; want.ai_socktype = SOCK_STREAM; bool yes = false;
    if (!getaddrinfo(host.c_str(), port.c_str(), &want, &all)) for (addrinfo* a = all; a && !yes; a = a->ai_next) {
        const SOCKET s = socket(a->ai_family, SOCK_STREAM, 0); if (s == INVALID_SOCKET) continue; u_long on = 1; ioctlsocket(s, FIONBIO, &on); connect(s, a->ai_addr, (int)a->ai_addrlen);
        fd_set f; FD_ZERO(&f); FD_SET(s, &f); timeval t = { 4, 0 }; yes = select(0, nullptr, &f, nullptr, &t) == 1; closesocket(s); }
    if (all) freeaddrinfo(all); WSACleanup(); return yes;
}
void status(bool quick)
{
    const int is = now() < s_say_until ? (int)s_say : SILENT; if (is == ASKING || is == OFF_ASKING) return;
    s_quick = quick; s_asked = now(); if (s_lan) { say(ASKING); return; }
    say(OFF_ASKING); std::thread([] { const bool up = answers(); fprintf(stderr, "[go] online play is off; the server %s\n", up ? "is there" : "does not answer"); say(up ? s_quick ? OFF_QUICK : OFF : OFF_DOWN, up ? 12 : 6); }).detach();
}
void turn_on()
{
    static std::atomic<bool> once{ false }; if (once.exchange(true)) return; const std::string at = server(); const char* const set[][2] = { { "TM_ONLINE", "1" }, { "TM_ONLINE_SERVER", at.c_str() } };
    fprintf(stderr, "[go] online play is switched on: the game starts again\n"); if (!tm_game_restart(set, 2, s_quick ? "quick" : "")) once = false;
}

/* Only this room stays in the title's list (rooms that are gone are taken out): then the first row is the right one. */
void only(uint32_t k)
{
    const uint32_t count = vm_read32(COUNT); if (k) for (uint32_t a = 0; a < SIZE; a += 4) vm_write32(LIST + a, vm_read32(LIST + k * SIZE + a));
    if (count == 1) return;
    for (uint32_t i = 1; i < count; i++) for (uint32_t a = 0; a < SIZE; a += 4) vm_write32(LIST + i * SIZE + a, 0);
    vm_write32(COUNT, 1); vm_write8(SORT, 1);
}
bool s_out;      /* out of the page LAN GAMES and in again */
/* The page LAN GAMES: which button next, 0 = none yet. */
uint32_t lobby(double here)
{
    static uint32_t tried; static double tried_at;      /* the list may still name a room that is gone. Back here after one try, it is left alone for a while: a try costs half a minute */
    static uint32_t asked_at; static double asked, wait, came, last, search, joining; static int told, pressed; const double n = now();
    if (n - last > 5 || search != s_began) { came = n; search = s_began; } last = n; const double since = n - came;      /* the page is gone for a moment whenever the list is asked for: still the same visit */
    if (s_out && here > .6) {      /* CIRCLE leaves the list, a second one the page; an empty list is never left, so its last row is shown again */
        if (!vm_read32(COUNT)) { vm_write32(COUNT, 1); vm_write8(SORT, 1); } last = 0; return CIRCLE; }
    if (since < .6) { asked = n; wait = 4 + chance(3); told = pressed = 0; joining = 0; asked_at = np_vlan_lists(); return 0; }
    if (here < .6 || n < joining) return 0;      /* another button now would break off the joining */
    if (np_vlan_state() != NP_VLAN_JOINED) { if (since > 15) stop(NO_SERVER, 8); return 0; }
    const int f = tm_menu_mouse_focus(); if (f < 0) return 0;      /* one of the four words at the top */
    if (pressed > 6) { pressed = 0; s_not[s_here] = n + 60; s_out = true; return CIRCLE; }      /* it does not let us in */
    if (s_want == QUICK && tried && n - tried_at > 10) { const bool late = n - tried_at < 90; if (late) s_not[tried] = n + 90; tried = 0; if (late) { fprintf(stderr, "[go] this room does not open\n"); s_out = true; return CIRCLE; } }
    const uint32_t count = std::min(vm_read32(COUNT), 250u); uint32_t row = ~0u, best = 0, best_ip = 0;
    if (s_want != HOST) for (uint32_t i = 0; i < count; i++) {
        const uint32_t g = LIST + i * SIZE, ip = vm_read32(g + G_IP), players = vm_read16(g + G_PLAYERS), most = vm_read16(g + G_MAX);
        if (s_want == JOIN) { if (ip == s_target) row = i; continue; }
        const auto no = s_not.find(ip); if (ip == me() || vm_read32(g + G_STATE) != STAGING || players + 1 >= most || vm_read32(g + G_LOCKED) || (no != s_not.end() && no->second > n)) continue;
        if (row == ~0u || players > best || (players == best && ip < best_ip)) { row = i; best = players; best_ip = ip; }      /* the fullest; two who look at the same time choose the same */
    }
    if (row != ~0u) {
        if (told != 1) { told = 1; fprintf(stderr, "[go] %u rooms, number %u is taken\n", count, row); }
        if (f) return LEFT;
        s_here = vm_read32(LIST + row * SIZE + G_IP); only(row); if (!(++pressed & 1)) {
            tried = s_here; tried_at = n; joining = n + 8; } s_creating = s_mine = false; return CROSS;      /* into the list, then into the room */
    }
    if (s_want != HOST && (np_vlan_lists() == asked_at || since < wait) && since < 12) { if (n - asked < 2.5) return 0; asked = n; return TRIANGLE; }
    if (s_want == JOIN) { stop(GONE, 8); return 0; }
    if (told != 2) { told = 2; fprintf(stderr, "[go] %u rooms, none is taken: a room of our own\n", count); }
    s_creating = f == 1; s_mine = false; return f < 1 ? RIGHT : f > 1 ? LEFT : CROSS;
}
/* Our room of a random match, open: it starts by itself. true = the buttons are ours now. */
uint32_t waiting(double since)
{
    static uint32_t was; static double at, came; const double n = now(); if (since < .6) { was = 0; at = came = n; return 0; }
    const uint32_t players = vm_read8(ROOM + R_PLAYERS); if (vm_read8(ROOM + R_STATE) != STAGING) { say(SILENT, 0); return 0; }
    if (players != was) { was = players; at = n; static const char* fixed = getenv("TM_GO_ALONE"); s_alone = n + (fixed ? atof(fixed) : 40 + chance(20)); }      /* TM_GO_ALONE: for tests, both at once */
    tm_online_lone = players < 2;
    if (players < 2) { say(ALONE);
        /* Two who look at the same time could leave their rooms for each other's again and again. Who has the higher address goes, the other one waits for him. */
        if (const uint32_t he = tm_online_lone_ip; he && GetTickCount64() - tm_online_lone_at < 4000 && n - at > 3) {
            if (he > me()) { if (n - came < 150) s_alone = std::max(s_alone, n + 30); } else { s_not.erase(he) /* he is there, whatever was before */; if (s_alone > n) fprintf(stderr, "[go] somebody else is alone too: to his room\n"); s_alone = n; } }
        if (n < s_alone) return 0;      /* somebody else may be alone in a room as well */
        s_leaving = true; go(QUICK); return 0; }
    const int left = (int)(at + 20 - n) + 1; if (left > 0) { s_left = left; say(STARTS); return 0; }
    s_say = SILENT; const int f = tm_menu_mouse_focus(); if (n > at + 40) { at = n; s_starting = 0; return 0; } if (!s_starting) { s_starting = n; fprintf(stderr, "[go] the match starts\n"); } return f < 0 ? 0 : f > 0 ? LEFT : CROSS;
}
void drive(uint16_t* b)
{
    static std::string at = "?"; static double since, pressed; static uint32_t hold; const double n = now();
    char name[40]; tm_menu_mouse_page(name, sizeof name); if (at != name) { at = name; since = n; hold = 0; if (s_want || s_auto) fprintf(stderr, "[go] page \"%s\"\n", name); }
    const bool room = at == "_gameRoom"; s_results = s_lan && at == "netGameResults"; s_main = at == "MainMenu";
    if (s_want || !s_auto || !room) tm_online_lone = false;
    if (!s_want && !(s_auto && room)) { hold = 0; s_starting = 0; return; }
    if (s_want || hold || s_starting) { b[2] = b[3] = 0; b[4] = b[5] = b[6] = b[7] = 128; for (int i = 8; i < 20; i++) b[i] = 0; s_swallow = true; }
    if (at != "_lanLobby" && !at.empty()) s_out = false;
    if (hold) { if (n - pressed < .1) press(b, hold); else if (n - pressed > .5) hold = 0; return; }
    const auto choose = [](int item) { const int f = tm_menu_mouse_focus(); return f < 0 ? 0u : f == item ? CROSS : f < item ? DOWN : UP; };
    if (s_want == LEAVE && (s_main || n - s_began > 60)) { stop(SILENT); return; }
    if (s_want && n - s_began > (s_want == QUICK ? 150 : 90)) { stop(STUCK, 8); return; }
    uint32_t k = 0; const double here = n - since;
    if (!s_want) k = waiting(here);
    else if (s_want == LEAVE) {
        if (here < .5) return;
        if (at == "_gameRoom") { const int f = tm_menu_mouse_focus(); k = f < 0 ? 0 : f < 7 ? RIGHT : CROSS; } else if (at == "_pane_quit") k = choose(1); else if (at == "netGameResults") k = here > 1 ? CROSS : 0;
        else if (at == "_lanLobby" || at == "mpMenu" || at == "_pane_roomSettings" || (at.empty() && here > 8)) k = CIRCLE;
    }
    else if (at == "_lanLobby") { s_leaving = false; k = lobby(here); }
    else if (here < .5) return;
    else if (at == "MainMenu" || at == "mpMenu") k = choose(1);
    else if (at == "netGameResults") k = here > 1 ? CROSS : 0;
    else if (at == "_gameRoom") {
        if (s_leaving) { const int f = tm_menu_mouse_focus(); k = f < 0 ? 0 : f < 7 ? RIGHT : CROSS; }
        else if (s_creating && !s_mine) k = tm_menu_mouse_focus() == 1 ? CROSS : 0;      /* the room to be: its settings come first */
        else if (!s_creating && tm_menu_mouse_focus() == 1 && !vm_read32(ME)) { if (here > 2) { fprintf(stderr, "[go] not in the room: back\n"); s_leaving = true; } }      /* the page of a room to be made: the joining has failed */
        else if (tm_menu_mouse_focus() >= 0) { const bool host = s_creating; s_creating = false; if (host && s_want == QUICK) { vm_write8(R_MAP, (uint8_t)(1 + (int)chance(7.999))); s_auto = true; } else s_auto = false; if (host) s_here = 0; go(NOTHING); since = n; if (!s_auto) say(SILENT, 0); }
    }
    else if (at == "_pane_quit") k = choose(1);
    else if (at == "_pane_roomSettings") { k = tm_menu_mouse_focus() > 0 ? CROSS : DOWN; s_mine = k == CROSS; }      /* APPLY SETTINGS & CREATE ROOM is offered on every row but the name's */
    else if (at.empty() ? here > 25 : here > 12) k = CROSS;      /* a message; the title's own "joining" is one as well */
    if (k) { hold = k; pressed = n; press(b, k); }
    if (s_want && s_want != LEAVE && !s_leaving) say(at == "_pane_roomSettings" ? OPENING : s_want == JOIN ? JOINING : s_want == HOST ? OPENING : LOOKING);
}

int (*s_key_next)(int); void (*s_pad_next)(uint32_t, uint16_t*);
void again() { if (!s_results || s_want) return; s_auto = false; s_leaving = true; if (s_here) s_not[s_here] = now() + 120; go(QUICK); }
void give_up() { if (s_want == LEAVE) return; if (s_want) { const double until = s_began; s_auto = s_leaving = false; s_say = SILENT; go(LEAVE); s_began = std::max(until, now()); } else { fprintf(stderr, "[go] not yet\n"); s_auto = false; s_say = SILENT; } }
int on_key(int k)
{
    if (k == VK_ESCAPE && (s_want || (s_auto && s_say == STARTS))) { give_up(); return 1; }
    if (k == 'N' && s_results && !s_want) { again(); return 1; }
    return s_key_next ? s_key_next(k) : 0;
}
void on_pad(uint32_t port, uint16_t* b)
{
    static uint32_t was; const uint32_t is = b[2] | b[3] << 8, fresh = port ? 0 : is & ~was; if (!port) was = is;
    if (s_main && !s_want) {      /* the title would ask for its own servers */
        if (fresh & TRIANGLE) { const int is = now() < s_say_until ? (int)s_say : SILENT; if (is == OFF || is == OFF_QUICK) turn_on(); else status(false); }
        b[3] &= (uint16_t)~(TRIANGLE >> 8); b[12] = 0; }
    if (!port && !cellPad_keyboard_active()) { if (fresh & CIRCLE && s_want) give_up(); else if (fresh & TRIANGLE && s_results && !s_want) again(); }
    if (!port) { if (s_swallow && !s_want) { if (!is) s_swallow = false; b[2] = b[3] = 0; for (int i = 8; i < 20; i++) b[i] = 0; } drive(b); }
    if (s_pad_next) s_pad_next(port, b);
}

/* ---- results */
std::string beside(const char* file) { char exe[MAX_PATH]; const DWORD n = GetModuleFileNameA(nullptr, exe, sizeof exe); std::string p(exe, n); return p.substr(0, p.rfind('\\') + 1) + file; }
void keep()
{
    static const char* const maps[] = { "", "city", "canals", "chase", "times", "arena", "suburbs", "park", "rooftops" };
    const int64_t t0 = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); std::string rows; int players = 0; const uint32_t map = vm_read8(R_MAP), mode = vm_read8(R_MODE);
    for (uint32_t i = 0; i < 16; i++) {
        if (t0 - (int64_t)tm_online_seen[i] > 20000) continue;      /* his name stays in the table after he has left */
        char name[17] = {}; bool good = false;
        for (int c = 0; c < 16; c++) { const char x = (char)vm_read8(NAMES + 0x180u * i + c); if (!x) break; good = (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z') || (c && ((x >= '0' && x <= '9') || x == '_' || x == '-')); if (!good) break; name[c] = x; }
        if (!good) continue; char row[48]; snprintf(row, sizeof row, "%s%s:%u:%u", players++ ? ";" : "", name, vm_read16(SCORES + 0x54u * i + 0x10u), vm_read16(SCORES + 0x54u * i + 0x12u)); rows += row; }
    static double wrote = -1e9; if (now() - wrote < 45) return;      /* the page is gone and there again for a moment: the same match */
    fprintf(stderr, "[go] result: map %u, mode %u, %s\n", map, mode, rows.c_str()); if (players < 2 || map < 1 || map > 8) return;
    SYSTEMTIME t; GetLocalTime(&t); FILE* f = fopen(beside("online.txt").c_str(), "ab"); if (!f) { fprintf(stderr, "[go] online.txt cannot be written\n"); return; }
    wrote = now(); fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d|%s|%u|%s\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, maps[map], mode, rows.c_str()); fclose(f);
}

/* ---- a line of words at the bottom of the picture */
void words()
{
    int was = -1; for (;; Sleep(100)) {
        static bool kept; if (s_results && !kept) { kept = true; Sleep(500); keep(); } else if (!s_results) kept = false;
        if (s_say == ASKING) {
            const int is = np_vlan_state(); if (is == NP_VLAN_JOINED) { if (s_quick) { s_say = SILENT; go(QUICK); } else say(CONNECTED, 6); } else if (is == NP_VLAN_WRONG_VERSION) say(OLD, 8); else if (now() - s_asked > (is == NP_VLAN_CONNECTING ? 8 : 3)) say(NO_SERVER, 6);
            if (s_say != ASKING) fprintf(stderr, "[go] the server: %s\n", is == NP_VLAN_JOINED ? "connected" : is == NP_VLAN_WRONG_VERSION ? "wants another version" : "does not answer"); }
        if (s_want || tm_replay_covered()) { was = -1; continue; }      /* the whole page says it (tm_online_page) */
        int what = now() < s_say_until ? (int)s_say : SILENT; if (what >= LOOKING && what <= JOINING) what = SILENT; if (s_results && !s_want) what = AGAIN; if (tm_match_loaded && !s_want && what != AGAIN) what = SILENT;
        const int key = what * 1000 + (what == STARTS ? (int)s_left * 2 : 0) + (cellPad_keyboard_active() ? 1 : 0); if (what ? key == was : was <= 0) continue; was = what ? key : 0;
        if (!what) { rsx_live_draw_screen_on(0, 0); continue; }
        ReplayPanel p; p.film = false; p.keys = cellPad_keyboard_active(); { const char* e = getenv("TM_PAD_STYLE"); p.xbox = e && !_stricmp(e, "xbox"); } p.action = "CANCEL"; char s[80];
        switch (what) {
        case ALONE: p.note = "WAITING FOR PLAYERS: THE MATCH STARTS BY ITSELF"; p.action = ""; break;
        case STARTS: snprintf(s, sizeof s, "THE MATCH STARTS IN %d S", (int)s_left); p.note = s; p.action = p.keys ? "NOT YET" : ""; break;
        case GONE: p.note = "THIS ROOM IS CLOSED OR FULL"; p.action = ""; break; case NO_SERVER: p.note = "THE SERVER DOES NOT ANSWER"; p.action = ""; break; case STUCK: p.note = "THIS DID NOT WORK. PLEASE CHOOSE BY HAND"; p.action = ""; break;
        case ASKING: case OFF_ASKING: p.note = "ASKING THE SERVER"; p.action = ""; break; case CONNECTED: p.note = "CONNECTED: THE SERVER IS UP"; p.action = ""; break;
        case OLD: p.note = "THE SERVER IS UP, BUT WANTS THE NEWEST VERSION OF THE GAME"; p.action = ""; break; case OFF_DOWN: p.note = "ONLINE PLAY IS OFF, AND THE SERVER DOES NOT ANSWER"; p.action = ""; break;
        case OFF: case OFF_QUICK: p.note = what == OFF ? "THE SERVER IS UP. ONLINE PLAY IS OFF" : "ONLINE PLAY IS OFF"; p.key = p.keys ? cellPad_key_name("triangle") : p.xbox ? "Y" : "TRIANGLE"; p.action = "SWITCH ON (RESTARTS THE GAME)"; break;
        case AGAIN: p.note = ""; p.key = p.keys ? "N" : p.xbox ? "Y" : "TRIANGLE"; p.action = "NEW GAME"; break; }
        uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h); if (!h) { was = -1; continue; }
        PerfPicture o = replay_panel_draw(p, (int)std::min<uint32_t>(h, w * 9 / 16)); o.h += (int)(std::min<uint32_t>(h, w * 9 / 16) / 18); o.rgba.resize((size_t)o.w * o.h * 4);      /* above the title's own line of keys */
        if (rsx_live_draw_panel_set(o.rgba.data(), (uint32_t)o.w, (uint32_t)o.h)) rsx_live_draw_screen_on(0, 1); else was = -1;
    }
}
}

/* While the pages of the title are gone through by themselves a page of ours lies over them (replay.cpp, cover), as for a replay: true = it is wanted now. note " " = nothing can be cancelled. */
bool tm_online_page(std::string* title, std::string* note)
{
    const int want = s_want, is = s_say; const double start = s_starting; if (!want && (!start || tm_match_loaded || now() - start > 20)) return false;
    if (title) *title = want == LEAVE ? "MAIN MENU" : !want ? "THE MATCH STARTS" : want == JOIN ? "JOINING THE ROOM" : want == HOST || is == OPENING ? "OPENING A ROOM" : "LOOKING FOR A MATCH";
    if (note) *note = !want || want == LEAVE ? " " : ""; return true;
}
void tm_online_cancel(void) { if (s_want) give_up(); }
/* QUICK ONLINE ACTION in the main menu (main_menu.cpp). */
void tm_online_quick(void) { if (!s_want) status(true); }
extern "C" void tm_online_go_init(void)
{
    const char* lan = getenv("PS3_NET_LAN"); s_lan = lan && *lan;
    const char* e = s_lan ? getenv("TM_ONLINE_GO") : nullptr; unsigned a, b, c, d;
    if (e && !strcmp(e, "quick")) go(QUICK); else if (e && !strcmp(e, "host")) go(HOST);
    else if (e && sscanf(e, "join:%u.%u.%u.%u", &a, &b, &c, &d) == 4 && a == 10 && b == 77 && c < 256 && d < 256) { s_target = a << 24 | b << 16 | c << 8 | d; go(JOIN); }
    s_began = now() + 60;      /* the title starts first */
    s_key_next = g_rsx_window_key_hook; g_rsx_window_key_hook = on_key; s_pad_next = cellPad_taken_hook; cellPad_taken_hook = on_pad; std::thread(words).detach();
}
#else
extern "C" void tm_online_go_init(void) {}
#endif
