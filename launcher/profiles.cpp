/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Profiles of settings: profiles\<name>.syprofile beside the exe, one line, the same text as the code to share:
 *
 *   SYP1:<name>;NAME=value;NAME=value...;SUM=<8 digits>      %xx for every letter that is not plain; the sum (FNV-1a) tells a cut or changed text
 *
 * Only the settings in k_list can be in one, each with the values it may have: nothing of the player (name, server, account, folders), no cheats,
 * mods or designs, no test switches. A listed setting that is not in the text goes back to its default; NAME=~ leaves it as it is (what this
 * version of the launcher does not know, too). Also left alone: a value of now that a profile cannot hold, such as a crosshair of the player's own.
 * One wrong value and the whole text is refused: nothing is changed. */
#include "backend.h"
#include "../src/crosshair_draw.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
namespace fs = std::filesystem;

namespace {
/* allowed: b = 0 or 1, n:<from>:<to> a number, i:<from>:<to> a whole one, l:<a>|<b>.. one of these, w a window's size, k and p keys and buttons, c a ready-made crosshair.
 * here: right for this PC only, not in what is shared. */
struct Setting { const char* name; const char* group; const char* def; const char* allowed; bool here = false; };
const Setting k_list[] = {
    { "PS3_BORDERLESS", "graphics", "1", "b" }, { "PS3_WINDOW", "graphics", "1280x720", "w" }, { "TM_FPS", "graphics", "0", "i:0:1000" }, { "RSX_VSYNC", "graphics", "off", "l:off|on|half|vrr" }, { "RSX_REFLEX", "graphics", "0", "l:0|1|2" },
    { "RSX_RENDER_SCALE", "graphics", "1", "l:1|2|3" }, { "RSX_FSR", "graphics", "1", "b" }, { "RSX_FSR_SHARPNESS", "graphics", "0.2", "n:0:2" }, { "TM_NO_MLAA", "graphics", "0", "b" }, { "TM_DRAW_DISTANCE", "graphics", "2", "n:1:8" }, { "TM_PS3_BLUR", "graphics", "0", "b" },
    { "TM_UPSCALER", "graphics", "off", "l:off|dlss|fsr|xess" }, { "TM_UPSCALE", "graphics", "native", "l:native|quality|performance" }, { "TM_HD", "graphics", "0", "b" }, { "TM_WIDE", "graphics", "off", "l:off|auto|21:9|32:9" }, { "TM_FOV", "graphics", "100", "i:60:160" },
    { "TM_HDR", "graphics", "auto", "l:off|auto" }, { "TM_HDR_WHITE", "graphics", "200", "i:80:500" }, { "TM_HDR_HIGHLIGHTS", "graphics", "100", "i:0:200" }, { "TM_FILM", "graphics", "0", "b" }, { "TM_MOOD", "graphics", "", "l:Night|Sunset|Thick fog|Winter morning|Blood moon|Toxic|random" },
    { "PAD_KEYS", "controls", "", "k" }, { "PAD_BUTTONS", "controls", "", "p" }, { "PAD_PLAYERS", "controls", "shared", "l:shared|keyboard1|keyboard2" }, { "PAD_VIBRATION", "controls", "100", "i:0:200" }, { "PAD_DEADZONE_LEFT", "controls", "0", "l:0|5|10|15|20|25|30|fine" }, { "PAD_DEADZONE_RIGHT", "controls", "0", "l:0|5|10|15|20|25|30|fine" },
    { "PAD_SENS_RIGHT", "controls", "100", "i:10:400" }, { "PAD_INVERT_RIGHT_Y", "controls", "0", "b" }, { "PAD_LIGHT_BAR", "controls", "1", "b" }, { "PAD_DASH", "controls", "1", "b" }, { "TM_PAD_STYLE", "controls", "auto", "l:auto|ps|xbox" }, { "TM_MENU_MOUSE", "controls", "1", "b" },
    { "TM_HUD", "hud", "1", "b" }, { "TM_HUD_MAP", "hud", "1", "b" }, { "TM_HUD_HEALTH", "hud", "1", "b" }, { "TM_HUD_WEAPONS", "hud", "1", "b" }, { "TM_HUD_SCORES", "hud", "1", "b" }, { "TM_HUD_AIM", "hud", "1", "b" }, { "TM_HUD_NAMES", "hud", "1", "b" }, { "TM_HUD_MESSAGES", "hud", "1", "b" }, { "TM_HUD_BUTTONS", "hud", "1", "b" },
    { "TM_HUD_SIZE", "hud", "100", "i:50:150" }, { "TM_HUD_ALPHA", "hud", "100", "i:10:100" }, { "TM_HUD_EDGE", "hud", "0", "i:0:25" }, { "TM_HUD_RADAR", "hud", "0", "l:0|1|2|3|4" }, { "TM_CROSSHAIR", "hud", "", "c" }, { "TM_CROSSHAIR_SIZE", "hud", "100", "i:50:300" },
    { "TM_SOUND_MUSIC", "sound", "100", "i:0:100" }, { "TM_SOUND_EFFECTS", "sound", "100", "i:0:100" }, { "TM_SOUND_VOICES", "sound", "100", "i:0:100" }, { "TM_SOUND_FORMAT", "sound", "3", "l:0|1|2|3", true }, { "TM_SUBTITLES", "sound", "0", "b" },
    { "TM_HIGH_PERF", "performance", "0", "b", true }, { "TM_JQ_WORKERS", "performance", "", "i:1:16", true }, { "TM_JQ_EXTRA", "performance", "", "i:0:16", true }, { "TM_SOUND_CORE", "performance", "", "b", true }, { "RSX_SHOW_FPS", "performance", "0", "l:0|1|2" }, { "RSX_PERF_CORNER", "performance", "tl", "l:tl|tr|bl|br" },
    { "TM_SKIP_INTRO", "performance", "1", "b" }, { "TM_GAME_MENU", "performance", "1", "b" }, { "TM_MENU_OPACITY", "performance", "90", "i:25:100" }, { "TM_MENU_SIZE", "performance", "100", "i:75:150" }, { "TM_MENU_FULL", "performance", "0", "b" }, { "TM_LAUNCHER_MOTION", "performance", "1", "b" }, { "TM_TROPHY_NOTE", "performance", "1", "l:0|1|2" } };
const Setting* setting(const std::string& n) { for (auto& s : k_list) if (n == s.name) return &s; return nullptr; }
std::vector<std::string> parts(const std::string& s, const char* at) { std::vector<std::string> v(1); for (char c : s) if (strchr(at, c)) v.emplace_back(); else v.back() += c; return v; }
bool number(const std::string& v, bool whole, double lo, double hi)
{
    if (v.empty() || v.size() > 8 || v.find_first_not_of(whole ? "0123456789" : "0123456789.") != std::string::npos || std::count(v.begin(), v.end(), '.') > 1 || v[0] == '.' || v.back() == '.') return false; const double x = atof(v.c_str()); return x >= lo && x <= hi;
}
bool binds(const std::string& v, bool pad)      /* as src's readers take them: action=KEY+KEY;action=KEY */
{
    static const std::set<std::string> act = { "up", "down", "left", "right", "cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select", "lup", "ldown", "lleft", "lright", "rup", "rdown", "rleft", "rright" },
        keys = { "TAB", "ENTER", "SHIFT", "CTRL", "CAPS", "SPACE", "PGUP", "PGDN", "END", "HOME", "LEFT", "UP", "RIGHT", "DOWN", "INS", "DEL", "NONE" }, sticks = { "lup", "ldown", "lleft", "lright", "rup", "rdown", "rleft", "rright" }, pads = { "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS", "START", "BACK", "UP", "DOWN", "LEFT", "RIGHT", "NONE" };
    if (v.size() > 700) return false;
    for (auto& p : parts(v, ";,")) {
        if (p.empty()) continue; const size_t q = p.find('='); const std::string what = p.substr(0, q); if (q == std::string::npos || !act.count(what) || (pad && sticks.count(what))) return false;
        for (auto& k : parts(p.substr(q + 1), "+")) { const bool one = k.size() == 1 && isalnum((unsigned char)k[0]) && !islower((unsigned char)k[0]), num = k.size() == 4 && !k.compare(0, 3, "NUM") && isdigit((unsigned char)k[3]); if (pad ? !pads.count(k) : !(one || num || keys.count(k))) return false; } }
    return true;
}
bool allowed(const Setting& s, const std::string& v)
{
    if (v.empty()) return !*s.def; const char* a = s.allowed; double lo = 0, hi = 0; int x, y; char more;
    switch (*a) {
    case 'b': return v == "0" || v == "1";
    case 'n': case 'i': sscanf(a + 1, ":%lf:%lf", &lo, &hi); return number(v, *a == 'i', lo, hi);
    case 'l': { const auto l = parts(a + 2, "|"); return std::find(l.begin(), l.end(), v) != l.end(); }
    case 'w': return v.size() < 12 && sscanf(v.c_str(), "%dx%d%c", &x, &y, &more) == 2 && x >= 640 && x <= 7680 && y >= 360 && y <= 4320 && v == std::to_string(x) + "x" + std::to_string(y);
    case 'k': case 'p': return binds(v, *a == 'p');
    case 'c': return std::any_of(std::begin(crosshair::READY), std::end(crosshair::READY), [&](auto& r) { return v == r.name; }); }
    return false;
}
std::string packed(const std::string& s) { std::string o; char b[4]; for (unsigned char c : s) if (isalnum(c) || strchr(".-_:", c)) o += (char)c; else { snprintf(b, sizeof b, "%%%02X", c); o += b; } return o; }
std::string unpacked(const std::string& s)
{
    std::string o; for (size_t i = 0; i < s.size(); i++) if (s[i] == '%') { if (i + 2 >= s.size() || !isxdigit((unsigned char)s[i + 1]) || !isxdigit((unsigned char)s[i + 2])) throw Error("That code is damaged."); const char c = (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); if ((unsigned char)c < 32 || (unsigned char)c > 126) throw Error("That code is damaged."); o += c; i += 2; } else o += s[i];
    return o;
}
std::string plain_name(const std::string& n) { std::string o; for (char c : n) o += isalnum((unsigned char)c) || c == ' ' || c == '-' || c == '_' ? c : '-'; o = o.substr(0, 32); while (!o.empty() && o.back() == ' ') o.pop_back(); while (!o.empty() && strchr(" _", o[0])) o.erase(0, 1); return o.empty() ? "Shared" : o; }

typedef std::map<std::string, std::string> Values;      /* of every setting in k_list; "~" = left as it is */
struct Profile { std::string name; Values v; };
Values now()
{
    Values ini = backend::settings_now(), o; const auto has = [&](const char* n) { const auto i = ini.find(n); return i == ini.end() ? std::string() : i->second; };
    /* what older versions wrote, said in today's words */
    if (const std::string d = has("TM_DLSS"); has("TM_UPSCALER").empty() && !d.empty() && d != "0" && d != "off") { ini["TM_UPSCALER"] = "dlss"; ini["TM_UPSCALE"] = d == "1" ? "native" : d; }
    if (const int cap = atoi(has("RSX_FPS_LIMIT").c_str()), own = atoi(has("TM_FPS").c_str()); cap > 0 && (!own || cap < own)) ini["TM_FPS"] = std::to_string(cap);
    for (auto& s : k_list) { const auto i = ini.find(s.name); const std::string v = i == ini.end() || i->second.empty() ? s.def : i->second; o[s.name] = allowed(s, v) ? v : "~"; }      /* a value set by hand that a profile cannot hold */
    return o;
}
std::string sum(const std::string& s) { uint32_t h = 2166136261u; for (unsigned char c : s) h = (h ^ c) * 16777619u; char b[12]; snprintf(b, sizeof b, "%08x", h); return b; }
std::string text(const Profile& p, bool share)
{
    std::string o = "SYP1:" + packed(p.name); for (auto& s : k_list) { const std::string v = share && s.here ? "~" : p.v.at(s.name); if (v != s.def || s.here) o += std::string(";") + s.name + "=" + (v == "~" ? v : packed(v)); } return o + ";SUM=" + sum(o);
}
Profile read(const std::string& all)
{
    const size_t a = all.find("SYP1:"); if (a == std::string::npos || all.size() > 16384) throw Error("That is not a profile. Its code begins with SYP1:"); size_t e = a; while (e < all.size() && (unsigned char)all[e] > 32) e++;
    const std::string whole = all.substr(a, e - a); const size_t end = whole.rfind(";SUM="); if (end == std::string::npos || whole.substr(end + 5) != sum(whole.substr(0, end))) throw Error("That code is damaged, or a part of it is missing.");
    const auto l = parts(whole.substr(5, end - 5), ";"); Profile p; p.name = plain_name(unpacked(l[0])); for (auto& s : k_list) p.v[s.name] = s.here ? "~" : s.def; std::set<std::string> seen;
    for (size_t i = 1; i < l.size(); i++) {
        const size_t q = l[i].find('='); const std::string n = l[i].substr(0, q); if (q == std::string::npos || n.empty() || n.size() > 32 || !seen.insert(n).second || seen.size() > 200) throw Error("That code is damaged, or a part of it is missing.");
        if (n == "TM_REPLAY") continue;      /* up to 0.3.0 the switch of the films: TM_FILM now, off for everybody until switched on again */
        const Setting* s = setting(n); const std::string raw = l[i].substr(q + 1), v = raw == "~" ? raw : unpacked(raw); if (!s) throw Error("This profile holds something that is not a setting to share (" + plain_name(n) + "). Nothing was changed. Is this launcher the newest one?");
        if (v != "~" && !allowed(*s, v)) throw Error("This profile holds a value that is not possible (" + n + "). Nothing was changed."); p.v[n] = v; }
    return p;
}
fs::path dir() { return backend::here() / L"profiles"; }
fs::path file(const std::string& name) { if (name != plain_name(name)) throw Error("Please use English letters, digits, spaces and - in the name, 32 at most."); return dir() / (backend::safe_name(name).wstring() + L".syprofile"); }
void keep(const Profile& p) { std::error_code ec; fs::create_directories(dir(), ec); backend::write_whole(file(p.name), text(p, false) + "\r\n"); }
Profile stored(const std::string& name) { const auto t = backend::slurp(file(name), 1 << 15); if (!t) throw Error("That profile is not there any more."); Profile p = read(*t); p.name = name; return p; }
bool same(const Values& a, const Values& b) { for (auto& s : k_list) if (const auto &x = a.at(s.name), &y = b.at(s.name); x != y && x != "~" && y != "~" ) return false; return true; }
std::vector<Profile> all() { std::vector<Profile> v; std::error_code ec; for (auto& d : fs::directory_iterator(dir(), ec)) if (d.path().extension() == L".syprofile") try { v.push_back(stored(utf8(d.path().stem().wstring()))); } catch (const std::exception&) {} std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return _stricmp(a.name.c_str(), b.name.c_str()) < 0; }); return v; }
std::string object(const Values& v, bool own) { std::string o; for (auto& s : k_list) if (const std::string& x = v.at(s.name); own || x != s.def) o += (o.empty() ? "" : ",") + jstr(s.name) + ":" + jstr(x); return "{" + o + "}"; }
/* What cannot be on this PC stays as it is: an upscaler that is not built in, HD textures that were not made. */
std::string impossible(const std::string& n, const std::string& v) { return n == "TM_UPSCALER" && v != "off" && !backend::can_upscale(v) ? "upscaler" : n == "TM_HD" && v == "1" && !backend::has_hd() ? "hd" : ""; }
}

