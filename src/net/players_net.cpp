/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include "players_net.h"
#ifdef TM_HAVE_PLUM
#define PLUM_STATIC
#include <plum/plum.h>
#endif
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")

namespace pnet {
using namespace net;
namespace {
/* What is said to the server: server/rooms/src/wire.rs. */
enum : uint8_t { HELLO = 1, NONCE, PROOF, WELCOME, REFUSED, WAYS, MEET, PEER, NOBODY, ROOM, ROOMS, ALIVE };
constexpr uint8_t UDP = 0xD7, SEE = 1, SEEN_ = 0x81, PASSED = 0x82, R_VERSION = 2;
constexpr int PORT = 36110; constexpr const char* TITLE = "BCES01400";
constexpr uint32_t SEARCH = 160, ANSWER_MOST = 1024;      /* the title's question for rooms has this length */

struct Out { Bytes b; explicit Out(uint8_t kind) : b{ 0, 0, kind } {}
    Out& raw(const void* p, size_t n) { b.insert(b.end(), (const uint8_t*)p, (const uint8_t*)p + n); return *this; } Out& u8(uint8_t v) { b.push_back(v); return *this; } Out& u16(uint16_t v) { return u8((uint8_t)(v >> 8)).u8((uint8_t)v); }
    Out& text(const std::string& s) { const size_t n = std::min<size_t>(s.size(), 255); return u8((uint8_t)n).raw(s.data(), n); } const Bytes& done() { b[0] = (uint8_t)((b.size() - 2) >> 8); b[1] = (uint8_t)(b.size() - 2); return b; } };
struct In { const uint8_t* p; size_t n; bool ok = true; const uint8_t* raw(size_t k) { static const uint8_t none[256]{}; if (k > n) { ok = false; n = 0; return none; } const uint8_t* r = p; p += k; n -= k; return r; }
    uint8_t u8() { return *raw(1); } uint16_t u16() { const uint8_t* r = raw(2); return (uint16_t)(r[0] << 8 | r[1]); } };

std::string env(const char* n) { const char* e = getenv(n); return e ? e : ""; }
uint64_t now() { static const uint64_t f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return (uint64_t)x.QuadPart; }(); LARGE_INTEGER t; QueryPerformanceCounter(&t); const uint64_t c = (uint64_t)t.QuadPart; return 1000 * SEC + c / f * SEC + c % f * SEC / f; }

std::string s_version, s_server_name, s_wish, s_name; int s_port = PORT; bool s_log; std::string s_bind;
std::atomic<int> s_state{ CONNECTING }; std::atomic<uint32_t> s_me{ 0 }, s_lists{ 0 }; std::atomic<bool> s_over{ false }; std::atomic<void (*)(uint32_t, const void*, uint32_t)> s_side{ nullptr };
std::mutex s_first; std::condition_variable s_told; bool s_known;      /* s_name and s_known; told when the server has answered, or cannot */
Keys* s_keys; Ways* s_ways; std::mutex s_lock;      /* s_ways, s_token; held for thinking only */
uint64_t s_token; uint16_t s_second; Addr s_server; std::atomic<bool> s_seen{ false };
SOCKET s_udp = INVALID_SOCKET; bool s_v6; std::mutex s_line_lock; SOCKET s_line = INVALID_SOCKET;
std::mutex s_door_lock; Addr s_door;
/* rooms */
std::mutex s_room_lock; Bytes s_question /* the title's own words */, s_answer; uint16_t s_ports[4] = { 10029, 0, 10029, 0 }; uint64_t s_answered, s_asked_us, s_told_room; bool s_told_any, s_searching; std::vector<Room> s_rooms; uint64_t s_search_at; uint16_t s_search_from[2], s_search_to[2];

sockaddr_storage wide(const Addr& a, int& n)
{
    sockaddr_storage s{}; if (s_v6) { auto& x = (sockaddr_in6&)s; x.sin6_family = AF_INET6; memcpy(&x.sin6_addr, a.ip, 16); x.sin6_port = htons(a.port); n = sizeof x; } else { auto& x = (sockaddr_in&)s; x.sin_family = AF_INET; memcpy(&x.sin_addr, a.ip + 12, 4); x.sin_port = htons(a.port); n = sizeof x; } return s;
}
Addr narrow(const sockaddr_storage& s) { Addr a; if (s.ss_family == AF_INET6) { const auto& x = (const sockaddr_in6&)s; memcpy(a.ip, &x.sin6_addr, 16); a.port = ntohs(x.sin6_port); } else { const auto& x = (const sockaddr_in&)s; a = Addr::of4((const uint8_t*)&x.sin_addr, ntohs(x.sin_port)); } return a; }
void to_udp(const Addr& a, const void* p, size_t n) { if (!s_v6 && !a.v4()) return; int k; const auto s = wide(a, k); sendto(s_udp, (const char*)p, (int)n, 0, (const sockaddr*)&s, k); }

/* To the server. Its frames are small; a line that does not even take those is as good as broken. */
bool say(const Bytes& b)
{
    std::lock_guard g(s_line_lock); if (s_line == INVALID_SOCKET) return false;
    for (size_t at = 0; at < b.size();) { const int k = send(s_line, (const char*)b.data() + at, (int)(b.size() - at), 0); if (k <= 0) { shutdown(s_line, SD_BOTH); return false; } at += (size_t)k; }
    return true;
}
/* What Ways wants, after its lock is given back. */
void act(std::vector<Act>&& all)
{
    for (Act& a : all) switch (a.what) {
        case Act::SEND: to_udp(a.to, a.data.data(), a.data.size()); break;
        case Act::MEET: say(Out(MEET).u16(a.who).done()); break;
        case Act::TITLE: title_deliver(NET | a.who, a.from, a.dest, a.data.data(), (uint32_t)a.data.size()); break;
        case Act::SIDE: if (const auto f = s_side.load()) f(NET | a.who, a.data.data(), (uint32_t)a.data.size()); break;
        case Act::LOG: fprintf(stderr, "[net] %s\n", a.text.c_str()); break; }
}
template <class F> void with(F&& f) { std::vector<Act> a; { std::lock_guard g(s_lock); f(*s_ways); a.swap(s_ways->out); } act(std::move(a)); }

/* ---- the UDP side */
void udp_work()
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL); static uint8_t b[4096]; uint64_t shown = 0; uint32_t word = 0;
    while (!s_over) {
        uint64_t t = now(), wait = 10 * MS;
        with([&](Ways& w) { w.tick(t); const uint64_t n = w.next(t); wait = std::min<uint64_t>(n - t, w.up().empty() ? 50 * MS : 5 * MS); });
        if (uint64_t token; s_me && t - shown > (s_seen ? 5 * SEC : 300 * MS)) {      /* shows the server where we are, and keeps the router's port open */
            shown = t; Addr to; uint16_t second; { std::lock_guard g(s_lock); token = s_token; to = s_server; second = s_second; }
            uint8_t d[32]{ UDP, SEE }; for (int i = 0; i < 8; i++) d[2 + i] = (uint8_t)(token >> (56 - 8 * i)); word++; memcpy(d + 10, &word, 4); to_udp(to, d, sizeof d); if (second) { to.port = second; to_udp(to, d, sizeof d); } }
        WSAPOLLFD f{ s_udp, POLLRDNORM, 0 }; if (WSAPoll(&f, 1, (int)(wait / MS)) <= 0) continue;
        for (int k = 0; k < 256; k++) {
            sockaddr_storage s; int sn = sizeof s; const int n = recvfrom(s_udp, (char*)b, sizeof b, 0, (sockaddr*)&s, &sn); if (n < 0) { if (WSAGetLastError() == WSAEMSGSIZE || WSAGetLastError() == WSAECONNRESET) continue; break; } if (n < 2) continue;
            const Addr from = narrow(s); t = now();
            if (b[0] != UDP) { with([&](Ways& w) { w.datagram(t, from, b, (size_t)n); }); continue; }
            { std::lock_guard g(s_lock); if (!(from == s_server) && !(!memcmp(from.ip, s_server.ip, 16) && from.port == s_second)) continue; }
            if (b[1] == SEEN_ && n >= 24) { if (!s_seen.exchange(true)) { Addr a; memcpy(a.ip, b + 6, 16); a.port = (uint16_t)(b[22] << 8 | b[23]); fprintf(stderr, "[net] the server sees us%s%s\n", s_log ? " at " : "", s_log ? a.text().c_str() : ""); } }
            else if (b[1] == PASSED && n > 4) with([&](Ways& w) { w.passed(t, (uint16_t)(b[2] << 8 | b[3]), b + 4, (size_t)n - 4); });
        }
    }
}
bool open_udp()
{
    const auto make = [](int family, const sockaddr* a, int n) { const SOCKET s = socket(family, SOCK_DGRAM, 0); if (s == INVALID_SOCKET) return s; if (family == AF_INET6) { DWORD off = 0; setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (const char*)&off, sizeof off); }
        if (bind(s, a, n)) { closesocket(s); return (SOCKET)INVALID_SOCKET; } return s; };
    if (s_bind.empty()) { sockaddr_in6 a{}; a.sin6_family = AF_INET6; s_udp = make(AF_INET6, (sockaddr*)&a, sizeof a); s_v6 = s_udp != INVALID_SOCKET; }
    if (s_udp == INVALID_SOCKET) { sockaddr_in a{}; a.sin_family = AF_INET; if (!s_bind.empty()) inet_pton(AF_INET, s_bind.c_str(), &a.sin_addr); s_udp = make(AF_INET, (sockaddr*)&a, sizeof a); }
    if (s_udp == INVALID_SOCKET) return false;
    u_long one = 1; ioctlsocket(s_udp, FIONBIO, &one); int big = 1 << 20; setsockopt(s_udp, SOL_SOCKET, SO_RCVBUF, (const char*)&big, sizeof big); setsockopt(s_udp, SOL_SOCKET, SO_SNDBUF, (const char*)&big, sizeof big);
    DWORD off = 0, n; WSAIoctl(s_udp, _WSAIOW(IOC_VENDOR, 12) /* SIO_UDP_CONNRESET */, &off, sizeof off, nullptr, 0, &n, nullptr, nullptr); return true;
}
uint16_t udp_port() { sockaddr_storage s; int n = sizeof s; return getsockname(s_udp, (sockaddr*)&s, &n) ? 0 : narrow(s).port; }

