/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Changes to a map: objects with their collision, pick-ups and start places. Used by the game (arena.cpp) and by the launcher's map page. */
#pragma once
#include <functional>
#include <memory>
#include <stdint.h>
#include <string>
#include <vector>

namespace arena_map {
enum Kind { MOVE, PICKUP, START, KINDS };
/* A line of a design is key=ID:number:number...,ID:...  The ids count the things of the player's own, unchanged map.
 *   move=ID:dx:dy:dz:turn     by how much, and degrees round the upright axis
 *   pickup=ID:x:y:z:type      where, and which of the 18 (0 to 17)
 *   start=ID:x:y:z            where */
struct Edit { int kind, id; double v[4]; };
extern const char* const KEYS[KINDS];
constexpr size_t LONGEST = 4000;             /* letters in one of these lines: about 150 objects; all three have to fit into the head of a replay */
/* The changes in one line's value; false when a part of it is not one (nothing is added then). */
bool parse(int kind, const std::string& value, std::vector<Edit>& to);
std::string text(int kind, const std::vector<Edit>& all);

struct Object { float place[12]; std::vector<uint32_t> nodes, bodies; float middle[3], radius; bool state; };      /* state: all of it hangs under a 0C node of another kind of match, never drawn in a challenge */
struct Point { float at[3]; int type; uint32_t next[5]; };      /* type of a way point: 1 a player starts here, 2 an opponent; next: the points it leads to, itself: none */
struct Info { std::vector<Object> objects; std::vector<Point> pickups, ways; };
/* All of these throw std::runtime_error. usrdir: the folder of the player's files, which are only read. */
Info info(const std::string& usrdir, const std::string& map);
std::vector<uint8_t> member(const std::string& usrdir, const std::string& map, const char* ending);      /* a file of the map's archive, by the end of its name; empty: there is none */
/* levels/<map>.psarc with the objects moved, written to out (whole or not at all). */
void make_level(const std::string& usrdir, const std::string& map, const std::vector<Edit>& all, const std::string& out);
/* The scene of a map with changes that come and go, for the editor in the game: what is written is only told. */
struct Word { uint32_t at, value; bool distance; };      /* a place in the scene tree, big-endian there; distance: up to where something is drawn, the map's own */
class Live {
public:
    Live(const std::string& usrdir, const std::string& map); ~Live();
    const std::vector<Object>& objects() const; uint32_t size() const; uint32_t word(uint32_t at) const;
    std::vector<Word> set(const std::vector<Edit>& all);      /* these changes instead of those before: every word that is another one now */
private: struct In; std::unique_ptr<In> in;
};
/* pts/<map>.pkp (PICKUP) or .pts (START) with the changes. */
void make_points(const std::string& usrdir, const std::string& map, int kind, const std::vector<Edit>& all, const std::string& out);
}
