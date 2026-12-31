/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * The ways from this player to the others: found, measured, changed when they break. No sockets, no threads and no clock of its own: whoever uses it
 * says what came in and what time it is, and does what stands in `out` afterwards. So the tests can play every network (tools/dev/net_test.cpp).
 *
 * A player is known by the last two bytes of his address, 10.77.x.y. The server gives us his public key and where he may be reached; both sides then
 * try every way at the same time, which opens their routers from the inside. Ways: his own network, a port his router opened, IPv6, the address the
 * server sees, guessed ports of a router that takes a new one for each destination, another player who reaches both, and the server itself.
 * The quickest that answers is used; the rest are kept in mind. When it falls silent all are tried again and packets go two ways until one answers.
 *
 * Packets between players (UDP):
 *   0xD5 | from u16 | counter 48 bits | sealed (AES-GCM, the nine bytes before are signed too): kind u8 | ...
 *       PING number u32 | of our last packets so many in a thousand did not arrive u16      PONG number u32 | the same
 *       DATA from ports 2 x u16 | to ports 2 x u16 | the title's packet       SIDE our own packet       BYE
 *   0xD6 | to u16 | from u16 | such a packet                through another player, who cannot read it
 * To and from the server: server/rooms/src/wire.rs.
 */
#pragma once
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "crypt.h"

namespace net {
using Bytes = std::vector<uint8_t>;
constexpr uint64_t MS = 1000, SEC = 1000000;      /* times are in microseconds */

struct Addr {                /* IPv6, or IPv4 as ::ffff:a.b.c.d */
    uint8_t ip[16]{}; uint16_t port = 0;
    bool operator==(const Addr& o) const { return port == o.port && !memcmp(ip, o.ip, 16); }
    bool v4() const { static const uint8_t m[12] = { 0,0,0,0,0,0,0,0,0,0,255,255 }; return !memcmp(ip, m, 12); }
    static Addr of4(const uint8_t a[4], uint16_t port) { Addr r; r.ip[10] = r.ip[11] = 255; memcpy(r.ip + 12, a, 4); r.port = port; return r; }
    std::string text() const;
};

enum Kind : uint8_t { OWN = 0, DOOR = 1, V6 = 2, PUBLIC = 3, PUBLIC2 = 4, GUESS = 5, SEEN = 6, PLAYER = 7, SERVER = 8 };
const char* kind_name(int kind);
struct Known { uint8_t kind; Addr at; };

struct Quality { int state = 0 /* 0 none, 1 being made, 2 direct, 3 through a player or the server, 4 no way */, bars = -1, rtt_ms = -1, jitter_ms = -1, loss_pm = 0; };

/* What Ways wants done. */
struct Act {
    enum { SEND, MEET, TITLE, SIDE, LOG } what; Addr to; uint16_t who = 0; uint16_t from[2]{}, dest[2]{}; Bytes data; std::string text;
};

class Ways {
public:
    enum Relay { NO_RELAY, RELAY, ONLY_RELAY /* tests */ };
    explicit Ways(const Keys& keys) : keys_(keys) {}
    std::vector<Act> out;
    bool chatty = false; int dup = -1 /* 0 never, 1 always every packet twice, -1 when it helps */; Relay relay = RELAY;

    void joined(uint64_t now, uint16_t me, const Addr& server, uint64_t token, bool server_relays);      /* welcomed by the server, also again */
    void peer(uint64_t now, uint16_t who, const uint8_t key[64], const std::vector<Known>& ways);        /* the server brings us together */
    void nobody(uint64_t now, uint16_t who);
    void datagram(uint64_t now, const Addr& from, const uint8_t* p, size_t n);
    void passed(uint64_t now, uint16_t who, const uint8_t* p, size_t n);                                  /* through the server */
    void send(uint64_t now, uint16_t who, const uint16_t from[2], const uint16_t dest[2], const void* p, size_t n);
    bool side(uint64_t now, uint16_t who, const void* p, size_t n);
    void look(uint64_t now, uint16_t who);
    void bye(uint64_t now);
    void tick(uint64_t now);
    uint64_t next(uint64_t now) const;                                    /* tick() is wanted then at the latest */
    bool quality(uint64_t now, uint16_t who, Quality& q) const;
    std::vector<uint16_t> up() const;

private:
    struct Way {
        Kind kind; Addr at; uint16_t via = 0;
        uint64_t asked = 0, answered = 0, since = 0; int pongs = 0; float rtt = 0, jitter = 0;
        struct { uint32_t n = 0; uint64_t t = 0; } open[8]; int slot = 0;
        bool alive(uint64_t now) const { return answered && now - answered < 25 * SEC && !silent; }
        bool silent = false;                                              /* the last pings stayed without an answer */
        float score() const { return rtt + 2 * jitter + (kind == PLAYER ? 8000.f : kind == SERVER ? 20000.f : 0.f); }
    };
    struct Waiting { uint64_t t; Bytes b; };
    struct Peer {
        uint16_t who = 0; uint8_t key[64]{}; bool keyed = false; Box tx, rx; uint64_t counter = 0;
        uint64_t top = 0, window[16]{};                                   /* the counters that came, the last 1024 */
        std::vector<Way> ways; int use = -1;
        uint64_t wanted = 0, looked = 0, began = 0 /* since when he is wanted */, pace = 0 /* since when the ways are tried, quickly at first */, met = 0, heard = 0, sent = 0, twice_until = 0, worried = 0; int asks = 0; bool none = false, said = false;
        std::deque<Waiting> waiting;
        uint64_t loss_at = 0, loss_top = 0; uint32_t loss_got = 0; int loss_in = 0, loss_out = 0;
    };
    struct Late { uint64_t t; uint16_t who; Bytes b; };

    const Keys& keys_; uint16_t me_ = 0; Addr server_; uint64_t token_ = 0; bool server_relays_ = false;
    std::map<uint16_t, std::unique_ptr<Peer>> peers_; std::deque<Late> late_; uint32_t number_ = 1;
    double share_ = 200e3; uint64_t share_at_ = 0;                        /* bytes we pass on for others */

    Peer& of(uint16_t who); void want(uint64_t now, Peer& p); void start(uint64_t now, Peer& p);
    void ask(uint64_t now, Peer& p);
    Bytes seal(Peer& p, const Bytes& plain); void put(const Peer& p, const Way& w, const Bytes& sealed); void put_all(uint64_t now, Peer& p, const Bytes& sealed);
    void ping(uint64_t now, Peer& p, Way& w); void opened(uint64_t now, Peer& p, const uint8_t* p0, size_t n, Kind kind, const Addr& from, uint16_t via);
    int find(const Peer& p, Kind kind, const Addr& at, uint16_t via) const; void choose(uint64_t now, Peer& p); void add(Peer& p, Kind kind, const Addr& at, uint16_t via = 0);
    bool fresh(Peer& p, uint64_t counter); void log(const char* f, ...);
    uint64_t due(const Peer& p, const Way& w, uint64_t now) const;
    static bool active(const Peer& p, uint64_t now) { return now - p.wanted < 30 * SEC || (p.heard && now - p.heard < 12 * SEC); }
    std::string name(const Peer& p, const Way& w) const;
};
}
