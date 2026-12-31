/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#include "map_plan.h"
#include "car_picture.h"
#include "backend.h"
#include "../src/crosshair_draw.h"
#include "version.h"
#include "../src/arena_map.h"
#include "../src/trophy_set.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <dxgi.h>
#include <intrin.h>
#include <tlhelp32.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <thread>
#include "own_zip.h"
namespace fs = std::filesystem;

/* ---- text ----------------------------------------------------------------------------------------------------------- */
std::string utf8(const std::wstring& w)
{
    if (w.empty()) return {};
    std::string s((size_t)WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), (int)s.size(), nullptr, nullptr);
    return s;
}
std::wstring wide(const std::string& s)
{
    if (s.empty()) return {};
    std::wstring w((size_t)MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size());
    return w;
}
std::string jstr(const std::string& s)
{
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    return o + "\"";
}
static std::string num(uint64_t v) { return std::to_string(v); }
static std::string yes(bool b) { return b ? "true" : "false"; }

namespace backend {
/* ---- where things are ------------------------------------------------------------------------------------------------ */
static const wchar_t GAME_EXE[] = L"twistedmetal.exe";
static fs::path s_here, s_root;                          /* the folder of the exe files; the one with input\ and gamedata\ */
static std::mutex s_lock;                                /* settings and saves: one change at a time */

static std::optional<std::string> env(const wchar_t* n)
{
    const DWORD k = GetEnvironmentVariableW(n, nullptr, 0);
    if (!k) return {};
    std::wstring v(k, 0); v.resize(GetEnvironmentVariableW(n, v.data(), k));
    return utf8(v);
}
static fs::path game_exe() { return s_here / GAME_EXE; }
static fs::path game_elf() { return s_root / L"input" / L"EBOOT.elf"; }
static fs::path data_root() { auto e = env(L"PS3_GAMEDATA_ROOT"); return e && !e->empty() ? s_root / wide(*e) : s_root / L"gamedata"; }
static fs::path shader_dir() { return s_root / L"scratch" / L"rsx_shader_cache_v2"; }

fs::path root() { return s_root; }
fs::path here() { return s_here; }
void set_root(const fs::path& p) { s_root = p; }
std::optional<std::string> slurp(const fs::path& p, size_t most)
{
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    std::string s; char b[65536];
    while (f.read(b, sizeof b), f.gcount()) { s.append(b, (size_t)f.gcount()); if (s.size() > most) return {}; }
    return s;
}
/* The new file is complete on the disk before it takes the old one's place: this PC may lose power. */
void write_whole(const fs::path& p, const std::string& data)
{
    const fs::path t = p.wstring() + L".new";
    HANDLE h = CreateFileW(t.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) throw Error("Could not write " + utf8(t.wstring()));
    DWORD n = 0; const bool ok = WriteFile(h, data.data(), (DWORD)data.size(), &n, nullptr) && n == data.size() && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok || !MoveFileExW(t.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(t.c_str()); throw Error("Could not write " + utf8(p.wstring())); }
}

/* ---- settings.ini ---------------------------------------------------------------------------------------------------- */
/* The names the launcher may write. Others in the file stay as they are. */
static const char* const k_names[] = {
    "PS3_BORDERLESS", "PS3_WINDOW", "PS3_SCREEN", "LD_GPU", "TM_RENDERER", "RSX_RENDER_SCALE", "RSX_FSR", "RSX_FSR_SHARPNESS", "TM_NO_MLAA", "TM_FPS", "TM_DRAW_DISTANCE", "TM_PS3_BLUR", "RSX_VSYNC", "RSX_FPS_LIMIT", "RSX_REFLEX", "RSX_PERF_CORNER",
    "PAD_KEYS", "PAD_BUTTONS", "PAD_PLAYERS", "PAD_VIBRATION", "PAD_DEADZONE_LEFT", "PAD_DEADZONE_RIGHT", "PAD_SENS_RIGHT", "PAD_INVERT_RIGHT_Y",
    "PAD_LIGHT_BAR", "PAD_DASH", "TM_VOICE", "TM_VOICE_KEY", "TM_VOICE_VOLUME", "TM_CHAT_KEY", "TM_PAD_STYLE", "TM_MENU_MOUSE", "TM_HIGH_PERF", "TM_JQ_WORKERS", "TM_JQ_EXTRA", "TM_SOUND_CORE", "RSX_SHOW_FPS", "TM_TROPHY_NOTE",
    "TM_SKIP_INTRO", "TM_UNLOCK_ALL", "TM_DLC", "TM_EXTRAS_OFF", "TM_ARENA", "TM_MOOD", "TM_HD", "TM_DLSS", "TM_UPSCALER", "TM_UPSCALE", "TM_HDR", "TM_HDR_WHITE", "TM_HDR_HIGHLIGHTS", "TM_GAME_MENU", "TM_MENU_OPACITY", "TM_MENU_SIZE", "TM_MENU_FULL", "TM_LAUNCHER_MOTION", "TM_LAUNCHER_LANG", "TM_UPDATE_CHECK", "TM_MODS", "TM_CHEATS", "TM_WIDE", "TM_FOV",
    "TM_HUD", "TM_HUD_MAP", "TM_HUD_HEALTH", "TM_HUD_WEAPONS", "TM_HUD_SCORES", "TM_HUD_AIM", "TM_HUD_NAMES", "TM_HUD_MESSAGES", "TM_HUD_BUTTONS", "TM_HUD_SIZE", "TM_HUD_ALPHA", "TM_HUD_EDGE", "TM_HUD_RADAR", "TM_SOUND_MUSIC", "TM_SOUND_EFFECTS", "TM_SOUND_VOICES", "TM_SOUND_FORMAT", "TM_SUBTITLES", "TM_CROSSHAIR", "TM_CROSSHAIR_SIZE",
    "TM_REPLAY", "TM_FILM", "TM_REPLAY_SAVE", "TM_REPLAY_KEEP",
    "PS3_NP_ONLINE_ID", "TM_ONLINE", "TM_ONLINE_SERVER", "TM_ONLINE_LINKS" };
static bool known(const std::string& n) { return std::any_of(std::begin(k_names), std::end(k_names), [&](const char* k) { return n == k; }); }

struct Line { std::string text, name, value; };          /* name: empty for a comment and the like */
static fs::path ini_path() { return s_here / L"settings.ini"; }
static std::vector<Line> ini_read()
{
    std::vector<Line> out; std::string all = slurp(ini_path()).value_or("");
    if (!all.compare(0, 3, "\xEF\xBB\xBF")) all.erase(0, 3);
    for (size_t i = 0; i < all.size();) {
        size_t e = all.find('\n', i); if (e == std::string::npos) e = all.size();
        Line l; l.text = all.substr(i, e - i); while (!l.text.empty() && l.text.back() == '\r') l.text.pop_back(); i = e + 1;
        const size_t a = l.text.find_first_not_of(" \t"), q = l.text.find('=');
        if (a != std::string::npos && l.text[a] != '#' && q != std::string::npos && q > a) { l.name = l.text.substr(a, q - a); l.value = l.text.substr(q + 1); }
        out.push_back(l); }
    return out;
}
static std::map<std::string, std::string> ini_values()   /* the first one of a name counts, as in the game */
{
    std::map<std::string, std::string> m;
    for (auto& l : ini_read()) if (!l.name.empty()) m.emplace(l.name, l.value);
    if (!env(L"TM_ONLINE")) m.emplace("TM_ONLINE", "1");      /* online play is on unless it was switched off (owner, 2026-12-30), as in the game */
    if (const auto on = m.find("TM_ONLINE"); on != m.end() && on->second == "1") if (auto& at = m["TM_ONLINE_SERVER"]; at.empty()) at = SCRAPYARD_SERVER;      /* switched on elsewhere: ours, as in the game */
    return m;
}
std::map<std::string, std::string> settings_now() { return ini_values(); }
void settings_change(const std::map<std::string, std::string>& change)
{
    std::lock_guard l(s_lock); auto lines = ini_read(); std::string out; std::set<std::string> done;
    if (lines.empty()) out = "# Scrapyard Engine settings: one NAME=value a line, # for a comment. All of them: docs/settings.md\r\n";
    for (auto& [n, v] : change) if (!known(n) || v.size() > 900 || v.find_first_of("\r\n") != std::string::npos) throw Error("That value cannot be stored.");
    for (auto& x : lines) { const auto c = change.find(x.name); if (c != change.end() && !x.name.empty()) { if (c->second.empty() || !done.insert(x.name).second) continue; x.text = x.name + "=" + c->second; } out += x.text + "\r\n"; }
    for (auto& [n, v] : change) if (!v.empty() && !done.count(n)) out += n + "=" + v + "\r\n";
    write_whole(ini_path(), out);
}
static void ini_set(const std::string& name, const std::string& value)
{
    auto lines = ini_read(); bool done = false; std::string out;
    if (lines.empty()) out = "# Scrapyard Engine settings: one NAME=value a line, # for a comment. All of them: docs/settings.md\r\n";
    for (auto& l : lines) {
        if (l.name == name) { if (done || value.empty()) continue; l.text = name + "=" + value; done = true; }
        out += l.text + "\r\n"; }
    if (!done && !value.empty()) out += name + "=" + value + "\r\n";
    write_whole(ini_path(), out);
}
std::string set(const std::string& name, const std::string& value)
{
    if (!known(name)) throw Error("Unknown setting: " + name);
    if (value.size() > 900 || value.find_first_of("\r\n") != std::string::npos) throw Error("That value cannot be stored.");
    std::lock_guard l(s_lock); ini_set(name, value); return "true";
}

/* ---- this PC ----------------------------------------------------------------------------------------------------------- */
static std::string cpu_name()
{
    int r[12] = {}; for (int i = 0; i < 3; i++) __cpuid(r + 4 * i, (int)0x80000002 + i);
    std::string s((const char*)r, strnlen((const char*)r, 48));
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}
static uint64_t s_card_mb;                                 /* of the largest card */
static std::string gpus()
{
    typedef HRESULT(WINAPI * Make)(REFIID, void**);
    std::string out; std::set<std::wstring> seen; IDXGIFactory1* f = nullptr;
    HMODULE m = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const Make make = m ? (Make)(void*)GetProcAddress(m, "CreateDXGIFactory1") : nullptr;
    if (make && SUCCEEDED(make(__uuidof(IDXGIFactory1), (void**)&f))) {
        IDXGIAdapter1* a;
        for (UINT i = 0; f->EnumAdapters1(i, &a) == S_OK; i++) {
            DXGI_ADAPTER_DESC1 d; a->GetDesc1(&d); a->Release();
            if (!(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) s_card_mb = std::max<uint64_t>(s_card_mb, d.DedicatedVideoMemory >> 20);
            if ((d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || !seen.insert(d.Description).second) continue;
            out += (out.empty() ? "" : ",") + std::string("{\"name\":") + jstr(utf8(d.Description)) + ",\"mb\":" + num(d.DedicatedVideoMemory >> 20) + "}"; }
        f->Release(); }
    return "[" + out + "]";
}
/* The connected screens from left to right. The id is the one the game knows a screen by (PS3_SCREEN): made the same way in ps3recomp's rsx_screens.h. */
std::vector<Screen> screens()
{
    std::vector<Screen> out;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM to) -> BOOL {
        MONITORINFOEXW mi = {}; mi.cbSize = sizeof mi; if (!GetMonitorInfoW(m, (MONITORINFO*)&mi)) return TRUE;
        Screen s; s.x = mi.rcMonitor.left; s.y = mi.rcMonitor.top; s.w = mi.rcMonitor.right - s.x; s.h = mi.rcMonitor.bottom - s.y; s.main = mi.dwFlags & MONITORINFOF_PRIMARY;
        DEVMODEW dm = {}; dm.dmSize = sizeof dm; if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) { s.w = dm.dmPelsWidth; s.h = dm.dmPelsHeight; s.hz = dm.dmDisplayFrequency > 1 ? dm.dmDisplayFrequency : 0; }
        DISPLAY_DEVICEW d = {}; d.cb = sizeof d; std::wstring from = mi.szDevice; const size_t number = from.find(L"DISPLAY"); if (number != from.npos) from.erase(0, number);
        if (EnumDisplayDevicesW(mi.szDevice, 0, &d, EDD_GET_DEVICE_INTERFACE_NAME)) { const std::wstring all = d.DeviceID; const size_t a = all.find(L"DISPLAY#"); if (a != all.npos) { from = all.substr(a + 8); from.resize(std::min(from.size(), from.find(L"#{"))); } }
        for (wchar_t c : from.substr(0, 95)) s.id += c < 128 && isalnum((int)c) ? (char)c : '-';
        /* the name on its box; Windows only knows it by the way of the cable */
        UINT32 np = 0, nm = 0; std::vector<DISPLAYCONFIG_PATH_INFO> paths; std::vector<DISPLAYCONFIG_MODE_INFO> modes;
        if (!GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm)) { paths.resize(np); modes.resize(nm); if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, paths.data(), &nm, modes.data(), nullptr)) np = 0; } else np = 0;
        for (UINT32 i = 0; i < np && s.name.empty(); i++) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME a = {}; a.header = { DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof a, paths[i].sourceInfo.adapterId, paths[i].sourceInfo.id };
            if (DisplayConfigGetDeviceInfo(&a.header) || wcscmp(a.viewGdiDeviceName, mi.szDevice)) continue;
            DISPLAYCONFIG_TARGET_DEVICE_NAME b = {}; b.header = { DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof b, paths[i].targetInfo.adapterId, paths[i].targetInfo.id };
            if (!DisplayConfigGetDeviceInfo(&b.header)) s.name = utf8(b.monitorFriendlyDeviceName); }
        ((std::vector<Screen>*)to)->push_back(s); return TRUE; }, (LPARAM)&out);
    std::sort(out.begin(), out.end(), [](const Screen& a, const Screen& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    return out;
}
static std::string screens_json()
{
    std::string o; for (auto& s : screens()) o += (o.empty() ? "" : ",") + std::string("{\"id\":") + jstr(s.id) + ",\"name\":" + jstr(s.name) + ",\"w\":" + num((uint64_t)s.w) + ",\"h\":" + num((uint64_t)s.h) + ",\"main\":" + yes(s.main) + "}";
    return "[" + o + "]";
}
static int threads() { return (int)GetActiveProcessorCount(ALL_PROCESSOR_GROUPS); }
static void auto_workers(int& w, int& x) { const int t = threads(); w = t >= 12 ? 6 : 4; x = t >= 16 ? 6 : t >= 12 ? 2 : 0; }     /* 6 + 6 is the measured one, on 16 threads */

/* ---- the game running ----------------------------------------------------------------------------------------------------- */
static HANDLE s_game; static std::mutex s_game_lock;
static bool job_on(); static bool job_alone();
static bool this_copy(DWORD pid)                         /* another folder's game has files and saves of its own; one that cannot be asked counts as ours */
{
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return true; wchar_t at[MAX_PATH * 4]; DWORD n = MAX_PATH * 4; const bool ok = QueryFullProcessImageNameW(p, 0, at, &n); CloseHandle(p); std::error_code ec; const bool same = ok && fs::equivalent(at, game_exe(), ec); return !ok || ec || same;
}
static bool any_game()                                   /* a job runs the same exe without its window */
{
    if (job_alone()) return false;
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (h == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e; e.dwSize = sizeof e; bool hit = false;
    for (BOOL ok = Process32FirstW(h, &e); ok && !hit; ok = Process32NextW(h, &e)) hit = !_wcsicmp(e.szExeFile, GAME_EXE) && e.th32ParentProcessID != GetCurrentProcessId() && this_copy(e.th32ProcessID);     /* ours: s_game, or a look at the shaders */
    CloseHandle(h); return hit;
}
bool running(unsigned long* exit_code)
{
    { std::lock_guard l(s_game_lock);
      if (s_game) {
          if (WaitForSingleObject(s_game, 0) == WAIT_TIMEOUT) return true;
          DWORD c = 0; GetExitCodeProcess(s_game, &c); if (exit_code) { *exit_code = c; CloseHandle(s_game); s_game = nullptr; return false; } } }
    return any_game();
}
/* The launcher's language: the player's choice, else that of Windows; what there is no file for is English. */
std::string language()
{
    static const char* const have[] = { "ar", "fr", "es", "de", "tr" }; std::string want;
    try { std::lock_guard l(s_lock); const auto ini = ini_values(); if (const auto i = ini.find("TM_LAUNCHER_LANG"); i != ini.end()) want = i->second; else want = env(L"TM_LAUNCHER_LANG").value_or(""); } catch (const std::exception&) {}
    if (want.empty()) switch (PRIMARYLANGID(GetUserDefaultUILanguage())) { case LANG_ARABIC: want = "ar"; break; case LANG_FRENCH: want = "fr"; break; case LANG_SPANISH: want = "es"; break; case LANG_GERMAN: want = "de"; break; case LANG_TURKISH: want = "tr"; break; }
    for (auto h : have) if (want == h) return want; return "en";
}

static void not_while_running() { if (running()) throw Error("Close the game first."); }

typedef std::map<std::wstring, std::wstring> Extra;      /* for this one start: before what the player set */
static std::wstring game_environment(const std::wstring& replay = L"", const std::wstring& edit = L"", const std::wstring& go = L"", const Extra& extra = {})                   /* as tools/dev/run_uk.bat sets it */
{
    const auto ini = ini_values();
    /* the game takes the environment first, so what the player set here must not be there */
    struct Less { bool operator()(const std::wstring& a, const std::wstring& b) const { return _wcsicmp(a.c_str(), b.c_str()) < 0; } };
    std::map<std::wstring, std::wstring, Less> v;
    wchar_t* all = GetEnvironmentStringsW();
    for (const wchar_t* p = all; *p; p += wcslen(p) + 1) { const wchar_t* q = wcschr(p + 1, L'='); if (q) v[std::wstring(p, q)] = q + 1; }
    FreeEnvironmentStringsW(all);
    for (auto& [n, x] : ini) if (known(n)) v.erase(wide(n));
    auto def = [&](const wchar_t* n, const std::wstring& x) { if (!ini.count(utf8(n)) && !v.count(n)) v[n] = x; };
    v[L"PS3_VFS_ROOT"] = (s_root / L"input").wstring();
    int w, x; auto_workers(w, x);
    def(L"RSX_LIVE_DRAW", L"1"); def(L"GCM_SUBCH1_3D", L"1"); def(L"TM_LOADDONE", L"0"); def(L"TM_SKIP_INTRO", L"1"); def(L"PS3_VERBOSE", L"0");
    def(L"GCM_SEMA_ACQUIRE", L"1"); def(L"SPU_FLOAT_RZ", L"1"); def(L"TM_NO_MLAA", L"0");
    def(L"TM_JQ_WORKERS", std::to_wstring(w)); def(L"TM_JQ_EXTRA", std::to_wstring(x));
    std::error_code ec; const fs::path meta = s_root / L"meta"; fs::create_directories(meta / L"spu_miss", ec);
    def(L"SPU_DUMP_MISS", (meta / L"spu_miss").wstring());
    v.erase(L"TM_REPLAY_OPEN"); if (!replay.empty()) { v[L"TM_REPLAY_OPEN"] = replay; v[L"TM_SKIP_INTRO"] = L"1"; }
    v.erase(L"TM_EDIT_MAP"); if (!edit.empty()) { v[L"TM_EDIT_MAP"] = edit; v[L"TM_SKIP_INTRO"] = L"1"; }
    v.erase(L"TM_ONLINE_GO"); if (!go.empty()) { v[L"TM_ONLINE_GO"] = go; v[L"TM_SKIP_INTRO"] = L"1"; }
    v.erase(L"PS3_NET_TICKET"); { const auto on = ini.find("TM_ONLINE"), at = ini.find("TM_ONLINE_SERVER"); if (on != ini.end() && on->second == "1" && at != ini.end() && at->second.substr(0, at->second.find(':')) == SCRAPYARD_SERVER) if (const std::string t = online_ticket(); !t.empty()) v[L"PS3_NET_TICKET"] = wide(t); }      /* only for our own server */
    v.erase(L"TM_BENCH"); for (auto& [n, y] : extra) v[n] = y; if (!extra.empty()) v.erase(L"PS3_NET_TICKET");
    std::wstring block; for (auto& [n, y] : v) block += n + L"=" + y + L'\0'; block += L'\0';
    return block;
}
static std::string start(const std::wstring& replay, const std::wstring& edit = L"", const std::wstring& go = L"", const Extra& extra = {})      /* a replay to play or a map to edit at once, or "" */
{
    std::lock_guard l(s_lock);
    if (job_alone()) throw Error("Wait until the work on the Game files or Performance page is finished, or stop it.");
    if (running()) throw Error("The game is already running.");
    pings_end();
    if (!fs::exists(game_exe()) || !fs::exists(game_elf())) throw Error("The game is not set up on this PC yet.");
    std::wstring block = game_environment(replay, edit, go, extra); const fs::path meta = s_root / L"meta";
    MoveFileExW((meta / L"run.log").c_str(), (meta / L"run_previous.log").c_str(), MOVEFILE_REPLACE_EXISTING);
    SECURITY_ATTRIBUTES sa = { sizeof sa, nullptr, TRUE };
    HANDLE log = CreateFileW((meta / L"run.log").c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    /* only these two handles go to the game */
    SIZE_T n = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &n); std::vector<char> mem(n);
    STARTUPINFOEXW si = {}; si.StartupInfo.cb = sizeof si; si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)mem.data();
    HANDLE pass[2] = { nul, log }; const bool have = log != INVALID_HANDLE_VALUE && nul != INVALID_HANDLE_VALUE;
    InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &n);
    if (have) { UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass, sizeof pass, nullptr, nullptr);
                si.StartupInfo.dwFlags = STARTF_USESTDHANDLES; si.StartupInfo.hStdInput = nul; si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = log; }
    std::wstring cmd = L"\"" + game_exe().wstring() + L"\" \"" + game_elf().wstring() + L"\"";
    PROCESS_INFORMATION pi = {};
    const BOOL ok = CreateProcessW(game_exe().c_str(), cmd.data(), nullptr, nullptr, have, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                                   block.data(), s_root.c_str(), &si.StartupInfo, &pi);
    const DWORD err = GetLastError();
    DeleteProcThreadAttributeList(si.lpAttributeList); if (log != INVALID_HANDLE_VALUE) CloseHandle(log); if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) { const std::string why = "Windows could not start the game (error " + std::to_string(err) + ")."; std::thread([why] { report_by_itself("start", why); }).detach(); throw Error(why); }
    AllowSetForegroundWindow(pi.dwProcessId); CloseHandle(pi.hThread);
    std::lock_guard g(s_game_lock); if (s_game) CloseHandle(s_game); s_game = pi.hProcess;
    return "true";
}