namespace backend {
std::string profiles()
{
    const Values is = now(); std::string o; for (auto& p : all()) o += (o.empty() ? "" : ",") + std::string("{\"name\":") + jstr(p.name) + ",\"used\":" + (same(p.v, is) ? "true" : "false") + ",\"code\":" + jstr(text(p, true)) + ",\"set\":" + object(p.v, true) + "}";
    return "{\"list\":[" + o + "],\"now\":" + object(is, true) + "}";
}
std::string profile_save(const std::string& name, bool over)
{
    if (!over && fs::exists(file(name))) throw Error("There is a profile with that name already."); keep({ name, now() }); return profiles();
}
std::string profile_rename(const std::string& name, const std::string& to)
{
    const fs::path a = file(name), b = file(to); if (fs::exists(b) && _stricmp(name.c_str(), to.c_str())) throw Error("There is a profile with that name already."); std::error_code ec; fs::rename(a, b, ec); if (ec) throw Error("The profile could not be renamed."); return profiles();
}
std::string profile_delete(const std::string& name) { std::error_code ec; fs::remove(file(name), ec); if (ec) throw Error("The profile could not be deleted."); return profiles(); }
std::string profile_look(const std::string& code)
{
    const Profile p = read(code); const Values is = now(); std::string o;
    for (auto& s : k_list) { const std::string &v = p.v.at(s.name), &w = is.at(s.name); if (v == "~" || w == "~" || v == w) continue; o += (o.empty() ? "" : ",") + std::string("{\"name\":\"") + s.name + "\",\"group\":\"" + s.group + "\",\"from\":" + jstr(w) + ",\"to\":" + jstr(v) + ",\"no\":\"" + impossible(s.name, v) + "\"}"; }
    return "{\"name\":" + jstr(p.name) + ",\"changes\":[" + o + "]}";
}
std::string profile_add(const std::string& code)      /* into the list, under a free name */
{
    Profile p = read(code); const std::string n = p.name; for (int i = 2; fs::exists(file(p.name)); i++) p.name = n.substr(0, 28) + " " + std::to_string(i); keep(p); return jstr(p.name);
}
typedef std::map<std::string, std::string> Change;
static void add(Change& change, const Values& is, const Setting& s, const std::string& v)
{
    change[s.name] = v == s.def ? "" : v; if (!strcmp(s.name, "TM_FPS")) change["RSX_FPS_LIMIT"] = "";
    if (!strcmp(s.name, "TM_UPSCALER") || !strcmp(s.name, "TM_UPSCALE")) { change["TM_DLSS"] = ""; for (const char* n : { "TM_UPSCALER", "TM_UPSCALE" }) if (!change.count(n)) change[n] = is.at(n) == "~" ? "" : is.at(n); }
}
static bool put(const Change& change, const Values& is)
{
    if (change.empty()) return false; const auto have = all(); if (std::none_of(have.begin(), have.end(), [&](auto& q) { return q.name != "Settings before" && same(q.v, is); })) keep({ "Settings before", is });      /* nothing is lost by trying one */
    settings_change(change); return true;
}
std::string profile_use(const std::string& code, const std::string& groups)
{
    const Profile p = read(code); const Values is = now(); Change change; const auto want = parts(groups, ",");
    for (auto& s : k_list) { const std::string& v = p.v.at(s.name); if (v == "~" || is.at(s.name) == "~" || v == is.at(s.name) || std::find(want.begin(), want.end(), s.group) == want.end() || !impossible(s.name, v).empty()) continue; add(change, is, s, v); }
    return put(change, is) ? "true" : "false";
}
bool profile_set(const std::map<std::string, std::string>& want)
{
    const Values is = now(); Change change; for (auto& [n, v] : want) { const Setting* s = setting(n); if (!s || !allowed(*s, v) || !impossible(n, v).empty()) throw Error("This cannot be set on this PC (" + n + ")."); if (v != is.at(n)) add(change, is, *s, v); }
    return put(change, is);
}
std::string profile_text(const std::string& name) { return jstr(text(stored(name), true)); }
void profile_export(const std::string& name, const fs::path& to) { write_whole(to, text(stored(name), true) + "\r\n"); }
std::string profile_file(const fs::path& from) { const auto t = slurp(from, 1 << 15); if (!t) throw Error("That file could not be read, or is too large."); const Profile p = read(*t); return jstr(text(p, true)); }
}
