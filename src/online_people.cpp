/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * Who the others are (European build; only with PS3_NET_LAN): the place in the ranking and the ping.
 *
 * - Page of a room, list of players: the title's column Skill, N/A for everybody since its servers are gone, holds the place in our ranking ("#3",
 *   "-" = none this season), and the column of the clans, which has no heading in a LAN room, the ping in ms. Both are put in where the title looks
 *   up the words for them (tm_online_room_text, called by the text look-up in hle_extra.cpp; no hook of their own).
 * - Page LAN GAMES: the title's own column Ping, 0 for every room until now.
 * - TM_PING=1: no game and no window. Measures the way to the players whose addresses come in on stdin ("10.77.x.y 10.77.x.y" a line) and writes
 *   "10.77.x.y ms" lines; ends with its input. The launcher's list of rooms uses it.
 *
 * The ping is measured by the players' network itself, straight to the other PC (np_vlan_look, np_vlan_quality). Which address a player of the room
 * has, his PC tells the others once a second: "NAME" and the name (np_vlan_side). The places come from the account service (server/community.py
 * places), which is known by its certificate, as in the launcher. TM_ONLINE_ACCOUNTS=host:port:certificate: another one, for tests.
 */
#define NOMINMAX
#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "ppu_recomp.h"
#include "np_vlan.h"
#include "../launcher/version.h"
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "bcrypt.lib")