std::string play() { return start(L""); }
/* The benchmark: these stand before the player's settings for this one start. The file is not touched, so nothing has to be put back. */
std::string play_bench(const fs::path& out)
{
    return start(L"", L"", L"", { { L"TM_BENCH", out.wstring() }, { L"TM_FPS", L"0" }, { L"RSX_FPS_LIMIT", L"0" }, { L"RSX_VSYNC", L"off" }, { L"RSX_SHOW_FPS", L"2" }, { L"TM_REPLAY", L"0" }, { L"TM_FILM", L"0" }, { L"TM_REPLAY_SAVE", L"0" }, { L"TM_RECORDS", L"0" }, { L"TM_GAME_MENU", L"0" }, { L"TM_SKIP_INTRO", L"1" },
        { L"TM_ONLINE", L"0" }, { L"PS3_NET_LAN", L"" }, { L"TM_CHEATS", L"" }, { L"TM_ARENA", L"" }, { L"TM_MODS", L"" }, { L"TM_MOOD", L"" } });
}

/* ---- the way to the hosts of the rooms: src/online_people.cpp, TM_PING. It ends when its input is closed, with this program too. */
static struct { std::mutex lock; HANDLE to = nullptr, process = nullptr; uint64_t asked = 0; std::map<std::string, std::pair<int, uint64_t>> ms; std::string sent; } s_ping;
static void ping_end_locked() { if (s_ping.to) { CloseHandle(s_ping.to); s_ping.to = nullptr; } if (s_ping.process) { CloseHandle(s_ping.process); s_ping.process = nullptr; } s_ping.sent.clear(); }
void pings_end() { HANDLE p = nullptr; { std::lock_guard g(s_ping.lock); if (s_ping.process) DuplicateHandle(GetCurrentProcess(), s_ping.process, GetCurrentProcess(), &p, 0, FALSE, DUPLICATE_SAME_ACCESS); ping_end_locked(); } if (p) { if (WaitForSingleObject(p, 4000) == WAIT_TIMEOUT) TerminateProcess(p, 1); CloseHandle(p); } }
static void ping_start_locked()
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, nullptr, TRUE }; HANDLE in = nullptr, to = nullptr, from = nullptr, out = nullptr; if (!CreatePipe(&in, &to, &sa, 0)) return; if (!CreatePipe(&from, &out, &sa, 0)) { CloseHandle(in); CloseHandle(to); return; }
    SetHandleInformation(to, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(from, HANDLE_FLAG_INHERIT, 0);
    HANDLE log = CreateFileW((s_root / L"meta" / L"ping.log").c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); const bool have = log != INVALID_HANDLE_VALUE;
    SIZE_T n = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &n); std::vector<char> mem(n); STARTUPINFOEXW si = {}; si.StartupInfo.cb = sizeof si; si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)mem.data(); InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &n);
    HANDLE pass[3] = { in, out, log }; UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass, (have ? 3 : 2) * sizeof(HANDLE), nullptr, nullptr);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES; si.StartupInfo.hStdInput = in; si.StartupInfo.hStdOutput = out; si.StartupInfo.hStdError = have ? log : out;
    std::wstring block, cmd = L"\"" + game_exe().wstring() + L"\" \"" + game_elf().wstring() + L"\""; { wchar_t* all = GetEnvironmentStringsW(); for (const wchar_t* p = all; *p; p += wcslen(p) + 1) if (_wcsnicmp(p, L"TM_PING=", 8) && _wcsnicmp(p, L"PS3_N", 5) && _wcsnicmp(p, L"TM_ONLINE", 9)) block += std::wstring(p) + L'\0'; FreeEnvironmentStringsW(all); }
    block += std::wstring(L"TM_PING=1") + L'\0' + L"TM_ONLINE=1" + L'\0' + L"TM_ONLINE_SERVER=" + wide(ini_values()["TM_ONLINE_SERVER"]) + L'\0' + L'\0'; PROCESS_INFORMATION pi = {};
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT, block.data(), s_root.c_str(), &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(si.lpAttributeList); CloseHandle(in); CloseHandle(out); if (have) CloseHandle(log); if (!ok) { CloseHandle(to); CloseHandle(from); return; }
    CloseHandle(pi.hThread); s_ping.to = to; s_ping.process = pi.hProcess;
    std::thread([from] { std::string t; char b[512]; DWORD got = 0; while (ReadFile(from, b, sizeof b, &got, nullptr) && got) { t.append(b, got); for (size_t e; (e = t.find('\n')) != std::string::npos; t.erase(0, e + 1)) { char ip[16]; int ms; if (sscanf(t.c_str(), "%15[0-9.] %d", ip, &ms) == 2 && ms >= 0) { std::lock_guard g(s_ping.lock); s_ping.ms[ip] = { ms, GetTickCount64() }; } } } CloseHandle(from); }).detach();
}
std::string pings(const std::string& to)
{
    if (to.size() > 480 || to.find_first_not_of("0123456789. ") != std::string::npos) throw Error("Unknown command");
    const auto ini = ini_values(); const auto on = ini.find("TM_ONLINE"), at = ini.find("TM_ONLINE_SERVER"); if (on == ini.end() || on->second != "1" || at == ini.end() || at->second.empty() || !fs::exists(game_exe()) || !fs::exists(game_elf()) || job_alone() || running() || account_tested()) return "{}";
    static std::once_flag once; std::call_once(once, [] { std::thread([] { for (;; Sleep(2000)) { bool end; { std::lock_guard g(s_ping.lock); end = s_ping.process && GetTickCount64() - s_ping.asked > 40000; } if (end) pings_end(); } }).detach(); });
    std::lock_guard g(s_ping.lock); const uint64_t t = GetTickCount64(); static uint64_t tried; s_ping.asked = t; if (s_ping.process && WaitForSingleObject(s_ping.process, 0) == WAIT_OBJECT_0) ping_end_locked();
    if (!s_ping.process && !to.empty() && (!tried || t - tried > 15000)) { tried = t; ping_start_locked(); }
    if (s_ping.to && to != s_ping.sent) { const std::string l = to + "\n"; DWORD n; if (WriteFile(s_ping.to, l.data(), (DWORD)l.size(), &n, nullptr)) s_ping.sent = to; }
    std::string r; for (auto& [ip, m] : s_ping.ms) if (t - m.second < 20000) r += (r.empty() ? "" : ",") + jstr(ip) + ":" + std::to_string(m.first); return "{" + r + "}";
}
std::string online_play(const std::string& go)
{
    unsigned a, b; char more; if (go != "quick" && go != "host" && (sscanf(go.c_str(), "join:10.77.%3u.%3u%c", &a, &b, &more) != 2 || a > 255 || b > 255)) throw Error("Unknown command");
    const auto ini = ini_values(); const auto on = ini.find("TM_ONLINE"); if (on == ini.end() || on->second != "1") throw Error("Switch online play on first.");
    return start(L"", L"", wide(go));
}
std::string arena_edit(const std::string& map)      /* the design in use (TM_ARENA) is the one that is changed */
{
    for (const char* m : { "city", "canals", "chase", "times", "arena", "suburbs", "park", "rooftops" }) if (map == m) return start(L"", wide(map));
    throw Error("Choose one map first.");
}

