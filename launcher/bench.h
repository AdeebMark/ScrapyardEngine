/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* The benchmark (bench.cpp): the game measures (src/bench.cpp), here its numbers are read, kept, and settings are recommended from them. */
#include <map>
#include <string>
#include <vector>

struct BenchPart { double fps = 0, low = 0, gpu = -1; };
struct BenchMap { std::string map; double seconds = 0, frames = 0, fps = 0, low = 0, ms = 0, p50 = 0, p95 = 0, p99 = 0, worst = 0, cpu = -1, gpu = -1, clock = -1, ram = 0, vram = 0, front = 1, others = -1; std::vector<BenchPart> parts; std::vector<double> line; };
struct BenchRun { std::string end, when; int w = 0, h = 0, wanted = 0; std::vector<BenchMap> maps; std::map<std::string, std::string> set /* the settings it ran with */, pc; };
/* A damaged file gives a run without maps, never numbers out of any range. */
BenchRun bench_read(const std::string& text);
std::string bench_write(const BenchRun& r);
bool bench_whole(const BenchRun& r);             /* all its maps are there */
double bench_fps(const BenchRun& r);             /* all frames through the whole time */
double bench_low(const BenchRun& r);             /* the weakest map's slowest 1 % */
int bench_score(const BenchRun& r);              /* 10 x (three quarters of the frame rate and a quarter of the low) */
const char* bench_limit(const BenchMap& m);      /* what held it back: "gpu", "cpu", "both", "?" */

/* What this PC has and can do, as far as a recommendation needs it. */
struct BenchPc { int w = 1920, h = 1080 /* the screen */; double hz = 60, card_gb = 0; bool dlss = false, fsr = false, xess = false; };
struct BenchAdvice { std::string name, to; const char* why; double a = 0, b = 0; bool estimate = false; };      /* a setting, its value, the reason (launcher/ui/text.js has the words; a and b are its numbers) */
struct BenchPlan { double target = 0, expect = 0, low = 0, cpu_fps = 0 /* what the processor allows at least; 0 = the card was the limit, not known */; bool reaches = true, estimate = false; std::vector<BenchAdvice> list; };
/* How long the card needs for a picture with these settings, against 720p without an upscaler: = 1. Measured on one card, so for others an estimate. */
double bench_work(int scale, const std::string& upscaler, const std::string& how);
double bench_memory(int scale, const std::string& upscaler);      /* GB more than 720p */
/* The settings for `rate` frames a second (0 = as many as the screen shows) on this PC. Only what the run has shown decides, no list of cards. */
BenchPlan bench_plan(const BenchRun& r, const BenchPc& pc, double rate);