/* ---- where others may reach us */
Bytes our_ways()
{
    std::vector<Known> v; const uint16_t port = udp_port();
    if (!s_bind.empty()) { uint8_t a[4]; if (inet_pton(AF_INET, s_bind.c_str(), a) == 1) v.push_back({ OWN, Addr::of4(a, port) }); }
    else {
        ULONG n = 32768; std::vector<uint8_t> b; ULONG r; do { b.resize(n); r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS, nullptr, (IP_ADAPTER_ADDRESSES*)b.data(), &n); } while (r == ERROR_BUFFER_OVERFLOW && n < 1 << 20);
        std::vector<Known> later; int six = 0;
        if (!r) for (auto* a = (IP_ADAPTER_ADDRESSES*)b.data(); a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue; const bool leads_out = a->FirstGatewayAddress != nullptr;
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
                if (u->DadState != IpDadStatePreferred) continue; sockaddr_storage s{}; memcpy(&s, u->Address.lpSockaddr, (size_t)std::min<int>(u->Address.iSockaddrLength, sizeof s)); Addr x = narrow(s); x.port = port;
                if (s.ss_family == AF_INET) { if (x.ip[12] == 169 && x.ip[13] == 254) continue; (leads_out ? v : later).push_back({ OWN, x }); }
                else if (s_v6 && leads_out && (x.ip[0] & 0xE0) == 0x20 && six < 3) { six++; later.push_back({ V6, x }); } } }
        std::stable_sort(later.begin(), later.end(), [](const Known& a, const Known& b) { return a.kind > b.kind; }); v.insert(v.end(), later.begin(), later.end());      /* networks that lead nowhere (virtual machines) last */
    }
    { std::lock_guard g(s_door_lock); if (s_door.port) v.insert(v.begin(), { DOOR, s_door }); }
    if (v.size() > 10) v.resize(10);
    Out o(WAYS); o.u8((uint8_t)v.size()); for (const Known& k : v) o.u8(k.kind).raw(k.at.ip, 16).u16(k.at.port); return o.done();
}
#ifdef TM_HAVE_PLUM
void plum_said(int, plum_state_t state, const plum_mapping_t* m)
{
    Addr a; uint8_t ip[4]; if (state == PLUM_STATE_SUCCESS && m && m->external_port && inet_pton(AF_INET, m->external_host, ip) == 1) a = Addr::of4(ip, m->external_port);
    std::lock_guard g(s_door_lock); if (!(s_door == a)) { s_door = a; fprintf(stderr, "[net] %s\n", a.port ? "the router has opened a port" : "no port in the router any more"); }
}
void open_door() { plum_config_t c{}; c.log_level = s_log ? PLUM_LOG_LEVEL_INFO : PLUM_LOG_LEVEL_NONE; c.log_callback = [](plum_log_level_t, const char* s) { fprintf(stderr, "[net] router: %s\n", s); }; if (plum_init(&c)) return; plum_mapping_t m{}; m.protocol = PLUM_IP_PROTOCOL_UDP; m.internal_port = m.external_port = udp_port(); plum_create_mapping(&m, plum_said); }
#endif