/* ---- saves: the same rules as tools/save_tool.py --------------------------------------------------------------------------- */
static const wchar_t SAVE[] = L"BCES01400-FIXED-";
static fs::path live() { return data_root() / L"dev_hdd0" / L"home" / L"00000001" / L"savedata" / SAVE; }
static fs::path kept() { return data_root() / L"kept_saves"; }
static fs::path backups() { return kept() / L"_backups"; }
static uint16_t le16(const std::string& b, size_t o) { return (uint16_t)((uint8_t)b[o] | (uint8_t)b[o + 1] << 8); }

/* offset of the first of the ten story records, 466 bytes apart; refuses what does not look like this title's save */
static size_t records(const std::string& b)
{
    static const std::string mark("\x0b\x00\xce\x01", 4);
    if (b.size() != 32768 || b.compare(0, 6, "TwkBin")) throw Error("That is not a save of this game (BCES01400).");
    size_t found = 0; int n = 0;
    for (size_t p = b.find(mark); p != std::string::npos; p = b.find(mark, p + 1)) {
        bool all = true; for (size_t i = 0; i < 10 && all; i++) all = p + 466 * i + 4 + 462 <= b.size() && !b.compare(p + 466 * i, 4, mark);
        if (all) { found = p + 4; n++; } }
    if (n != 1) throw Error("The story records are not where they should be. Nothing was changed.");
    return found;
}
static std::string save_file(const fs::path& folder)
{
    auto b = slurp(folder / L"SYS-DATA", 1 << 20);
    if (!b) throw Error("There is no save in that folder.");
    records(*b); return *b;
}
static std::string describe(const fs::path& folder)      /* its story slots, or why it cannot be read */
{
    try {
        const std::string b = save_file(folder); const size_t o = records(b); std::string s;
        for (size_t i = 0; i < 10; i++) if (le16(b, o + 466 * i + 4))
            s += (s.empty() ? "" : ",") + std::string("{\"slot\":") + num(i + 1) + ",\"events\":" + num(le16(b, o + 466 * i + 2)) + "}";
        return "{\"slots\":[" + s + "]}"; }
    catch (const Error& e) { return "{\"error\":" + jstr(e.what()) + "}"; }
}
fs::path safe_name(const std::string& name)
{
    const std::wstring w = wide(name);
    static const std::wstring bad = L"\\/:*?\"<>|"; static const std::set<std::wstring> dev = { L"CON", L"PRN", L"AUX", L"NUL" };
    std::wstring up = w.substr(0, w.find(L'.')); for (auto& c : up) c = towupper(c);
    const bool port = up.size() == 4 && (!up.compare(0, 3, L"COM") || !up.compare(0, 3, L"LPT")) && iswdigit(up[3]);
    if (w.empty() || w.size() > 40 || w[0] == L'_' || w[0] == L'.' || w[0] == L' ' || w.back() == L'.' || w.back() == L' ' || dev.count(up) || port ||
        std::any_of(w.begin(), w.end(), [](wchar_t c) { return c < 32 || bad.find(c) != std::wstring::npos; }))
        throw Error("Please choose another name: letters, digits, spaces, - and _.");
    return w;
}
static void copy_folder(const fs::path& from, const fs::path& to)   /* whole or not at all */
{
    const fs::path fresh = to.wstring() + L".new", old = to.wstring() + L".old";
    fs::remove_all(fresh); fs::remove_all(old); fs::create_directories(to.parent_path());
    fs::copy(from, fresh, fs::copy_options::recursive);
    const bool had = fs::exists(to);
    if (had) fs::rename(to, old);
    try { fs::rename(fresh, to); } catch (...) { if (had) fs::rename(old, to); throw; }
    fs::remove_all(old);
}
static std::vector<fs::path> list_dirs(const fs::path& p)
{
    std::vector<fs::path> v; std::error_code ec;
    for (auto& d : fs::directory_iterator(p, ec)) { const auto x = d.path().extension(); if (d.is_directory() && x != L".new" && x != L".old") v.push_back(d.path()); }
    std::sort(v.begin(), v.end()); return v;
}
static void backup()
{
    if (!fs::exists(live())) return;
    SYSTEMTIME t; GetLocalTime(&t); wchar_t n[40]; swprintf(n, 40, L"%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    fs::path p = backups() / n; for (int i = 2; fs::exists(p); i++) { wchar_t m[8]; swprintf(m, 8, L"-%02d", i); p = backups() / (std::wstring(n) + m); }
    copy_folder(live(), p);
}
template <class F> static std::string changing(F f)
{
    std::lock_guard l(s_lock); not_while_running();
    try { f(); } catch (const fs::filesystem_error& e) { throw Error("Windows refused a file operation: " + utf8(e.path1().wstring())); }
    return saves();
}
static bool all_owned(const std::string& b);
std::string saves()
{
    std::string k, b;
    for (auto& d : list_dirs(kept())) if (d.filename() != L"_backups") k += (k.empty() ? "" : ",") + std::string("{\"name\":") + jstr(utf8(d.filename().wstring())) + ",\"info\":" + describe(d) + "}";
    const auto old = list_dirs(backups());
    bool unlocked = false; try { unlocked = all_owned(save_file(live())); } catch (const Error&) {}
    return "{\"live\":" + (fs::exists(live() / L"SYS-DATA") ? describe(live()) : std::string("null")) + ",\"kept\":[" + k + "],\"backups\":" + num(old.size()) +
           ",\"unlocked\":" + (unlocked ? "true" : "false") + ",\"last\":" + (old.empty() ? "null" : jstr(utf8(old.back().filename().wstring()))) + "}";
}
/* ---- replays: what the game kept by itself (replays\\matches, the oldest are deleted by the game) and what the player keeps or got from
 * somebody (replays\\kept). The file: src/replay_file.cpp. Here only its readable lines are read; the game checks the rest. ------------- */
static const wchar_t REPLAY[] = L".syreplay";
static fs::path replay_dir(bool kept) { return s_here / L"replays" / (kept ? L"kept" : L"matches"); }
static bool replay_name(const std::wstring& n) { return n.size() > 9 && n.size() < 120 && n.ends_with(REPLAY) && n[0] != L'.' && std::none_of(n.begin(), n.end(), [](wchar_t c) { return c < 32 || wcschr(L"\\/:*?\"<>|", c); }); }
static std::optional<std::map<std::string, std::string>> replay_head(const fs::path& p)
{
    std::ifstream f(p, std::ios::binary); std::string b(16384, 0); f.read(b.data(), (std::streamsize)b.size()); b.resize((size_t)f.gcount());
    const std::string magic = "SYREPLAY1\n"; const size_t end = b.find("\n\n"); if (b.compare(0, magic.size(), magic) || end == std::string::npos || b.size() < end + 14) return {};
    std::map<std::string, std::string> m; for (size_t i = magic.size(); i < end;) { const size_t e = std::min(b.find('\n', i), end), q = b.find('=', i); if (q >= e) return {}; m[b.substr(i, q - i)] = b.substr(q + 1, e - q - 1); i = e + 1; }
    uint32_t packed; memcpy(&packed, &b[end + 2], 4); std::error_code ec; if (fs::file_size(p, ec) != end + 14 + (uintmax_t)packed) return {};      /* cut short on its way here */
    for (auto& [k, v] : m) for (char& c : v) if ((unsigned char)c > 126 || (unsigned char)c < 32) c = '?';
    return m;
}
static fs::path replay_file(const std::string& name, bool kept)
{
    const std::wstring n = wide(name); const fs::path p = replay_dir(kept) / n; if (!replay_name(n) || !fs::is_regular_file(p)) throw Error("That replay is not there any more."); return p;
}
std::string replays()
{
    std::string o; std::error_code ec;
    for (bool kept : { false, true }) for (auto& d : fs::directory_iterator(replay_dir(kept), ec)) {
        const std::wstring n = d.path().filename().wstring(); std::error_code e2; if (!d.is_regular_file(e2) || !replay_name(n)) continue;
        auto m = replay_head(d.path()); o += (o.empty() ? "" : ",") + std::string("{\"file\":") + jstr(utf8(n)) + ",\"kept\":" + yes(kept) + ",\"bytes\":" + num(d.file_size(e2)) + ",\"good\":" + yes(m.has_value());
        for (const char* k : { "made", "map", "result", "kills", "deaths", "others", "secs", "mood" }) o += std::string(",\"") + k + "\":" + jstr(m ? (*m)[k].substr(0, 40) : "");
        o += "}"; }
    return "[" + o + "]";
}
std::string replay_play(const std::string& name, bool kept)
{
    const fs::path p = replay_file(name, kept); if (!replay_head(p)) throw Error("That replay is damaged."); return start(p.wstring());
}
static fs::path free_name(const fs::path& dir, const std::wstring& stem)
{
    fs::path p = dir / (stem + REPLAY); for (int i = 2; fs::exists(p); i++) p = dir / (stem + L" " + std::to_wstring(i) + REPLAY); return p;
}
std::string replay_keep(const std::string& name)
{
    std::lock_guard l(s_lock); const fs::path from = replay_file(name, false); std::error_code ec; fs::create_directories(replay_dir(true), ec); fs::rename(from, free_name(replay_dir(true), from.stem().wstring()), ec); if (ec) throw Error("The replay could not be moved."); return replays();
}
std::string replay_rename(const std::string& name, const std::string& to)
{
    std::lock_guard l(s_lock); const fs::path from = replay_file(name, true), p = replay_dir(true) / (safe_name(to).wstring() + REPLAY); if (fs::exists(p)) throw Error("There is a replay with that name already.");
    std::error_code ec; fs::rename(from, p, ec); if (ec) throw Error("The replay could not be renamed."); return replays();
}
std::string replay_delete(const std::string& name, bool kept) { std::lock_guard l(s_lock); std::error_code ec; fs::remove(replay_file(name, kept), ec); if (ec) throw Error("The replay could not be deleted."); return replays(); }
std::string replay_import(const fs::path& from)
{
    std::error_code ec; if (fs::file_size(from, ec) > (100u << 20) || ec || !replay_head(from)) throw Error("That is not a replay, or it did not arrive whole.");
    std::wstring n; for (wchar_t w : from.stem().wstring()) n += w < 127 && (iswalnum(w) || w == L' ' || w == L'-') ? w : L'-';
    n = n.substr(0, 40); while (!n.empty() && n.back() == L' ') n.pop_back(); while (!n.empty() && n[0] == L' ') n.erase(0, 1); if (n.empty()) n = L"Imported";
    std::lock_guard l(s_lock); fs::create_directories(replay_dir(true), ec); fs::copy_file(from, free_name(replay_dir(true), n), ec); if (ec) throw Error("The replay could not be copied."); return replays();
}
fs::path replay_path(const std::string& name, bool kept) { return replay_file(name, kept); }

/* What the game wrote into records.txt (src/records.cpp): story events and challenge matches. */
std::string records()
{
    std::string out; std::ifstream f(s_here / L"records.txt", std::ios::binary); std::string l;
    while (std::getline(f, l)) { char when[24]; int e, d; double s; if (sscanf(l.c_str(), "%23[0-9: -]|story|%d|%d|%lf", when, &e, &d, &s) != 4 || e < 1 || e > 18 || d < 0 || d > 3 || !(s > 0 && s < 1e6)) {
            char map[24], res[8], id[32] = ""; char m[256];
            if (sscanf(l.c_str(), "%23[0-9: -]|challenge|%23[a-z0-9_]|%7[a-z]|%d|%d|%lf|%31[a-z0-9-]", when, map, res, &e, &d, &s, id) >= 6 && e >= 0 && d >= 0 && s > 0 && s < 1e6) {
                snprintf(m, sizeof m, "%s{\"when\":\"%s\",\"map\":\"%s\",\"result\":\"%s\",\"kills\":%d,\"deaths\":%d,\"secs\":%.2f,\"challenge\":\"%s\"}", out.empty() ? "" : ",", when, map, res, e, d, s, id); out += m; }
            continue; }
        char b[128]; snprintf(b, sizeof b, "%s{\"when\":\"%s\",\"event\":%d,\"hard\":%d,\"secs\":%.2f}", out.empty() ? "" : ",", when, e, d, s); out += b; }
    return "[" + out + "]";
}
/* ---- trophies: the set is in the player's own files, what is unlocked was written by the game (ps3recomp sceNpTrophy.c) ------------------- */
static trophy_set::Set trophy_read() { return trophy_set::read(s_root / L"input" / L"PS3_GAME"); }
static fs::path trophy_kept(const trophy_set::Set& s) { return data_root() / L"trophies" / wide(s.id.substr(0, s.id.find('_')) + ".json"); }
std::string trophies()
{
    const auto s = trophy_read(); if (s.list.empty()) return "null"; std::map<int, long long> when; const std::string k = slurp(trophy_kept(s), 1 << 20).value_or("");
    for (size_t i = 0; (i = k.find("\"id\"", i)) != std::string::npos; i++) { int id; long long t; if (sscanf(k.c_str() + i, "\"id\" : %d , \"timestamp\" : %lld", &id, &t) == 2) when[id] = t; }
    std::map<int, std::pair<long long, long long>> far_; const std::string g = slurp(data_root() / L"trophies" / L"progress.json", 1 << 16).value_or("");      /* {"13":[5,25],...}: src/ranked.cpp */
    for (size_t i = 0; (i = g.find('"', i)) != std::string::npos; i++) { int id, n = 0; long long a, b; if (sscanf(g.c_str() + i, "\"%d\":[%lld,%lld]%n", &id, &a, &b, &n) == 3 && n && b > 0) { far_[id] = { std::clamp(a, 0ll, b), b }; i += n - 1; } }
    std::string o; for (auto& t : s.list) { const auto w = when.find(t.id); const bool has = w != when.end(), tell = has || !t.hidden;
        o += (o.empty() ? "" : ",") + std::string("{\"id\":") + std::to_string(t.id) + ",\"grade\":\"" + (strchr("PGSB", t.grade) && t.grade ? t.grade : 'B') + "\",\"hidden\":" + yes(t.hidden) + ",\"name\":" + jstr(tell ? t.name : "") + ",\"detail\":" + jstr(tell ? t.detail : "") + ",\"when\":" + (has ? std::to_string(w->second) : "null") + (far_.count(t.id) && tell ? ",\"have\":" + std::to_string(far_[t.id].first) + ",\"of\":" + std::to_string(far_[t.id].second) : "") + "}"; }
    return "{\"title\":" + jstr(s.title) + ",\"list\":[" + o + "]}";
}
bool trophy_file(const std::wstring& name, std::vector<char>& out)
{
    int id = -1; wchar_t more; if (swscanf(name.c_str(), L"%d.pn%c", &id, &more) != 2 || name != std::to_wstring(id) + L".png") return false;
    const std::string p = trophy_set::picture(trophy_read(), id); out.assign(p.begin(), p.end()); return !p.empty();
}
bool trophy_news()
{
    static fs::path at; static std::optional<fs::file_time_type> had, had_far; static bool first = true; std::error_code ec;
    if (at.empty()) { const auto s = trophy_read(); if (s.list.empty()) return false; at = trophy_kept(s); }
    const auto t = fs::last_write_time(at, ec); const std::optional<fs::file_time_type> now = ec ? std::nullopt : std::optional(t); const auto t2 = fs::last_write_time(at.parent_path() / L"progress.json", ec); const std::optional<fs::file_time_type> far_ = ec ? std::nullopt : std::optional(t2);
    const bool news = !first && (now != had || far_ != had_far); first = false; had = now; had_far = far_; return news;
}
std::string save_keep(const std::string& name) { return changing([&] {
    const fs::path to = kept() / safe_name(name); if (fs::exists(to)) throw Error("There is a save with that name already."); save_file(live()); copy_folder(live(), to); }); }
std::string save_use(const std::string& name) { return changing([&] {
    const fs::path from = kept() / safe_name(name); save_file(from); backup(); copy_folder(from, live()); }); }
std::string save_import(const fs::path& folder) { return changing([&] {
    fs::path from = folder; if (!fs::exists(from / L"SYS-DATA") && fs::exists(from / SAVE / L"SYS-DATA")) from /= SAVE;
    save_file(from); fs::path to = kept() / L"Imported"; for (int i = 2; fs::exists(to); i++) to = kept() / (L"Imported " + std::to_wstring(i));
    copy_folder(from, to); }); }
std::string save_story(int slot, int events) { return changing([&] {
    if (slot < 1 || slot > 10 || events < 0 || events > 18) throw Error("Slot 1 to 10, 0 to 18 events.");
    std::string b = save_file(live()); const size_t o = records(b) + 466 * (size_t)(slot - 1);
    if (le16(b, o + 4) != 1) throw Error("That story slot is empty: start a story in it once first.");
    backup(); const int ch = std::min(events / 6, 2); b[o] = (char)ch; b[o + 1] = 0; b[o + 2] = (char)events; b[o + 3] = 0;
    write_whole(live() / L"SYS-DATA", b); }); }
/* What the player owns: the file is a list of records (number, length, data) from byte 8 on; record 1 starts with three
 * lists of 64 items, one bit each: ranked online, story, every other mode. All items there are, without the eight boss
 * vehicles nobody can choose and without Axel (21): the title strikes that one out when it loads a save and does not
 * find the store's key file, so the page sees to it that TM_DLC is on. */
static const uint64_t k_items = 0x03FFFFFFFF0EF737ull;
static size_t owned(const std::string& b)
{
    for (size_t o = 8; o + 4 <= b.size();) {
        const size_t id = le16(b, o), len = le16(b, o + 2); o += 4;
        if (id == 1 && len == 44 && o + len <= b.size()) return o;
        if (!id) break; o += len;
    }
    throw Error("The list of unlocked items is not where it should be. Nothing was changed.");
}
static bool all_owned(const std::string& b)
{
    uint64_t v[2]; memcpy(v, b.data() + owned(b) + 8, 16); return (v[0] & k_items) == k_items && (v[1] & k_items) == k_items;
}
std::string save_unlock() { return changing([&] {
    std::string b = save_file(live()); records(b); const size_t o = owned(b) + 8;
    if (all_owned(b)) return;
    uint64_t v[2]; memcpy(v, b.data() + o, 16); v[0] |= k_items; v[1] |= k_items; memcpy(&b[o], v, 16);
    backup(); write_whole(live() / L"SYS-DATA", b); }); }
std::string save_undo() { return changing([&] {
    const auto old = list_dirs(backups()); if (old.empty()) throw Error("There is no backup.");
    save_file(old.back()); copy_folder(old.back(), live()); fs::remove_all(old.back()); }); }

/* ---- designs of the Arena Designer: arenas\\<name>.arena beside the exe, read by src/arena.cpp ------------------------------------ */
static fs::path arena_dir() { return s_here / L"arenas"; }
static fs::path arena_file(const std::string& name)
{
    if (std::any_of(name.begin(), name.end(), [](char c) { return (unsigned char)c > 126; })) throw Error("Please use English letters and digits in the name.");      /* the game opens it by this name */
    return arena_dir() / (safe_name(name).wstring() + L".arena");
}
static std::string arena_clean(const std::string& text)  /* only what a design can hold */
{
    static const std::set<std::string> numbers = { "sun_height", "sun_turn", "sun", "shade", "fog", "sky", "bright", "health", "damage", "ram", "speed", "turbo", "jump", "special", "pickups" },
                                       colours = { "sun_colour", "shade_colour", "fog_colour", "sky_colour" };
    std::string out = "# Scrapyard Engine arena design\r\n"; std::set<std::string> seen;
    for (size_t i = 0; i < text.size();) {
        size_t e = text.find('\n', i); if (e == std::string::npos) e = text.size();
        std::string l = text.substr(i, e - i); i = e + 1; while (!l.empty() && l.back() == '\r') l.pop_back();
        const size_t q = l.find('='); if (q == std::string::npos || l[0] == '#') continue;
        const std::string k = l.substr(0, q), v = l.substr(q + 1); auto all = [&](size_t from, const char* set) { return v.size() > from && v.size() < 32 && v.find_first_not_of(set, from) == std::string::npos; };
        if (const auto kind = std::find(std::begin(arena_map::KEYS), std::end(arena_map::KEYS), k); kind != std::end(arena_map::KEYS)) {      /* changes to the map itself */
            std::vector<arena_map::Edit> all; const int n = (int)(kind - arena_map::KEYS); if (arena_map::parse(n, v, all) && !all.empty() && seen.insert(k).second) out += k + "=" + arena_map::text(n, all) + "\r\n"; continue; }
        const bool ok = numbers.count(k) ? all(0, "0123456789.-") : colours.count(k) ? v.size() == 7 && v[0] == '#' && all(1, "0123456789abcdefABCDEF") : k == "map" ? all(0, "abcdefghijklmnopqrstuvwxyz0123456789") : k == "challenge" && all(0, "abcdefghijklmnopqrstuvwxyz0123456789-");
        if (ok && seen.insert(k).second) out += k + "=" + v + "\r\n"; }
    return out;
}
std::string arenas()
{
    std::vector<fs::path> v; std::error_code ec; std::string o;
    for (auto& d : fs::directory_iterator(arena_dir(), ec)) if (d.is_regular_file(ec) && d.path().extension() == L".arena") v.push_back(d.path());
    std::sort(v.begin(), v.end());
    for (auto& p : v) if (auto t = slurp(p, 1 << 16)) o += (o.empty() ? "" : ",") + std::string("{\"name\":") + jstr(utf8(p.stem().wstring())) + ",\"text\":" + jstr(arena_clean(*t)) + "}";
    return "[" + o + "]";
}
std::string arena_save(const std::string& name, const std::string& text, bool fresh)
{
    std::lock_guard l(s_lock); const fs::path p = arena_file(name); if (fresh && fs::exists(p)) throw Error("There is a design with that name already.");
    std::error_code ec; fs::create_directories(arena_dir(), ec); write_whole(p, arena_clean(text)); return arenas();
}
static const std::set<std::string> MAPS = { "suburbs", "park", "rooftops", "city", "canals", "chase", "times", "arena" };
/* What the map page draws: places of objects, pick-ups and way points, read from the player's own files. */
std::string arena_places(const std::string& map)
{
    if (!MAPS.count(map)) throw Error("There is no such map.");
    static std::mutex one; std::lock_guard l(one); static std::map<std::string, std::string> had; if (auto it = had.find(map); it != had.end()) return it->second;
    const fs::path usr = s_root / L"input" / L"PS3_GAME" / L"USRDIR"; std::error_code ec; if (!fs::exists(usr / L"levels" / wide(map + ".psarc"), ec)) throw Error("The files of the game are not there yet (page Game files).");
    try {
        const arena_map::Info i = arena_map::info(usr.string(), map); std::string o = "{\"objects\":[", s; char b[160];
        for (auto& x : i.objects) { snprintf(b, sizeof b, "[%.1f,%.1f,%.1f,%.1f%s]", x.place[9], x.place[10], x.place[11], x.radius, x.state ? ",1" : ""); o += s + b; s = ","; }
        o += "],\"pickups\":["; s.clear(); for (auto& p : i.pickups) { snprintf(b, sizeof b, "[%.1f,%.1f,%.1f,%d]", p.at[0], p.at[1], p.at[2], p.type); o += s + b; s = ","; }
        o += "],\"ways\":["; s.clear(); for (size_t n = 0; n < i.ways.size(); n++) { auto& p = i.ways[n]; snprintf(b, sizeof b, "[%.1f,%.1f,%.1f,%d", p.at[0], p.at[1], p.at[2], p.type); o += s + b; for (uint32_t t : p.next) if (t > n) o += "," + std::to_string(t); o += "]"; s = ","; }
        return had[map] = o + "]}";
    } catch (const std::exception& e) { throw Error(std::string("The map could not be read: ") + e.what()); }
}
std::string arena_plan(const std::string& map)
{
    if (!MAPS.count(map)) throw Error("There is no such map."); static std::mutex one; std::lock_guard l(one);
    try { return map_plan::make((s_root / L"input" / L"PS3_GAME" / L"USRDIR").string(), map, (s_root / L"build" / L"plans").string()); }
    catch (const std::exception& e) { throw Error(std::string("The map could not be drawn: ") + e.what()); }
}
/* Pictures for the pages, made when they are asked for the first time: of the maps, card-<vehicle>.png, clown.png, title.png (car_picture.h) */
bool plan_file(const std::wstring& name, std::vector<char>& out)
{
    const std::string usr = (s_root / L"input" / L"PS3_GAME" / L"USRDIR").string(), dir = (s_root / L"build" / L"plans").string(), n = utf8(name); std::wstring file = name; static std::mutex one;
    try {
        if (n == "clown.png" || n == "title.png") { std::lock_guard l(one); const std::string what = n.substr(0, 5); if (!car_picture::art(usr, what, dir)) return false; file = wide(what) + L"-2.png"; }
        else if (const size_t k = n.find('-'), e = n.rfind(".png"); k != std::string::npos && e == n.size() - 4 && !n.compare(0, k, "card")) {
            const std::string car = n.substr(k + 1, e - k - 1); const bool ours = car == "trapper" || car == "spectre" || car == "crazy8" || car == "brimston" || car == "manslaug"; if (!ours && car != "axel") return false;
            const fs::path from = ours ? s_root / L"build" / L"vehicles" / wide(car) / L"files" : fs::path(usr); std::lock_guard l(one); if (!car_picture::car(usr, from.string(), car, dir)) return false; file = L"card-" + wide(car) + L"-1.png"; }
        else { if (k == std::string::npos || !MAPS.count(n.substr(0, k))) return false; const std::string what = n.substr(k); if (what != "-ground.jpg" && what != "-things.png" && what != "-looks.png" && what != "-photo.jpg") return false;
            if (what == "-photo.jpg") { std::lock_guard l(one); if (!map_plan::photo(usr, n.substr(0, k), dir)) return false; } }
    } catch (const std::exception&) { return false; }
    std::ifstream f(fs::path(dir) / file, std::ios::binary); if (!f) return false; out.assign(std::istreambuf_iterator<char>(f), {}); return true;
}
std::string arena_delete(const std::string& name) { std::lock_guard l(s_lock); std::error_code ec; fs::remove(arena_file(name), ec); if (ec) throw Error("The design could not be deleted."); return arenas(); }
std::string arena_import(const fs::path& from)
{
    auto t = slurp(from, 1 << 16); if (!t) throw Error("That file could not be read.");
    const std::string c = arena_clean(*t); if (std::count(c.begin(), c.end(), '\n') < 2) throw Error("That is not an arena design.");
    std::string n; for (wchar_t w : from.stem().wstring()) n += w < 127 && (iswalnum(w) || w == L' ' || w == L'-') ? (char)w : '-';
    n = n.substr(0, 32); while (!n.empty() && n.back() == ' ') n.pop_back(); while (!n.empty() && n[0] == ' ') n.erase(0, 1); if (n.empty()) n = "Imported";
    std::string k = n; for (int i = 2; fs::exists(arena_file(k)); i++) k = n + " " + std::to_string(i);
    return arena_save(k, c, true);
}

void arena_export(const std::string& name, const fs::path& to)
{
    const auto t = slurp(arena_file(name), 1 << 16); if (!t) throw Error("There is no design with that name.");
    write_whole(to, arena_clean(*t));
}

/* ---- crosshairs of the player: crosshairs\\<name>.crosshair beside the exe, one line each, read by src/crosshair.cpp ---------------- */
static fs::path crosshair_dir() { return s_here / L"crosshairs"; }
static fs::path crosshair_file(const std::string& name)
{
    if (std::any_of(name.begin(), name.end(), [](char c) { return (unsigned char)c > 126; })) throw Error("Please use English letters and digits in the name.");
    for (auto& r : crosshair::READY) if (!_stricmp(r.name, name.c_str())) throw Error("One of the ready-made crosshairs has that name.");
    return crosshair_dir() / (safe_name(name).wstring() + L".crosshair");
}
std::string crosshairs()
{
    std::vector<fs::path> v; std::error_code ec; std::string o;
    for (auto& d : fs::directory_iterator(crosshair_dir(), ec)) if (d.is_regular_file(ec) && d.path().extension() == L".crosshair") v.push_back(d.path());
    std::sort(v.begin(), v.end());
    for (auto& p : v) if (auto t = slurp(p, 1 << 16)) { crosshair::Design d; const bool good = crosshair::parse(*t, &d); const size_t at = good ? t->find("SYX1:") : 0;
        o += (o.empty() ? "" : ",") + std::string("{\"name\":") + jstr(utf8(p.stem().wstring())) + ",\"text\":" + jstr(good ? t->substr(at, t->find_first_of(" \t\r\n", at) - at) : "") + "}"; }
    return "[" + o + "]";
}
std::string crosshair_save(const std::string& name, const std::string& text, bool fresh)
{
    std::lock_guard l(s_lock); const fs::path p = crosshair_file(name); crosshair::Design d; if (fresh && fs::exists(p)) throw Error("There is a crosshair with that name already.");
    if (text.size() > 12000 || text.compare(0, 5, "SYX1:") || text.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_=,.:") != std::string::npos || !crosshair::parse(text, &d)) throw Error("That is not a crosshair.");
    std::error_code ec; fs::create_directories(crosshair_dir(), ec); write_whole(p, text + "\r\n"); return crosshairs();
}
std::string crosshair_delete(const std::string& name) { std::lock_guard l(s_lock); std::error_code ec; fs::remove(crosshair_file(name), ec); if (ec) throw Error("The crosshair could not be deleted."); return crosshairs(); }

/* ---- the game's files ----------------------------------------------------------------------------------------------------------- */
std::string sha256(const std::string& d)
{
    unsigned char h[32]; BCRYPT_ALG_HANDLE a = nullptr;
    if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) return {};
    BCRYPT_HASH_HANDLE x = nullptr; bool ok = !BCryptCreateHash(a, &x, nullptr, 0, nullptr, 0, 0) && !BCryptHashData(x, (PUCHAR)d.data(), (ULONG)d.size(), 0) && !BCryptFinishHash(x, h, 32, 0);
    if (x) BCryptDestroyHash(x); BCryptCloseAlgorithmProvider(a, 0);
    std::string s; char b[3]; for (int i = 0; ok && i < 32; i++) { snprintf(b, 3, "%02x", h[i]); s += b; } return s;
}
static std::string sfo(const std::string& d, const char* key)
{
    auto u32 = [&](size_t o) { uint32_t v = 0; if (o + 4 <= d.size()) memcpy(&v, d.data() + o, 4); return (size_t)v; };
    if (d.size() < 20 || d.compare(0, 4, std::string("\0PSF", 4))) return {};
    const size_t keys = u32(8), data = u32(12), n = u32(16);
    for (size_t i = 0; i < n && i < 64; i++) {
        const size_t e = 20 + 16 * i; if (e + 16 > d.size()) break;
        const size_t k = keys + le16(d, e), v = data + u32(e + 12), len = u32(e + 4);
        if (k < d.size() && !strncmp(d.c_str() + k, key, d.size() - k) && v < d.size()) return std::string(d.c_str() + v, strnlen(d.c_str() + v, std::min(len, d.size() - v))); }
    return {};
}
static const char EBOOT_UK[] = "df985e80fdc6767e4480d925738fa28875e364a124df64b635e44677e1bf5d84";
std::string verify()
{
    const auto elf = slurp(game_elf()); const std::string info = slurp(s_root / L"input" / L"PS3_GAME" / L"PARAM.SFO").value_or("");
    uint64_t files = 0, bytes = 0, bad = 0; std::error_code ec; std::string first;
    /* a file that was being written when the power went is there, but full of zeros */
    for (auto it = fs::recursive_directory_iterator(s_root / L"input" / L"PS3_GAME", ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const uint64_t n = it->file_size(ec); files++; bytes += n; std::ifstream f(it->path(), std::ios::binary); char b[4096] = {}; bool data = false;
        f.read(b, sizeof b); data = std::any_of(b, b + f.gcount(), [](char c) { return c != 0; });
        if (f && n > sizeof b) { f.seekg((std::streamoff)(n - sizeof b)); f.read(b, sizeof b); data |= std::any_of(b, b + f.gcount(), [](char c) { return c != 0; }); }
        if (!data) { bad++; if (first.empty()) first = utf8(it->path().filename().wstring()); } }
    const bool same = elf && sha256(*elf) == EBOOT_UK;
    return "{\"id\":" + jstr(sfo(info, "TITLE_ID")) + ",\"elf\":" + jstr(!elf ? "missing" : same ? "ok" : "different") + ",\"files\":" + num(files) + ",\"bytes\":" + num(bytes) +
           ",\"bad\":" + num(bad) + ",\"first\":" + jstr(first) + ",\"ok\":" + yes(same && !bad && files >= 5951) + "}";
}

/* An ISO 9660 image, just enough to read two small files. */
struct Iso {
    std::ifstream f;
    explicit Iso(const fs::path& p) : f(p, std::ios::binary) {}
    std::string at(uint64_t o, size_t n) { std::string s(n, 0); f.clear(); f.seekg((std::streamoff)o); f.read(s.data(), (std::streamsize)n); s.resize((size_t)f.gcount()); return s; }
    static uint32_t le(const std::string& s, size_t o) { uint32_t v = 0; if (o + 4 <= s.size()) memcpy(&v, s.data() + o, 4); return v; }
    std::optional<std::string> file(std::vector<std::string> path, size_t most)
    {
        const std::string v = at(16 * 2048, 2048); if (v.size() < 2048 || v.compare(1, 5, "CD001")) return {};
        uint32_t lba = le(v, 156 + 2), len = le(v, 156 + 10);
        for (size_t k = 0; k < path.size(); k++) {
            const std::string d = at((uint64_t)lba * 2048, std::min<uint32_t>(len, 8u << 20)); bool hit = false;
            for (size_t o = 0; o < d.size() && !hit;) {
                const size_t n = (uint8_t)d[o]; if (!n) { o = (o / 2048 + 1) * 2048; continue; }
                if (n < 34 || o + n > d.size()) break;
                std::string name = d.substr(o + 33, std::min<size_t>((uint8_t)d[o + 32], n - 33)); name = name.substr(0, name.find(';')); if (!name.empty() && name.back() == '.') name.pop_back();
                if (!_stricmp(name.c_str(), path[k].c_str())) { lba = le(d, o + 2); len = le(d, o + 10); hit = true; }
                o += n; }
            if (!hit) return {}; }
        return at((uint64_t)lba * 2048, std::min<size_t>(len, most));
    }
};
std::string check_copy(const fs::path& p)
{
    std::string info, eb; bool elf = false;
    if (fs::is_directory(p)) {
        fs::path g = p; if (fs::exists(p / L"PS3_GAME")) g = p / L"PS3_GAME";
        info = slurp(g / L"PARAM.SFO", 1 << 20).value_or("");
        std::ifstream f(g / L"USRDIR" / L"EBOOT.BIN", std::ios::binary); char b[32] = {}; if (f.read(b, 32)) eb.assign(b, 32);
        elf = fs::exists(g / L"USRDIR" / L"EBOOT.ELF") || fs::exists(p / L"EBOOT.ELF"); }
    else { Iso i(p); info = i.file({ "PS3_GAME", "PARAM.SFO" }, 1 << 20).value_or(""); eb = i.file({ "PS3_GAME", "USRDIR", "EBOOT.BIN" }, 32).value_or(""); }
    const std::string id = sfo(info, "TITLE_ID"), ver = sfo(info, "APP_VER");
    /* ELF, or a SELF that is only packed (key revision 0x8000): plain; any other SELF: a readable copy is needed; anything else: the disc's own encryption is still on */
    const char* k = "missing";
    if (elf || !eb.compare(0, 4, "\x7f" "ELF")) k = "plain";
    else if (eb.size() >= 10 && !eb.compare(0, 4, std::string("SCE\0", 4))) k = (uint8_t)eb[8] == 0x80 && !eb[9] ? "plain" : "self";
    else if (!eb.empty()) k = "disc";
    return "{\"path\":" + jstr(utf8(p.wstring())) + ",\"id\":" + jstr(id) + ",\"version\":" + jstr(ver) + ",\"eboot\":" + jstr(k) + ",\"supported\":" + yes(id == "BCES01400") + "}";
}

std::string check_eboot(const fs::path& p)
{
    const auto d = slurp(p); const bool same = d && sha256(*d) == EBOOT_UK;
    return "{\"path\":" + jstr(utf8(p.wstring())) + ",\"state\":" + jstr(same ? "ok" : d && !d->compare(0, 4, "\x7f" "ELF") ? "other" : d && !d->compare(0, 4, std::string("SCE\0", 4)) ? "self" : "wrong") + "}";
}

/* ---- long jobs ------------------------------------------------------------------------------------------------------------------ */
struct Job { std::string what, name, text, tail, wrong; int step = 0, steps = 0; uint64_t done = 0, all = 0; bool on = false, ok = false, stopped = false; HANDLE group = nullptr; };
static std::atomic<bool> s_quiet;      /* without a window: prepare() and play_and_wait() say it themselves */
static Job s_job; static std::mutex s_job_lock; static std::atomic<bool> s_job_news;
static bool job_on() { std::lock_guard l(s_job_lock); return s_job.on; }
static bool job_alone() { std::lock_guard l(s_job_lock); return s_job.on && s_job.what != "hd"; }      /* the HD textures are made beside a running game */
bool working() { return job_on(); }
bool job_news() { return s_job_news.exchange(false); }
std::string job()
{
    std::lock_guard l(s_job_lock); const Job& j = s_job; if (j.what.empty()) return "null";
    return "{\"what\":" + jstr(j.what) + ",\"on\":" + yes(j.on) + ",\"ok\":" + yes(j.ok) + ",\"stopped\":" + yes(j.stopped) + ",\"name\":" + jstr(j.name) + ",\"step\":" + num((uint64_t)j.step) +
           ",\"steps\":" + num((uint64_t)j.steps) + ",\"done\":" + num(j.done) + ",\"all\":" + num(j.all) + ",\"text\":" + jstr(j.text) + ",\"wrong\":" + jstr(j.wrong.substr(0, j.wrong.find(' '))) + ",\"tail\":" + jstr(j.tail) + "}";
}
static void job_line(const std::string& l)               /* what tm_prepare (src/game_shaders.cpp) and tools/setup_game.py print */
{
    std::lock_guard g(s_job_lock); Job& j = s_job; char w[32]; unsigned long long a, b; int n = 0;
    if (sscanf(l.c_str(), "@step %d %d %n", &j.step, &j.steps, &n) == 2 && n) { j.name = l.substr((size_t)n); j.done = j.all = 0; j.tail += j.name + "\n"; }
    else if (sscanf(l.c_str(), "@part %llu %llu", &a, &b) == 2) { j.done = a; j.all = b; }
    else if (sscanf(l.c_str(), "prepare %31s %llu %llu", w, &a, &b) == 3) { j.name = w; j.done = a; j.all = b; }
    else if (!l.compare(0, 8, "@failed ")) j.text = l.substr(8);
    else if (!l.compare(0, 7, "@wrong ")) j.wrong = l.substr(7);
    else if (l != "@done" && l.compare(0, 9, "prepared ")) j.tail += l + "\n";
    if (j.tail.size() > 6000) j.tail.erase(0, j.tail.find('\n', j.tail.size() - 5000) + 1);
    s_job_news = true;
}
/* Runs a program without a window; its lines go to `line`. A group so that stopping it ends what it started as well. */
static DWORD run_quiet(std::wstring cmd, std::wstring block, HANDLE group, const fs::path& err_log, const std::function<void(const std::string&)>& line)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, nullptr, TRUE }; HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) throw Error("Windows could not start the work.");
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    HANDLE err = err_log.empty() ? wr : CreateFileW(err_log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (err == INVALID_HANDLE_VALUE) err = nul;
    SIZE_T n = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &n); std::vector<char> mem(n);
    STARTUPINFOEXW si = {}; si.StartupInfo.cb = sizeof si; si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)mem.data(); InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &n);
    HANDLE pass[3] = { nul, wr, err }; UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass, (err == wr || err == nul ? 2 : 3) * sizeof(HANDLE), nullptr, nullptr);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES; si.StartupInfo.hStdInput = nul; si.StartupInfo.hStdOutput = wr; si.StartupInfo.hStdError = err;
    PROCESS_INFORMATION pi = {};
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                                   block.empty() ? nullptr : block.data(), s_root.c_str(), &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(si.lpAttributeList); CloseHandle(wr); CloseHandle(nul); if (err != wr && err != nul) CloseHandle(err);
    if (!ok) { CloseHandle(rd); throw Error("Windows could not start the work."); }
    if (group) AssignProcessToJobObject(group, pi.hProcess);
    ResumeThread(pi.hThread); CloseHandle(pi.hThread);
    std::string t; char b[4096]; DWORD got = 0;
    while (ReadFile(rd, b, sizeof b, &got, nullptr) && got) {
        t.append(b, got);
        for (size_t e; (e = t.find('\n')) != std::string::npos; t.erase(0, e + 1)) { std::string l = t.substr(0, e); while (!l.empty() && l.back() == '\r') l.pop_back(); if (!l.empty()) line(l); } }
    if (!t.empty()) line(t);
    CloseHandle(rd); WaitForSingleObject(pi.hProcess, INFINITE); DWORD c = 1; GetExitCodeProcess(pi.hProcess, &c); CloseHandle(pi.hProcess); return c;
}
/* Windows' own tar (part of Windows 10 and 11) reads and writes zip files; both names are inside the project's folder. */
static std::wstring tar() { wchar_t d[MAX_PATH]; GetSystemDirectoryW(d, MAX_PATH); return L"\"" + std::wstring(d) + L"\\tar.exe\""; }
static bool has_tar() { wchar_t d[MAX_PATH]; GetSystemDirectoryW(d, MAX_PATH); return GetFileAttributesW((std::wstring(d) + L"\\tar.exe").c_str()) != INVALID_FILE_ATTRIBUTES; }      /* Wine has none: own_zip.h */
void unpack(const std::wstring& zip, const std::wstring& into)
{
    if (!has_tar()) { if (!own_zip::unpack(s_root / zip, s_root / into)) throw Error("The package could not be unpacked."); return; }
    if (run_quiet(tar() + L" -xf \"" + zip + L"\" -C \"" + into + L"\"", L"", nullptr, L"NUL", [](const std::string&) {})) throw Error("The package could not be unpacked.");
}
static std::wstring in_quotes(const std::wstring& a)        /* no argument here ends in a backslash or holds a quote: checked by the caller */
{ return L"\"" + a + L"\""; }
static fs::path python()
{
    { std::error_code none; const fs::path own = s_root / L"kit" / L"python" / L"python.exe"; if (fs::exists(own, none)) return own; }      /* a download brings its own */
    std::vector<fs::path> v; std::error_code ec;
    for (const wchar_t* root : { L"LOCALAPPDATA", L"ProgramFiles" }) if (auto e = env(root)) {
        std::vector<fs::path> d; const fs::path base = fs::path(wide(*e)) / (root[0] == L'L' ? L"Programs\\Python" : L"");
        for (auto& x : fs::directory_iterator(base, ec)) if (!x.path().filename().wstring().compare(0, 7, L"Python3") && fs::exists(x.path() / L"python.exe", ec)) d.push_back(x.path() / L"python.exe");
        std::sort(d.begin(), d.end(), [](const fs::path& a, const fs::path& b) { return _wtoi(a.parent_path().filename().c_str() + 6) > _wtoi(b.parent_path().filename().c_str() + 6); });
        v.insert(v.end(), d.begin(), d.end()); }
    wchar_t p[MAX_PATH]; if (SearchPathW(nullptr, L"python.exe", nullptr, MAX_PATH, p, nullptr) && !wcsstr(p, L"WindowsApps")) v.insert(v.begin(), p);     /* that one only opens the shop */
    return v.empty() ? fs::path() : v[0];
}
static fs::path setup_script() { return s_root / L"tools" / L"setup_game.py"; }
std::string tools()
{
    const fs::path py = python();
    if (py.empty()) return "[{\"name\":\"Python\",\"found\":null,\"get\":\"winget install Python.Python.3.12\"}]";
    std::string out; run_quiet(in_quotes(py) + L" -X utf8 " + in_quotes(setup_script()) + L" --check", L"", nullptr, L"NUL", [&](const std::string& l) { if (l[0] == '[') out = l; });
    if (out.empty()) throw Error("The setup script did not answer."); return out;
}
void install(const std::string& tool)
{
    const fs::path py = python(); std::wstring cmd = L"cmd.exe /c \"";
    if (tool.size() > 60 || !std::all_of(tool.begin(), tool.end(), [](unsigned char c) { return isalnum(c) || strchr(" -()", c); })) throw Error("Unknown program: " + tool);
    if (py.empty()) cmd += L"winget install Python.Python.3.12"; else cmd += in_quotes(py) + L" -X utf8 " + in_quotes(setup_script()) + L" --install " + in_quotes(wide(tool));
    cmd += L" & pause\""; STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi;
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, s_root.c_str(), &si, &pi)) throw Error("Windows could not start it.");
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
}
std::string shaders_ready()
{
    if (job_on() || !fs::exists(game_exe()) || !fs::exists(game_elf())) return "\"\"";
    std::string r = "failed", cmd; std::wstring block = game_environment(); block.insert(0, std::wstring(L"TM_PREPARE=check") + L'\0');
    run_quiet(in_quotes(game_exe()) + L" " + in_quotes(game_elf()), block, nullptr, L"NUL", [&](const std::string& l) { if (!l.compare(0, 9, "prepared ")) r = l.substr(9); });
    return jstr(r);
}
void job_start(const std::string& what, const std::vector<std::string>& o)
{
    std::lock_guard one(s_lock); if (what != "hd") not_while_running(); if (job_on()) throw Error("Something is being worked on already.");
    pings_end(); std::wstring cmd, block; fs::path log; std::error_code ec; fs::create_directories(s_root / L"meta", ec);
    if (what == "shaders") {
        if (!fs::exists(game_exe()) || !fs::exists(game_elf())) throw Error("The game is not set up on this PC yet.");
        cmd = in_quotes(game_exe()) + L" " + in_quotes(game_elf()); block = game_environment(); block.insert(0, std::wstring(L"TM_PREPARE=1") + L'\0'); log = s_root / L"meta" / L"prepare.log"; }
    else if (what == "setup" || what == "build" || what == "dlss" || what == "fsr" || what == "xess") {
        const fs::path py = python(); if (py.empty()) throw Error("Python is missing. In a console: winget install Python.Python.3.12");
        if (!fs::exists(setup_script())) throw Error("The setup script is not here.");
        cmd = in_quotes(py) + L" -X utf8 -u " + in_quotes(setup_script());
        static const wchar_t* const names[] = { L" --source ", L" --eboot ", L" --keys " };
        for (size_t i = 0; i < o.size() && i < 3 && what == "setup"; i++) if (!o[i].empty()) {
            std::wstring p = wide(o[i]); if (p.find(L'"') != std::wstring::npos || !fs::exists(p, ec)) throw Error("This does not exist: " + o[i]);
            if (p.back() == L'\\') p += L"."; cmd += names[i] + in_quotes(p); }
        for (size_t i = 3; i < o.size() && what == "setup"; i++) if (o[i] == "rpcs3" || o[i] == "dlss" || o[i] == "fsr" || o[i] == "xess") cmd += L" --" + wide(o[i]);
        if (what != "setup") cmd += L" --build-only"; if (what == "dlss" || what == "fsr" || what == "xess") cmd += L" --" + wide(what); }
    else if (what == "tools") {      /* everything that is missing, one after the other */
        const fs::path py = python(); if (!fs::exists(setup_script())) throw Error("The setup script is not here.");
        const std::wstring rest = L" -X utf8 -u " + in_quotes(setup_script()) + L" --install-all"; cmd = py.empty() ? L"" : in_quotes(py) + rest; }
    else if (what == "hd") {
        const fs::path py = python(), hd = s_root / L"tools" / L"hd" / L"setup_hd.py"; if (py.empty()) throw Error("Python is missing. In a console: winget install Python.Python.3.12");
        if (!fs::exists(hd) || !fs::exists(game_elf())) throw Error("The game is not set up on this PC yet.");
        cmd = in_quotes(py) + L" -X utf8 -u " + in_quotes(hd) + L" --card " + std::to_wstring((gpus(), s_card_mb)); }
    else throw Error("Unknown job");
    HANDLE group = CreateJobObjectW(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {}; li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (group) SetInformationJobObject(group, JobObjectExtendedLimitInformation, &li, sizeof li);     /* closing the launcher ends the job too */
    { std::lock_guard l(s_job_lock); s_job = Job(); s_job.what = what; s_job.on = true; s_job.group = group; }
    s_job_news = true;
    std::thread([=, cmd_ = cmd] {
        std::string bad; DWORD c = 1; try {
            std::wstring cmd = cmd_; if (what == "tools" && cmd.empty()) {     /* Python itself comes first: the script is written in it */
                job_line("@step 1 2 Python"); const DWORD w = run_quiet(L"cmd.exe /d /c winget install --id Python.Python.3.12 -e --silent --disable-interactivity --accept-source-agreements --accept-package-agreements", L"", group, log, job_line);
                const fs::path py = python(); if (py.empty()) throw Error(w == 9009 || w == 1 ? "Windows' program installer (winget) is missing. Get \"App Installer\" from the Microsoft Store, then try again." : "Python could not be installed (error " + std::to_string(w) + "). Is this PC online? You can also get it from python.org.");
                cmd = in_quotes(py) + L" -X utf8 -u " + in_quotes(setup_script()) + L" --install-all"; }
            std::ofstream all; if (what != "shaders") all.open(s_root / L"meta" / (what == "hd" ? L"hd.log" : what == "tools" ? L"tools.log" : L"setup.log"), std::ios::binary); c = run_quiet(cmd, block, group, log, [&](const std::string& l) { if (all && l.compare(0, 5, "@part")) all << l << "\r\n" << std::flush; job_line(l); }); } catch (const std::exception& e) { bad = e.what(); }
        /* the very first settings, as at the start of the launcher */
        if (!c && (what == "setup" || what == "build")) { std::error_code gone; fs::remove(s_root / L"meta" / L"rebuild_due.txt", gone); }
        std::string failed; { std::lock_guard l(s_job_lock); s_job.on = false; s_job.ok = !c && !s_job.stopped; if (!bad.empty()) s_job.text = bad;
        if (!s_job.ok && !s_job.stopped && s_job.text.empty()) s_job.text = "It ended with error " + std::to_string(c) + ".";
        s_job.group = nullptr; if (group) CloseHandle(group); s_job_news = true;
        if (!s_job.ok && !s_job.stopped && s_job.wrong.empty()) failed = (s_job.name.empty() ? "" : s_job.name + ": ") + s_job.text; }      /* wrong: the copy of the game is not the right one, the page says what to do */
        if (!failed.empty() && !s_quiet) report_by_itself(what, failed); }).detach();
}
static void said_report(const std::function<void(const std::string&)>& say);
/* ---- without a window: another launcher sets the game up or starts it (recomplauncher.json) --------------------------------- */
static std::string built_from()                          /* what a finished set-up was made with; the same again: nothing to do */
{
    std::error_code ec; std::string s = SCRAPYARD_VERSION; s += " " + std::to_string(fs::file_size(s_here / L"game_code.dll", ec)); if (ec) return {};
    const auto kit = slurp(s_root / L"kit" / L"engine.txt"); return s + " " + (kit ? sha256(*kit) : "") + "\n";
}
/* Prints "progress <0 to 1> <what>" and, when it fails, the reason last. Everything the steps say is in meta\setup.log too. */
int prepare(const std::string& source, const std::string& eboot, const std::vector<std::string>& more, const std::function<void(const std::string&)>& say)
{
    const fs::path mark = s_root / L"meta" / L"prepared.txt"; std::error_code ec; s_quiet = true;
    auto got = [&](const std::string& n) { return n != "dlss" || fs::exists(s_root / L"sdk" / L"dlss" / L"bin" / L"nvngx_dlss.dll", ec); };
    if (const auto was = slurp(mark); was && !was->empty() && *was == built_from() && fs::exists(game_exe(), ec) && fs::exists(game_elf(), ec) && std::all_of(more.begin(), more.end(), got)) { say("progress 1 Already built"); return 0; }
    fs::remove(mark, ec);
    std::vector<std::string> o = { source, fs::exists(game_elf(), ec) && !fs::exists(wide(eboot), ec) ? "" : eboot, "" }; o.insert(o.end(), more.begin(), more.end());
    try { job_start("setup", o); } catch (const std::exception& e) { say(e.what()); return 1; }
    static const struct { const char* step; int share; const char* text; } k[] = { { "Get the upscaler", 3, "Getting the upscaler" }, { "Game files", 15, "Copying the game's files" }, { "Game program", 1, "Checking the game's program" }, { "Runtime source", 1, "Getting ready" },
        { "Translate the game code", 12, "Translating the game's code" }, { "Translate the SPU programs", 12, "Translating the sound and physics programs" }, { "Build the runtime", 1, "Getting ready" }, { "Build the game", 48, "Building the game" }, { "Prepare the shaders", 7, "Preparing the shaders" } };
    std::string last;
    for (;;) {
        const bool on = job_on(); Job j; { std::lock_guard l(s_job_lock); j = s_job; }
        int before = 0, share = 0; const char* text = "Starting"; for (auto& x : k) { if (j.name == x.step) { share = x.share; text = x.text; break; } before += x.share; } if (!share) before = 0;
        char b[200]; snprintf(b, sizeof b, "progress %.3f %s", (before + share * (j.all ? std::min(1.0, (double)j.done / (double)j.all) : 0.0)) / 100.0, text);
        if (last != b) say(last = b);
        if (!on) {
            if (j.ok) { write_whole(mark, built_from()); say("progress 1 Ready"); return 0; }
            const size_t from = j.tail.size() > 1500 ? j.tail.find('\n', j.tail.size() - 1500) + 1 : 0; say(j.tail.substr(from));
            if (!j.wrong.empty()) say("wrong-input " + j.wrong); else if (!j.stopped) { report_by_itself("setup", j.name + ": " + j.text); said_report(say); } say(j.text.empty() ? "The set-up was stopped." : j.text); return 1; }
        Sleep(250); }
}
int play_and_wait(const std::function<void(const std::string&)>& say)
{
    try { start(L""); } catch (const std::exception& e) { say(e.what()); return 1; }
    unsigned long code = 0; for (;;) { while (running(&code)) Sleep(300); int i = 0; while (i < 10 && !running()) { Sleep(300); i++; } if (i == 10) { game_over(code); said_report(say); return (int)code; } }      /* "restart" in the game's menu starts a new copy */
}
void job_stop() { std::lock_guard l(s_job_lock); if (s_job.on && s_job.group) { s_job.stopped = true; TerminateJobObject(s_job.group, 1); } }

/* ---- mods: mods\\<name>\\ beside the exe, read by src/mods.cpp ------------------------------------------------------------------------- */
static fs::path mods_dir() { return s_here / L"mods"; }
static fs::path mod_folder(const std::string& name)
{
    if (name.find('|') != std::string::npos || std::any_of(name.begin(), name.end(), [](char c) { return (unsigned char)c > 126 || c == ';' || c == '#'; })) throw Error("Please use English letters and digits in the name of the mod's folder.");
    return mods_dir() / safe_name(name);
}
std::string mods()
{
    std::string o; for (auto& d : list_dirs(mods_dir())) {
        std::error_code ec; uint64_t files = 0, numbers = 0; const std::string n = utf8(d.filename().wstring()); if (n[0] == '_') continue; bool usable = true; try { mod_folder(n); } catch (const Error&) { usable = false; }
        for (fs::recursive_directory_iterator it(d / L"files", fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) files += it->is_regular_file(ec);
        uint64_t pictures = 0; for (fs::directory_iterator it(d / L"textures", ec), end; !ec && it != end; it.increment(ec)) pictures += it->path().extension() == L".dds";
        ec.clear();
        if (const auto b = slurp(d / L"balance.csv", 1 << 20)) for (size_t i = 0; i < b->size();) { size_t e = b->find('\n', i); if (e == std::string::npos) e = b->size(); numbers += (*b)[i] != '#' && b->substr(i, e - i).find(',') != std::string::npos; i = e + 1; }
        o += (o.empty() ? "" : ",") + std::string("{\"folder\":") + jstr(n) + ",\"usable\":" + yes(usable) + ",\"files\":" + num(files) + ",\"pictures\":" + num(pictures) + ",\"numbers\":" + num(numbers) + ",\"about\":" + jstr(slurp(d / L"mod.json", 1 << 16).value_or("")) + "}"; }
    return "[" + o + "]";
}
std::string mod_delete(const std::string& name) { std::lock_guard l(s_lock); not_while_running(); std::error_code ec; fs::remove_all(mod_folder(name), ec); if (ec) throw Error("The mod could not be deleted."); return mods(); }
std::string mod_install(const fs::path& zip)
{
    std::lock_guard l(s_lock); const fs::path in = s_root / L"scratch" / L"mod_in"; std::error_code ec; fs::remove_all(in, ec); fs::create_directories(in / L"x");
    struct Clean { fs::path p; ~Clean() { std::error_code e; fs::remove_all(p, e); } } clean{ in };
    if (fs::file_size(zip, ec) > (4ull << 30) || ec) throw Error("That file could not be read, or is larger than 4 GB.");
    fs::copy_file(zip, in / L"in.zip"); unpack(L"scratch\\mod_in\\in.zip", L"scratch\\mod_in\\x");
    fs::path from = in / L"x"; auto is_mod = [](const fs::path& p) { return fs::exists(p / L"files") || fs::exists(p / L"balance.csv"); };
    std::string name = utf8(zip.stem().wstring());
    if (!is_mod(from)) { const auto d = list_dirs(from); if (d.size() == 1 && is_mod(d[0])) { from = d[0]; name = utf8(from.filename().wstring()); } else throw Error("That is not a mod: there is no \"files\" folder and no balance.csv in it."); }
    static const std::set<std::wstring> no = { L".exe", L".dll", L".bat", L".cmd", L".ps1", L".vbs", L".js", L".scr", L".com", L".msi", L".lnk", L".reg", L".hta", L".url" };      /* a mod never needs a program */
    for (auto& f : fs::recursive_directory_iterator(from)) { std::wstring e = f.path().extension().wstring(); for (auto& c : e) c = towlower(c); const DWORD a = GetFileAttributesW(f.path().c_str());
        if (no.count(e) || (a != INVALID_FILE_ATTRIBUTES && a & FILE_ATTRIBUTE_REPARSE_POINT)) throw Error("This mod was not taken: it holds a program or a link (" + utf8(f.path().filename().wstring()) + ")."); }
    std::string n; for (char c : name) n += isalnum((unsigned char)c) || c == ' ' || c == '-' ? c : '-'; n = n.substr(0, 32); while (!n.empty() && (n.back() == ' ' || n.back() == '-')) n.pop_back(); while (!n.empty() && (n[0] == ' ' || n[0] == '-')) n.erase(0, 1); if (n.empty()) n = "Mod";
    std::string k = n; for (int i = 2; fs::exists(mod_folder(k)); i++) k = n + " " + std::to_string(i);
    fs::create_directories(mods_dir()); fs::rename(from, mod_folder(k)); return mods();
}

/* ---- a report for whoever helps: the logs and what this PC is, without names, folders of the player or addresses ------------------- */
static void replace_all(std::string& s, const std::string& what, const std::string& with)     /* letters of either size, slashes of either kind */
{
    if (what.size() < 3) return; auto low = [](std::string x) { for (char& c : x) c = c == '/' ? '\\' : (char)tolower((unsigned char)c); return x; };
    const std::string a = low(s), b = low(what); std::string o; size_t i = 0;
    for (size_t k; (k = a.find(b, i)) != std::string::npos; i = k + b.size()) { o.append(s, i, k - i); o += with; }
    if (i) { o.append(s, i, std::string::npos); s = std::move(o); }
}
static void replace_word(std::string& s, const std::string& what, const std::string& with)
{
    if (what.size() < 3) return; auto in = [](unsigned char c) { return isalnum(c) || c == '_' || c > 127; };
    std::string a = s, b = what, o; for (char& c : a) c = (char)tolower((unsigned char)c); for (char& c : b) c = (char)tolower((unsigned char)c); size_t i = 0;
    for (size_t k = 0; (k = a.find(b, k)) != std::string::npos;) { const size_t e = k + b.size(); if ((k && in(a[k - 1])) || (e < a.size() && in(a[e]))) { k++; continue; } o.append(s, i, k - i); o += with; i = k = e; }
    if (i) { o.append(s, i, std::string::npos); s = std::move(o); }
}
std::string without_names(std::string s, const std::string& folder, const std::string& home, const std::string& user, const std::string& pc)
{
    auto ansi = [](const std::string& u) { const std::wstring w = wide(u); std::string a((size_t)WideCharToMultiByte(CP_ACP, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr), 0); WideCharToMultiByte(CP_ACP, 0, w.data(), (int)w.size(), a.data(), (int)a.size(), nullptr, nullptr); return a; };
    for (auto& [what, with] : { std::pair<std::string, std::string>{ folder, "<engine>" }, { home, "<home>" } }) for (const std::string& f : { what, ansi(what) }) replace_all(s, f, with);
    /* any other ...\Users\<name> */
    for (size_t k = 0; k + 7 < s.size(); k++) if ((s[k] == '\\' || s[k] == '/') && !_strnicmp(&s[k + 1], "users", 5)) {
        size_t a = k + 6; while (a < s.size() && (s[a] == '\\' || s[a] == '/')) a++; if (a == k + 6) continue;
        size_t e = a; while (e < s.size() && !strchr("\\/\r\n'\"<>|:", s[e])) e++; s.replace(a, e - a, "<user>"); }
    for (const std::string& f : { pc, ansi(pc) }) replace_word(s, f, "<pc>"); for (const std::string& f : { user, ansi(user) }) replace_word(s, f, "<user>");
    /* addresses in a network: four numbers with dots, or six pairs of hex digits */
    std::string o; for (size_t i = 0; i < s.size();) {
        const bool fresh = !i || !(isalnum((unsigned char)s[i - 1]) || s[i - 1] == '.' || s[i - 1] == ':'); int n = 0; unsigned a, b, c, d, e, f;
        if (fresh && isdigit((unsigned char)s[i])) { const std::string t = s.substr(i, 16); if (sscanf(t.c_str(), "%3u.%3u.%3u.%3u%n", &a, &b, &c, &d, &n) == 4 && a < 256 && b < 256 && c < 256 && d < 256 && !(i + n < s.size() && (s[i + n] == '.' || isalnum((unsigned char)s[i + n]))) && a != 127 && a) { o += "<address>"; i += (size_t)n; continue; } }
        if (fresh && isxdigit((unsigned char)s[i])) { const std::string t = s.substr(i, 17); n = 0; if (t.size() == 17 && (t[2] == ':' || t[2] == '-') && sscanf(t.c_str(), "%2x%*1[:-]%2x%*1[:-]%2x%*1[:-]%2x%*1[:-]%2x%*1[:-]%2x%n", &a, &b, &c, &d, &e, &f, &n) == 6 && n == 17) { o += "<address>"; i += 17; continue; } }
        o += s[i++]; }
    return o;
}
static std::string ends_of(const fs::path& p)            /* a long log: how it began and how it ended */
{
    const uint64_t head = 512 << 10, tail = 3 << 20; std::error_code ec; const uint64_t n = fs::file_size(p, ec); std::ifstream f(p, std::ios::binary); if (ec || !f) return {};
    auto take = [&](uint64_t at, uint64_t len) { std::string s((size_t)len, 0); f.clear(); f.seekg((std::streamoff)at); f.read(s.data(), (std::streamsize)len); s.resize((size_t)f.gcount()); return s; };
    return n <= head + tail ? take(0, n) : take(0, head) + "\n\n... " + num(n - head - tail) + " bytes left out ...\n\n" + take(n - tail, tail);
}
static std::string reg(const wchar_t* name) { wchar_t v[128] = {}; DWORD n = sizeof v; return RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", name, RRF_RT_REG_SZ, nullptr, v, &n) ? "" : utf8(v); }
static std::string drivers()
{
    typedef HRESULT(WINAPI * Make)(REFIID, void**); std::string out; IDXGIFactory1* f = nullptr; HMODULE m = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const Make make = m ? (Make)(void*)GetProcAddress(m, "CreateDXGIFactory1") : nullptr; IDXGIAdapter1* a;
    if (make && SUCCEEDED(make(__uuidof(IDXGIFactory1), (void**)&f))) {
        for (UINT i = 0; f->EnumAdapters1(i, &a) == S_OK; i++) { DXGI_ADAPTER_DESC1 d; a->GetDesc1(&d); LARGE_INTEGER v = {}; a->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v); a->Release(); if (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
            char b[64]; snprintf(b, sizeof b, "%u.%u.%u.%u", HIWORD(v.HighPart), LOWORD(v.HighPart), HIWORD(v.LowPart), LOWORD(v.LowPart)); out += "Graphics card: " + utf8(d.Description) + ", " + num(d.DedicatedVideoMemory >> 20) + " MB, driver " + b + "\r\n"; }
        f->Release(); }
    return out;
}
/* What this PC is, for a result others may see: no name of a person or of the PC. */
std::map<std::string, std::string> this_pc()
{
    MEMORYSTATUSEX m = { sizeof m }; GlobalMemoryStatusEx(&m); const auto lower = [](std::string s) { for (char& c : s) c = (char)tolower((unsigned char)c); return s; }; const std::string want = lower(settings_now()["LD_GPU"]); std::string card, driver; uint64_t most = 0; bool chosen = false; std::istringstream all(drivers());
    for (std::string l; std::getline(all, l);) {      /* "Graphics card: <name>, <n> MB, driver <n>" */
        const size_t a = l.find(": "), b = l.rfind(" MB, driver "), c = b == std::string::npos ? b : l.rfind(", ", b - 1); if (a == std::string::npos || c == std::string::npos || c < a) continue;
        const std::string name = l.substr(a + 2, c - a - 2); const uint64_t mb = strtoull(l.c_str() + c + 2, nullptr, 10); const bool this_one = !want.empty() && lower(name).find(want) != std::string::npos; if (!card.empty() && (chosen || (!this_one && mb <= most))) continue;
        chosen = this_one; most = mb; card = name; driver = l.substr(b + 12); while (!driver.empty() && (unsigned char)driver.back() <= 32) driver.pop_back(); }
    return { { "cpu", cpu_name() }, { "threads", std::to_string(threads()) }, { "memory", std::to_string((m.ullTotalPhys + (1ull << 29)) >> 30) + " GB" }, { "card", card }, { "card_mb", std::to_string(most) }, { "driver", driver },
             { "windows", (atoi(reg(L"CurrentBuildNumber").c_str()) >= 22000 ? "Windows 11 " : "Windows 10 ") + reg(L"DisplayVersion") + ", build " + reg(L"CurrentBuildNumber") }, { "version", SCRAPYARD_VERSION } };
}
std::string report(const std::string& words)
{
    std::lock_guard l(s_lock); SYSTEMTIME t; GetLocalTime(&t); wchar_t n[40]; swprintf(n, 40, L"report-%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    const fs::path d = s_root / L"reports" / n; std::error_code ec; fs::remove_all(d, ec); fs::create_directories(d);
    wchar_t w[256]; DWORD k = 256; const std::string pc = GetComputerNameW(w, &k) ? utf8(w) : "", user = env(L"USERNAME").value_or(""), home = env(L"USERPROFILE").value_or(""), here = utf8(s_root.wstring());
    const auto ini = ini_values(); auto own = [&](const char* k) { auto i = ini.find(k); return i == ini.end() ? std::string() : i->second; }; const std::string player = own("PS3_NP_ONLINE_ID"), server = own("TM_ONLINE_SERVER"), host = server.substr(0, server.find(':')), ticket = online_ticket();
    auto put = [&](const wchar_t* name, std::string s) { if (s.empty()) return; s = without_names(s, here, home, user, pc); replace_word(s, player, "<player>"); replace_word(s, server, "<server>"); replace_word(s, host, "<server>"); replace_word(s, ticket, "<ticket>"); write_whole(d / name, s); };
    MEMORYSTATUSEX m = { sizeof m }; GlobalMemoryStatusEx(&m); const auto elf = slurp(game_elf());
    std::string r = "Scrapyard Engine report\r\n\r\nVersion: " SCRAPYARD_VERSION "\r\nWindows: " + (atoi(reg(L"CurrentBuildNumber").c_str()) >= 22000 ? "Windows 11 " + reg(L"EditionID") : reg(L"ProductName")) + " " + reg(L"DisplayVersion") + ", build " + reg(L"CurrentBuildNumber") + "\r\nProcessor: " + cpu_name() + ", " + num((uint64_t)threads()) + " threads\r\nMemory: " + num((m.ullTotalPhys + (1ull << 29)) >> 30) + " GB\r\n" + drivers() +
        "Game: " + (!elf ? "not set up" : sha256(*elf) == EBOOT_UK ? "UK release" : "another program") + ", " + (fs::exists(game_exe()) ? "built" : "not built") + "\r\n\r\nWhat happened:\r\n" + (words.empty() ? "(nothing written)" : words) + "\r\n\r\nSettings:\r\n";
    for (auto& [a, b] : ini) if (known(a)) r += a + "=" + b + "\r\n";
    try {
        put(L"report.txt", r); for (const wchar_t* f : { L"run.log", L"run_previous.log", L"prepare.log", L"setup.log", L"tools.log", L"hd.log", L"launcher_crash.txt" }) put(f, ends_of(s_root / L"meta" / f));
        const std::wstring rel = L"reports\\" + std::wstring(n); if (!has_tar() ? !own_zip::pack(d, s_root / (rel + L".zip")) : run_quiet(tar() + L" -a -cf \"" + rel + L".zip\" -C \"" + rel + L"\" .", L"", nullptr, L"NUL", [](const std::string&) {}) != 0) throw Error("The report could not be packed."); }
    catch (...) { fs::remove_all(d, ec); throw; }
    fs::remove_all(d, ec); return jstr(utf8(std::wstring(n) + L".zip"));
}

/* ---- a report by itself, when something went wrong ------------------------------------------------------------------------------- */
struct Made { std::string kind, text, file; }; static std::vector<Made> s_made; static std::mutex s_made_lock;
void report_by_itself(const std::string& kind, const std::string& text)
{
    std::string file; try { file = report("(This report was made by itself.) " + text); file = file.substr(1, file.size() - 2); } catch (const std::exception&) {}      /* no room, or no right to write: the player hears of the failure all the same */
    std::lock_guard l(s_made_lock); s_made.push_back({ kind, text, file });
}
bool report_waiting() { std::lock_guard l(s_made_lock); return !s_made.empty(); }
std::string made_report()
{
    std::lock_guard l(s_made_lock); if (s_made.empty()) return "null"; const Made m = s_made[0]; s_made.erase(s_made.begin()); return "{\"kind\":" + jstr(m.kind) + ",\"text\":" + jstr(m.text) + ",\"file\":" + jstr(m.file) + "}";
}
static void said_report(const std::function<void(const std::string&)>& say) { std::lock_guard l(s_made_lock); for (auto& m : s_made) if (!m.file.empty()) say("The report is ready: reports\\" + m.file); s_made.clear(); }
fs::path report_path(const std::string& name)
{
    int y, t; char more; if (sscanf(name.c_str(), "report-%8d-%6d.zi%c", &y, &t, &more) != 3 || name.size() != 26 || name.find_first_of("/\\:") != std::string::npos) throw Error("There is no such report.");
    const fs::path p = s_root / L"reports" / wide(name); if (!fs::exists(p)) throw Error("The report is not there any more."); return p;
}
std::string game_verdict(const std::string& log, unsigned long code, bool running)
{
    const size_t from = log.rfind("[boot] settings read"); const std::string_view l = std::string_view(log).substr(from == std::string::npos ? 0 : from);      /* "restart" in the game's menu goes on in the same file */
    const auto at = [&](const char* k) { return l.find(k); }; const size_t quit = at("[quit] requested"), none = std::string_view::npos; char b[24]; snprintf(b, sizeof b, "0x%08lX", code);
    const bool picture = at("first picture on the screen") != none || at("[fps] ") != none;
    if (running) return picture ? "" : "The game has been running for two minutes and has not shown a picture.";
    if (const size_t x = std::min({ at("[CRASH] code="), at("[STACKOVERFLOW]"), at("[ABORT]") }); x != none && x < quit) return l.compare(x, 7, "[ABORT]") ? "The game crashed." : "The game stopped itself after an error.";
    if (quit != none) return "";      /* asked to end, by the player */
    if (code) return "The game ended unexpectedly (" + std::string(b) + ").";
    return picture || l.empty() ? "" : "The game ended before it showed a picture.";
}
static fs::path run_log() { return s_root / L"meta" / L"run.log"; }
static std::string stamp() { std::error_code ec; const auto t = fs::last_write_time(run_log(), ec); return ec ? "none" : std::to_string(t.time_since_epoch().count()); }
static void seen_log() { try { write_whole(s_root / L"meta" / L"run_seen.txt", stamp()); } catch (const std::exception&) {} }
void game_over(unsigned long code)
{
    Sleep(300); bench_over(); if (const auto was = slurp(s_root / L"meta" / L"run_seen.txt", 100); was && *was == stamp()) return;      /* another copy, started by hand: this log is an old one */
    const std::string why = game_verdict(ends_of(run_log()), code, false); seen_log(); if (!why.empty()) report_by_itself("game", why);
}
void game_goes_on(unsigned long long ms)
{
    static bool asked; if (ms < 120000) { asked = false; return; } if (asked) return; asked = true;
    const std::string why = game_verdict(ends_of(run_log()), 0, true); if (!why.empty()) report_by_itself("game", why);
}
static wchar_t s_crash_file[MAX_PATH * 4];
void crashed(const char* what, const void* at)
{
    static LONG once; if (InterlockedExchange(&once, 1) || !*s_crash_file) return; HANDLE f = CreateFileW(s_crash_file, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (f == INVALID_HANDLE_VALUE) return;
    char b[2048]; SYSTEMTIME t; GetLocalTime(&t); const char* self = (const char*)GetModuleHandleW(nullptr); HMODULE m = nullptr; char name[MAX_PATH] = "?"; if (at && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)at, &m)) GetModuleFileNameA(m, name, MAX_PATH);
    const char* slash = strrchr(name, '\\'); int n = snprintf(b, sizeof b, "Launcher %s, %04d-%02d-%02d %02d:%02d\r\n%s in %s+0x%llX\r\n", SCRAPYARD_VERSION, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, what, slash ? slash + 1 : name, (unsigned long long)((const char*)at - (const char*)m));
    void* fr[32]; const USHORT k = RtlCaptureStackBackTrace(0, 32, fr, nullptr); for (USHORT i = 0; i < k && n < 1900; i++) { HMODULE q = nullptr; if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)fr[i], &q) && (const char*)q == self) n += snprintf(b + n, sizeof b - n, "  +0x%llX\r\n", (unsigned long long)((const char*)fr[i] - self)); }
    DWORD w; WriteFile(f, b, (DWORD)n, &w, nullptr); FlushFileBuffers(f); CloseHandle(f);
}
void look_back()
{
    const fs::path meta = s_root / L"meta", crash = meta / L"launcher_crash.txt", seen = meta / L"run_seen.txt"; std::error_code ec;
    if (fs::exists(crash, ec)) { report_by_itself("launcher", "The launcher crashed the last time."); fs::rename(crash, meta / L"launcher_crash_reported.txt", ec); }
    if (running()) return; const auto was = slurp(seen, 100); if (was && *was != stamp()) if (const std::string why = game_verdict(ends_of(run_log()), 0, false); why.find("before") == std::string::npos && !why.empty()) report_by_itself("game", why);      /* it was started without this window, or outlived it */
    if (!was || *was != stamp()) seen_log();
}

