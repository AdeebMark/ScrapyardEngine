/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The players' network (src/net/ways.cpp) on pretend lines: routers of every kind, delays, losses, lines that break. No real network, a pretend clock.
 * clang-cl /std:c++20 /O2 /EHsc /I src\net tools\dev\net_test.cpp src\net\ways.cpp src\net\crypt.cpp  (tools\dev\net_test.bat) */
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <queue>
#include <random>
#include <set>
#include "ways.h"
using namespace net;

enum Router { OPEN, CONE /* one port for everybody, lets in whom we spoke to */, NEXT /* a new port for each destination, one after the other */, RANDOM /* any port */, SHUT /* nothing but the server */ };
struct World;
struct Box_ {      /* a router */
    Router kind; uint8_t ip[4]; std::map<std::string, uint16_t> given; std::map<uint16_t, std::pair<int, std::set<std::string>>> back; uint16_t port = 20000; std::mt19937 r{ 7 };
};
struct Pc { int n; uint16_t at; Keys keys; Ways w{ keys }; Addr own; int box; double delay = 20; uint64_t token; bool off = false; std::vector<Bytes> title, side; std::vector<uint64_t> title_t; std::vector<Known> seen; };
struct World {
    uint64_t now = 1000 * SEC; std::mt19937 r{ 1 }; double loss = 0, wobble = 0; std::vector<std::unique_ptr<Pc>> pc; std::vector<Box_> box; bool relay = true; long passed = 0; std::set<std::pair<int, int>> met; bool print = false;
    std::set<std::pair<int, int>> cut;      /* pairs of PCs without a direct line from now on */
    Addr srv; struct Ev { uint64_t t; uint64_t n; std::function<void()> f; bool operator<(const Ev& o) const { return t != o.t ? t > o.t : n > o.n; } }; std::priority_queue<Ev> q; uint64_t n = 0;
    World() { const uint8_t a[4] = { 9, 9, 9, 9 }; srv = Addr::of4(a, 36110); }
    void later(double ms, std::function<void()> f) { q.push({ now + (uint64_t)(ms * 1000), n++, std::move(f) }); }
    Pc& add(Router k, int home = -1)
    {
        const int i = (int)pc.size(); if (home < 0) { Box_ b; b.kind = k; b.ip[0] = 80; b.ip[1] = 1; b.ip[2] = 1; b.ip[3] = (uint8_t)(i + 1); b.r.seed(i + 5); box.push_back(b); home = (int)box.size() - 1; }
        auto p = std::make_unique<Pc>(); p->n = i; p->at = (uint16_t)(0x0101 + i); p->box = home; p->token = 1000 + i; const uint8_t own[4] = { 192, 168, (uint8_t)home, (uint8_t)(10 + i) }; p->own = Addr::of4(own, 5000); pc.push_back(std::move(p));
        Pc& x = *pc.back(); x.w.chatty = print; x.w.joined(now, x.at, srv, x.token, relay);
        const uint8_t s2[4] = { 9, 9, 9, 9 }; x.seen = { { OWN, x.own }, { PUBLIC, leave(x, srv) }, { PUBLIC2, leave(x, Addr::of4(s2, 36111)) } }; return x;
    }
    /* out through the router: from which address does it come */
    Addr leave(Pc& p, const Addr& to)
    {
        Box_& b = box[p.box]; std::string k = std::to_string(p.n); if (b.kind == NEXT || b.kind == RANDOM) k += ">" + to.text();
        auto& g = b.given[k]; if (!g) { do g = b.kind == RANDOM ? (uint16_t)(1024 + b.r() % 60000) : b.port++; while (b.back.count(g)); }
        auto& e = b.back[g]; e.first = p.n; e.second.insert(to.text()); return Addr::of4(b.ip, g);
    }
    void carry(Pc& p, const Addr& to, const Bytes& d)
    {
        if (p.off || (loss > 0 && std::uniform_real_distribution<>(0, 1)(r) < loss)) return; const double late = wobble > 0 ? std::uniform_real_distribution<>(0, wobble)(r) : 0;
        if (to.ip[12] == 192) { for (auto& o : pc) if (o->own == to && o->box == p.box && !cut.count({ p.n, o->n })) { Pc* z = o.get(); later(0.3 + late, [=, this, a = p.own] { if (!z->off) z->w.datagram(now, a, d.data(), d.size()); run(*z); }); } return; }
        const Addr from = leave(p, to);
        if (to == srv) {      /* what server/rooms does with PASS */
            if (d.size() < 13 || d[0] != 0xD7 || !relay) return; const uint16_t who = (uint16_t)(d[10] << 8 | d[11]); passed++;
            for (auto& o : pc) if (o->at == who && met.count({ std::min(p.n, o->n), std::max(p.n, o->n) })) { Pc* z = o.get(); Bytes in(d.begin() + 12, d.end()); later(p.delay + z->delay + 60 + late, [=, this, a = p.at] { if (!z->off) z->w.passed(now, a, in.data(), in.size()); run(*z); }); } return; }
        for (size_t i = 0; i < box.size(); i++) if (!memcmp(box[i].ip, to.ip + 12, 4)) {
            if (box[i].kind == SHUT || box[p.box].kind == SHUT || (int)i == p.box) return;
            const auto b = box[i].back.find(to.port); if (b == box[i].back.end() || cut.count({ p.n, b->second.first })) return; Pc* z = pc[b->second.first].get();
            later(p.delay + z->delay + late, [=, this] { const auto x = box[i].back.find(to.port); if (box[i].kind != OPEN && !x->second.second.count(from.text())) return; if (!z->off) z->w.datagram(now, from, d.data(), d.size()); run(*z); }); return; }
    }
    void run(Pc& p)
    {
        p.w.tick(now); auto acts = std::move(p.w.out); p.w.out.clear();
        for (Act& a : acts) switch (a.what) {
            case Act::SEND: carry(p, a.to, a.data); break;
            case Act::TITLE: p.title.push_back(a.data); p.title_t.push_back(now); break;
            case Act::SIDE: p.side.push_back(a.data); break;
            case Act::LOG: if (print) printf("  %7.3f pc%d %s\n", (double)(now - 1000 * SEC) / 1e6, p.n, a.text.c_str()); break;
            case Act::MEET: if (p.off) break; later(p.delay * 2 + 100, [=, this, &p] { Pc* o = nullptr; for (auto& x : pc) if (x->at == a.who && !x->off) o = x.get(); if (!o) { p.w.nobody(now, a.who); return; }
                met.insert({ std::min(p.n, o->n), std::max(p.n, o->n) }); p.w.peer(now, o->at, o->keys.open_half(), o->seen); o->w.peer(now, p.at, p.keys.open_half(), p.seen); run(p); run(*o); }); break; }
    }
    void go(double s, const std::function<void(int)>& each = {}, double step = 33)
    {
        const uint64_t end = now + (uint64_t)(s * 1e6); uint64_t t = now, k = now; int i = 0;
        while (now < end) {
            uint64_t to = std::min(end, std::min(t, k)); if (!q.empty() && q.top().t < to) { auto e = q.top(); q.pop(); now = e.t; e.f(); continue; }
            now = to; if (now >= k) { for (auto& p : pc) run(*p); k = now + 5 * MS; } if (now >= t) { if (each) { each(i++); for (auto& p : pc) run(*p); } t = now + (uint64_t)(step * 1000); } }
    }
    void say(Pc& a, Pc& b, int i, size_t n = 200) { Bytes d(n); d[0] = (uint8_t)(i >> 8); d[1] = (uint8_t)i; const uint16_t p[2] = { 10029, 0 }; a.w.send(now, b.at, p, p, d.data(), d.size()); }
};
int bad = 0;
Quality last;
void ok(bool x, const char* what) { if (!x) printf("     state %d, %d ms, passed on\n", last.state, last.rtt_ms); printf("%s %s\n", x ? "ok  " : "BAD ", what); if (!x) bad++; }
int got(const Pc& p) { std::set<int> s; for (auto& d : p.title) s.insert(d[0] << 8 | d[1]); return (int)s.size(); }
Quality q(World& w, Pc& a, Pc& b) { Quality r; a.w.quality(w.now, b.at, r); return last = r; }

