/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Updates of Scrapyard Engine itself, never of the game. A release (tools/make_release.py) is three files at SCRAPYARD_UPDATE_URL:
 * update.txt (version, notes, the package, every file with its SHA-256), update.sig (ECDSA P-256 over update.txt) and the package,
 * a zip. Nothing is used before the signature and the sums are right. Nothing about the player is sent.
 * Files are swapped with a journal in update\: when it fails, or the power goes, everything goes back to how it was. */
#include "backend.h"
#include "version.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
namespace fs = std::filesystem;
namespace backend {
static std::mutex s_one; static std::string s_news = SCRAPYARD_NEWS_URL, s_url = SCRAPYARD_UPDATE_URL, s_key = SCRAPYARD_UPDATE_KEY; static bool s_test;
struct Release { std::string version, notes, package, sum; uint64_t bytes = 0; std::map<std::string, std::string> files; };

void update_test(const std::string& url, const std::string& key) { s_url = url; s_news = url + "releases.json"; s_key = key; s_test = true; }
static fs::path dir() { return root() / L"update"; }
static bool hex(const std::string& s, size_t n) { return s.size() == n && s.find_first_not_of("0123456789abcdef") == std::string::npos; }
static std::vector<unsigned char> bytes_of(const std::string& s) { std::vector<unsigned char> v; for (size_t i = 0; i + 1 < s.size(); i += 2) v.push_back((unsigned char)strtoul(s.substr(i, 2).c_str(), nullptr, 16)); return v; }

/* Only places that hold parts of this project; never the player's game, saves, settings or designs. */
bool update_path_ok(const std::string& p)
{
    if (p.empty() || p.size() > 200 || p[0] == '/' || p.back() == '/' || p.find("//") != std::string::npos) return false;
    for (unsigned char c : p) if (!(isalnum(c) || strchr("/._-+ ()", c))) return false;
    for (size_t i = 0; i < p.size();) { size_t e = p.find('/', i); if (e == std::string::npos) e = p.size(); const std::string part = p.substr(i, e - i); if (part[0] == '.' && part != ".gitignore" && part != ".gitattributes") return false; if (part.back() == '.' || part.back() == ' ') return false; i = e + 1; }
    std::string low = p; for (char& c : low) c = (char)tolower((unsigned char)c);
    if (!low.compare(0, 6, "build/")) return low == "build/scrapyardengine.exe";
    for (const char* no : { "input/", "gamedata/", "meta/", "scratch/", "hd/", "sdk/", "update/", "reports/", "src/recomp/", "src/spu_gen/" }) if (!low.compare(0, strlen(no), no)) return false;
    return true;
}
static bool newer(const std::string& a, const std::string& b)
{
    int x[3] = {}, y[3] = {}; if (sscanf(a.c_str(), "%d.%d.%d", x, x + 1, x + 2) != 3) return false; sscanf(b.c_str(), "%d.%d.%d", y, y + 1, y + 2);
    return std::lexicographical_compare(y, y + 3, x, x + 3);
}
static Release parse(const std::string& t)
{
    Release r; bool first = true;
    for (size_t i = 0; i < t.size();) {
        size_t e = t.find('\n', i); if (e == std::string::npos) e = t.size(); const std::string l = t.substr(i, e - i); i = e + 1;
        const size_t s = l.find(' '); const std::string k = l.substr(0, s), v = s == std::string::npos ? "" : l.substr(s + 1);
        if (first) { if (l != "scrapyard-update 1") throw Error("This update needs a newer launcher. Please download it by hand."); first = false; }
        else if (k == "version") r.version = v;
        else if (k == "note") r.notes += (r.notes.empty() ? "" : "\n") + v;
        else if (k == "package") { char n[128], h[80]; unsigned long long b; if (sscanf(v.c_str(), "%127s %79s %llu", n, h, &b) == 3) { r.package = n; r.sum = h; r.bytes = b; } }
        else if (k == "file" && v.size() > 65) { const std::string p = v.substr(65); if (!hex(v.substr(0, 64), 64) || !update_path_ok(p)) throw Error("The update lists a file it must not touch: " + p); r.files[p] = v.substr(0, 64); } }
    int a, b, c; char rest;
    if (sscanf(r.version.c_str(), "%d.%d.%d%c", &a, &b, &c, &rest) != 3 || !hex(r.sum, 64) || r.package.find_first_of("/\\:") != std::string::npos || r.package.empty() || !r.bytes || r.bytes > (256u << 20) || r.files.empty()) throw Error("The list of the update is not complete.");
    return r;
}
static bool signed_by_us(const std::string& data, std::string sig)
{
    while (!sig.empty() && isspace((unsigned char)sig.back())) sig.pop_back();
    const std::string sum = sha256(data); if (!hex(sig, 128) || !hex(s_key, 128) || !hex(sum, 64)) return false;
    auto k = bytes_of(s_key), s = bytes_of(sig), h = bytes_of(sum);
    std::vector<unsigned char> blob(sizeof(BCRYPT_ECCKEY_BLOB)); BCRYPT_ECCKEY_BLOB b = { BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32 }; memcpy(blob.data(), &b, sizeof b); blob.insert(blob.end(), k.begin(), k.end());
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_KEY_HANDLE key = nullptr; bool ok = false;
    if (!BCryptOpenAlgorithmProvider(&a, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0)) {
        if (!BCryptImportKeyPair(a, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, blob.data(), (ULONG)blob.size(), 0)) { ok = !BCryptVerifySignature(key, nullptr, h.data(), 32, s.data(), 64, 0); BCryptDestroyKey(key); }
        BCryptCloseAlgorithmProvider(a, 0); }
    return ok;
}
static std::string fetch(const std::string& from, uint64_t most)
{
    const std::wstring url = wide(from); URL_COMPONENTS u = { sizeof u }; wchar_t host[256], path[2048];
    u.lpszHostName = host; u.dwHostNameLength = 256; u.lpszUrlPath = path; u.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) throw Error("The address for updates is not right.");
    const bool safe = u.nScheme == INTERNET_SCHEME_HTTPS; if (!safe && !(s_test && !wcscmp(host, L"127.0.0.1"))) throw Error("Updates are only taken over https.");
    struct H { HINTERNET h = nullptr; ~H() { if (h) WinHttpCloseHandle(h); } } s, c, r;      /* closed in the opposite order */
    s.h = WinHttpOpen(L"ScrapyardEngine", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0); if (s.h) WinHttpSetTimeouts(s.h, 8000, 8000, 15000, 30000);
    c.h = s.h ? WinHttpConnect(s.h, host, u.nPort, 0) : nullptr;
    r.h = c.h ? WinHttpOpenRequest(c.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, safe ? WINHTTP_FLAG_SECURE : 0) : nullptr;      /* led on from https to https only: Windows' own rule */
    if (!r.h || !WinHttpSendRequest(r.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(r.h, nullptr)) throw Error("The server for updates cannot be reached.");
    DWORD code = 0, n = sizeof code; WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr);
    if (code != 200) throw Error("The server for updates answered with " + std::to_string(code) + ".");
    std::string out; std::vector<char> b(1 << 16);
    for (;;) { if (!WinHttpReadData(r.h, b.data(), (DWORD)b.size(), &n)) throw Error("The download broke off. Please try again."); if (!n) return out; out.append(b.data(), n); if (out.size() > most) throw Error("The download is larger than it should be."); }
}
static std::string get(const std::string& name, uint64_t most) { return fetch(s_url + (s_url.back() == '/' ? "" : "/") + name, most); }
static Release newest(std::string* raw)
{
    const std::string t = get("update.txt", 4 << 20); if (!signed_by_us(t, get("update.sig", 4096))) throw Error("The update is not signed by Scrapyard Engine. It was not used.");
    if (raw) *raw = t; return parse(t);
}