/* ---- rooms. The title looks for rooms by a question to everybody in its LAN, and a host answers. We ask our own title in the server's name what it says
 * about its room, the server keeps that, and gives it to whoever asks. */
void ask_title(uint64_t t)
{
    Bytes q; uint16_t from[2], to[2]; { std::lock_guard g(s_room_lock); if (s_question.empty() || t - s_asked_us < 2 * SEC) return; s_asked_us = t; q = s_question; from[0] = s_ports[0]; from[1] = s_ports[1]; to[0] = s_ports[2]; to[1] = s_ports[3]; }
    title_deliver(ASKER, from, to, q.data(), (uint32_t)q.size());
}
void tell_room(uint64_t t)
{
    Bytes a; { std::lock_guard g(s_room_lock); const bool room = s_answered && t - s_answered < 5 * SEC;
        if (room ? t - s_told_room < 5 * SEC : !s_told_any) return; s_told_room = t; s_told_any = room; if (room) a = s_answer; }
    say(Out(ROOM).raw(a.data(), a.size()).done()); if (s_log) fprintf(stderr, "[net] our room: %s\n", a.empty() ? "none" : "told");
}
void search() { { std::lock_guard g(s_room_lock); const uint64_t t = now(); if (s_searching && t - s_search_at < 3 * SEC) return; s_searching = true; s_search_at = t; } if (s_state == JOINED) say(Out(ROOMS).done()); }
std::vector<std::pair<uint16_t, Bytes>> s_list;      /* the server's list while it comes in; its thread only */
void rooms(In in)
{
    const bool last = in.u8() != 0; while (in.n && in.ok) { const uint16_t at = in.u16(), n = in.u16(); const uint8_t* p = in.raw(n); if (in.ok && s_list.size() < 500) s_list.emplace_back(at, Bytes(p, p + n)); }
    if (!last) return; uint16_t from[2], to[2]; bool wanted; { std::lock_guard g(s_room_lock); wanted = s_searching; s_searching = false; for (int i = 0; i < 2; i++) { from[i] = s_search_to[i]; to[i] = s_search_from[i]; } }
    { std::vector<Room> v; for (auto& [at, b] : s_list) if ((NET | at) != s_me) v.push_back({ NET | at, b }); std::lock_guard g(s_room_lock); s_rooms = std::move(v); }
    if (wanted) { int n = 0; for (auto& [at, b] : s_list) if ((NET | at) != s_me) { title_deliver(NET | at, from, to, b.data(), (uint32_t)b.size()); n++; } s_lists++; if (s_log) fprintf(stderr, "[net] rooms: %d\n", n); }
    s_list.clear();
}

