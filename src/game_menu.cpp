/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The settings menu in the game: F1, or L3 and R3 together. Everything the launcher's pages Graphics, Controls, Performance and
 * Cheats offer that can sensibly be changed while playing, each with a word whether it counts at once or from the next start,
 * and buttons that start the game again or close it. A match with nobody from outside stands still meanwhile (camera.cpp).
 *
 *   TM_GAME_MENU=0 none     TM_MENU_OPACITY=25..100 (90)     TM_MENU_SIZE=75..150 (100)     TM_MENU_FULL=1 over the whole screen
 *
 * A choice is written into settings.ini beside the exe, one line, as the launcher does it. All work is done by a thread of the
 * menu's own; the hooks only hand over what was pressed. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "hud.h"
#include "crosshair.h"
#include "game_menu.h"
#include "game_options.h"
#include "renderer.h"
#include "settings_file.h"
#include "voice.h"

extern "C" { extern volatile int g_tm_ps3_blur; }      /* src/hle_extra.cpp */
extern "C" {
void tm_trophy_note(int how);      /* trophies.cpp */
extern int (*g_rsx_window_key_hook)(int key); extern void (*g_rsx_window_mouse_hook)(unsigned msg, int x, int y, int w, int h, int wheel);      /* rsx_null_backend.c */
extern volatile int g_rsx_window_menu; void rsx_null_ask_borderless(int on); int rsx_null_borderless(void); int rsx_null_screen(int n, char* id, unsigned size, int* w, int* h, int* is_main); void rsx_null_ask_screen(const char* id);
extern void (*cellPad_taken_hook)(uint32_t port, uint16_t* button); int cellPad_keyboard_active(void); int cellPad_port_on_keyboard(uint32_t port); void cellPad_settings_changed(void);      /* cellPad.c */
void rsx_live_draw_output_size(uint32_t* w, uint32_t* h); int rsx_live_draw_menu_set(const void* rgba, uint32_t w, uint32_t h, float shade); void rsx_live_draw_menu_on(int on);
int rsx_live_draw_fsr_enabled(void); void rsx_live_draw_set_fsr(int on); void rsx_live_draw_set_fsr_sharpness(float stops);
void rsx_live_draw_set_hdr(int want, float white, float highlights); int rsx_live_draw_hdr_state(void);
void rsx_live_draw_set_vsync(const char* how); void rsx_live_draw_set_fps_limit(double fps);
int rsx_live_draw_overlay_level(void); void rsx_live_draw_overlay_set_level(int level);
int rsx_live_draw_hd_state(void); void rsx_live_draw_toggle_hd(void);
unsigned rsx_live_draw_aim_height(void); void ps3_host_quit(const char* why); void tm_replay_quit(void); int tm_fps_mode(void);
void tm_perf_panel_corner(const char* where); void tm_camera_options(const char* wide, const char* fov); int tm_camera_photo(void); int tm_camera_editor(void); void tm_dlc_set(int on); int tm_dlc_get(void); void tm_cheats_set(const char* names);
}

