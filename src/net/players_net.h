/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * The players' network: the title's LAN mode with players anywhere (docs/online.md).
 *
 * PS3_NET_LAN=host[:port]   (port 36110) our room server (server/rooms). Every player gets an address 10.77.x.y there; the match goes from player to
 *                           player (ways.h), the title believes it is in a LAN (title_sockets.cpp).
 * PS3_NP_ONLINE_ID, PS3_NET_TICKET   the player's name, and the proof that it belongs to his account
 * PS3_NET_RELAY=0|only      never through the server; tests: only through it
 * PS3_NET_DOOR=0            the router is not asked to open a port
 * PS3_NET_DUP=0|1           never / always every packet twice (else when it helps)
 * PS3_NET_LOG=1             more lines ([net])        PS3_NET_BIND=127.x.x.x   tests: only from this address
 */
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "ways.h"

namespace pnet {
enum State { CONNECTING, JOINED, WRONG_VERSION, NO_SERVER, OFF };
/* Addresses as numbers: 10.77.1.2 = 0x0A4D0102. */
constexpr uint32_t NET = 0x0A4D0000u, NOT_YET = NET | 0xFE01u, ASKER = NET | 0xFEFEu;      /* ours before the server gave one; who asks our title about its room */

void        version(const char* v);                 /* before on(): the server lets one version in */
bool        on();                                   /* PS3_NET_LAN is set; begins the first time */
State       state();                                /* JOINED also while the server is away for a moment */
uint32_t    address(int wait_ms = 0);
std::string name(int wait_ms = 0);                  /* as the server has it: a taken name gets digits */
void        stop();                                 /* says goodbye; exit() does it too */

std::vector<uint32_t> players();                    /* those we are connected to */
bool        quality(uint32_t who, net::Quality& q);
void        look(uint32_t who);                     /* measure the way to him; counts for some seconds */
bool        side(uint32_t who, const void* data, uint32_t n);      /* our own packets beside the title's; may get lost */
void        on_side(void (*f)(uint32_t who, const void* data, uint32_t n));      /* on the network's thread: copy and go */
struct Room { uint32_t host; net::Bytes what; };      /* what: the 300 bytes the host's title says about it */
std::vector<Room> rooms(bool ask);                  /* the server's last list without the title's lobby; ask: have a new one brought */
uint32_t    lists();                                /* how many lists of rooms the title has got */

/* title_sockets.cpp */
void title_register();                              /* the title's socket functions; before the runtime's own */
void title_deliver(uint32_t from_ip, const uint16_t from[2], const uint16_t to[2], const void* data, uint32_t n);
/* what the title sends: to a player, or to everybody */
void title_sends(uint32_t to_ip, bool everybody, const uint16_t from[2], const uint16_t to[2], const void* data, uint32_t n);
}
