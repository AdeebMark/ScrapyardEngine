/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Writes a film with replay_film.cpp, reads it again and compares: picture, sound, times, seeking.
 * With a film as argument: its pictures, the gaps between them, and its sound into <film>.f32 (48 kHz, two channels).
 * clang-cl /std:c++20 /EHsc /O2 tools\dev\replay_film_test.cpp src\replay_film.cpp /Fe:build\film_test.exe */
#include "../../src/replay_film.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
static int bad; static void is(bool ok, const char* what, double v) { printf("%s %s: %.3f\n", ok ? "ok  " : "FAIL", what, v); bad |= !ok; }
static int shot(const char* f, double t)      /* the picture at that time as <film>_<t>.ppm */
{
    const std::string s = f; FilmReader r; if (!r.open(std::wstring(s.begin(), s.end()))) return 1; r.seek(t); FilmReader::Piece p; do if (!r.next(p) || p.kind == p.END) return 1; while (p.kind != p.PICTURE || p.at < t - .009);
    char n[300]; snprintf(n, 300, "%s_%.1f.ppm", f, t); FILE* o = fopen(n, "wb"); fprintf(o, "P6 %d %d 255\n", r.w, r.h);
    for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) { const uint8_t* c = &p.nv12[(size_t)r.w * (r.h + y / 2) + x / 2 * 2]; const double l = (p.nv12[(size_t)y * r.w + x] - 16) / 219., b = (c[0] - 128) / 224., d = (c[1] - 128) / 224.; for (double v : { l + 1.5748 * d, l - .1873 * b - .4681 * d, l + 1.8556 * b }) fputc((int)(255 * fmin(1, fmax(0, v)) + .5), o); }
    fclose(o); return 0;
}
static int look(const char* f)
{
    const std::string s = f; FilmReader r; if (!r.open(std::wstring(s.begin(), s.end()))) return printf("cannot open %s\n", f), 1;
    FILE* o = fopen((s + ".f32").c_str(), "wb"); FilmReader::Piece p; int frames = 0, gaps = 0; double last = -1, most = 0, sound = -1; long long samples = 0;
    while (r.next(p) && p.kind != p.END) if (p.kind == p.PICTURE) { if (last >= 0) { most = fmax(most, p.at - last); gaps += p.at - last > .018; } last = p.at; frames++; } else if (p.kind == p.SOUND) { if (sound < 0) sound = p.at; samples += p.stereo.size() / 2; fwrite(p.stereo.data(), 4, p.stereo.size(), o); }
    fclose(o); printf("%dx%d, %.2f s, %d pictures (%.1f a second), %d gaps, longest %.0f ms; sound from %.3f s, %.2f s long\n", r.w, r.h, r.length, frames, frames / last, gaps, most * 1e3, sound, samples / 48000.); return 0;
}
int main(int n, char** a)
{
    if (n > 2) { for (int i = 2; i < n; i++) shot(a[1], atof(a[i])); return 0; }
    if (n > 1) return look(a[1]);
    for (int size = 0; size < 2; size++) {
        const int W = size ? 1920 : 1280, H = size ? 1080 : 720, N = 300; const std::wstring path = L"film_test.mp4"; std::vector<uint8_t> px((size_t)W * H * 3 / 2);
        const auto paint = [&](int f) { for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) px[(size_t)y * W + x] = (uint8_t)(16 + (x / 8 + y / 8 + f) % 200); for (int y = 0; y < H / 2; y++) for (int x = 0; x < W; x += 2) { px[(size_t)(H + y) * W + x] = (uint8_t)(60 + x * 130 / W); px[(size_t)(H + y) * W + x + 1] = (uint8_t)(60 + y * 260 / H); } };
        LARGE_INTEGER q0, q1, hz; QueryPerformanceFrequency(&hz); double busy = 0;
        { FilmWriter w; if (!w.open(path, W, H, 60)) { printf("FAIL open: %s\n", w.how.c_str()); return 1; } printf("%dx%d encoder: %s\n", W, H, w.how.c_str());
          std::vector<float> s(1600); long long at = 0; FILETIME c, e, k0, u0, k1, u1; GetProcessTimes(GetCurrentProcess(), &c, &e, &k0, &u0);
          for (int f = 0; f < N; f++) { paint(f); QueryPerformanceCounter(&q0); w.video(px.data(), f / 60.); for (int i = 0; i < 800; i++) s[2 * i] = s[2 * i + 1] = .5f * (float)sin((at + i) * 440 * 6.283185307 / 48000); w.sound(s.data(), 800, at / 48000.); at += 800; QueryPerformanceCounter(&q1); busy += (double)(q1.QuadPart - q0.QuadPart) / hz.QuadPart; }
          QueryPerformanceCounter(&q0); const bool ok = w.close(); QueryPerformanceCounter(&q1); GetProcessTimes(GetCurrentProcess(), &c, &e, &k1, &u1); is(ok, "closed, ms", 1e3 * (q1.QuadPart - q0.QuadPart) / hz.QuadPart); printf("     %.2f ms a frame in the writer\n", busy * 1e3 / N); }
        { FilmReader r; is(r.open(path) && r.w == W && r.h == H, "opened, rows", r.h); is(fabs(r.length - 5) < .1, "length", r.length);
          FilmReader::Piece p; int frames = 0; double err = 0, cerr = 0, late = 0, loud = 0; long long samples = 0; QueryPerformanceCounter(&q0);
          while (r.next(p) && p.kind != p.END) if (p.kind == p.PICTURE) { late = fmax(late, fabs(p.at - frames / 60.)); if (frames % 50 == 10) { paint(frames); double d = 0, c = 0; for (int i = 0; i < W * H; i++) d += abs(px[i] - p.nv12[i]); for (int i = W * H; i < W * H * 3 / 2; i++) c += abs(px[i] - p.nv12[i]); err = fmax(err, d / (W * H)); cerr = fmax(cerr, c / (W * H / 2)); } frames++; } else if (p.kind == p.SOUND) { samples += p.stereo.size() / 2; for (float v : p.stereo) loud = fmax(loud, v); }
          QueryPerformanceCounter(&q1); is(frames == N, "pictures", frames); is(late < .002, "largest error in time", late); is(err < 6, "luma differs by", err); is(cerr < 3, "chroma differs by", cerr); is(fabs(loud - .5) < .1, "sound level", loud); is(llabs(samples - 240000) < 3000, "sound samples", (double)samples); printf("     %.2f ms a frame in the reader\n", 1e3 * (q1.QuadPart - q0.QuadPart) / hz.QuadPart / N);
          r.seek(3.5); double first = -1; for (int i = 0; i < 50 && first < 0; i++) { r.next(p, false); if (p.kind == p.PICTURE) first = p.at; } is(first <= 3.51 && first > 2.4, "seek to 3.5 starts at", first); }
        DeleteFileW(path.c_str());
    }
    return bad;
}