namespace {
std::vector<wchar_t> s_env;                       /* the environment this copy was started with */
std::map<std::string, std::string> s_now, s_boot; std::set<std::string> s_changed;
std::string env(const char* n, const char* def) { const char* e = getenv(n); return e && *e ? e : def; }

struct Choice { std::string value, text; };
struct Item {
    const char *name, *about, *var, *def; std::vector<Choice> choices;
    std::function<void(const std::string&)> now;      /* puts it into effect; none = from the next start */
    std::function<bool()> can = nullptr;              /* whether `now` is possible in this run */
    std::function<std::string()> read = nullptr;      /* for what a key can change as well */
    bool action = false;
};
struct Page { const char* name; std::vector<Item> items; };
std::vector<Page> s_pages; constexpr int MENU_PAGE = 8;

const std::vector<Choice> SWITCH = { { "0", "OFF" }, { "1", "ON" } };
std::vector<Choice> percent(std::initializer_list<int> n) { std::vector<Choice> v; for (int i : n) v.push_back({ std::to_string(i), i ? std::to_string(i) + "%" : "OFF" }); return v; }
std::string yes(int on) { return on ? "1" : "0"; }

std::string value_of(const Item& i)
{
    if (i.read) return i.read();
    const auto f = s_now.find(i.var); return f != s_now.end() ? f->second : env(i.var, i.def);
}
bool same(const std::string& a, const std::string& b) { if (!_stricmp(a.c_str(), b.c_str())) return true; char *p, *q; const double x = strtod(a.c_str(), &p), y = strtod(b.c_str(), &q); return !a.empty() && !b.empty() && !*p && !*q && x == y; }
int place(const Item& i, const std::string& v) { for (size_t k = 0; k < i.choices.size(); k++) if (same(i.choices[k].value, v)) return (int)k; return -1; }
bool at_once(const Item& i) { return i.now && (!i.can || i.can()); }
bool waits(const Item& i) { return !i.action && !at_once(i) && s_boot.count(i.var) && !same(value_of(i), s_boot[i.var]); }

Item cheat(const char* key, const char* name, const char* about)
{
    const std::string k = key; const auto list = [] { std::string l = s_now.count("TM_CHEATS") ? s_now["TM_CHEATS"] : env("TM_CHEATS", ""); return "|" + l + "|"; };
    Item i{ name, about, "TM_CHEATS", "", SWITCH }; i.read = [=] { return yes(list().find("|" + k + "|") != std::string::npos); };
    i.now = [=](const std::string& v) {      /* one line holds them all */
        std::string l = list(), out; for (const char* one : { "health", "turbo", "damage", "ammo", "guns", "special" }) if (one == k ? v == "1" : l.find("|" + std::string(one) + "|") != std::string::npos) out += (out.empty() ? "" : "|") + std::string(one);
        s_now["TM_CHEATS"] = out; tm_cheats_set(out.c_str()); };
    return i;
}

/* The page CROSSHAIR: its second line and the pictures of all shapes. Read again whenever the menu is opened: the launcher may have made or changed one. */
std::vector<MenuShape> s_shapes;
Page* aim_page() { for (auto& p : s_pages) if (!strcmp(p.name, "CROSSHAIR")) return &p; return nullptr; }
void read_shapes(bool use)
{
    Item& i = aim_page()->items[1]; i.choices = { { "", "THE GAME'S OWN" } }; s_shapes.assign(1, {});
    for (auto& n : tm_crosshair_names()) { MenuShape m; if (!tm_crosshair_design(n, &m.design)) continue; m.drawn = true; s_shapes.push_back(m); std::string big = n; for (char& x : big) x = (char)toupper((unsigned char)x); i.choices.push_back({ n, big }); }
    const std::string now = value_of(i); if (use && !now.empty()) tm_crosshair_set(now.c_str());
}

/* The line SCREEN of the page DISPLAY, read again whenever the menu is opened: screens come and go. */
void read_screens()
{
    for (auto& i : s_pages[0].items) if (!strcmp(i.var, "PS3_SCREEN")) {
        i.choices = { { "", "AUTOMATIC" } }; char id[96]; int w, h, first;
        for (int n = 0; rsx_null_screen(n, id, sizeof id, &w, &h, &first); n++) i.choices.push_back({ id, std::to_string(n + 1) + ": " + std::to_string(w) + " X " + std::to_string(h) + (first ? " (MAIN)" : "") });
        const std::string now = value_of(i); if (place(i, now) < 0) i.choices.push_back({ now, "NOT CONNECTED" }); }
}

void make_pages()
{
    static std::string dlss_before = env("TM_DLSS", ""); if (dlss_before == "off" || dlss_before == "0") dlss_before.clear(); if (dlss_before == "1") dlss_before = "native";      /* the setting of older versions */
    std::vector<Choice> rates = { { "0", "NO LIMIT" }, { "30", "30 (AS ON THE PS3)" } }; for (int n : { 40, 45, 50, 60, 75, 90, 100, 120, 144, 165, 180, 240 }) rates.push_back({ std::to_string(n), std::to_string(n) + " FPS" });
    Item border{ "FULL SCREEN", "Without a frame, over the whole screen. Also F11.", "PS3_BORDERLESS", "1", SWITCH, [](const std::string& v) { rsx_null_ask_borderless(v == "1"); } }; border.read = [] { return yes(rsx_null_borderless()); };
    Item fps{ "FRAME LIMIT", "Without a limit the game draws as many frames as this PC can. It runs at the same speed with all of them.", "TM_FPS", "0", rates, [](const std::string& v) { rsx_live_draw_set_fps_limit(atof(v.c_str())); }, [] { return !tm_fps_mode(); } };
    Item show{ "PERFORMANCE DISPLAY", "Frames a second, or everything. Also F10.", "RSX_SHOW_FPS", "0", { { "0", "OFF" }, { "1", "FRAMES A SECOND" }, { "2", "EVERYTHING" } }, [](const std::string& v) { rsx_live_draw_overlay_set_level(atoi(v.c_str())); } }; show.read = [] { return std::to_string(rsx_live_draw_overlay_level()); };
    Item fsr{ "FSR 1", "A sharper picture when it is enlarged to the screen. Also F9.", "RSX_FSR", "1", SWITCH, [](const std::string& v) { rsx_live_draw_set_fsr(v == "1"); } }; fsr.read = [] { return yes(rsx_live_draw_fsr_enabled()); };
    static const std::string vulkan_not = std::string("Vulkan was not possible at this start, so DirectX is used. ") + tm_renderer_why_not();
    s_pages.push_back({ "DISPLAY", {
        border, { "SCREEN", "Which connected screen the game is on, numbered from left to right. Automatic leaves it to Windows, from the next start.", "PS3_SCREEN", "", {}, [](const std::string& v) { rsx_null_ask_screen(v.c_str()); } },
        { "WINDOW SIZE", "When full screen is off.", "PS3_WINDOW", "1280x720", { { "1280x720", "1280 X 720" }, { "1600x900", "1600 X 900" }, { "1920x1080", "1920 X 1080" }, { "2560x1440", "2560 X 1440" }, { "3840x2160", "3840 X 2160" } } },
        fps, { "V-SYNC", "G-Sync and FreeSync need a screen that has it, switched on in Windows or the driver. Other screens show torn pictures with it.", "RSX_VSYNC", "off", { { "off", "OFF (WHOLE PICTURES)" }, { "on", "ON" }, { "half", "EVERY SECOND STEP" }, { "vrr", "G-SYNC / FREESYNC" } }, [](const std::string& v) { rsx_live_draw_set_vsync(v.c_str()); } },
        { "LOW LATENCY", "NVIDIA Reflex, on GeForce cards. Boost also keeps the card at full speed.", "RSX_REFLEX", "0", { { "0", "OFF" }, { "1", "ON" }, { "2", "ON + BOOST" } } },
        { "GRAPHICS SYSTEM", *tm_renderer_why_not() ? vulkan_not.c_str() : "Vulkan can run better on some cards.", "TM_RENDERER", "directx", { { "directx", "DIRECTX 12 (STANDARD)" }, { "vulkan", "VULKAN" } } },
        fsr, { "FSR SHARPNESS", "How strongly FSR 1 sharpens.", "RSX_FSR_SHARPNESS", "0.2", { { "0", "STRONGEST" }, { "0.2", "STRONG (STANDARD)" }, { "0.5", "MEDIUM" }, { "1", "LIGHT" }, { "2", "SOFT" } }, [](const std::string& v) { rsx_live_draw_set_fsr_sharpness((float)atof(v.c_str())); } },
        show, { "ITS PLACE", "The corner of the performance display.", "RSX_PERF_CORNER", "tl", { { "tl", "TOP LEFT" }, { "tr", "TOP RIGHT" }, { "bl", "BOTTOM LEFT" }, { "br", "BOTTOM RIGHT" } }, [](const std::string& v) { tm_perf_panel_corner(v.c_str()); } } } });
    static const bool hdr_can = env("TM_HDR", "auto") != "off" && env("TM_HDR", "auto") != "0";      /* the light is only kept when it was on at the start */
    const auto hdr = [](const std::string&) { const auto of = [](const char* v) { for (auto& o : s_pages[1].items) if (!strcmp(o.var, v)) return value_of(o); return std::string(); };
        rsx_live_draw_set_hdr(of("TM_HDR") != "off", (float)atof(of("TM_HDR_WHITE").c_str()), (float)atof(of("TM_HDR_HIGHLIGHTS").c_str())); };
    const auto lens = [](const std::string&) { tm_camera_options(value_of(s_pages[1].items[6]).c_str(), value_of(s_pages[1].items[7]).c_str()); };
    Item hd{ "HD TEXTURES", "They are made once with the launcher (page Graphics). Also F7.", "TM_HD", "0", SWITCH, [](const std::string& v) { if (rsx_live_draw_hd_state() != (v == "1")) rsx_live_draw_toggle_hd(); }, [] { return rsx_live_draw_hd_state() >= 0; } };
    s_pages.push_back({ "PICTURE", {
        { "DRAWING RESOLUTION", "What the 3D picture is drawn in, then fitted to your screen. More needs a faster graphics card.", "RSX_RENDER_SCALE", "1", { { "1", "1280 X 720 (PS3)" }, { "2", "2560 X 1440" }, { "3", "3840 X 2160" } } },
        { "UPSCALER", "Smoother edges, or more speed at 1440p and 4K. DLSS: GeForce RTX cards. FSR and XeSS: every card. The launcher gets them (page Graphics).", "TM_UPSCALER", dlss_before.empty() ? "off" : "dlss", { { "off", "OFF" }, { "dlss", "NVIDIA DLSS" }, { "fsr", "AMD FSR" }, { "xess", "INTEL XESS" } } },
        { "UPSCALER QUALITY", "Full size looks best. Quality (at 4K) and performance (from 1440p) draw the scene smaller and are faster.", "TM_UPSCALE", dlss_before.empty() ? "native" : dlss_before.c_str(), { { "native", "FULL SIZE" }, { "quality", "QUALITY" }, { "performance", "PERFORMANCE" } } },
        hd, { "EDGE SMOOTHING", "The game's own antialiasing.", "TM_NO_MLAA", "0", { { "1", "OFF" }, { "0", "ON" } } },
        { "DRAW DISTANCE", "How far away trees, poles and houses appear.", "TM_DRAW_DISTANCE", "2", { { "1", "AS ON THE PS3" }, { "2", "2X (STANDARD)" }, { "3", "3X" }, { "4", "4X" }, { "8", "8X" } } },
        { "WIDE SCREEN", "In a match you see more to the left and right. Menus, films and split screen stay 16:9.", "TM_WIDE", "off", { { "off", "OFF (16:9)" }, { "auto", "AS WIDE AS THE WINDOW" }, { "21:9", "21:9" }, { "32:9", "32:9" } }, lens },
        { "FIELD OF VIEW", "How much of the world the camera shows in a match.", "TM_FOV", "100", percent({ 80, 90, 100, 110, 120, 130 }), lens },
        { "MOTION BLUR AS ON THE PS3", "Longer smears in fast movement, the same at every frame rate. Off: the more frames, the sharper the picture.", "TM_PS3_BLUR", "0", SWITCH, [](const std::string& v) { g_tm_ps3_blur = v == "1"; } },
        { "HDR", "Brighter fire, lamps and sun on an HDR screen. Switch HDR on in Windows first (Windows key + Alt + B).", "TM_HDR", "auto", { { "off", "OFF" }, { "auto", "WHEN WINDOWS SHOWS HDR" } }, hdr, [] { return hdr_can; } },
        { "HDR BRIGHTNESS", "How bright white is: menus, letters and the picture as a whole.", "TM_HDR_WHITE", "200", { { "100", "100 NITS" }, { "150", "150 NITS" }, { "200", "200 NITS (STANDARD)" }, { "250", "250 NITS" }, { "300", "300 NITS" }, { "400", "400 NITS" } }, hdr, [] { return hdr_can; } },
        { "HDR HIGHLIGHTS", "How far fire, lamps and sun go beyond white.", "TM_HDR_HIGHLIGHTS", "100", percent({ 0, 50, 75, 100, 125, 150, 200 }), hdr, [] { return hdr_can; } } } });
    Item dlc{ "EXTRA CONTENT (DLC)", "Axel, the extra paint packs, our own Trapper and Spectre, and what later versions add. Best before vehicle select.", "TM_DLC", "1", SWITCH, [](const std::string& v) { tm_dlc_set(v == "1"); } }; dlc.read = [] { return yes(tm_dlc_get()); };
    Item photo{ "PHOTO MODE", "In a match with one player's view: it stands still and the camera flies. Also F5.", "", "", { { "", "START" } }, [](const std::string&) {} }; photo.action = true;
    Item editor{ "MAP EDITOR", "In a challenge match: take things, pick-ups and start places and put them elsewhere. Also F12.", "", "", { { "", "START" } }, [](const std::string&) {} }; editor.action = true;
    s_pages.push_back({ "GAME", {
        photo, editor, { "MOOD OF THE MAPS", "Time of day and weather for every match.", "TM_MOOD", "", { { "", "AS THE MAPS ARE" }, { "random", "ANOTHER ONE EVERY MATCH" }, { "Night", "NIGHT" }, { "Sunset", "SUNSET" }, { "Thick fog", "THICK FOG" }, { "Winter morning", "WINTER MORNING" }, { "Blood moon", "BLOOD MOON" }, { "Toxic", "TOXIC" } } },
        dlc, { "UNLOCK EVERYTHING", "All vehicles and weapons, only while this is on. The save is not changed.", "TM_UNLOCK_ALL", "0", SWITCH },
        { "FILM EVERY MATCH (VIDEO)", "Slows the game: up to a quarter fewer frames. F4 on the results screen plays it. 3D replays work without it.", "TM_FILM", "0", SWITCH }, { "SAVE 3D REPLAYS", "Challenge matches, kept on the launcher's page Replays.", "TM_REPLAY_SAVE", "1", SWITCH },
        { "SKIP THE LEGAL SCREENS", "At the start of the game.", "TM_SKIP_INTRO", "1", SWITCH }, { "HIGH PERFORMANCE MODE", "Asks Windows and the NVIDIA driver for full speed for this game.", "TM_HIGH_PERF", "0", SWITCH },
        { "TROPHY MESSAGES", "When you unlock one. With cheats, or with other rules than the game's own, there are none.", "TM_TROPHY_NOTE", "1", { { "1", "WITH A SOUND" }, { "2", "WITHOUT A SOUND" }, { "0", "OFF" } }, [](const std::string& v) { tm_trophy_note(atoi(v.c_str())); } },
        { "ONE CORE FOR SOUND", "Prevents breaks in the sound in big fights.", "TM_SOUND_CORE", "1", SWITCH } } });
    s_pages.push_back({ "CHEATS", { cheat("health", "HEALTH DOES NOT GO DOWN", "Nothing can hurt your vehicle. Cheats do nothing in a match with other PCs, and earn no medals."), cheat("turbo", "ENDLESS TURBO", "The turbo gauge stays full."), cheat("damage", "KILLER WEAPONS", "Your first hit destroys an opponent."),
        cheat("ammo", "ENDLESS WEAPONS", "No missile is ever used up."), cheat("guns", "MEGA GUNS", "Your guns do about four times the damage."), cheat("special", "SPECIAL WEAPON ALWAYS READY", "No waiting for it to load again.") } });
    const auto pad = [](const std::string&) { cellPad_settings_changed(); }; auto dead = percent({ 0, 5, 10, 15, 20, 25, 30 }); dead[0].text = "STANDARD"; dead.push_back({ "fine", "NONE AT ALL (VERY FINE)" });
    s_pages.push_back({ "CONTROLS", {
        { "VIBRATION", "How strongly the controller shakes.", "PAD_VIBRATION", "100", percent({ 0, 25, 50, 75, 100, 150, 200 }), pad },
        { "LEFT STICK DEAD ZONE", "Raise it if the car steers by itself.", "PAD_DEADZONE_LEFT", "0", dead, pad }, { "RIGHT STICK DEAD ZONE", "Raise it if the camera turns by itself.", "PAD_DEADZONE_RIGHT", "0", dead, pad },
        { "RIGHT STICK SPEED", "How fast the camera turns.", "PAD_SENS_RIGHT", "100", percent({ 50, 75, 100, 125, 150, 200 }), pad }, { "RIGHT STICK UP AND DOWN", "Swapped: pushing it forward looks down.", "PAD_INVERT_RIGHT_Y", "0", { { "0", "NORMAL" }, { "1", "SWAPPED" } }, pad },
        { "LIGHT OF THE CONTROLLER", "In the player's colour, on a DualShock 4 or DualSense.", "PAD_LIGHT_BAR", "1", SWITCH, pad },
        { "TURBO DASH WITH THE STICK", "Push the left stick forward twice, quickly.", "PAD_DASH", "1", SWITCH }, { "BUTTON NAMES", "On the screen. Automatic goes by the controller connected at the start.", "TM_PAD_STYLE", "auto", { { "auto", "AUTOMATIC" }, { "ps", "PLAYSTATION" }, { "xbox", "XBOX" } } },
        { "MOUSE IN MENUS", "In the menus of the game itself.", "TM_MENU_MOUSE", "1", SWITCH }, { "VOICE CHAT", "In online rooms and matches. The key and the volume: launcher, page Controls.", "TM_VOICE", "ptt", { { "ptt", "PUSH TO TALK" }, { "open", "ALWAYS OPEN" }, { "off", "OFF" } }, [](const std::string& v) { tm_voice_set(v.c_str()); } },
        { "KEYBOARD AND CONTROLLER", "Two players: split screen on one PC.", "PAD_PLAYERS", "shared", { { "shared", "THE SAME PLAYER" }, { "keyboard1", "KEYBOARD IS PLAYER 1" }, { "keyboard2", "KEYBOARD IS PLAYER 2" } } } } });
    const auto hud = [](int option, const char* name, const char* about, const char* var, const char* def, std::vector<Choice> c) {      /* src/hud.cpp; F2 can change the first one too */
        Item i{ name, about, var, def, std::move(c), [option](const std::string& v) { tm_hud_set(option, atoi(v.c_str())); } }; i.read = [option] { return std::to_string(tm_hud_get(option)); }; return i; };
    /* two settings in one line: whether the map is there, and how it looks (keep) */
    Item radar{ "RADAR", "The map with the opponents: how much of it, or none.", "TM_HUD_RADAR", "0", { { "off", "OFF" }, { "0", "CLOSE" }, { "1", "PARTIAL" }, { "2", "MEDIUM" }, { "3", "FULL" }, { "4", "LARGE MAP" } },
        [](const std::string& v) { tm_hud_set(TM_HUD_MAP, v != "off"); if (v != "off") tm_game_option_set(TM_HUD_RADAR, atoi(v.c_str())); } }; radar.read = [] { return tm_hud_get(TM_HUD_MAP) ? std::to_string(tm_game_option_get(TM_HUD_RADAR)) : std::string("off"); };
    s_pages.push_back({ "HUD", {
        hud(TM_HUD_ALL, "ALL OF IT", "What lies over the picture in a match. Also F2.", "TM_HUD", "1", SWITCH),
        hud(TM_HUD_SIZE, "SIZE", "With one player's view on the screen.", "TM_HUD_SIZE", "100", percent({ 50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150 })),
        hud(TM_HUD_ALPHA, "OPACITY", "Less: you see the match through it.", "TM_HUD_ALPHA", "100", percent({ 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 })),
        hud(TM_HUD_EDGE, "FROM THE EDGES", "More: closer to the middle. With one player's view on the screen.", "TM_HUD_EDGE", "0", { { "0", "AS THE GAME HAS IT" }, { "3", "3%" }, { "6", "6%" }, { "10", "10%" }, { "15", "15%" }, { "20", "20%" }, { "25", "25%" } }),
        radar, hud(TM_HUD_HEALTH, "HEALTH AND TURBO", "The two gauges.", "TM_HUD_HEALTH", "1", SWITCH),
        hud(TM_HUD_WEAPONS, "WEAPONS", "What you carry, and the special weapon.", "TM_HUD_WEAPONS", "1", SWITCH), hud(TM_HUD_SCORES, "SCORES AND CLOCK", "Opponents left, time, and the energy for shield, mine and freeze.", "TM_HUD_SCORES", "1", SWITCH),
        hud(TM_HUD_AIM, "CROSSHAIR", "And the red marks where a hit came from.", "TM_HUD_AIM", "1", SWITCH), hud(TM_HUD_NAMES, "OPPONENTS", "Their names, health and arrows, and the marks on pick-ups.", "TM_HUD_NAMES", "1", SWITCH),
        hud(TM_HUD_MESSAGES, "MESSAGES", "Kills, pick-ups and other texts.", "TM_HUD_MESSAGES", "1", SWITCH), hud(TM_HUD_BUTTONS, "BUTTON NAMES", "The key or button drawn on the weapons.", "TM_HUD_BUTTONS", "1", SWITCH) } });
    {   /* src/crosshair.cpp: the ready-made ones and the player's own files */
        auto& items = s_pages.back().items; const auto at = std::find_if(items.begin(), items.end(), [](const Item& i) { return !strcmp(i.var, "TM_HUD_AIM"); }); Item shown = *at; items.erase(at); shown.name = "SHOWN";      /* HUD is full: MENU_ROWS */
        s_pages.push_back({ "CROSSHAIR", { shown,
            { "SHAPE", "Draw or change your own in the launcher: it is here when you open this menu again. With one player's view on the screen.", "TM_CROSSHAIR", "", {}, [](const std::string& v) { tm_crosshair_set(v.c_str()); } },
            { "SIZE", "Of the shapes here, not of the game's own.", "TM_CROSSHAIR_SIZE", "100", percent({ 50, 75, 100, 125, 150, 200, 250, 300 }), [](const std::string& v) { tm_crosshair_size(atoi(v.c_str())); } } } });
        read_shapes(false);
    }
    read_screens();
    const auto own = [](int option, const char* name, const char* about, const char* var, const char* def, std::vector<Choice> c) {      /* src/game_options.cpp */
        Item i{ name, about, var, def, std::move(c), [option](const std::string& v) { tm_game_option_set(option, atoi(v.c_str())); } }; i.read = [option] { return std::to_string(tm_game_option_get(option)); }; return i; };
    const auto volume = percent({ 0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 });
    s_pages.push_back({ "SOUND", { own(TM_SOUND_MUSIC, "MUSIC", "Off: only the match is heard.", "TM_SOUND_MUSIC", "100", volume), own(TM_SOUND_EFFECTS, "EFFECTS", "Weapons, engines, explosions.", "TM_SOUND_EFFECTS", "100", volume),
        own(TM_SOUND_VOICES, "VOICES", "What is spoken in the game and its films.", "TM_SOUND_VOICES", "100", volume),
        own(TM_SOUND_FORMAT, "SOUND FORMAT", "What the game mixes its sound for.", "TM_SOUND_FORMAT", "3", { { "0", "STEREO SPEAKERS" }, { "1", "HEADPHONES" }, { "2", "DOLBY PRO LOGIC II" }, { "3", "5.1 SURROUND" } }),
        own(TM_SUBTITLES, "SUBTITLES", "The words under what is spoken.", "TM_SUBTITLES", "0", SWITCH) } });
    const auto none = [](const std::string&) {};
    s_pages.push_back({ "MENU", { { "BACKGROUND", "How much of the game shows through this menu.", "TM_MENU_OPACITY", "90", { { "100", "SOLID" }, { "90", "90%" }, { "80", "80%" }, { "70", "70%" }, { "60", "60%" }, { "50", "50%" }, { "40", "40%" }, { "25", "25%" } }, none },
        { "SIZE", "Smaller or larger, on every screen.", "TM_MENU_SIZE", "100", percent({ 75, 90, 100, 115, 130, 150 }), none }, { "OVER THE WHOLE SCREEN", "Darkens the rest of the picture too.", "TM_MENU_FULL", "0", SWITCH, none } } });
    for (auto& p : s_pages) for (auto& i : p.items) if (*i.var) s_boot[i.var] = env(i.var, i.def);
}

/* ---- the menu's state, only touched by its thread ---- */
enum { UP = 1, DOWN, LESS, MORE, OK, BACK, TAB_LEFT, TAB_RIGHT, TOGGLE, MOUSE_MOVE, MOUSE_CLICK, REDRAW };
struct Event { int what, x, y, w, h; };
std::mutex s_lock; std::vector<Event> s_events; HANDLE s_wake; std::atomic<bool> s_open{ false }; std::atomic<uint32_t> s_held{ 0 };
int s_tab, s_row, s_button, s_ask /* 1 start again, 2 close: are you sure */; std::vector<MenuHit> s_hits; int s_pw, s_ph;
void tell(int what, int x = 0, int y = 0, int w = 0, int h = 0) { { std::lock_guard<std::mutex> l(s_lock); if (what == MOUSE_MOVE && !s_events.empty() && s_events.back().what == what) s_events.pop_back(); s_events.push_back({ what, x, y, w, h }); } SetEvent(s_wake); }

void keep(const Item& i, const std::string& v)
{
    if (!strcmp(i.var, "TM_HUD_RADAR")) { const char* on = v == "off" ? "0" : "1"; s_now["TM_HUD_MAP"] = on; s_changed.insert("TM_HUD_MAP"); tm_setting_keep("TM_HUD_MAP", on); _putenv_s("TM_HUD_MAP", on); if (v == "off") return; }
    std::string store = v; if (!strcmp(i.var, "TM_CHEATS")) store = s_now["TM_CHEATS"]; else s_now[i.var] = v;
    s_changed.insert(i.var); if (!tm_setting_keep(i.var, store.c_str())) fprintf(stderr, "[menu] settings.ini could not be written\n");
    if (!strcmp(i.var, "TM_FPS")) { s_changed.insert("RSX_FPS_LIMIT"); tm_setting_drop("RSX_FPS_LIMIT"); }      /* the older second setting: it would hold the smaller of the two */
    if (!strncmp(i.var, "TM_UPSCALE", 10)) for (const char* one : { "TM_UPSCALER", "TM_UPSCALE" }) for (auto& o : s_pages[1].items) if (!strcmp(o.var, one)) { s_changed.insert(one); tm_setting_keep(one, value_of(o).c_str()); }      /* only together they replace the older TM_DLSS */
    if (at_once(i)) _putenv_s(i.var, store.c_str());
}
void choose(int to)
{
    Item& i = s_pages[s_tab].items[s_row]; if (i.action || to < 0 || to >= (int)i.choices.size()) return;
    const std::string v = i.choices[to].value; s_now[strcmp(i.var, "TM_CHEATS") ? i.var : "-"] = v; if (at_once(i)) i.now(v);
    keep(i, v); fprintf(stderr, "[menu] %s=%s (%s)\n", i.var, v.c_str(), at_once(i) ? "in use" : "from the next start");
}
void change(int by) { const Item& i = s_pages[s_tab].items[s_row]; const int at = place(i, value_of(i)); choose(at < 0 ? by > 0 ? 0 : (int)i.choices.size() - 1 : at + by); }
int waiting() { int n = 0; for (auto& p : s_pages) for (auto& i : p.items) n += waits(i); return n; }

/* The same command line and environment as this copy had, without what was changed here: that is in settings.ini now. */
bool start_again(const char* go = "")
{
    std::vector<wchar_t> block; const auto add = [&](const std::wstring& s) { block.insert(block.end(), s.begin(), s.end()); block.push_back(0); };
    for (const wchar_t* p = s_env.data(); *p; p += wcslen(p) + 1) {
        const wchar_t* q = wcschr(p + 1, L'='); std::wstring n(p, q ? q - p : wcslen(p)); bool out = !_wcsicmp(n.c_str(), L"TM_WAIT_PID") || !_wcsicmp(n.c_str(), L"TM_REPLAY_OPEN") || !_wcsicmp(n.c_str(), L"TM_EDIT_MAP") || !_wcsicmp(n.c_str(), L"TM_ONLINE_GO");
        for (const auto& c : s_changed) out |= !_wcsicmp(n.c_str(), std::wstring(c.begin(), c.end()).c_str());
        if (!out) add(p);
    }
    if (*go) add(L"TM_ONLINE_GO=" + std::wstring(go, go + strlen(go)));
    add(L"TM_WAIT_PID=" + std::to_wstring(GetCurrentProcessId())); block.push_back(0);
    /* the log goes on in the same file; no other handle (sockets, the cache) goes along */
    HANDLE h[3] = { GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE), GetStdHandle(STD_ERROR_HANDLE) }; std::vector<HANDLE> pass;
    for (HANDLE& x : h) { DWORD f; if (!x || x == INVALID_HANDLE_VALUE || !GetHandleInformation(x, &f) || !SetHandleInformation(x, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) x = nullptr; else if (std::find(pass.begin(), pass.end(), x) == pass.end()) pass.push_back(x); }
    SIZE_T n = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &n); std::vector<char> mem(n); STARTUPINFOEXW si = {}; si.StartupInfo.cb = sizeof si; si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)mem.data();
    InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &n);
    if (!pass.empty()) { UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass.data(), pass.size() * sizeof(HANDLE), nullptr, nullptr); si.StartupInfo.dwFlags = STARTF_USESTDHANDLES; si.StartupInfo.hStdInput = h[0]; si.StartupInfo.hStdOutput = h[1]; si.StartupInfo.hStdError = h[2]; }
    std::wstring cmd = GetCommandLineW(); wchar_t exe[MAX_PATH]; const DWORD k = GetModuleFileNameW(nullptr, exe, MAX_PATH); PROCESS_INFORMATION pi = {}; if (!k || k >= MAX_PATH) return false;
    fflush(nullptr);
    BOOL ok = CreateProcessW(exe, cmd.data(), nullptr, nullptr, !pass.empty(), CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT, block.data(), nullptr, &si.StartupInfo, &pi);
    if (!ok) fprintf(stderr, "[menu] the game could not be started again (error %lu)\n", GetLastError());
    DeleteProcThreadAttributeList(si.lpAttributeList); if (!ok) return false;
    AllowSetForegroundWindow(pi.dwProcessId); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return true;
}
void leave(const char* why) { tm_replay_quit(); ps3_host_quit(why); Sleep(20000); TerminateProcess(GetCurrentProcess(), 0); }      /* it waits for a save that is being written */

