/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The player's account on our server (server/accounts.py) and whether the server is there.
 * The server is known by its certificate (SCRAPYARD_SERVER_CERT), not by a name: passwords and tokens are only written after
 * that was compared. Who is signed in is a token, kept in build\account.dat, readable for this user of Windows only; the page
 * never gets it, and it is in no settings file and no report. */
#include "backend.h"
#include "version.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <algorithm>
#include <fstream>
#include <mutex>
namespace fs = std::filesystem;
namespace backend {
static std::string s_host = SCRAPYARD_SERVER, s_cert = SCRAPYARD_SERVER_CERT; static int s_port = SCRAPYARD_ACCOUNT_PORT; static std::mutex s_token_lock;
void account_test(const std::string& host, int port, const std::string& cert) { s_host = host; s_port = port; s_cert = cert; }
static fs::path token_path() { return here() / L"account.dat"; }
static bool good_token(const std::string& t) { return t.size() == 64 && t.find_first_not_of("0123456789abcdef") == std::string::npos; }
static std::string token()
{
    std::lock_guard g(s_token_lock); auto f = slurp(token_path(), 1 << 16); if (!f || f->empty()) return {};
    DATA_BLOB in = { (DWORD)f->size(), (BYTE*)f->data() }, out = {}; if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};      /* another user's, or damaged: signed out */
    std::string t((char*)out.pbData, out.cbData); LocalFree(out.pbData); return good_token(t) ? t : std::string();
}
static void keep(const std::string& t)      /* "" = signed out */
{
    std::lock_guard g(s_token_lock); std::error_code ec; if (t.empty()) { fs::remove(token_path(), ec); return; }
    DATA_BLOB in = { (DWORD)t.size(), (BYTE*)t.data() }, out = {}; if (!CryptProtectData(&in, L"Scrapyard Engine", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) throw Error("Windows could not keep the sign-in.");
    const std::string s((char*)out.pbData, out.cbData); LocalFree(out.pbData); write_whole(token_path(), s);
}
bool account_tested() { return s_host != SCRAPYARD_SERVER; }
bool signed_in() { return !token().empty(); }

struct Answer { DWORD code = 0; std::string body, token; };
static Answer talk(const std::string& what, const std::string* send)
{
    const Error gone("The Scrapyard Engine server cannot be reached. Check your internet connection, or try again later.");
    struct H { HINTERNET h = nullptr; ~H() { if (h) WinHttpCloseHandle(h); } } s, c, r;
    s.h = WinHttpOpen(L"ScrapyardEngine", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0); if (!s.h) throw gone; WinHttpSetTimeouts(s.h, 8000, 8000, 10000, 15000);
    DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3; if (!WinHttpSetOption(s.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls)) { tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2; WinHttpSetOption(s.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls); }
    c.h = WinHttpConnect(s.h, wide(s_host).c_str(), (INTERNET_PORT)s_port, 0);
    r.h = c.h ? WinHttpOpenRequest(c.h, send ? L"POST" : L"GET", wide("/" + what).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr; if (!r.h) throw gone;
    DWORD off = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION, any = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;      /* no name and no authority: the certificate itself is compared below */
    if (!WinHttpSetOption(r.h, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off) || !WinHttpSetOption(r.h, WINHTTP_OPTION_SECURITY_FLAGS, &any, sizeof any)) throw gone;
    /* first the head alone, which holds nothing of the player's */
    const DWORD n = send ? (DWORD)send->size() : 0; if (!WinHttpSendRequest(r.h, send ? L"Content-Type: application/json" : nullptr, (DWORD)-1, nullptr, 0, n, 0)) throw gone;
    PCCERT_CONTEXT cert = nullptr; DWORD size = sizeof cert, wrote = 0; if (!WinHttpQueryOption(r.h, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &cert, &size) || !cert) throw gone;
    const std::string sum = sha256(std::string((char*)cert->pbCertEncoded, cert->cbCertEncoded)); CertFreeCertificateContext(cert);
    if (s_cert.size() != 64 || sum != s_cert) throw Error("This is not the Scrapyard Engine server: something between you and it answers instead. Nothing of yours was sent.");
    if (n && (!WinHttpWriteData(r.h, send->data(), n, &wrote) || wrote != n)) throw gone;
    if (!WinHttpReceiveResponse(r.h, nullptr)) throw gone;
    Answer a; size = sizeof a.code; WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &a.code, &size, nullptr);
    wchar_t t[80] = {}; size = sizeof t; if (WinHttpQueryHeaders(r.h, WINHTTP_QUERY_CUSTOM, L"X-Token", t, &size, nullptr)) a.token = utf8(t);
    for (char b[2048];;) { DWORD got = 0; if (!WinHttpReadData(r.h, b, sizeof b, &got)) throw gone; if (!got) break; a.body.append(b, got); if (a.body.size() > 262144) throw gone; }
    if (a.body.empty() || a.body[0] != '{' || a.body.back() != '}') throw gone;
    return a;
}
/* {"ok":{..}} or {"no":"<word>"}: the words are the server's, their sentences in ui/text.js */
std::string online(const std::string& what, const std::string& json)
{
    static const char* const free[] = { "name", "register", "login", "forgot", "recover" }, * const own[] = { "me", "logout", "change", "delete", "friends", "friend", "unfriend", "block", "unblock", "report", "admin", "challenge" }, * const either[] = { "rooms", "ranking", "weekly" };      /* either: the answer is a little different for who is signed in */
    if (what == "status") return "{\"ok\":" + talk(what, nullptr).body + "}";
    const bool both = std::any_of(std::begin(either), std::end(either), [&](auto* k) { return what == k; }), mine = both ? signed_in() : std::any_of(std::begin(own), std::end(own), [&](auto* k) { return what == k; });
    if (!mine && !both && std::none_of(std::begin(free), std::end(free), [&](auto* k) { return what == k; })) throw Error("Unknown command");
    if (json.size() < 2 || json.front() != '{' || json.back() != '}' || json.size() > 3000) throw Error("Unknown command");
    std::string body = json; const std::string t = mine ? token() : std::string();
    if (mine) { if (t.empty()) return "{\"no\":\"signed_out\"}"; body = "{\"token\":\"" + t + "\"" + (json == "{}" ? "" : ",") + json.substr(1); }
    Answer a;
    if (what == "logout") { keep(""); try { talk(what, &body); } catch (const Error&) {} return "{\"ok\":{}}"; }      /* signed out here in any case */
    a = talk(what, &body);
    if (a.code != 200) { if (mine && a.code == 401 && token() == t) keep(""); const size_t i = a.body.find("\"error\": \""), e = i == std::string::npos ? i : a.body.find('"', i + 10); return "{\"no\":" + jstr(e == std::string::npos ? "server" : a.body.substr(i + 10, e - i - 10)) + "}"; }
    if (what == "register" || what == "login" || what == "recover") { if (!good_token(a.token)) throw Error("The server gave a strange answer."); keep(a.token); }
    if (what == "delete") keep("");
    return "{\"ok\":" + a.body + "}";
}
/* For one start of the game: the word by which the room server knows that the name is this player's. "" = not signed in, or no answer. */
std::string online_ticket()
{
    const std::string t = token(); if (t.empty()) return {};
    const std::string body = "{\"token\":\"" + t + "\"}";
    try { const Answer a = talk("ticket", &body); if (a.code == 200 && a.token.size() == 32 && a.token.find_first_not_of("0123456789abcdef") == std::string::npos) return a.token; if (a.code == 401 && token() == t) keep(""); } catch (const Error&) {}
    return {};
}
/* What the game wrote into online.txt (src/online_go.cpp) goes to the ranking, each line once; how far that has got stands in online.sent. An older line than
 * a quarter of an hour is let go: a match counts only when two players tell of it at about the same time. */
void online_results()
{
    static std::mutex one; std::unique_lock g(one, std::try_to_lock); if (!g) return;
    std::error_code ec; const fs::path from = here() / L"online.txt", mark = here() / L"online.sent"; const auto size = fs::file_size(from, ec); if (ec) return;
    size_t at = 0; if (const auto m = slurp(mark, 64)) at = (size_t)strtoull(m->c_str(), nullptr, 10); if (at > size) at = 0; if (at == size) return;
    std::ifstream f(from, std::ios::binary); f.seekg((std::streamoff)at); const std::string t = token();
    for (std::string l; std::getline(f, l) && !f.eof();) {
        at += l.size() + 1; char map[24], table[560]; int mode, y, mo, d, h, mi, s; SYSTEMTIME st = {}; FILETIME ft, now, utc;
        if (!t.empty() && sscanf(l.c_str(), "%4d-%2d-%2d %2d:%2d:%2d|%23[a-z]|%d|%559[A-Za-z0-9_:;-]", &y, &mo, &d, &h, &mi, &s, map, &mode, table) == 9 && mode == 0) {      /* death matches: the title's other modes count something else than kills */
            st.wYear = (WORD)y; st.wMonth = (WORD)mo; st.wDay = (WORD)d; st.wHour = (WORD)h; st.wMinute = (WORD)mi; st.wSecond = (WORD)s; GetSystemTimeAsFileTime(&now);
            const auto n = [](const FILETIME& x) { return (int64_t)((uint64_t)x.dwHighDateTime << 32 | x.dwLowDateTime); };
            if (SystemTimeToFileTime(&st, &ft) && LocalFileTimeToFileTime(&ft, &utc) && n(now) - n(utc) < 9000000000ll) {
                const std::string body = "{\"token\":\"" + t + "\",\"map\":\"" + map + "\",\"mode\":\"0\",\"table\":\"" + table + "\"}"; const Answer a = talk("result", &body); if (a.code == 429) return; } }      /* no server: Error, and again later */
        write_whole(mark, std::to_string(at)); }
}
/* scrapyard://join/<name>: a click on it opens this launcher. For this user of Windows only; off takes it away again. */
void invitations(bool on)
{
    const wchar_t* const key = L"Software\\Classes\\scrapyard"; if (!on) { RegDeleteTreeW(HKEY_CURRENT_USER, key); return; }
    wchar_t exe[MAX_PATH * 4]; const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH * 4); if (!n || n >= MAX_PATH * 4) return; const std::wstring run = L"\"" + std::wstring(exe) + L"\" /join \"%1\"", name = L"URL:Scrapyard Engine", none;
    const auto put = [&](const std::wstring& sub, const wchar_t* what, const std::wstring& v) { return RegSetKeyValueW(HKEY_CURRENT_USER, (key + sub).c_str(), what, REG_SZ, v.c_str(), (DWORD)(v.size() + 1) * sizeof(wchar_t)) == ERROR_SUCCESS; };
    if (!put(L"", nullptr, name) || !put(L"", L"URL Protocol", none) || !put(L"\\shell\\open\\command", nullptr, run)) throw Error("Windows did not take the link for invitations.");
}
/* The name in an invitation, "" = that is none. Anybody can write such a link. */
std::string invited(const std::string& link)
{
    std::string n = link; const std::string head = "scrapyard://join/"; if (n.rfind(head, 0) == 0) n = n.substr(head.size()); while (!n.empty() && (n.back() == '/' || n.back() == ' ')) n.pop_back();
    const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }; if (n.size() < 3 || n.size() > 16 || !letter(n[0])) return {};
    return std::all_of(n.begin(), n.end(), [&](char c) { return letter(c) || (c >= '0' && c <= '9') || c == '_' || c == '-'; }) ? n : std::string();
}
}
