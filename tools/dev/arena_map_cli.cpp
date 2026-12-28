/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* src/arena_map.cpp without the game: list USRDIR MAP | level USRDIR MAP MOVES OUT | points USRDIR MAP pickup|start CHANGES OUT | parse KIND TEXT */
#include "../../src/arena_map.h"
#include <cstdio>
#include <cstdlib>
#include <exception>
int main(int n, char** a)
{
    using namespace arena_map; std::vector<Edit> v; const std::string c = n > 1 ? a[1] : "";
    try {
        if (c == "list" && n == 4) { for (const Info i = info(a[2], a[3]); const auto& x : i.objects) { printf("%u %zu %zu %.9g", x.nodes[0], x.nodes.size(), x.bodies.size(), x.radius); for (float f : x.place) printf(" %.9g", f); puts(""); } return 0; }
        if (c == "parse" && n == 4) { const int k = atoi(a[2]); const bool ok = parse(k, a[3], v); printf("%s %s\n", ok ? "ok" : "no", text(k, v).c_str()); return 0; }
        if (c == "level" && n == 6 && parse(MOVE, a[4], v)) { make_level(a[2], a[3], v, a[5]); return 0; }
        if (c == "points" && n == 7) { const int k = a[4][0] == 'p' ? PICKUP : START; if (parse(k, a[5], v)) { make_points(a[2], a[3], k, v, a[6]); return 0; } }
        puts("wrong arguments"); return 2;
    } catch (const std::exception& e) { printf("error: %s\n", e.what()); return 1; }
}