/* ---- the line to the server */
void known(const std::string& name) { std::lock_guard g(s_first); if (!name.empty()) s_name = name; s_known = true; s_told.notify_all(); }
SOCKET call_server(Addr& at)
{
    addrinfo h{}, *r = nullptr; h.ai_family = s_v6 ? AF_UNSPEC : AF_INET; h.ai_socktype = SOCK_STREAM; if (getaddrinfo(s_server_name.c_str(), std::to_string(s_port).c_str(), &h, &r)) return INVALID_SOCKET;
    SOCKET got = INVALID_SOCKET;
    for (auto* a = r; a && got == INVALID_SOCKET && !s_over; a = a->ai_next) {
        const SOCKET s = socket(a->ai_family, SOCK_STREAM, 0); if (s == INVALID_SOCKET) continue; if (!s_bind.empty()) { sockaddr_in b{}; b.sin_family = AF_INET; inet_pton(AF_INET, s_bind.c_str(), &b.sin_addr); bind(s, (sockaddr*)&b, sizeof b); }
        u_long one = 1; ioctlsocket(s, FIONBIO, &one); connect(s, a->ai_addr, (int)a->ai_addrlen); WSAPOLLFD f{ s, POLLWRNORM, 0 }; int e = 0, n = sizeof e;
        if (WSAPoll(&f, 1, 5000) == 1 && !(f.revents & (POLLERR | POLLHUP)) && !getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&e, &n) && !e) { BOOL yes = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&yes, sizeof yes); sockaddr_storage x{}; memcpy(&x, a->ai_addr, a->ai_addrlen); at = narrow(x); got = s; } else closesocket(s); }
    freeaddrinfo(r); return got;
}
/* One connection, until it ends. */
void talk(SOCKET s, const Addr& at, const uint8_t session[16])
{
    { std::lock_guard g(s_line_lock); s_line = s; }
    say(Out(HELLO).raw("SYE1", 4).text(s_version).text(TITLE).text(s_wish).raw(session, 16).raw(s_keys->open_half(), 64).u16((uint16_t)s_me.load()).done());
    Bytes in; uint8_t b[8192]; uint64_t heard = now(), alive = heard, looked = 0; Bytes ways; bool joined = false;
    while (!s_over) {
        uint64_t t = now();
        if (joined) { ask_title(t); tell_room(t); if (t - alive > 10 * SEC) { alive = t; say(Out(ALIVE).done()); } if (t - looked > (looked ? 10 : 0) * SEC || (s_door_lock.lock(), [] { const bool d = s_door.port != 0; s_door_lock.unlock(); static bool was; const bool n = d != was; was = d; return n; }())) { looked = t; Bytes w = our_ways(); if (w != ways) { ways = std::move(w); say(ways); } } }
        if (t - heard > (joined ? 35 : 10) * SEC) break;
        WSAPOLLFD f{ s, POLLRDNORM, 0 }; if (WSAPoll(&f, 1, 100) <= 0) continue; const int n = recv(s, (char*)b, sizeof b, 0); if (n < 0 && WSAGetLastError() == WSAEWOULDBLOCK) continue; if (n <= 0) break;
        heard = t = now(); in.insert(in.end(), b, b + n); size_t p = 0;
        while (in.size() - p >= 3) {
            const size_t len = (size_t)in[p] << 8 | in[p + 1]; if (!len) return; if (in.size() - p < 2 + len) break; const uint8_t kind = in[p + 2]; In x{ in.data() + p + 3, len - 1 }; p += 2 + len;
            if (kind == NONCE && x.n == 32) { uint8_t m[32]{}; const std::string k = env("PS3_NET_TICKET"); if (!k.empty()) { Bytes d(x.p, x.p + 32); d.insert(d.end(), s_wish.begin(), s_wish.end()); hmac(k.data(), k.size(), d.data(), d.size(), m); } say(Out(PROOF).raw(m, 32).done()); }
            else if (kind == WELCOME) {
                const uint16_t me = x.u16(); uint64_t token = 0; for (int i = 0; i < 8; i++) token = token << 8 | x.u8(); const bool relay = x.u8() != 0, mine = x.u8() != 0; const size_t k = x.u8(); const std::string name((const char*)x.raw(k), k); const uint16_t second = x.u16(); if (!x.ok) return;
                with([&](Ways& w) { s_token = token; s_server = at; s_second = second; w.joined(t, me, at, token, relay); }); s_seen = false; s_me = NET | me; { std::lock_guard g(s_room_lock); s_told_any = false; s_told_room = 0; s_searching = false; }
                fprintf(stderr, "[net] %s is 10.77.%u.%u%s%s\n", name.c_str(), me >> 8, me & 255, mine ? ", signed in" : "", relay ? "" : ", no relay"); s_state = JOINED; joined = true; known(name); }
            else if (kind == REFUSED) { const uint8_t why = x.u8(); fprintf(stderr, "[net] the server says no (%u) %.*s\n", why, (int)std::min<size_t>(x.n, 100), (const char*)x.p); if (why == R_VERSION) s_state = WRONG_VERSION; known(""); return; }
            else if (kind == PEER && joined) { const uint16_t who = x.u16(); const uint8_t* key = x.raw(64); std::vector<Known> v; for (int k = x.u8(); k > 0 && x.ok; k--) { Known w; w.kind = x.u8(); memcpy(w.at.ip, x.raw(16), 16); w.at.port = x.u16(); if (x.ok) v.push_back(w); } if (x.ok) with([&](Ways& w) { w.peer(t, who, key, v); }); }
            else if (kind == NOBODY && joined) { const uint16_t who = x.u16(); with([&](Ways& w) { w.nobody(t, who); }); }
            else if (kind == ROOMS && joined) rooms(x);
        }
        in.erase(in.begin(), in.begin() + (ptrdiff_t)p); if (in.size() > 70000) break;
    }
}
void server_work()
{
    uint8_t session[16]; random_bytes(session, 16); int tries = 0;
    while (!s_over) {
        Addr at; const SOCKET s = call_server(at); const uint64_t t = now(); s_list.clear();
        if (s != INVALID_SOCKET) { talk(s, at, session); { std::lock_guard g(s_line_lock); s_line = INVALID_SOCKET; } closesocket(s); if (now() - t > 20 * SEC) tries = 0; if (!s_over && s_state == JOINED) fprintf(stderr, "[net] the line to the server is broken\n"); }
        if (s_state != WRONG_VERSION) { bool others; { std::lock_guard g(s_lock); others = !s_ways->up().empty(); } if (!others && (s == INVALID_SOCKET || tries)) { if (s_state != NO_SERVER) fprintf(stderr, "[net] no server\n"); s_state = NO_SERVER; } known(""); }
        for (uint64_t wait = s_state == WRONG_VERSION ? 60 * SEC : std::min<uint64_t>(15 * SEC, (500 * MS) << std::min(tries, 5)), end = now() + wait; now() < end && !s_over;) Sleep(50); tries++;
    }
}
bool good(const std::string& n) { const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }; return n.size() >= 3 && n.size() <= 16 && letter(n[0]) && std::all_of(n.begin(), n.end(), [&](char c) { return letter(c) || (c >= '0' && c <= '9') || c == '_' || c == '-'; }); }
}