int main(int argc, char**)
{
    const char* const names[] = { "open", "cone", "next port", "random port", "shut" };
    /* every pair of routers: is there a direct way where there can be one, how long until the first packet, does everything arrive once */
    for (int a = OPEN; a <= SHUT; a++) for (int b = a; b <= SHUT; b++) {
        World w; w.print = argc > 1; Pc &x = w.add((Router)a), &y = w.add((Router)b); w.go(10, [&](int i) { w.say(x, y, i); w.say(y, x, i); });
        const bool direct = b != SHUT && !(b == RANDOM && a >= CONE) && !(a == NEXT && b == NEXT); const Quality u = q(w, x, y); char s[200];
        const double first = y.title_t.empty() ? 99 : (double)(y.title_t[0] - 1000 * SEC) / 1e6; bool twice = false; { std::set<Bytes> seen; for (auto& d : x.title) twice |= !seen.insert(d).second; }
        snprintf(s, sizeof s, "%s / %s: %s, %d ms, first packet after %.2f s, %d and %d of 304", names[a], names[b], u.state == 2 ? "direct" : u.state == 3 ? "relay" : "none", u.rtt_ms, first, got(x), got(y));
        ok((direct ? u.state == 2 : u.state == 3) && first < (direct ? 0.6 : 1.6) && got(x) >= 300 && got(y) >= 300 && !twice, s); }
    { World w; Pc &x = w.add(CONE), &y = w.add(CONE, 0); w.go(5, [&](int i) { w.say(x, y, i); }); ok(q(w, x, y).state == 2 && q(w, x, y).rtt_ms <= 1 && w.passed < 20, "one house: over its own network"); }
    { World w; w.relay = false; Pc &x = w.add(SHUT), &y = w.add(CONE); w.go(8, [&](int i) { w.say(x, y, i); }); ok(q(w, x, y).state == 4 && y.title.empty(), "without a relay: no way, and it says so"); }
    { World w; Pc &x = w.add(CONE); w.now += SEC; const uint16_t p[2]{}; for (int i = 0; i < 100; i++) { x.w.send(w.now, 0x0909, p, p, "x", 1); w.go(.1); } ok(q(w, x, *std::make_unique<Pc>()).state == 0 && x.w.up().empty(), "somebody who is not there"); }
    /* two who cannot reach each other, and a third near by whom both reach: better through him than through the far server */
    { World w; w.print = argc > 1; Pc &x = w.add(RANDOM), &y = w.add(CONE), &z = w.add(OPEN); w.go(12, [&](int i) { w.say(x, y, i); w.say(y, x, i); w.say(z, x, i); w.say(z, y, i); }); const long before = w.passed; w.go(5, [&](int i) { w.say(x, y, 400 + i); w.say(y, x, 400 + i); });
      const Quality u = q(w, x, y); ok(u.state == 3 && u.rtt_ms < 170 && w.passed - before < 20 && got(y) > 500, "through a player who reaches both"); 
      z.off = true; const int had = got(y); w.go(6, [&](int i) { w.say(x, y, 800 + i); w.say(y, x, 800 + i); }); printf("      he leaves: %d of 182 arrive\n", got(y) - had); ok(q(w, x, y).state == 3 && got(y) - had > 150, "he leaves: through the server"); }
    /* the direct line breaks in a match and comes back */
    { World w; w.print = argc > 1; Pc &x = w.add(CONE), &y = w.add(CONE); w.go(10, [&](int i) { w.say(x, y, i); w.say(y, x, i); }); w.cut = { { 0, 1 }, { 1, 0 } }; const int had = got(y); w.go(10, [&](int i) { w.say(x, y, 400 + i); w.say(y, x, 400 + i); });
      printf("      %d of 304 arrive\n", got(y) - had); ok(q(w, x, y).state == 3 && got(y) - had > 265, "the direct line breaks: over the relay"); w.cut.clear(); w.go(12, [&](int i) { w.say(x, y, 800 + i); w.say(y, x, 800 + i); }); ok(q(w, x, y).state == 2, "and it is back"); }
    /* a line that is away for three seconds altogether */
    { World w; w.relay = false; Pc &x = w.add(CONE), &y = w.add(CONE); w.go(5, [&](int i) { w.say(x, y, i); w.say(y, x, i); }); x.off = true; w.go(3, [&](int i) { w.say(x, y, 300 + i); w.say(y, x, 300 + i); }); x.off = false; const int had = got(y); w.go(3, [&](int i) { w.say(x, y, 500 + i); w.say(y, x, 500 + i); }); ok(got(y) - had > 85 && q(w, x, y).state == 2, "a pause of 3 s"); 
      x.off = true; w.go(20, [&](int i) { w.say(y, x, 700 + i); }); ok(q(w, y, x).state != 2, "20 s: not said to be connected"); x.off = false; w.go(8, [&](int i) { w.say(x, y, 2000 + i); w.say(y, x, 2000 + i); }); ok(q(w, x, y).state == 2, "and he comes back"); }
    { World w; Pc &x = w.add(SHUT), &y = w.add(SHUT); w.go(5, [&](int i) { w.say(x, y, i); w.say(y, x, i); }); w.met.clear(); for (Pc* p : { &x, &y }) p->w.joined(w.now, p->at, w.srv, p->token, true); const int had = got(y); w.go(5, [&](int i) { w.say(x, y, 400 + i); w.say(y, x, 400 + i); }); ok(got(y) - had > 135, "the server is started anew while two use its relay"); }
    /* losses: what arrives with and without the second copy */
    for (const int dup : { 0, -1 }) { World w; w.loss = .08; w.wobble = 15; Pc &x = w.add(CONE), &y = w.add(CONE); x.w.dup = y.w.dup = dup; w.go(30, [&](int i) { w.say(x, y, i); w.say(y, x, i); }); const Quality u = q(w, x, y); char s[120]; snprintf(s, sizeof s, "8%% lost, dup %d: %.1f %% of the title's packets arrive, measured %d in a thousand", dup, got(y) / 9.1, u.loss_pm); ok(u.state == 2 && (dup ? got(y) > 880 : got(y) > 800 && u.loss_pm > 40 && u.loss_pm < 130), s); }
    /* he starts the game anew, with new keys and the same address */
    { World w; Pc &x = w.add(CONE), &y = w.add(CONE); w.go(3, [&](int i) { w.say(x, y, i); }); auto n = std::make_unique<Pc>(); n->n = 1; n->at = y.at; n->box = y.box; n->own = y.own; n->token = y.token; n->seen = y.seen; n->w.joined(w.now, n->at, w.srv, n->token, true); w.pc[1] = std::move(n); Pc& y2 = *w.pc[1];
      w.go(8, [&](int i) { w.say(x, y2, 200 + i); w.say(y2, x, 200 + i); }); ok(got(y2) > 180 && q(w, x, y2).state == 2, "started anew at the same address"); }
    { World w; Pc &x = w.add(CONE), &y = w.add(CONE); w.go(2, [&](int i) { w.say(x, y, i); }); y.w.bye(w.now); w.run(y); y.off = true; w.go(.3); ok(x.w.up().empty(), "goodbye is heard at once"); }
    /* sixteen players of all kinds, everybody with everybody */
    { World w; for (int i = 0; i < 16; i++) w.add((Router)(i % 5)); w.go(15, [&](int i) { for (auto& a : w.pc) for (auto& b : w.pc) if (a != b) w.say(*a, *b, i, 60); }, 66); int up = 0, direct = 0; for (auto& a : w.pc) for (auto& b : w.pc) if (a != b) { const int s = q(w, *a, *b).state; up += s == 2 || s == 3; direct += s == 2; } char s[99]; snprintf(s, sizeof s, "sixteen: %d of 240 ways, %d direct", up, direct); ok(up == 240, s); }
    /* rubbish, and packets of others sent again: nothing happens */
    { World w; Pc &x = w.add(OPEN), &y = w.add(OPEN); Bytes last; w.go(3, [&](int i) { w.say(x, y, i); }); std::mt19937 r{ 3 }; const size_t had = y.title.size();
      for (int i = 0; i < 200000; i++) { Bytes d(r() % 80); for (auto& c : d) c = (uint8_t)r(); if (d.size() > 8) { d[0] = i & 1 ? 0xD5 : 0xD6; d[1] = 1; d[2] = i & 2 ? 1 : 2; if (i & 1) {} else { d[3] = 1; d[4] = 1; if (d.size() > 8) { d[5] = 0xD5; d[6] = 1; d[7] = 1; } } } y.w.datagram(w.now, x.own, d.data(), d.size()); y.w.passed(w.now, x.at, d.data(), d.size()); }
      x.w.out.clear(); w.say(x, y, 999); const auto acts = x.w.out; x.w.out.clear(); for (int k = 0; k < 5; k++) for (auto& a : acts) if (a.what == Act::SEND) y.w.datagram(w.now, x.seen[1].at, a.data.data(), a.data.size()); w.run(y);
      ok(y.title.size() == had + 1, "rubbish and repeated packets"); }
    printf(bad ? "%d BAD\n" : "all good\n", bad); return bad != 0;
}
