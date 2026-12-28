/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Draws the performance display with made-up numbers, no game needed:
 *   clang-cl /O2 /std:c++17 /EHsc /DPERF_PANEL_TEST /Isrc tools\dev\perf_panel_test.cpp src\perf_panel.cpp /Fe:meta\perf_panel_test.exe
 *   meta\perf_panel_test.exe <level> <screen height> <fps> <out.raw>      prints width and height; RGBA, premultiplied */
#include <cstdio>
#include <cstdlib>
#include "perf_panel.h"
int main(int c, char** v)
{
    if (c < 5) return 1;
    PerfNumbers n; n.fps = atof(v[3]); n.ms = 1000 / n.fps; n.low = n.fps * .86; n.cpu = .46; n.gpu = .71; n.ram = 3.4; n.ram_all = 32; n.vram = 2.7; n.vram_all = 8;
    for (int i = 0; i < 150; i++) n.frames.push_back((float)(n.ms + (rand() % 100 - 50) / 30. + (i == 40 || i == 97 ? 14 : 0)));
    const PerfPicture p = perf_panel_draw(n, atoi(v[1]), atoi(v[2]));
    FILE* f = fopen(v[4], "wb"); if (!f) return 1; fwrite(p.rgba.data(), 1, p.rgba.size(), f); fclose(f); printf("%d %d\n", p.w, p.h); return 0;
}
