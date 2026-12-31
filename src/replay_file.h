/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* A recorded match (replay_world.cpp) and its file, <name>.syreplay (replay_file.cpp). */
#include <cstdint>
#include <map>
#include <string>
#include <vector>
constexpr int REPLAY_BODY = 0xE0 / 4;      /* words of a vehicle's Havok body from +0xF0 on */
struct Shot { float t, health, f[REPLAY_BODY]; };
struct Fired { double t; uint64_t r[8]; uint32_t v[4][4]; bool have[4]; uint32_t s[4]; double f1, f2; };
struct ReplayPad { float t; uint16_t b[20]; };
struct ReplayDriver { uint32_t car = 0, kind = 0; bool mine = false; uint64_t paint[2] = {}; std::vector<Shot> way; };
constexpr uint32_t REPLAY_CAR = 0xD1B0u, REPLAY_ROW = 0x54u;
constexpr int REPLAY_SETUP = 8;            /* the choices of the page that sets a challenge up */
struct ReplayMatch {
    std::map<std::string, std::string> head;      /* readable: made, map, result, kills, deaths, secs, others, mood, design */
    ReplayDriver who[16]; std::vector<Fired> fired; std::vector<double> wrecks; std::vector<ReplayPad> pad; uint8_t rows[16 * REPLAY_ROW] = {}; int setup[REPLAY_SETUP] = {}; double length = 0;
};
/* Both say what went wrong, or "". A file may come from anybody: every number in it is checked, and no guest address is taken from it. */
std::string replay_write(const std::wstring& path, const ReplayMatch& m);
std::string replay_read(const std::wstring& path, ReplayMatch& m);
std::string replay_read(const std::vector<uint8_t>& all, ReplayMatch& m);
/* The replays of a folder, newest first; only their readable lines are read. bad: cut short or not a replay. */
struct ReplayItem { std::wstring path; bool kept = false, bad = false; std::map<std::string, std::string> head; };
void replay_list(const std::wstring& folder, bool kept, std::vector<ReplayItem>& to);
/* Leaves the newest `most` of the files the game named itself in this folder (0: all of them); how many are gone. */
int replay_thin(const std::wstring& folder, int most);