/* ---- swapping the files ---------------------------------------------------------------------------------------------------- */
static void move(const fs::path& a, const fs::path& b)
{
    std::error_code ec; fs::create_directories(b.parent_path(), ec);
    if (!MoveFileExW(a.c_str(), b.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) throw Error("Windows refused to replace " + utf8(b.filename().wstring()) + " (error " + std::to_string(GetLastError()) + ").");
}
/* journal: "had <path>" was there before and is kept in old\; "new <path>" was not there. Safe to do twice. */
static void put_back()
{
    const auto j = slurp(dir() / L"journal.txt"); if (!j) return;
    for (size_t i = 0; i < j->size();) {
        size_t e = j->find('\n', i); if (e == std::string::npos) break; const std::string l = j->substr(i, e - i); i = e + 1; if (l.size() < 5 || !update_path_ok(l.substr(4))) continue;
        const fs::path p = root() / fs::path(wide(l.substr(4))), old = dir() / L"old" / fs::path(wide(l.substr(4))); std::error_code ec;
        if (!l.compare(0, 4, "had ")) { if (fs::exists(old, ec)) move(old, p); } else fs::remove(p, ec); }
    fs::remove(dir() / L"journal.txt");
}
static void swap_in(const Release& r, const std::string& raw)
{
    const fs::path fresh = dir() / L"new", old = dir() / L"old"; fs::remove_all(old); std::string j; std::vector<std::string> in, out;
    for (auto& [p, sum] : r.files) {
        const auto n = slurp(fresh / fs::path(wide(p)), 256u << 20); if (!n || sha256(*n) != sum) throw Error("The package is damaged: " + p);
        const fs::path at = root() / fs::path(wide(p)); const auto have = slurp(at, 256u << 20); if (have && sha256(*have) == sum) continue;
        in.push_back(p); j += (fs::exists(at) ? "had " : "new ") + p + "\n"; }
    if (const auto was = slurp(root() / L"release.txt")) try { for (auto& [p, sum] : parse(*was).files) if (!r.files.count(p) && fs::exists(root() / fs::path(wide(p)))) { out.push_back(p); j += "had " + p + "\n"; } } catch (const Error&) {}      /* gone in this version */
    write_whole(dir() / L"journal.txt", j);
    try {
        for (auto& p : in) { const fs::path at = root() / fs::path(wide(p)); if (fs::exists(at)) move(at, old / fs::path(wide(p))); move(fresh / fs::path(wide(p)), at); }
        for (auto& p : out) move(root() / fs::path(wide(p)), old / fs::path(wide(p)));
        write_whole(root() / L"release.txt", raw); if (fs::exists(root() / L"build" / L"twistedmetal.exe")) { fs::create_directories(root() / L"meta"); write_whole(root() / L"meta" / L"rebuild_due.txt", r.version + "\n"); } }
    catch (const std::exception& e) { const std::string why = e.what(); put_back(); throw Error(why + " Everything is as it was before."); }
    fs::remove(dir() / L"journal.txt"); std::error_code ec; fs::remove_all(fresh, ec); fs::remove(dir() / L"package.zip", ec);
}

/* ---- for the pages ----------------------------------------------------------------------------------------------------------- */
void update_recover() { std::error_code ec; if (fs::exists(dir() / L"journal.txt", ec)) try { put_back(); } catch (const std::exception&) {} }      /* the power went during an update */
/* off: no address yet; source: a copy made with git, which git pull updates */
std::string update_mode() { std::error_code ec; wchar_t v[4]; if (GetEnvironmentVariableW(L"RECOMPLAUNCHER", v, 4) == 1 && v[0] == L'1') return "off";      /* another launcher brings the updates */
    return s_url.empty() || s_key.empty() ? "off" : fs::exists(root() / L".git", ec) ? "source" : "on"; }
std::string update_check()
{
    std::lock_guard l(s_one); if (update_mode() == "off") return "null";
    const Release r = newest(nullptr);
    /* What GitHub says about each release, for the window "What's new": the page makes only text of it. Without it the signed notes do. */
    std::string news; try { news = fetch(s_news, 2 << 20); } catch (const Error&) {}
    return "{\"newer\":" + std::string(newer(r.version, SCRAPYARD_VERSION) ? "true" : "false") + ",\"version\":" + jstr(r.version) + ",\"notes\":" + jstr(r.notes) + ",\"bytes\":" + std::to_string(r.bytes) + ",\"releases\":" + jstr(news) + "}";
}
std::string update_install()
{
    std::lock_guard l(s_one); const std::string m = update_mode();
    if (m == "off") throw Error("There are no updates to get yet."); if (m == "source") throw Error("This copy was made with git: update it with git pull.");
    if (!s_test && running()) throw Error("Close the game first."); if (working()) throw Error("Wait until the work that is running is finished, or stop it.");
    std::string raw; const Release r = newest(&raw); if (!newer(r.version, SCRAPYARD_VERSION)) throw Error("This is the newest version already.");
    try {
    const std::string zip = get(r.package, r.bytes); if (zip.size() != r.bytes || sha256(zip) != r.sum) throw Error("The download is damaged. Please try again.");
    std::error_code ec; fs::remove_all(dir() / L"new", ec); fs::create_directories(dir() / L"new"); write_whole(dir() / L"package.zip", zip);
    unpack(L"update\\package.zip", L"update\\new"); swap_in(r, raw); return "true"; }
    catch (const std::exception& e) { report_by_itself("update", "The update to version " + r.version + " failed. " + e.what()); throw; }
}

/* ---- the installer: <launcher> <update.txt> <package> "SYEPACK1" <length of both, 8 bytes each> --------------------------------- */
static std::string part_of_exe(int which)                /* 0 the list, 1 the package; "": this is not an installer */
{
    wchar_t p[MAX_PATH * 4]; GetModuleFileNameW(nullptr, p, MAX_PATH * 4); std::ifstream f(p, std::ios::binary); char e[24]; f.seekg(-24, std::ios::end); const uint64_t end = (uint64_t)f.tellg();
    if (!f.read(e, 24) || memcmp(e, "SYEPACK1", 8)) return {};
    uint64_t n[2]; memcpy(n, e + 8, 16); if (n[0] > (4u << 20) || n[1] > (256u << 20) || n[0] + n[1] > end) return {};
    std::string s((size_t)n[which], 0); f.seekg((std::streamoff)(end - n[1] - (which ? 0 : n[0]))); f.read(s.data(), (std::streamsize)s.size()); return f ? s : std::string();
}
static fs::path first_folder() { wchar_t w[MAX_PATH] = L"C:\\"; GetWindowsDirectoryW(w, MAX_PATH); return fs::path(w).root_path() / L"ScrapyardEngine"; }
std::string setup_info()
{
    static const std::string made = [] { const std::string l = part_of_exe(0); if (l.empty()) return std::string("null");
        try { return "{\"version\":" + jstr(parse(l).version) + ",\"folder\":" + setup_folder(first_folder()) + "}"; } catch (const std::exception&) { return std::string("null"); } }();
    return made;
}
/* The engine goes into <folder>\engine and the runtime beside it. Compilers and old tools want a short path in plain letters. */
std::string setup_folder(const fs::path& p)
{
    const std::string t = utf8(p.wstring()); std::error_code ec; std::string why; const fs::path in = p / L"engine";
    if (std::any_of(t.begin(), t.end(), [](char c) { return (unsigned char)c > 126 || strchr("%!&^;'", c); })) why = "Please choose a folder with English letters only in its path: the compilers cannot use this one.";
    else if (t.size() > 60) why = "Please choose a shorter path, for example C:\\ScrapyardEngine.";
    else if (t.find("OneDrive") != std::string::npos) why = "Please choose a folder outside OneDrive: it would upload about 30 GB.";
    else if (fs::exists(in / L".git", ec)) why = "That folder holds a copy made with git. Please choose another one.";
    else if (fs::exists(in, ec) && !fs::is_empty(in, ec) && !fs::exists(in / L"release.txt", ec)) why = "There is something else in that folder already. Please choose another one.";
    fs::path up = p; while (!up.empty() && !fs::exists(up, ec) && up != up.parent_path()) up = up.parent_path(); const auto room = fs::space(up, ec);
    if (why.empty() && ec) why = "That drive cannot be used."; const uint64_t gb = ec ? 0 : room.available >> 30;
    if (why.empty() && gb < 20) why = "There is not enough room on that drive: 20 GB are needed, " + std::to_string(gb) + " GB are free.";
    return "{\"path\":" + jstr(t) + ",\"free\":" + std::to_string(gb) + ",\"there\":" + (fs::exists(in / L"release.txt", ec) ? "true" : "false") + ",\"why\":" + jstr(why) + "}";
}
static void shortcut_to(const fs::path& exe)
{
    PWSTR d = nullptr; Microsoft::WRL::ComPtr<IShellLinkW> l; Microsoft::WRL::ComPtr<IPersistFile> f;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &d)) && SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&l))) && SUCCEEDED(l.As(&f))) {
        l->SetPath(exe.c_str()); l->SetWorkingDirectory(exe.parent_path().c_str()); f->Save((fs::path(d) / L"Scrapyard Engine.lnk").c_str(), TRUE); }
    CoTaskMemFree(d);
}
void setup_install(const fs::path& folder, bool shortcut)
{
    std::lock_guard l(s_one); const std::string raw = part_of_exe(0), zip = part_of_exe(1); if (raw.empty()) throw Error("This is not the installer.");
    const std::string no = setup_folder(folder); if (no.find("\"why\":\"\"") == std::string::npos) throw Error("That folder cannot be used. Please choose another one.");
    const Release r = parse(raw); if (zip.size() != r.bytes || sha256(zip) != r.sum) throw Error("The installer is damaged. Please download it again.");
    const fs::path to = folder / L"engine"; std::error_code ec; fs::create_directories(to, ec); if (ec) throw Error("Windows does not allow writing to that folder. Please choose another one.");
    if (const auto was = slurp(to / L"release.txt")) { std::string v; try { v = parse(*was).version; } catch (const Error&) {} if (newer(v, r.version)) throw Error("Version " + v + " is there already, which is newer than this installer (" + r.version + ")."); }
    set_root(to); update_recover(); fs::remove_all(dir() / L"new", ec); fs::create_directories(dir() / L"new"); write_whole(dir() / L"package.zip", zip); unpack(L"update\\package.zip", L"update\\new"); swap_in(r, raw);
    if (shortcut) shortcut_to(to / L"build" / L"ScrapyardEngine.exe");
}
}
