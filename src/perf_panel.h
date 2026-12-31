/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
#include <cstdint>
#include <string>
#include <vector>
struct PerfNumbers { double fps = 0, low = 0, ms = 0, cpu = 0, gpu = 0, ram = 0, ram_all = 0, vram = 0, vram_all = 0; int target = 60; std::vector<float> frames; };   /* loads 0 to 1, below 0 = unknown; low 0 = not known yet; memory in GB; frames in ms, newest first */
struct PerfPicture { int w = 0, h = 0; std::vector<uint8_t> rgba; };   /* colour times alpha */
PerfPicture perf_panel_draw(const PerfNumbers& n, int level, int screen_h);
/* The replay's bar (replay.cpp): the offer after a match, or the film's place with a mark for every wreck. */
struct ReplayPanel { bool film = true, world = false /* the replay in the world: offered, or shown */, badge = false /* only the word REPLAY and the time */, offer = true, keys = true, xbox = false, paused = false; double at = 0, length = 0, speed = 1; std::vector<double> marks; std::string note, key, action = "CANCEL"; /* of a panel with words only: what the key at its end does, "" = no key */ };
constexpr double REPLAY_BAR = .03;      /* the bar begins and ends this part of the panel's width from its sides */
PerfPicture replay_panel_draw(const ReplayPanel& p, int screen_h);
/* A page over the whole picture: a replay is loaded, or over (with a list to choose from). Not see-through; NV12 as rsx_live_draw_screen_set takes it. */
struct ReplayPage { std::string title, about, note; std::vector<std::string> items; int focus = 0, step = 0 /* of the moving dots */; bool keys = true, xbox = false; };
constexpr double REPLAY_ITEM_TOP = .47, REPLAY_ITEM_STEP = .085, REPLAY_ITEM_HIGH = .068, REPLAY_ITEM_WIDE = .30;      /* parts of the picture's height, and of its width */
std::vector<uint8_t> replay_page_draw(const ReplayPage& p, int w, int h);
/* The list of the replays (main menu, EXTRAS): REPLAY_LINES of them at a time, from `first` on. */
struct ReplayLine { std::string map, result, about /* opponents, time */, made; bool kept = false, bad = false; };
struct ReplayListPage { std::vector<ReplayLine> lines; int first = 0, focus = 0; std::string note; bool keys = true, xbox = false; };
constexpr int REPLAY_LINES = 8; constexpr double REPLAY_LINE_TOP = .235, REPLAY_LINE_STEP = .079, REPLAY_LINE_HIGH = .068, REPLAY_LINE_WIDE = .80;
std::vector<uint8_t> replay_list_draw(const ReplayListPage& p, int w, int h);
/* The photo mode's bar (camera.cpp); on = false: only the note, as a message. */
struct PhotoPanel { bool on = true, keys = true, xbox = false; std::string note; bool operator==(const PhotoPanel&) const = default; };
PerfPicture photo_panel_draw(const PhotoPanel& p, int screen_w, int screen_h);
/* A trophy was unlocked (trophies.cpp). grade: P G S B, 0 = none was given, name says why. */
struct TrophyCard { std::wstring name; char grade = 0; int pw = 0, ph = 0; std::vector<uint8_t> picture; /* RGBA, colour times alpha */ };
PerfPicture trophy_draw(const TrophyCard& c, int screen_h);
/* The keyboard for a line of text (text_entry.cpp): four rows of keys, and CANCEL, SHIFT, SPACE, DELETE, OK under them. */
constexpr int ENTRY_WIDE = 10, ENTRY_LAST = 5;
constexpr const wchar_t* ENTRY_KEYS[2][4] = { { L"1234567890", L"qwertyuiop", L"asdfghjkl'", L"zxcvbnm,.?" }, { L"!@#$%&*()-", L"QWERTYUIOP", L"ASDFGHJKL\"", L"ZXCVBNM_:+" } };
struct EntryView { std::wstring title, text; size_t cursor = 0, limit = 0; int row = -1, col = 0 /* the key chosen with a controller or the mouse, row -1: none */; bool shift = false, keys = true, xbox = false, blink = true, line = false /* only the line, low on the screen: in a match */; bool operator==(const EntryView&) const = default; };
struct EntryHit { int row, col, x0, y0, x1, y1; };      /* pixels of the picture */
/* Lines of chat and who speaks (chat.cpp). */
struct TalkLine { std::wstring name, text; bool mine = false; bool operator==(const TalkLine&) const = default; };
struct TalkView { std::vector<TalkLine> lines; std::vector<std::wstring> speakers; int mic = 0 /* voice.h */; bool open = false; std::string key; bool operator==(const TalkView&) const = default; };
PerfPicture talk_draw(const TalkView& v, int screen_w, int screen_h);
PerfPicture entry_draw(const EntryView& v, int screen_w, int screen_h, std::vector<EntryHit>* hits);