void close_menu() { s_ask = 0; s_open = false; rsx_live_draw_menu_on(0); g_rsx_window_menu = 0; }
void press()
{
    if (s_ask) { const int what = s_ask; if (s_button) { s_ask = 0; s_button = what; return; } fprintf(stderr, "[menu] %s\n", what == 1 ? "start again" : "close the game"); if (what == 2) leave("menu"); else if (start_again()) leave("menu: start again"); s_ask = 0; return; }
    if (s_row >= 0) { Item& i = s_pages[s_tab].items[s_row]; if (i.action) { close_menu(); Sleep(150); if (!strcmp(i.name, "MAP EDITOR")) tm_camera_editor(); else tm_camera_photo(); return; } const int at = place(i, value_of(i)); if (at + 1 < (int)i.choices.size()) change(1); else if (at > 0) change(-at); return; }
    if (!s_button) close_menu(); else { s_ask = s_button; s_button = 1; }
}
void handle(const Event& e)
{
    const int rows = (int)s_pages[s_tab].items.size();
    switch (e.what) {
    case TOGGLE: if (s_open) close_menu(); else { read_shapes(true); read_screens(); s_open = true; g_rsx_window_menu = 1; s_ask = 0; if (s_row < 0) s_row = 0; } break;
    case UP: if (s_ask) break; if (s_row < 0) s_row = rows - 1; else if (s_row) s_row--; else { s_row = -1; s_button = 0; } break;
    case DOWN: if (s_ask) break; if (s_row < 0) s_row = 0; else if (s_row + 1 < rows) s_row++; else { s_row = -1; s_button = 0; } break;
    case LESS: case MORE: { const int by = e.what == LESS ? -1 : 1; if (s_ask || s_row < 0) s_button = std::clamp(s_button + by, 0, s_ask ? 1 : 2); else change(by); break; }
    case OK: press(); break;
    case BACK: if (s_ask) { s_button = s_ask; s_ask = 0; } else close_menu(); break;
    case TAB_LEFT: case TAB_RIGHT: if (s_ask) break; s_tab = (s_tab + (e.what == TAB_LEFT ? (int)s_pages.size() - 1 : 1)) % (int)s_pages.size(); s_row = 0; break;
    case MOUSE_MOVE: case MOUSE_CLICK: {
        const int x = e.x - (e.w - s_pw) / 2, y = e.y - (e.h - s_ph) / 2; const bool click = e.what == MOUSE_CLICK;
        for (auto h = s_hits.rbegin(); h != s_hits.rend(); ++h) {      /* the small ones lie on the large ones */
            if (x < h->x0 || x >= h->x1 || y < h->y0 || y >= h->y1) continue;
            if (h->what == MenuHit::BUTTON) { if (!s_ask) s_row = -1; s_button = h->index; if (click) press(); return; }
            if (s_ask) return;
            if (h->what == MenuHit::TAB) { if (click) { s_tab = h->index; s_row = 0; } return; }
            if (h->what == MenuHit::SHAPE) { if (click) { s_row = 1; choose(h->index); } return; }
            s_row = h->index; if (click) { if (h->what == MenuHit::LESS) change(-1); else if (h->what == MenuHit::MORE) change(1); else press(); } return;
        } } break;
    }
}
std::atomic<int> s_pad_last{ -1 };      /* the port of the controller used last here, -1 = the keyboard */
bool by_keys() { return s_pad_last < 0 && cellPad_keyboard_active() != 0; }
void draw()
{
    MenuView v; for (auto& p : s_pages) v.tabs.push_back(p.name);
    v.tab = s_tab; v.row = s_ask ? -1 : s_row; v.button = s_button; v.keys = by_keys(); v.xbox = !_stricmp(env("TM_PAD_STYLE", "").c_str(), "xbox");
    for (auto& i : s_pages[s_tab].items) { MenuRow r; r.name = i.name; r.action = i.action; const std::string x = value_of(i); const int at = i.action ? 0 : place(i, x); r.value = at < 0 ? x : i.choices[at].text; r.less = !i.action && at != 0; r.more = !i.action && at + 1 < (int)i.choices.size(); r.restart = !i.action && !at_once(i); r.waiting = waits(i); v.rows.push_back(r); }
    const int n = waiting(); if (n) v.note = std::to_string(n) + (n == 1 ? " CHANGE WAITS" : " CHANGES WAIT") + " FOR A RESTART";
    if (s_ask) { v.buttons = { s_ask == 1 ? "YES, RESTART" : "YES, CLOSE", "NO" }; v.about = std::string(s_ask == 1 ? "Restart the game now?" : "Close the game now?") + " A match that is running is lost; the story is kept as it was last saved."; }
    else { v.buttons = { "RESUME", "RESTART THE GAME", "CLOSE THE GAME" }; v.about = s_row >= 0 ? s_pages[s_tab].items[s_row].about : s_button == 0 ? "Back to the game." : s_button == 1 ? "Closes the game and starts it again, with all changes." : "Back to Windows."; }
    v.opacity = std::clamp(atof(value_of(s_pages[MENU_PAGE].items[0]).c_str()), 0., 100.) / 100; v.size = std::clamp(atof(value_of(s_pages[MENU_PAGE].items[1]).c_str()), 50., 200.) / 100; v.full = value_of(s_pages[MENU_PAGE].items[2]) == "1";
    uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h); if (!w || !h) return;
    if (const Page* a = aim_page(); a == &s_pages[s_tab]) {
        static int first; const unsigned high = rsx_live_draw_aim_height(); v.shapes = s_shapes; v.shape = place(a->items[1], value_of(a->items[1])); v.shape_k = (high ? high : h) / 720. * std::clamp(atoi(value_of(a->items[2]).c_str()), 50, 300) / 100;
        const int line = std::max(v.shape, 0) / SHAPES_WIDE, last = std::max(0, ((int)s_shapes.size() - 1) / SHAPES_WIDE + 1 - SHAPES_HIGH); v.shape_first = first = std::min(std::clamp(first, std::max(0, line - SHAPES_HIGH + 1), line), last); }
    const PerfPicture p = menu_draw(v, (int)w, (int)h, &s_hits); s_pw = p.w; s_ph = p.h; if (rsx_live_draw_menu_set(p.rgba.data(), (uint32_t)p.w, (uint32_t)p.h, v.full ? (float)v.opacity : 0.f)) rsx_live_draw_menu_on(1);
}
DWORD WINAPI work(LPVOID)
{
    uint32_t was = 0, ow = 0, oh = 0; ULONGLONG next = 0; bool keys = false;
    for (;;) {
        WaitForSingleObject(s_wake, s_open ? 15 : INFINITE); std::vector<Event> now; { std::lock_guard<std::mutex> l(s_lock); now.swap(s_events); } bool fresh = !now.empty();
        for (const auto& e : now) if (s_open || e.what == TOGGLE) handle(e);
        if (!s_open) { was = 0; continue; }
        /* a direction held down goes on */
        uint32_t held = s_held; DWORD front = 0; GetWindowThreadProcessId(GetForegroundWindow(), &front); if (front == GetCurrentProcessId()) for (const auto& [k, b] : { std::pair{ VK_UP, 0x10 }, { VK_DOWN, 0x40 }, { VK_LEFT, 0x80 }, { VK_RIGHT, 0x20 } }) if (GetAsyncKeyState(k) & 0x8000) held |= b;
        const ULONGLONG t = GetTickCount64(); if (held != was) { was = held; next = t + 420; } else if (held && t >= next) { next = t + 90; handle({ held & 0x10 ? UP : held & 0x40 ? DOWN : held & 0x80 ? LESS : MORE }); fresh = true; }
        uint32_t w, h; rsx_live_draw_output_size(&w, &h); if (w != ow || h != oh) { ow = w; oh = h; fresh = true; }
        if (keys != by_keys()) { keys = !keys; fresh = true; }
        if (fresh && s_open) draw();
    }
}