void version(const char* v) { s_version = v; }
bool on()
{
    static const bool is = [] {
        const std::string at = env("PS3_NET_LAN"); if (at.empty()) return false; WSADATA w; if (WSAStartup(MAKEWORD(2, 2), &w)) return false;
        /* host, host:port, [IPv6]:port */
        const size_t c = at.rfind(':'); const bool port = c != std::string::npos && (at.find(':') == c || (c && at[c - 1] == ']')); s_server_name = at.substr(0, port ? c : at.size()); if (port) s_port = atoi(at.c_str() + c + 1); if (s_server_name.size() > 2 && s_server_name[0] == '[') s_server_name = s_server_name.substr(1, s_server_name.size() - 2);
        s_wish = env("PS3_NP_ONLINE_ID"); if (!good(s_wish)) s_wish = "Player"; s_name = s_wish; s_log = env("PS3_NET_LOG") == "1"; s_bind = env("PS3_NET_BIND");
        s_keys = new Keys; s_ways = new Ways(*s_keys); s_ways->chatty = s_log; const std::string r = env("PS3_NET_RELAY"), d = env("PS3_NET_DUP"); if (r == "0") s_ways->relay = Ways::NO_RELAY; if (r == "only") s_ways->relay = Ways::ONLY_RELAY; if (!d.empty()) s_ways->dup = atoi(d.c_str());
        if (!open_udp()) { fprintf(stderr, "[net] no UDP socket (%d)\n", WSAGetLastError()); s_state = OFF; known(""); return true; }
        std::thread(udp_work).detach(); std::thread(server_work).detach(); atexit(stop);
#ifdef TM_HAVE_PLUM
        if (env("PS3_NET_DOOR") != "0" && s_bind.empty() && env("TM_PING") != "1") std::thread(open_door).detach();
#endif
        return true; }();
    return is;
}
State state() { return (State)s_state.load(); }
static void wait(int ms) { std::unique_lock g(s_first); if (ms) s_told.wait_for(g, std::chrono::milliseconds(ms), [] { return s_known; }); }
uint32_t address(int ms) { if (!s_me) wait(ms); const uint32_t a = s_me; return a ? a : NOT_YET; }
std::string name(int ms) { wait(ms); std::lock_guard g(s_first); return s_name; }
void stop()
{
    if (!s_ways || s_over.exchange(true)) return; with([](Ways& w) { w.bye(now()); }); { std::lock_guard g(s_line_lock); if (s_line != INVALID_SOCKET) shutdown(s_line, SD_BOTH); }
#ifdef TM_HAVE_PLUM
    { bool open; { std::lock_guard g(s_door_lock); open = s_door.port != 0; } if (open) { std::atomic<bool>* done = new std::atomic<bool>{ false }; std::thread([done] { plum_cleanup(); *done = true; }).detach(); for (int i = 0; i < 100 && !*done; i++) Sleep(10); } }      /* the router's port is closed again */
#endif
}
std::vector<uint32_t> players() { std::vector<uint32_t> v; if (!s_ways) return v; std::lock_guard g(s_lock); for (const uint16_t w : s_ways->up()) v.push_back(NET | w); return v; }
bool quality(uint32_t who, Quality& q) { q = {}; if (!s_ways || (who & 0xFFFF0000u) != NET) return false; std::lock_guard g(s_lock); return s_ways->quality(now(), (uint16_t)who, q); }
void look(uint32_t who) { if (s_ways && (who & 0xFFFF0000u) == NET) with([&](Ways& w) { w.look(now(), (uint16_t)who); }); }
bool side(uint32_t who, const void* p, uint32_t n) { bool r = false; if (s_ways && (who & 0xFFFF0000u) == NET) with([&](Ways& w) { r = w.side(now(), (uint16_t)who, p, n); }); return r; }
void on_side(void (*f)(uint32_t, const void*, uint32_t)) { s_side = f; }
uint32_t lists() { return s_lists; }
std::vector<Room> rooms(bool ask) { if (ask && s_state == JOINED) say(Out(ROOMS).done()); std::lock_guard g(s_room_lock); return s_rooms; }