extern "C" void psnr_set_version(const char* version);
#ifdef TM_TITLE_BCES01400
extern "C" void tm_menu_mouse_page(char* name, int size);
extern std::atomic<bool> tm_online_lone; extern std::atomic<uint32_t> tm_online_lone_ip; extern std::atomic<uint64_t> tm_online_lone_at;      /* online_go.cpp */
namespace {
constexpr uint32_t PEOPLE = 0x01667B80u, EACH = 0x180u, P_NAME = 0x0Cu, P_STATE = 0x12Cu;      /* a player of the room; state 2 and more = he is there */
constexpr uint32_t COUNT = 0x014F3A74u, LIST = 0x014F3A7Cu, SIZE = 0x1E8u, G_IP = 0xA0u, G_PING = 0x1E4u;      /* as in online_go.cpp */
constexpr uint32_t TEXTS = 0x5FFF0000u;      /* behind those of key_prompts.cpp: unused by the title */
constexpr uint64_t FORGET = 6000, ASK_AGAIN = 60000;

struct Address { uint8_t ip[4]; uint64_t at; }; struct Place { int place; uint64_t at; };
std::mutex s_lock; std::map<std::string, Address> s_address; std::map<std::string, Place> s_place; bool s_on;

bool letter(char x) { return (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z'); }
bool good(const std::string& n) { return n.size() >= 3 && n.size() <= 16 && letter(n[0]) && std::all_of(n.begin(), n.end(), [](char x) { return letter(x) || (x >= '0' && x <= '9') || x == '_' || x == '-'; }); }
std::string name_of(uint32_t player) { std::string n; for (uint32_t i = 0; i < 17; i++) { const char x = (char)vm_read8(PEOPLE + player * EACH + P_NAME + i); if (!x) break; n += x; } return good(n) ? n : std::string(); }
std::string my_name() { const char* e = getenv("PS3_NP_ONLINE_ID"); return e && good(e) ? e : std::string(); }

/* On the network's own thread: copy and go. */
void heard(const uint8_t from[4], const void* data, uint32_t len)
{
    if (len == 6 && !memcmp(data, "ALONE!", 6)) { tm_online_lone_ip = (uint32_t)from[0] << 24 | from[1] << 16 | from[2] << 8 | from[3]; tm_online_lone_at = GetTickCount64(); return; }
    if (len < 7 || len > 20 || memcmp(data, "NAME", 4)) return; const std::string n((const char*)data + 4, len - 4); if (!good(n)) return;
    std::lock_guard g(s_lock); if (s_address.size() > 64 && !s_address.count(n)) { const uint64_t t = GetTickCount64(); std::erase_if(s_address, [&](auto& x) { return t - x.second.at > FORGET; }); if (s_address.size() > 64) return; }
    Address& a = s_address[n]; memcpy(a.ip, from, 4); a.at = GetTickCount64();
}

/* {"places": {"Name": 3, ...}}: only places come back, 0 = none */
bool ask(const std::vector<std::string>& names)
{
    static std::string host, cert; static int port;
    if (host.empty()) {
        host = SCRAPYARD_SERVER; cert = SCRAPYARD_SERVER_CERT; port = SCRAPYARD_ACCOUNT_PORT; char h[80], c[80]; int p;
        if (const char* e = getenv("TM_ONLINE_ACCOUNTS"); e && sscanf(e, "%79[^:]:%d:%79s", h, &p, c) == 3) { host = h; port = p; cert = c; }
        else { const char* lan = getenv("PS3_NET_LAN"); const std::string at = lan ? lan : ""; if (at.substr(0, at.find(':')) != host) cert.clear(); } }      /* another room server: its players are not ours */
    if (cert.empty()) return false;
    std::string body = "{\"names\":\""; for (const auto& n : names) body += n + " "; body += "\"}";
    struct H { HINTERNET h = nullptr; ~H() { if (h) WinHttpCloseHandle(h); } } s, c, r;
    s.h = WinHttpOpen(L"ScrapyardEngine", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0); if (!s.h) return false; WinHttpSetTimeouts(s.h, 8000, 8000, 10000, 10000);
    DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3; if (!WinHttpSetOption(s.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls)) { tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2; WinHttpSetOption(s.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls); }
    c.h = WinHttpConnect(s.h, std::wstring(host.begin(), host.end()).c_str(), (INTERNET_PORT)port, 0); r.h = c.h ? WinHttpOpenRequest(c.h, L"POST", L"/places", nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr; if (!r.h) return false;
    DWORD off = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION, any = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;      /* the certificate itself is compared, before anything is said */
    if (!WinHttpSetOption(r.h, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off) || !WinHttpSetOption(r.h, WINHTTP_OPTION_SECURITY_FLAGS, &any, sizeof any) || !WinHttpSendRequest(r.h, L"Content-Type: application/json", (DWORD)-1, nullptr, 0, (DWORD)body.size(), 0)) return false;
    PCCERT_CONTEXT x = nullptr; DWORD size = sizeof x, wrote = 0, code = 0; if (!WinHttpQueryOption(r.h, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &x, &size) || !x) return false;
    uint8_t sum[32]; const bool summed = BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, x->pbCertEncoded, x->cbCertEncoded, sum, 32) == 0; CertFreeCertificateContext(x);
    char hex[65]; for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", sum[i]); if (!summed || cert != hex) { fprintf(stderr, "[people] not our server\n"); cert.clear(); return false; }
    if (!WinHttpWriteData(r.h, body.data(), (DWORD)body.size(), &wrote) || !WinHttpReceiveResponse(r.h, nullptr)) return false;
    size = sizeof code; WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size, nullptr);
    std::string a; for (char b[1024];;) { DWORD got = 0; if (!WinHttpReadData(r.h, b, sizeof b, &got)) return false; if (!got) break; a.append(b, got); if (a.size() > 8192) return false; }
    if (code != 200) { fprintf(stderr, "[people] places: the server says %lu\n", code); return false; }
    std::lock_guard g(s_lock); for (const auto& n : names) if (const size_t i = a.find("\"" + n + "\": "); i != std::string::npos) s_place[n] = { std::max(0, atoi(a.c_str() + i + n.size() + 4)), GetTickCount64() };
    return true;
}

void work()
{
    const std::string mine = my_name(); uint64_t asked = 0, wait = 0; std::string told; std::map<uint32_t, uint64_t> rooms;      /* whose rooms were seen, when */
    for (;; Sleep(1000)) {
        char page[40] = ""; tm_menu_mouse_page(page, sizeof page); const uint64_t t = GetTickCount64(); uint8_t ip[4]; np_vlan_quality_t q;
        if (!mine.empty() && np_vlan_state() == NP_VLAN_JOINED) { uint8_t to[32][4]; const int n = np_vlan_peers(to, 32); const std::string say = "NAME" + mine; for (int i = 0; i < n; i++) { np_vlan_side(to[i], say.data(), (uint32_t)say.size()); if (tm_online_lone) np_vlan_side(to[i], "ALONE!", 6); } }
        if (tm_online_lone) for (const auto& [a, seen] : rooms) if (t - seen < 300000) { for (int k = 0; k < 4; k++) ip[k] = (uint8_t)(a >> (24 - 8 * k)); np_vlan_look(ip); }      /* the way to them stays open: they may be alone as well */
        if (rooms.size() > 24) rooms.clear();
        if (!strcmp(page, "_lanLobby")) for (uint32_t i = 0, n = std::min(vm_read32(COUNT), 30u); i < n; i++) {
            const uint32_t g = LIST + i * SIZE, a = vm_read32(g + G_IP); if (a >> 16 != 0x0A4D) continue;
            for (int k = 0; k < 4; k++) ip[k] = (uint8_t)(a >> (24 - 8 * k)); np_vlan_look(ip); rooms[a] = t;
            if (np_vlan_quality(ip, &q) && (q.rtt_ms >= 0 || q.state == 4 /* no way to him */) && vm_read32(g + G_IP) == a) vm_write32(g + G_PING, q.rtt_ms < 0 ? 999u : (uint32_t)std::clamp(q.rtt_ms, 1, 999)); }
        if (!strstr(page, "_gameRoom") && !strstr(page, "_pane_") && strcmp(page, "netGameResults")) continue;
        std::vector<std::string> names; std::string all; { std::lock_guard g(s_lock);
            for (uint32_t i = 0; i < 16; i++) { if (vm_read32(PEOPLE + i * EACH + P_STATE) < 2) continue; const std::string n = name_of(i); if (n.empty()) continue; all += n + " "; const auto p = s_place.find(n); if (p == s_place.end() || t - p->second.at > ASK_AGAIN) names.push_back(n); } }
        if (names.empty() || t - asked < wait) continue;
        asked = t; const bool ok = ask(names); wait = ok ? 3000 : 30000; if (all != told) { told = all; fprintf(stderr, "[people] in the room: %s(%s)\n", all.c_str(), ok ? "places known" : "no places"); }
    }
}
uint32_t text(int slot, const char* s)
{
    const uint32_t ea = TEXTS + (uint32_t)slot * 32u; int i = 0; for (; s[i] && i < 7; i++) vm_write16(ea + 2 * i, (uint8_t)s[i]); vm_write16(ea + 2 * i, 0); return ea;      /* the title copies 8 with the zero */
}
}

/* Where the page of a room asks for a word; 0 = the title's own. */
uint32_t tm_online_room_text(ppu_context* ctx)
{
    const uint32_t lr = (uint32_t)ctx->lr; if (!s_on || (lr >> 16) != 0x44) return 0;
    if (lr == 0x00444C40u || lr == 0x00444CF4u) return text(40, "Rank");
    if (lr == 0x00444BF8u || lr == 0x00444CACu) return text(41, "Ping");
    const bool rank = lr == 0x00448570u || lr == 0x00448698u, ping = lr == 0x004486B4u || lr == 0x004486D4u; if (!rank && !ping) return 0;
    const uint32_t i = ((uint32_t)ctx->gpr[23] - PEOPLE) / EACH; if (i >= 16u) return 0;
    const std::string n = name_of(i); char s[12] = "-"; std::unique_lock g(s_lock);
    if (rank) { const auto p = s_place.find(n); if (p != s_place.end() && p->second.place > 0) snprintf(s, sizeof s, "#%d", p->second.place); return text((int)i, s); }
    const auto a = s_address.find(n); if (n.empty() || a == s_address.end() || GetTickCount64() - a->second.at > FORGET) return text(16 + (int)i, "");      /* ourselves too */
    uint8_t ip[4]; memcpy(ip, a->second.ip, 4); g.unlock(); np_vlan_quality_t q; if (np_vlan_quality(ip, &q) && q.rtt_ms >= 0) snprintf(s, sizeof s, "%d ms", std::clamp(q.rtt_ms, 1, 999)); else s[0] = 0;
    return text(16 + (int)i, s);
}
extern "C" void tm_online_people_init(void)
{
    const char* lan = getenv("PS3_NET_LAN"); if (!lan || !*lan) return; const char* e = getenv("TM_ONLINE_PEOPLE"); if (e && *e == '0') return;
    s_on = true; np_vlan_side_handler(heard); std::thread(work).detach();
}
#else
uint32_t tm_online_room_text(ppu_context*) { return 0; }
extern "C" void tm_online_people_init(void) {}
#endif

/* TM_PING=1 */
int tm_ping(void)
{
    WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); psnr_set_version("scrapyard " SCRAPYARD_VERSION);
    { char me[17]; snprintf(me, sizeof me, "Look-%06x", (unsigned)(GetCurrentProcessId() * 2654435761u >> 8)); _putenv_s("PS3_NP_ONLINE_ID", me); _putenv_s("PS3_NET_TICKET", ""); _putenv_s("PS3_NET_ONLINE", "1"); }
    if (!np_vlan_on()) { printf("off\n"); return 1; }
    std::mutex lock; std::vector<uint32_t> want; bool over = false;
    std::thread([&] { char l[1024]; while (fgets(l, sizeof l, stdin)) { std::vector<uint32_t> v; unsigned a, b; int n; for (const char* p = l; v.size() < 30 && sscanf(p, " 10.77.%3u.%3u%n", &a, &b, &n) == 2; p += n) if (a < 256 && b < 256) v.push_back(a << 8 | b); std::lock_guard g(lock); want = v; } std::lock_guard g(lock); over = true; }).detach();
    for (;; Sleep(1000)) {
        std::vector<uint32_t> v; { std::lock_guard g(lock); if (over) break; v = want; }
        const int state = np_vlan_state(); if (state == NP_VLAN_WRONG_VERSION || state == NP_VLAN_OFF) { printf("off\n"); fflush(stdout); break; }
        for (const uint32_t a : v) { const uint8_t ip[4] = { 10, 77, (uint8_t)(a >> 8), (uint8_t)a }; np_vlan_look(ip); np_vlan_quality_t q; if (np_vlan_quality(ip, &q) && q.rtt_ms >= 0) printf("10.77.%u.%u %d\n", a >> 8, a & 255, std::max(1, q.rtt_ms)); }
        fflush(stdout); }
    np_vlan_stop(); fflush(stdout); TerminateProcess(GetCurrentProcess(), 0); return 0;      /* the reader of stdin may still be inside */
}