/* ---- the hooks ---- */
int (*s_key_next)(int); void (*s_pad_next)(uint32_t, uint16_t*); void (*s_mouse_next)(unsigned, int, int, int, int, int);
int on_key(int k)
{
    s_pad_last = -1;
    if (k == VK_F1) { tell(TOGGLE); return 1; }
    if (!s_open) return s_key_next ? s_key_next(k) : 0;
    const struct { int key, what; } keys[] = { { VK_UP, UP }, { 'W', UP }, { VK_DOWN, DOWN }, { 'S', DOWN }, { VK_LEFT, LESS }, { 'A', LESS }, { VK_RIGHT, MORE }, { 'D', MORE }, { VK_RETURN, OK }, { VK_SPACE, OK }, { VK_ESCAPE, BACK }, { VK_BACK, BACK }, { 'Q', TAB_LEFT }, { VK_PRIOR, TAB_LEFT }, { 'E', TAB_RIGHT }, { VK_NEXT, TAB_RIGHT }, { VK_TAB, TAB_RIGHT } };
    for (const auto& e : keys) if (e.key == k) tell(e.what);
    if (k == VK_F9 || k == VK_F11 || k == VK_F7) { tell(REDRAW); return 0; }
    return 1;
}
void on_pad(uint32_t port, uint16_t* b)      /* the title sees a controller nobody touches while the menu is there, and until all is let go */
{
    static uint32_t was[8]; static uint32_t held[8]; static std::atomic<uint32_t> swallow{ 0 }; const bool keys = cellPad_port_on_keyboard(port) != 0;
    uint32_t is = b[2] | b[3] << 8; const uint32_t buttons = is; if (port >= 8) { if (s_pad_next) s_pad_next(port, b); return; }
    if (!keys) { if (b[7] < 50) is |= 0x10; if (b[7] > 205) is |= 0x40; if (b[6] < 50) is |= 0x80; if (b[6] > 205) is |= 0x20; }      /* the left stick */
    const uint32_t fresh = is & ~was[port]; was[port] = is; if (!keys && fresh) s_pad_last = (int)port;
    if (!keys && (buttons & 6u) == 6u && fresh & 6u) { tell(TOGGLE); swallow |= 1u << port; }
    else if (s_open && !keys) {
        const struct { uint32_t b; int what; } acts[] = { { 0x10, UP }, { 0x40, DOWN }, { 0x80, LESS }, { 0x20, MORE }, { 0x4000, OK }, { 0x2000, BACK }, { 0x400, TAB_LEFT }, { 0x800, TAB_RIGHT } };
        for (const auto& a : acts) if (fresh & a.b) tell(a.what);
    }
    held[port] = keys ? 0 : is & 0xF0u; uint32_t all = 0; for (uint32_t h : held) all |= h; s_held = all;
    if (s_open) swallow |= 1u << port; else if (swallow >> port & 1 && !buttons) swallow &= ~(1u << port);
    if (swallow >> port & 1) { b[2] = b[3] = 0; b[4] = b[5] = b[6] = b[7] = 128; for (int i = 8; i < 20; i++) b[i] = 0; return; }
    if (s_pad_next) s_pad_next(port, b);
}
void on_mouse(unsigned msg, int x, int y, int w, int h, int wheel)
{
    if (!s_open) { if (s_mouse_next) s_mouse_next(msg, x, y, w, h, wheel); return; }
    if (msg == WM_MOUSEMOVE) { static int lx = -1, ly; if (x != lx || y != ly) { lx = x; ly = y; tell(MOUSE_MOVE, x, y, w, h); } }
    else if (msg == WM_LBUTTONDOWN) tell(MOUSE_CLICK, x, y, w, h); else if (msg == WM_RBUTTONDOWN) tell(BACK); else if (msg == WM_MOUSEWHEEL) tell(wheel > 0 ? UP : DOWN);
}
}

