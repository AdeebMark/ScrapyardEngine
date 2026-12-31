/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include "ways.h"

namespace net {
namespace {
enum { PING = 1, PONG = 2, DATA = 3, SIDE = 4, BYE = 5 };
constexpr uint8_t SEALED = 0xD5, THROUGH = 0xD6, SERVER_UDP = 0xD7, PASS = 2;
constexpr size_t HEAD = 9, WAYS_MAX = 28, WAITING_MAX = 64;
constexpr uint64_t PLAYER_AFTER = 400 * MS, SERVER_AFTER = 900 * MS;      /* detours are only tried when nothing nearer has answered by then */
void p16(Bytes& b, uint16_t v) { b.push_back((uint8_t)(v >> 8)); b.push_back((uint8_t)v); }
void p32(Bytes& b, uint32_t v) { p16(b, (uint16_t)(v >> 16)); p16(b, (uint16_t)v); }
void SecureZeroMemory_(void* p, size_t n) { for (volatile uint8_t* x = (volatile uint8_t*)p; n--;) *x++ = 0; }
uint16_t g16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
uint32_t g32(const uint8_t* p) { return (uint32_t)g16(p) << 16 | g16(p + 2); }
}
const char* kind_name(int k) { static const char* const n[] = { "own network", "opened port", "IPv6", "public", "public, second", "guessed port", "seen", "through a player", "through the server" }; return k >= 0 && k <= 8 ? n[k] : "?"; }
std::string Addr::text() const
{
    char s[64]; if (v4()) snprintf(s, sizeof s, "%u.%u.%u.%u:%u", ip[12], ip[13], ip[14], ip[15], port);
    else snprintf(s, sizeof s, "[%x:%x:%x:%x:%x:%x:%x:%x]:%u", g16(ip), g16(ip + 2), g16(ip + 4), g16(ip + 6), g16(ip + 8), g16(ip + 10), g16(ip + 12), g16(ip + 14), port);
    return s;
}
void Ways::log(const char* f, ...) { char s[300]; va_list a; va_start(a, f); vsnprintf(s, sizeof s, f, a); va_end(a); Act x{ Act::LOG }; x.text = s; out.push_back(std::move(x)); }
std::string Ways::name(const Peer&, const Way& w) const { std::string s = kind_name(w.kind); if (w.kind == PLAYER) s += " 10.77." + std::to_string(w.via >> 8) + "." + std::to_string(w.via & 255); else if (w.kind != SERVER) s += " " + w.at.text(); return s; }

/* ---- who */
Ways::Peer& Ways::of(uint16_t who) { auto& p = peers_[who]; if (!p) { p = std::make_unique<Peer>(); p->who = who; } return *p; }
void Ways::joined(uint64_t now, uint16_t me, const Addr& server, uint64_t token, bool relays)
{
    if (me_ && me_ != me) { peers_.clear(); late_.clear(); }      /* another address: to the others we are somebody else now */
    me_ = me; server_ = server; token_ = token; server_relays_ = relays;
    for (auto& [w, p] : peers_) { p->none = false; if (p->use < 0 && active(*p, now)) { p->asks = 0; p->met = 0; } else if (p->use >= 0 && p->ways[p->use].kind == SERVER) ask(now, *p);      /* a server started anew passes nothing on before we have met there */ }
}
void Ways::want(uint64_t now, Peer& p)
{
    if (!active(p, now)) { p.began = now; p.asks = 0; p.met = 0; p.none = p.said = false; if (p.use >= 0 && now - p.heard > 10 * SEC) p.use = -1; }
    if (!p.began) p.began = now;
    p.wanted = now;
}
void Ways::ask(uint64_t now, Peer& p) { p.met = now; p.asks++; Act a{ Act::MEET }; a.who = p.who; out.push_back(std::move(a)); }
void Ways::nobody(uint64_t now, uint16_t who) { auto i = peers_.find(who); if (i == peers_.end()) return; Peer& p = *i->second; if (p.use < 0 || now - p.heard > 5 * SEC) { p.none = true; p.waiting.clear(); } }
int Ways::find(const Peer& p, Kind kind, const Addr& at, uint16_t via) const
{
    for (size_t i = 0; i < p.ways.size(); i++) { const Way& w = p.ways[i]; if (kind == PLAYER ? w.kind == PLAYER && w.via == via : kind == SERVER ? w.kind == SERVER : w.kind < PLAYER && w.at == at) return (int)i; }
    return -1;
}
void Ways::add(Peer& p, Kind kind, const Addr& at, uint16_t via) { if (p.ways.size() < WAYS_MAX && find(p, kind, at, via) < 0) { Way w{ kind, at, via }; p.ways.push_back(w); } }
void Ways::start(uint64_t now, Peer& p) { p.pace = now; for (auto& w : p.ways) if (!w.alive(now)) w.asked = 0; }

void Ways::peer(uint64_t now, uint16_t who, const uint8_t key[64], const std::vector<Known>& known)
{
    if (who == me_) return;
    Peer& p = of(who); p.none = false;
    if (!p.keyed || memcmp(p.key, key, 64)) {
        uint8_t secret[32], h[32]; if (!keys_.agree(key, secret)) return;
        if (p.keyed) { auto waiting = std::move(p.waiting); const uint64_t wanted = p.wanted; peers_.erase(who); Peer& q = of(who); q.waiting = std::move(waiting); q.wanted = wanted; return peer(now, who, key, known); }      /* he has started anew */
        memcpy(p.key, key, 64); uint8_t both[4 + 128]; memcpy(both, "way>", 4);
        memcpy(both + 4, keys_.open_half(), 64); memcpy(both + 68, key, 64); hmac(secret, 32, both, sizeof both, h); p.tx.set(h);
        memcpy(both + 4, key, 64); memcpy(both + 68, keys_.open_half(), 64); hmac(secret, 32, both, sizeof both, h); p.rx.set(h);
        p.keyed = true; SecureZeroMemory_(secret, 32); SecureZeroMemory_(h, 32);
    }
    /* keep what works, forget what never answered */
    { const Way used = p.use >= 0 ? p.ways[p.use] : Way{ OWN, {} }; const bool had = p.use >= 0; std::erase_if(p.ways, [&](const Way& w) { return !w.alive(now); }); p.use = had ? find(p, used.kind, used.at, used.via) : -1; }
    const Known *one = nullptr, *two = nullptr;
    if (relay != ONLY_RELAY) for (const Known& k : known) {
        if (k.kind > PUBLIC2) continue;
        add(p, (Kind)k.kind, k.at); if (k.kind == PUBLIC) one = &k; if (k.kind == PUBLIC2) two = &k;
        if (chatty) log("10.77.%u.%u may be at %s %s", who >> 8, who & 255, kind_name(k.kind), k.at.text().c_str());
    }
    /* A router that gave him two ports for two destinations will give him another one for us: mostly the next ones. */
    if (one && two && !memcmp(one->at.ip, two->at.ip, 16) && one->at.port != two->at.port) {
        const int step = (int)two->at.port - (int)one->at.port;
        if (std::abs(step) <= 64) for (int i = 1; i <= 6; i++) { Addr a = two->at; const int port = a.port + i * step; if (port > 0 && port < 65536) { a.port = (uint16_t)port; add(p, GUESS, a); } }
    }
    if (!active(p, now)) p.began = now;
    if (p.use < 0) start(now, p);
    if (!p.wanted) p.wanted = now;      /* the other one wants us: it is a way for us too */
    else if (!active(p, now)) p.wanted = now - 20 * SEC;
    tick(now);
}

/* ---- packets */
Bytes Ways::seal(Peer& p, const Bytes& plain)
{
    Bytes b(HEAD + plain.size() + Box::TAG); const uint64_t c = ++p.counter; b[0] = SEALED; b[1] = (uint8_t)(me_ >> 8); b[2] = (uint8_t)me_; for (int i = 0; i < 6; i++) b[3 + i] = (uint8_t)(c >> (40 - 8 * i));
    if (!p.tx.seal(c, b.data(), HEAD, plain.data(), plain.size(), b.data() + HEAD)) b.clear();
    return b;
}
void Ways::put(const Peer& p, const Way& w, const Bytes& sealed)
{
    if (sealed.empty()) return; Act a{ Act::SEND };
    if (w.kind == SERVER) { a.to = server_; a.data = { SERVER_UDP, PASS }; p32(a.data, (uint32_t)(token_ >> 32)); p32(a.data, (uint32_t)token_); p16(a.data, p.who); }
    else if (w.kind == PLAYER) { const auto i = peers_.find(w.via); if (i == peers_.end() || i->second->use < 0 || i->second->ways[i->second->use].kind >= PLAYER) return; a.to = i->second->ways[i->second->use].at; a.data = { THROUGH }; p16(a.data, p.who); p16(a.data, me_); }
    else a.to = w.at;
    a.data.insert(a.data.end(), sealed.begin(), sealed.end()); out.push_back(std::move(a));
}
/* A packet of the title or ours. While the way in use is in doubt it goes by the second best as well; the other side takes the first that comes. */
void Ways::put_all(uint64_t now, Peer& p, const Bytes& sealed)
{
    put(p, p.ways[p.use], sealed);
    if (p.worried) { int best = -1; for (int i = 0; i < (int)p.ways.size(); i++) if (i != p.use && p.ways[i].alive(now) && (best < 0 || p.ways[i].score() < p.ways[best].score())) best = i; if (best >= 0) return put(p, p.ways[best], sealed); }
    /* twice, a little later: on lines that lose packets, and single ones after a pause (a join begins with a few that must not get lost) */
    const bool rare = now - p.sent > 150 * MS; p.sent = now;
    if (dup == 1 || (dup < 0 && (rare || now < p.twice_until) && sealed.size() < 700)) late_.push_back({ now + 12 * MS, p.who, sealed });
}
void Ways::send(uint64_t now, uint16_t who, const uint16_t from[2], const uint16_t dest[2], const void* data, size_t n)
{
    if (!who || who == me_ || !me_ || n > 2048) return;
    Peer& p = of(who); want(now, p); Bytes b; b.reserve(9 + n); b.push_back(DATA); p16(b, from[0]); p16(b, from[1]); p16(b, dest[0]); p16(b, dest[1]); b.insert(b.end(), (const uint8_t*)data, (const uint8_t*)data + n);
    if (p.use >= 0) return put_all(now, p, seal(p, b));
    if (p.none && now - p.met < 5 * SEC) return;
    if (p.waiting.size() >= WAITING_MAX) p.waiting.pop_front();
    p.waiting.push_back({ now, std::move(b) }); tick(now);
}
bool Ways::side(uint64_t now, uint16_t who, const void* data, size_t n)
{
    const auto i = peers_.find(who); if (i == peers_.end() || i->second->use < 0 || n > 1200) return false;
    Peer& p = *i->second; Bytes b{ SIDE }; b.insert(b.end(), (const uint8_t*)data, (const uint8_t*)data + n); put(p, p.ways[p.use], seal(p, b)); return true;
}
void Ways::look(uint64_t now, uint16_t who) { if (!who || who == me_ || !me_) return; Peer& p = of(who); want(now, p); p.looked = now; }
void Ways::bye(uint64_t)
{
    for (auto& [who, p] : peers_) if (p->use >= 0) for (int i = 0; i < 2; i++) put(*p, p->ways[p->use], seal(*p, { BYE }));
}
void Ways::ping(uint64_t now, Peer& p, Way& w)
{
    w.asked = now; auto& o = w.open[w.slot++ % 8]; o.n = number_++; o.t = now;
    Bytes b{ PING }; p32(b, o.n); p16(b, (uint16_t)p.loss_in); put(p, w, seal(p, b));
}

bool Ways::fresh(Peer& p, uint64_t c)
{
    const auto bit = [&](uint64_t x) -> uint64_t& { return p.window[x / 64 % 16]; };
    if (c > p.top) { if (c - p.top >= 1024) memset(p.window, 0, sizeof p.window); else for (uint64_t x = p.top / 64 + 1; x <= c / 64; x++) p.window[x % 16] = 0; p.top = c; }
    else if (p.top - c >= 960 || (bit(c) >> (c % 64) & 1)) return false;
    bit(c) |= 1ull << (c % 64); return true;
}
void Ways::opened(uint64_t now, Peer& p, const uint8_t* b, size_t n, Kind kind, const Addr& from, uint16_t via)
{
    if (!p.keyed || n < HEAD + Box::TAG + 1 || n > 2300) return;
    uint64_t c = 0; for (int i = 0; i < 6; i++) c = c << 8 | b[3 + i];
    uint8_t d[2300]; if (!p.rx.open(c, b, HEAD, b + HEAD, n - HEAD, d) || !fresh(p, c)) return;
    n -= HEAD + Box::TAG; p.heard = now; p.none = false; p.loss_got++;
    if (relay == ONLY_RELAY && kind != SERVER) return;
    int w = find(p, kind, from, via);
    if (w < 0) {      /* from where nobody told us: his router took another port */
        if (p.ways.size() >= WAYS_MAX) for (int i = 0; i < (int)p.ways.size(); i++) if (i != p.use && !p.ways[i].alive(now)) { p.ways.erase(p.ways.begin() + i); if (p.use > i) p.use--; break; }
        add(p, kind, from, via); w = find(p, kind, from, via);
        if (w >= 0 && chatty) log("10.77.%u.%u comes from %s", p.who >> 8, p.who & 255, name(p, p.ways[w]).c_str());
    }
    if (d[0] == PING && n >= 7) {
        p.loss_out = std::min<int>(g16(d + 5), 1000); if (p.loss_out > 10) p.twice_until = now + 30 * SEC;
        if (w < 0) return; Bytes r{ PONG }; r.insert(r.end(), d + 1, d + 5); p16(r, (uint16_t)p.loss_in); put(p, p.ways[w], seal(p, r));
        if (p.use < 0 && now - p.ways[w].asked > 20 * MS && active(p, now)) ping(now, p, p.ways[w]);      /* he gets through to us: at once back the same way */
    } else if (d[0] == PONG && n >= 7) {
        p.loss_out = std::min<int>(g16(d + 5), 1000); const uint32_t id = g32(d + 1);
        for (auto& x : p.ways) for (auto& o : x.open) if (o.n == id && o.t) {
            const float t = (float)(now - o.t); o.t = 0; if (x.answered) { x.jitter += (std::fabs(t - x.rtt) - x.jitter) / 8; x.rtt += (t - x.rtt) / (x.pongs < 4 ? 2 : 8); } else { x.rtt = t; x.jitter = t / 8; x.since = now; }
            x.answered = now; x.silent = false; x.pongs++; choose(now, p); return; }
    } else if (d[0] == DATA && n >= 9) {
        Act a{ Act::TITLE }; a.who = p.who; for (int i = 0; i < 2; i++) { a.from[i] = g16(d + 1 + 2 * i); a.dest[i] = g16(d + 5 + 2 * i); } a.data.assign(d + 9, d + n); out.push_back(std::move(a));
    } else if (d[0] == SIDE) { Act a{ Act::SIDE }; a.who = p.who; a.data.assign(d + 1, d + n); out.push_back(std::move(a)); }
    else if (d[0] == BYE) { log("10.77.%u.%u has left", p.who >> 8, p.who & 255); p.use = -1; p.none = true; p.met = now; p.heard = 0; p.wanted = 0; p.ways.clear(); p.waiting.clear(); }
}
void Ways::datagram(uint64_t now, const Addr& from, const uint8_t* b, size_t n)
{
    if (n < HEAD || !me_) return;
    if (b[0] == SEALED) { const auto i = peers_.find(g16(b + 1)); if (i != peers_.end()) opened(now, *i->second, b, n, SEEN, from, 0); return; }
    if (b[0] != THROUGH || n < 5 + HEAD + Box::TAG || b[5] != SEALED) return;
    const uint16_t to = g16(b + 1), who = g16(b + 3); if (g16(b + 6) != who) return;
    if (to == me_) {      /* through whom? the one we reach at that address */
        const auto i = peers_.find(who); if (i == peers_.end()) return;
        for (auto& [v, q] : peers_) if (q->use >= 0 && find(*q, SEEN, from, 0) >= 0) { opened(now, *i->second, b + 5, n - 5, PLAYER, {}, v); return; }
        return;
    }
    /* for somebody else: only between two we both reach directly, and not more than a share of our line */
    const auto a = peers_.find(who), z = peers_.find(to); if (a == peers_.end() || z == peers_.end() || relay == ONLY_RELAY) return;
    if (z->second->use < 0 || z->second->ways[z->second->use].kind >= PLAYER || a->second->use < 0 || find(*a->second, SEEN, from, 0) < 0) return;
    share_ = std::min(200e3, share_ + (double)(now - share_at_) * 0.1); share_at_ = now; if (share_ < (double)n) return; share_ -= (double)n;
    Act x{ Act::SEND }; x.to = z->second->ways[z->second->use].at; x.data.assign(b, b + n); out.push_back(std::move(x));
}
void Ways::passed(uint64_t now, uint16_t who, const uint8_t* b, size_t n) { const auto i = peers_.find(who); if (relay != NO_RELAY && i != peers_.end() && n >= HEAD && b[0] == SEALED && g16(b + 1) == who) opened(now, *i->second, b, n, SERVER, {}, 0); }

/* ---- which way */
void Ways::choose(uint64_t now, Peer& p)
{
    /* without a sound way only one counts that has answered since */
    const uint64_t since = p.worried ? p.worried : p.use < 0 ? now - 2 * SEC : 0;
    int best = -1; for (int i = 0; i < (int)p.ways.size(); i++) if (p.ways[i].alive(now) && p.ways[i].answered >= since && (best < 0 || p.ways[i].score() < p.ways[best].score())) best = i;
    if (best < 0 || best == p.use) { if (best >= 0) p.worried = 0; return; }
    if (p.use >= 0) {
        const Way &a = p.ways[p.use], &b = p.ways[best];
        if (a.alive(now) && !p.worried && (b.pongs < 3 || b.score() > a.score() * 0.85f - 4000.f)) return;      /* not to and fro for nothing */
        if (p.worried && a.answered >= p.worried && a.alive(now)) { p.worried = 0; return; }                       /* it was only a moment */
    }
    if (p.worried && p.use >= 0) p.ways[p.use].silent = true;      /* until it answers */
    const bool first = p.use < 0; p.use = best; p.worried = 0; p.said = false; const Way& w = p.ways[best];
    log("10.77.%u.%u %s after %llu ms: %s, %.1f ms", p.who >> 8, p.who & 255, first ? "up" : "now", (unsigned long long)((now - p.began) / MS), name(p, w).c_str(), w.rtt / 1000);
    if (first) { auto wait = std::move(p.waiting); p.waiting.clear(); for (auto& x : wait) if (now - x.t < 4 * SEC) put_all(now, p, seal(p, x.b)); }
}
/* When this way is to be asked next. */
uint64_t Ways::due(const Peer& p, const Way& w, uint64_t now) const
{
    if (w.kind == SERVER && p.use < 0 && now - p.began < SERVER_AFTER && relay != ONLY_RELAY) return p.began + SERVER_AFTER;
    if (w.kind == PLAYER && p.use < 0 && now - p.began < PLAYER_AFTER) return p.began + PLAYER_AFTER;
    if (!w.asked) return 0;
    if (p.use < 0) { const uint64_t t = now - p.pace; return w.asked + (t < 1 * SEC ? 80 : t < 5 * SEC ? 200 : t < 20 * SEC ? 1000 : 4000) * MS; }
    if (p.worried) return w.asked + 100 * MS;
    if (&w == &p.ways[p.use]) return w.asked + (now - p.looked < 5 * SEC || w.pongs < 5 ? 400 : 1000) * MS;
    if (w.alive(now)) return w.asked + (w.pongs < 3 ? 400 * MS : 8 * SEC);
    return w.asked + (p.ways[p.use].kind >= PLAYER && w.kind < PLAYER ? 2 : 15) * SEC;      /* out of a detour as soon as there is a straight way */
}
void Ways::tick(uint64_t now)
{
    while (!late_.empty() && late_.front().t <= now) { const Late l = std::move(late_.front()); late_.pop_front(); const auto i = peers_.find(l.who); if (i != peers_.end() && i->second->use >= 0) put(*i->second, i->second->ways[i->second->use], l.b); }
    if (!me_) return;
    for (auto& [who, pp] : peers_) {
        Peer& p = *pp; while (!p.waiting.empty() && now - p.waiting.front().t > 4 * SEC) p.waiting.pop_front();
        if (!active(p, now)) { if (p.use >= 0 && now - p.heard > 25 * SEC) p.use = -1; continue; }
        /* the server is asked for him at first, and again when nothing works */
        if (p.use < 0 && (!p.asks || now - p.met > (p.none ? 5 * SEC : p.keyed && p.asks > 2 ? 10 * SEC : 1500 * MS))) ask(now, p);
        if (!p.keyed) continue;
        if (now - p.loss_at > 2 * SEC) {      /* the counters of his packets show how many did not come */
            const uint64_t all = p.top - p.loss_top; if (p.loss_at && all >= 10) p.loss_in += ((int)(1000 - std::min<uint64_t>(1000, p.loss_got * 1000ull / all)) - p.loss_in) / 2;
            p.loss_at = now; p.loss_top = p.top; p.loss_got = 0; }
        if (relay != NO_RELAY && server_relays_) add(p, SERVER, {});
        if (relay != ONLY_RELAY) for (auto& [v, q] : peers_) if (v != who && q->use >= 0 && q->ways[q->use].kind < PLAYER) add(p, PLAYER, {}, v);
        if (p.use >= 0) {
            Way& u = p.ways[p.use]; uint64_t oldest = 0; for (auto& o : u.open) if (o.t && o.t > u.answered && (!oldest || o.t < oldest)) oldest = o.t;
            const uint64_t patience = std::max<uint64_t>(500 * MS, (uint64_t)(3 * u.rtt) + 200 * MS);
            bool lame = false; if (u.kind == PLAYER) { const auto v = peers_.find(u.via); lame = v == peers_.end() || v->second->use < 0 || v->second->worried || v->second->ways[v->second->use].kind >= PLAYER; }      /* whoever carries it is in trouble himself */
            if (!p.worried && lame) p.worried = now;
            if (oldest && !p.worried && ((now - oldest > patience && now - p.heard > 400 * MS) || now - oldest > patience + 2 * SEC /* he still reaches us, we do not reach him */)) { p.worried = now; if (chatty) log("10.77.%u.%u is silent, all ways again", who >> 8, who & 255); }
            if (p.worried && now - p.worried > 700 * MS) { u.silent = true; const int was = p.use; choose(now, p); if (p.use == was && now - p.worried > 6 * SEC) { log("10.77.%u.%u lost", who >> 8, who & 255); p.use = -1; p.worried = 0; p.asks = 0; p.met = 0; p.began = now; p.said = false; start(now, p); } }
        } else if (!p.said && !p.none && now - p.began > 5 * SEC) { p.said = true; log("10.77.%u.%u: no way to him yet", who >> 8, who & 255); }
        for (auto& w : p.ways) if (due(p, w, now) <= now) {
            if (p.use >= 0 && &w != &p.ways[p.use]) { bool open = false; for (auto& o : w.open) open |= o.t && o.t > w.answered && now - o.t > 2 * SEC; if (open) w.silent = true; }
            ping(now, p, w); }
    }
}
uint64_t Ways::next(uint64_t now) const
{
    uint64_t t = now + 250 * MS; if (!late_.empty()) t = std::min(t, late_.front().t);
    if (me_) for (auto& [who, p] : peers_) if (p->keyed && active(*p, now)) for (auto& w : p->ways) t = std::min(t, due(*p, w, now));
    return std::max(t, now);
}
bool Ways::quality(uint64_t now, uint16_t who, Quality& q) const
{
    q = {}; const auto i = peers_.find(who); if (i == peers_.end()) return false; const Peer& p = *i->second;
    if (p.use < 0) { q.state = p.none || (active(p, now) && now - p.began > 5 * SEC) ? 4 : active(p, now) ? 1 : 0; return q.state != 0; }
    const Way& w = p.ways[p.use]; q.state = w.kind >= PLAYER ? 3 : 2; q.rtt_ms = (int)(w.rtt / 1000 + 0.5f); q.jitter_ms = (int)(w.jitter / 1000 + 0.5f); q.loss_pm = std::max(p.loss_in, p.loss_out);
    const int bad = q.rtt_ms + 2 * q.jitter_ms + q.loss_pm * 2; q.bars = bad < 60 ? 5 : bad < 110 ? 4 : bad < 180 ? 3 : bad < 280 ? 2 : 1; return true;
}
std::vector<uint16_t> Ways::up() const { std::vector<uint16_t> v; for (auto& [who, p] : peers_) if (p->use >= 0) v.push_back(who); return v; }
}
