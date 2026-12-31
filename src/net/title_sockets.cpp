/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * The title's sockets on the players' network. Packets stay in memory: the network's thread puts them into the socket's queue, the title takes them out;
 * no socket of Windows is involved. Only datagrams: the title uses one UDP port (10029) for all of its LAN play. TCP sockets can be made, and
 * nobody answers on them. Names, texts of addresses and the start stay with the runtime (libs/network/sysNet.c).
 */
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include "ppu_recomp.h"
#include "../memory/vm_watch_hooks.h"      /* ps3recomp */
#include "players_net.h"
extern "C" { void ps3_hle_register_ctx(uint32_t nid, const char* name, void (*fn)(ppu_context*)); uint32_t sys_net_errno_loc(void); }

namespace pnet {
namespace {
enum { EBADF_ = 9, EINVAL_ = 22, EWOULDBLOCK_ = 35, EMSGSIZE_ = 40, EADDRINUSE_ = 48, ENETUNREACH_ = 51, ENOTCONN_ = 57, ETIMEDOUT_ = 60, ECONNREFUSED_ = 61 };      /* BSD's numbers */
constexpr uint32_t SOL = 0xFFFF, NBIO = 0x1100, RCVTIMEO = 0x1006, SNDTIMEO = 0x1005, SO_ERR = 0x1007, SO_TYPE_ = 0x1008, SNDBUF = 0x1001, RCVBUF = 0x1002, PEEK = 2, DONTWAIT = 0x80; constexpr int POLL_IN = 1, POLL_OUT = 4, POLL_BAD = 0x20;
constexpr size_t MOST = 4096;      /* packets that wait in one socket */
struct Packet { uint32_t ip; uint16_t port[2]; net::Bytes b; };
struct Socket { bool used = false, stream = false, p2p = false, nonblocking = false; uint16_t port[2]{}; uint32_t peer = 0; uint16_t peer_port[2]{}; uint64_t wait_us = 0; std::deque<Packet> in; };
Socket s_all[128]; std::mutex s_lock; std::condition_variable s_came; uint16_t s_free = 49152;
using Lock = std::unique_lock<std::mutex>;

uint32_t R(ppu_context* c, int n) { return (uint32_t)c->gpr[n]; }
void give(ppu_context* c, int32_t v) { c->gpr[3] = (uint64_t)(int64_t)v; }
void fail(ppu_context* c, int e) { if (const uint32_t at = sys_net_errno_loc()) vm_write32(at, (uint32_t)e); give(c, (int32_t)(0x80010200u | (uint32_t)e)); }
Socket* of(uint32_t s) { return s > 0 && s < 128 && s_all[s].used ? &s_all[s] : nullptr; }
void put(uint32_t ea, const void* p, size_t n) { vm_note_host_write((vm_base + ea), n); memcpy((vm_base + ea), p, n); }
void put_address(uint32_t ea, uint32_t len, uint32_t ip, const uint16_t port[2], bool p2p)
{
    if (ea) { uint8_t a[16]{ 16, 2, (uint8_t)(port[0] >> 8), (uint8_t)port[0], (uint8_t)(ip >> 24), (uint8_t)(ip >> 16), (uint8_t)(ip >> 8), (uint8_t)ip }; if (p2p) { a[8] = (uint8_t)(port[1] >> 8); a[9] = (uint8_t)port[1]; } put(ea, a, 16); }
    if (len) vm_write32(len, 16);
}
void need_port(Socket& s) { if (!s.port[0]) { if (++s_free < 49152) s_free = 49153; s.port[0] = s_free; } }

void h_socket(ppu_context* c)
{
    const uint32_t type = R(c, 4); Lock g(s_lock);
    for (int i = 1; i < 128; i++) if (!s_all[i].used) { s_all[i] = Socket(); s_all[i].used = true; s_all[i].stream = type == 1 || type == 10; s_all[i].p2p = type == 6 || type == 10; g.unlock(); fprintf(stderr, "[net] the title's socket %d, type %u\n", i, type); return give(c, i); }
    fail(c, 24);
}
void h_close(ppu_context* c) { Lock g(s_lock); Socket* s = of(R(c, 3)); if (!s) return fail(c, EBADF_); *s = Socket(); s_came.notify_all(); give(c, 0); }
void h_bind(ppu_context* c)
{
    Lock g(s_lock); Socket* s = of(R(c, 3)); const uint32_t a = R(c, 4); if (!s) return fail(c, EBADF_); if (!a) return fail(c, EINVAL_); const uint16_t port = vm_read16(a + 2), v = s->p2p ? vm_read16(a + 8) : 0;
    if (port) for (Socket& o : s_all) if (&o != s && o.used && o.stream == s->stream && o.port[0] == port && o.port[1] == v) return fail(c, EADDRINUSE_);
    s->port[0] = port; s->port[1] = v; need_port(*s); const unsigned p = s->port[0]; g.unlock(); fprintf(stderr, "[net] the title listens on port %u\n", p); give(c, 0);
}
void h_listen(ppu_context* c) { Lock g(s_lock); of(R(c, 3)) ? give(c, 0) : fail(c, EBADF_); }
void h_accept(ppu_context* c)      /* nobody ever comes */
{
    Lock g(s_lock); const uint32_t n = R(c, 3); Socket* s = of(n); if (!s) return fail(c, EBADF_); if (s->nonblocking) return fail(c, EWOULDBLOCK_);
    s_came.wait(g, [&] { return !s_all[n].used; }); fail(c, EBADF_);
}
void h_connect(ppu_context* c)
{
    Lock g(s_lock); Socket* s = of(R(c, 3)); const uint32_t a = R(c, 4); if (!s) return fail(c, EBADF_); if (!a) return fail(c, EINVAL_); if (s->stream) return fail(c, ECONNREFUSED_);
    need_port(*s); s->peer = vm_read32(a + 4); s->peer_port[0] = vm_read16(a + 2); s->peer_port[1] = s->p2p ? vm_read16(a + 8) : 0; give(c, 0);
}
void h_shutdown(ppu_context* c) { Lock g(s_lock); of(R(c, 3)) ? give(c, 0) : fail(c, EBADF_); }

void send_to(ppu_context* c, uint32_t a)      /* a: the address, 0 = where it is connected to */
{
    const uint32_t from = R(c, 4), n = R(c, 5); uint32_t ip; uint16_t me[2], to[2];
    { Lock g(s_lock); Socket* s = of(R(c, 3)); if (!s) return fail(c, EBADF_); if (s->stream) return fail(c, ENOTCONN_); if (n > 2048) return fail(c, EMSGSIZE_);
      if (a) { ip = vm_read32(a + 4); to[0] = vm_read16(a + 2); to[1] = s->p2p ? vm_read16(a + 8) : 0; } else { if (!s->peer_port[0]) return fail(c, ENOTCONN_); ip = s->peer; to[0] = s->peer_port[0]; to[1] = s->peer_port[1]; }
      need_port(*s); me[0] = s->port[0]; me[1] = s->port[1]; }
    uint8_t b[2048]; memcpy(b, (vm_base + from), n); const uint32_t mine = address(); const bool all = ip == 0xFFFFFFFFu || ((ip & 0xFFFF0000u) == NET && (ip & 0xFF) == 0xFF);
    if (all || ip == mine || ip >> 24 == 127) title_deliver(mine, me, to, b, n);      /* as on the console, one hears oneself */
    if (all || ip != mine) title_sends(ip, all, me, to, b, n);
    give(c, (int32_t)n);      /* what does not get there is lost, as packets are */
}
void h_send(ppu_context* c) { send_to(c, 0); }
void h_sendto(ppu_context* c) { send_to(c, R(c, 7)); }

void receive(ppu_context* c, uint32_t from, uint32_t from_len)
{
    const uint32_t n = R(c, 3), to = R(c, 4), room = R(c, 5), flags = R(c, 6); Lock g(s_lock); Socket* s = of(n); if (!s) return fail(c, EBADF_); if (s->stream) return fail(c, ENOTCONN_);
    if (s->in.empty()) {
        if (s->nonblocking || (flags & DONTWAIT)) return fail(c, EWOULDBLOCK_); const auto there = [&] { return !s_all[n].used || !s_all[n].in.empty(); };
        if (s->wait_us) { if (!s_came.wait_for(g, std::chrono::microseconds(s->wait_us), there)) return fail(c, EWOULDBLOCK_); } else s_came.wait(g, there);
        if (!s_all[n].used) return fail(c, EBADF_); }
    Packet p; if (flags & PEEK) p = s->in.front(); else { p = std::move(s->in.front()); s->in.pop_front(); } const bool p2p = s->p2p; g.unlock();
    const uint32_t k = std::min<uint32_t>(room, (uint32_t)p.b.size()); put(to, p.b.data(), k); if (from) put_address(from, from_len, p.ip, p.port, p2p); give(c, (int32_t)k);
}
void h_recv(ppu_context* c) { receive(c, 0, 0); }
void h_recvfrom(ppu_context* c) { receive(c, R(c, 7), R(c, 8)); }

void h_setsockopt(ppu_context* c)
{
    Lock g(s_lock); Socket* s = of(R(c, 3)); if (!s) return fail(c, EBADF_); const uint32_t v = R(c, 6);
    if (R(c, 4) == SOL && v) { if (R(c, 5) == NBIO) s->nonblocking = vm_read32(v) != 0; else if (R(c, 5) == RCVTIMEO && R(c, 7) >= 16) s->wait_us = vm_read64(v) * 1000000ull + vm_read64(v + 8); }
    give(c, 0);      /* the rest makes no difference here */
}
void h_getsockopt(ppu_context* c)
{
    Lock g(s_lock); Socket* s = of(R(c, 3)); if (!s) return fail(c, EBADF_); uint32_t v = 0;
    if (R(c, 4) == SOL) switch (R(c, 5)) { case NBIO: v = s->nonblocking; break; case SO_TYPE_: v = s->stream ? 1 : 2; break; case SNDBUF: case RCVBUF: v = 65536; break; default: break; }
    if (R(c, 6)) vm_write32(R(c, 6), v); if (R(c, 7)) vm_write32(R(c, 7), 4); give(c, 0);
}
void h_getsockname(ppu_context* c) { uint16_t p[2]; bool p2p; { Lock g(s_lock); Socket* s = of(R(c, 3)); if (!s) return fail(c, EBADF_); p[0] = s->port[0]; p[1] = s->port[1]; p2p = s->p2p; } put_address(R(c, 4), R(c, 5), address(), p, p2p); give(c, 0); }

int ready(uint32_t n, int want) { const Socket* s = of(n); if (!s) return POLL_BAD; return want & ((s->in.empty() ? 0 : POLL_IN) | (s->stream ? 0 : POLL_OUT)); }
template <class F> int wait_for(Lock& g, int64_t us, F&& count) { int n = count(); if (n || !us) return n; const auto some = [&] { return (n = count()) != 0; }; if (us < 0) s_came.wait(g, some); else s_came.wait_for(g, std::chrono::microseconds(us), some); return n; }
void h_poll(ppu_context* c)      /* { socket s32, wanted s16, there s16 } */
{
    const uint32_t f = R(c, 3), n = R(c, 4); const int32_t ms = (int32_t)R(c, 5); if (n > 128 || (n && !f)) return fail(c, EINVAL_); Lock g(s_lock);
    const int r = wait_for(g, ms < 0 ? -1 : (int64_t)ms * 1000, [&] { int k = 0; for (uint32_t i = 0; i < n; i++) k += ready(vm_read32(f + 8 * i), (int16_t)vm_read16(f + 8 * i + 4)) != 0; return k; });
    for (uint32_t i = 0; i < n; i++) vm_write16(f + 8 * i + 6, (uint16_t)ready(vm_read32(f + 8 * i), (int16_t)vm_read16(f + 8 * i + 4))); give(c, r);
}
void h_select(ppu_context* c)      /* sets of 1024 bits in words of 32 */
{
    const uint32_t n = std::min(R(c, 3), 128u), set[3] = { R(c, 4), R(c, 5), R(c, 6) }, tv = R(c, 7); uint32_t want[3][4]{}, got[3][4]{};
    for (int k = 0; k < 3; k++) if (set[k]) for (uint32_t i = 0; i < 4; i++) want[k][i] = vm_read32(set[k] + 4 * i);
    const int64_t us = tv ? (int64_t)(vm_read64(tv) * 1000000ull + vm_read64(tv + 8)) : -1; Lock g(s_lock); bool wrong = false;
    const int r = wait_for(g, us, [&] { int count = 0; memset(got, 0, sizeof got); for (uint32_t i = 0; i < n; i++) for (int k = 0; k < 2; k++) if (want[k][i / 32] >> (i % 32) & 1) { const int x = ready(i, k ? POLL_OUT : POLL_IN); if (x == POLL_BAD) wrong = true; else if (x) { got[k][i / 32] |= 1u << (i % 32); count++; } } return wrong ? 1 : count; });
    if (wrong) return fail(c, EBADF_);
    for (int k = 0; k < 3; k++) if (set[k]) for (uint32_t i = 0; i < 32; i++) vm_write32(set[k] + 4 * i, i < 4 ? got[k][i] : 0); give(c, r);
}
}

void title_deliver(uint32_t ip, const uint16_t from[2], const uint16_t to[2], const void* p, uint32_t n)
{
    bool any = false; { Lock g(s_lock); for (Socket& s : s_all) {
        if (!s.used || s.stream || s.port[0] != to[0] || s.port[1] != to[1] || (s.peer_port[0] && (s.peer != ip || s.peer_port[0] != from[0]))) continue;
        if (s.in.size() >= MOST) s.in.pop_front(); s.in.push_back({ ip, { from[0], from[1] }, net::Bytes((const uint8_t*)p, (const uint8_t*)p + n) }); any = true; } }
    if (any) s_came.notify_all();
}
void title_register()
{
    static const struct { uint32_t nid; const char* name; void (*f)(ppu_context*); } all[] = {
        { 0x9C056962, "socket", h_socket }, { 0x6DB6E8CD, "socketclose", h_close }, { 0xB0A59804, "bind", h_bind }, { 0x28E208BB, "listen", h_listen }, { 0xC94F6939, "accept", h_accept }, { 0x64F66D35, "connect", h_connect },
        { 0xA50777C6, "shutdown", h_shutdown }, { 0xDC751B40, "send", h_send }, { 0x9647570B, "sendto", h_sendto }, { 0xFBA04F37, "recv", h_recv }, { 0x1F953B9F, "recvfrom", h_recvfrom }, { 0x88F03575, "setsockopt", h_setsockopt },
        { 0x5A045BD1, "getsockopt", h_getsockopt }, { 0x13EFE7F5, "getsockname", h_getsockname }, { 0x051EE3EE, "socketpoll", h_poll }, { 0x3F09E20A, "socketselect", h_select } };
    for (const auto& x : all) ps3_hle_register_ctx(x.nid, x.name, x.f);
}
}