extern "C" int tm_game_menu_open(void) { return s_open; }
extern "C" void tm_game_menu_show(void) { if (s_wake && !s_open) tell(TOGGLE); }      /* the row GAME SETTINGS of the title's page OPTIONS (main_menu.cpp) */
/* These settings are written down and the game starts again; go = where it goes by itself (TM_ONLINE_GO, online_go.cpp). false = it could not. */
bool tm_game_restart(const char* const (*settings)[2], int n, const char* go)
{
    for (int i = 0; i < n; i++) { if (!tm_setting_keep(settings[i][0], settings[i][1])) { fprintf(stderr, "[menu] settings.ini could not be written\n"); return false; } s_changed.insert(settings[i][0]); }
    if (!start_again(go)) return false;
    std::thread([] { leave("menu: start again"); }).detach(); return true;
}
extern "C" void tm_game_menu_boot(void)
{
    const char* e = getenv("TM_WAIT_PID");      /* the copy that started this one still holds its files and the window's place */
    if (e && *e) { if (HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, strtoul(e, nullptr, 10))) { WaitForSingleObject(h, 30000); CloseHandle(h); } _putenv_s("TM_WAIT_PID", ""); fprintf(stderr, "[menu] started again\n"); }
    wchar_t* all = GetEnvironmentStringsW(); if (!all) { s_env.assign(2, 0); return; } const wchar_t* p = all; while (*p) p += wcslen(p) + 1; s_env.assign((const wchar_t*)all, p + 1); FreeEnvironmentStringsW(all);
}
extern "C" void tm_game_menu_init(void)
{
    if (env("TM_GAME_MENU", "1") == "0") return;
    make_pages(); s_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr); CreateThread(nullptr, 0, work, nullptr, 0, nullptr);
    s_key_next = g_rsx_window_key_hook; g_rsx_window_key_hook = on_key; s_pad_next = cellPad_taken_hook; cellPad_taken_hook = on_pad; s_mouse_next = g_rsx_window_mouse_hook; g_rsx_window_mouse_hook = on_mouse;
}