/* The maker's files are here (tools/get_dlss.py) and the game was built after they came. Vulkan needs files of its own, which an older download has not. */
static bool has_upscaler(const std::string& which, bool vulkan)
{
    static const struct { const char* name; const wchar_t *built_with, *dll, *vulkan_with, *vulkan_dll; } k[] = {
        { "dlss", L"lib\\nvsdk_ngx_d.lib", L"nvngx_dlss.dll", L"include\\nvsdk_ngx_vk.h", L"nvngx_dlss.dll" },
        { "fsr", L"upscalers\\include\\ffx_upscale.h", L"amd_fidelityfx_upscaler_dx12.dll", L"api\\include\\vk\\ffx_api_vk.h", L"amd_fidelityfx_upscaler_vk.dll" },
        { "xess", L"include\\xess\\xess_d3d12.h", L"libxess.dll", L"include\\xess\\xess_vk.h", L"libxess.dll" } };
    for (auto& u : k) if (which == u.name) {
        std::error_code a, b; const fs::path sdk = s_root / L"sdk" / u.name; const auto part = fs::last_write_time(sdk / (vulkan ? u.vulkan_with : u.built_with), a), exe = fs::last_write_time(game_exe(), b);
        return !a && !b && exe > part && fs::exists(sdk / L"bin" / (vulkan ? u.vulkan_dll : u.dll), a); }
    return false;
}
static std::string upscalers_json(bool vulkan) { std::string o; for (const char* n : { "dlss", "fsr", "xess" }) o += (o.empty() ? "{" : ",") + jstr(n) + ":" + yes(has_upscaler(n, vulkan)); return o + "}"; }
bool can_upscale(const std::string& w) { auto ini = ini_values(); return has_upscaler(w, ini["TM_RENDERER"] == "vulkan") && (w != "dlss" || gpus().find("RTX") != std::string::npos); }
bool has_hd() { std::error_code ec; for (auto& d : fs::directory_iterator(s_root / L"hd" / L"pack", ec)) if (d.path().extension() == L".dds") return true; return false; }
/* ---- all of it for the pages ---------------------------------------------------------------------------------------------------- */
std::string state()
{
    std::string s, e; const auto ini = ini_values();
    for (const char* n : k_names) {
        auto i = ini.find(n); if (i != ini.end()) s += (s.empty() ? "" : ",") + jstr(n) + ":" + jstr(i->second);
        else if (auto v = env(wide(n).c_str())) e += (e.empty() ? "" : ",") + jstr(n) + ":" + jstr(*v); }
    uint64_t shaders = 0, bytes = 0; std::error_code ec;
    for (auto& d : fs::directory_iterator(shader_dir(), ec)) if (d.path().extension() == L".bin") { shaders++; bytes += d.file_size(ec); }
    uint64_t hd = 0, hd_bytes = 0;
    for (auto& d : fs::directory_iterator(s_root / L"hd" / L"pack", ec)) if (d.path().extension() == L".dds") { hd++; hd_bytes += d.file_size(ec); }
    std::string cars; for (const wchar_t* c : { L"trapper", L"spectre", L"crazy8", L"brimston", L"manslaug" }) if (fs::exists(s_root / L"build" / L"vehicles" / c / L"files" / L"cars" / (std::wstring(c) + L".psarc"), ec)) cars += (cars.empty() ? "" : ",") + jstr(utf8(c));
    int w, x; auto_workers(w, x);
    return "{\"setup\":" + setup_info() + ",\"version\":" + jstr(SCRAPYARD_VERSION) + ",\"updates\":" + jstr(update_mode()) + ",\"server\":" + jstr(SCRAPYARD_SERVER) + ",\"signed_in\":" + yes(signed_in()) + ",\"rebuild_due\":" + yes(fs::exists(s_root / L"meta" / L"rebuild_due.txt")) + ",\"installed\":" + yes(fs::exists(game_exe()) && fs::exists(game_elf())) + ",\"files\":" + yes(fs::exists(game_elf())) + ",\"has_disc\":" + yes(fs::exists(s_root / L"input" / L"PS3_GAME" / L"PARAM.SFO") && !fs::exists(s_root / L"input" / L".unfinished")) + ",\"disc\":" + (fs::exists(game_elf()) || !fs::exists(s_root / L"input" / L"PS3_GAME") ? "null" : check_copy(s_root / L"input")) + ",\"root\":" + jstr(utf8(s_root.wstring())) + ",\"running\":" + yes(running()) +
           ",\"can_rebuild\":" + yes(fs::exists(setup_script())) + ",\"job\":" + job() + ",\"settings\":{" + s + "},\"env\":{" + e + "},\"screens\":" + screens_json() + ",\"gpus\":" + gpus() + ",\"cpu\":" + jstr(cpu_name()) +
           ",\"threads\":" + num((uint64_t)threads()) + ",\"auto_jobs\":" + num((uint64_t)(w + x)) + ",\"shaders\":" + num(shaders) + ",\"shader_bytes\":" + num(bytes) + ",\"hd\":" + num(hd) + ",\"hd_bytes\":" + num(hd_bytes) + ",\"upscalers\":" + upscalers_json(false) + ",\"upscalers_vulkan\":" + upscalers_json(true) + ",\"vehicles\":[" + cars + "],\"hd_done\":" + yes(fs::exists(s_root / L"hd" / L"pack" / L"recipe.txt")) + "}";
}
fs::path place(const std::string& what)
{
    std::error_code ec;
    if (what == "saves") { const fs::path p = fs::exists(live()) ? live().parent_path() : data_root(); fs::create_directories(p, ec); return p; }
    if (what == "arenas") { fs::create_directories(arena_dir(), ec); return arena_dir(); }
    if (what == "mods") { fs::create_directories(mods_dir(), ec); return mods_dir(); }
    if (what == "pictures") { fs::create_directories(s_here / L"pictures", ec); return s_here / L"pictures"; }
    if (what == "replays") { fs::create_directories(s_here / L"replays", ec); return s_here / L"replays"; }
    if (what == "reports") { fs::create_directories(s_root / L"reports", ec); return s_root / L"reports"; }
    if (what == "log") return s_root / L"meta" / L"run.log";
    if (what == "steps") return s_root / L"docs" / L"building.md";
    return s_root;
}
void init()
{
    struct End { ~End() { std::error_code ec; const fs::path m = s_root / L"meta"; if (setup_info() != "null") return; fs::create_directories(m, ec); wcsncpy_s(s_crash_file, (m / L"launcher_crash.txt").c_str(), _TRUNCATE); } } end;
    wchar_t p[MAX_PATH * 4]; GetModuleFileNameW(nullptr, p, MAX_PATH * 4); s_here = fs::path(p).parent_path();
    const fs::path up = s_here.parent_path();
    s_root = !fs::exists(s_here / L"input") && (fs::exists(up / L"input") || fs::exists(up / L"tools" / L"setup_game.py")) ? up : s_here;
    if (setup_info() != "null") return;      /* the installer: nothing is here yet */
    update_recover();
    /* a name of its own from the start: online play is on, and two players cannot both be called Player */
    try { std::lock_guard l(s_lock); if (!env(L"PS3_NP_ONLINE_ID") && !ini_values().count("PS3_NP_ONLINE_ID")) { unsigned char r[2]; BCryptGenRandom(nullptr, r, sizeof r, BCRYPT_USE_SYSTEM_PREFERRED_RNG); ini_set("PS3_NP_ONLINE_ID", "Player_" + std::to_string(1000 + (r[0] << 8 | r[1]) % 9000)); } } catch (const std::exception&) {}
}
}