void title_sends(uint32_t to_ip, bool everybody, const uint16_t from[2], const uint16_t to[2], const void* p, uint32_t n)
{
    if (everybody) {
        if (n != SEARCH) return;      /* only a search for rooms means something to people who are not here */
        { std::lock_guard g(s_room_lock); if (s_question.empty()) { fprintf(stderr, "[net] the title searches: %u bytes from port %u to %u\n", n, from[0], to[0]); if (s_log) { for (uint32_t i = 0; i < n; i++) fprintf(stderr, "%02x", ((const uint8_t*)p)[i]); fprintf(stderr, "\n"); } }
          s_question.assign((const uint8_t*)p, (const uint8_t*)p + n); for (int i = 0; i < 2; i++) { s_ports[i] = s_search_from[i] = from[i]; s_ports[2 + i] = s_search_to[i] = to[i]; }
          s_answered = 0; }      /* who looks for a room has none: gone from the list at once, not after a while */
        tell_room(now()); return search(); }
    if (to_ip == ASKER) { if (n <= ANSWER_MOST) { std::lock_guard g(s_room_lock); s_answer.assign((const uint8_t*)p, (const uint8_t*)p + n); s_answered = now(); } return; }
    if ((to_ip & 0xFFFF0000u) == NET && s_ways) with([&](Ways& w) { w.send(now(), (uint16_t)to_ip, from, to, p, n); });
}
}
