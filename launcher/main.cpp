/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Scrapyard Engine launcher: one window with the pages of launcher/ui (inside the exe) in Windows' own web view.
 * A page asks with "id \x1f command \x1f arguments"; the answer is {"id":..,"ok":..} or {"id":..,"error":".."}.
 * SCRAPYARD_LAUNCHER_DEV=<folder>: take the pages from there instead and allow the developer tools. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wrl.h>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "WebView2.h"
#include "backend.h"
#include "version.h"
#include "own_bar.h"
using namespace Microsoft::WRL;
namespace fs = std::filesystem;

static const wchar_t TITLE[] = L"Scrapyard Engine", CLASS[] = L"ScrapyardEngineLauncher", HOST[] = L"https://launcher.scrapyard.invalid/";
enum { WM_ANSWER = WM_APP + 1, WM_SHOWUP, WM_AGAIN, WM_PICTURE };
static HWND s_wnd; static ComPtr<ICoreWebView2Environment> s_env; static ComPtr<ICoreWebView2Controller> s_ctl; static ComPtr<ICoreWebView2> s_web;
static std::wstring s_dev; static bool s_game_on;

static void say(const wchar_t* t) { MessageBoxW(s_wnd, t, TITLE, MB_ICONERROR); }

/* ---- the pages ------------------------------------------------------------------------------------------------------- */
static bool page_file(std::wstring name, std::vector<char>& out)
{
    if (name.empty()) name = L"index.html";
    if (name.find(L"..") != std::wstring::npos || name.find_first_of(L"\\/:") != std::wstring::npos) return false;
    if (name == L"lang.js") { const std::string l = backend::language(); if (l == "en") { out.clear(); return true; } name = L"lang_" + wide(l) + L".js"; }      /* the words of the language wanted; English is in text.js */
    if (!s_dev.empty()) { std::ifstream f(fs::path(s_dev) / name, std::ios::binary); if (!f) return false; out.assign(std::istreambuf_iterator<char>(f), {}); return true; }
    HRSRC r = FindResourceW(nullptr, name.c_str(), RT_RCDATA); if (!r) return false;
    const char* p = (const char*)LockResource(LoadResource(nullptr, r)); out.assign(p, p + SizeofResource(nullptr, r)); return true;
}
static const wchar_t* type_of(const std::wstring& n)
{
    auto is = [&](const wchar_t* e) { const size_t k = wcslen(e); return n.size() >= k && !n.compare(n.size() - k, k, e); };
    return is(L".css") ? L"text/css" : is(L".js") ? L"text/javascript" : is(L".webp") ? L"image/webp" : is(L".jpg") ? L"image/jpeg" : is(L".png") ? L"image/png" : is(L".woff2") ? L"font/woff2" : L"text/html; charset=utf-8";
}
struct Asked { ComPtr<ICoreWebView2WebResourceRequestedEventArgs> args; ComPtr<ICoreWebView2Deferral> later; std::wstring name; std::vector<char> data; bool ok = false; };
static void hand_out(ICoreWebView2WebResourceRequestedEventArgs* a, const std::wstring& n, const std::vector<char>& d, bool ok)
{
    ComPtr<IStream> s; s.Attach(SHCreateMemStream((const BYTE*)d.data(), (UINT)d.size())); ComPtr<ICoreWebView2WebResourceResponse> r;
    s_env->CreateWebResourceResponse(ok ? s.Get() : nullptr, ok ? 200 : 404, ok ? L"OK" : L"Not found", (std::wstring(L"Content-Type: ") + type_of(n) + L"\r\nCache-Control: no-store").c_str(), &r); a->put_Response(r.Get());
}
static HRESULT on_request(ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* a)
{
    ComPtr<ICoreWebView2WebResourceRequest> q; a->get_Request(&q); LPWSTR u = nullptr; q->get_Uri(&u); std::wstring url = u ? u : L""; CoTaskMemFree(u);
    std::vector<char> d; std::wstring n; bool ok = false;
    if (!url.compare(0, wcslen(HOST), HOST)) { n = url.substr(wcslen(HOST)); n = n.substr(0, n.find_first_of(L"?#"));
        if (!n.compare(0, 5, L"plan/")) {      /* it may have to be drawn first: beside the window, which goes on */
            Asked* w = new Asked; w->args = a; w->name = n; if (SUCCEEDED(a->GetDeferral(&w->later))) { std::thread([w] { w->ok = backend::plan_file(w->name.substr(5), w->data); if (!PostMessageW(s_wnd, WM_PICTURE, 0, (LPARAM)w)) {} }).detach(); return S_OK; }
            delete w; ok = backend::plan_file(n.substr(5), d); }
        else ok = !n.compare(0, 7, L"trophy/") ? backend::trophy_file(n.substr(7), d) : page_file(n, d); }
    hand_out(a, n, d, ok); return S_OK;
}

/* Windows' own dialogs, in the language of the pages: they hand over the words (text.js, SAID.dialogs), in pairs */
static std::mutex s_words_lock; static std::map<std::wstring, std::wstring> s_words;
static std::wstring in_words(const wchar_t* t) { std::lock_guard l(s_words_lock); const auto i = s_words.find(t); return i == s_words.end() ? t : i->second; }

/* ---- what the pages ask for --------------------------------------------------------------------------------------------- */
static std::vector<std::string> split(const std::string& s)
{
    std::vector<std::string> v(1); for (char c : s) if (c == '\x1f') v.emplace_back(); else v.back() += c; return v;
}
static fs::path pick(bool folder, const wchar_t* title, const wchar_t* kind = L"Disc image (*.iso)", const wchar_t* ends = L"*.iso")   /* empty: cancelled */
{
    ComPtr<IFileOpenDialog> d; if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) throw Error("Windows could not open the file dialog.");
    DWORD o = 0; d->GetOptions(&o); d->SetOptions(o | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST)); d->SetTitle(in_words(title).c_str());
    const std::wstring k = in_words(kind); const COMDLG_FILTERSPEC iso[] = { { k.c_str(), ends } }; if (!folder) d->SetFileTypes(1, iso);
    ComPtr<IShellItem> i; LPWSTR p = nullptr;
    if (FAILED(d->Show(s_wnd)) || FAILED(d->GetResult(&i)) || FAILED(i->GetDisplayName(SIGDN_FILESYSPATH, &p))) return {};
    fs::path r = p; CoTaskMemFree(p); return r;
}
static fs::path pick_new(const wchar_t* title, const std::wstring& name, const wchar_t* kind, const wchar_t* ends)     /* where to write a file */
{
    ComPtr<IFileSaveDialog> d; if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) throw Error("Windows could not open the file dialog.");
    DWORD o = 0; d->GetOptions(&o); d->SetOptions(o | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT); d->SetTitle(in_words(title).c_str()); const std::wstring k = in_words(kind); const COMDLG_FILTERSPEC t[] = { { k.c_str(), ends } }; d->SetFileTypes(1, t); d->SetDefaultExtension(ends + 2); d->SetFileName(name.c_str());
    ComPtr<IShellItem> i; LPWSTR p = nullptr; if (FAILED(d->Show(s_wnd)) || FAILED(d->GetResult(&i)) || FAILED(i->GetDisplayName(SIGDN_FILESYSPATH, &p))) return {};
    fs::path r = p; CoTaskMemFree(p); return r;
}
static void copy_text(const std::string& s)
{
    const std::wstring w = wide(s); const size_t n = (w.size() + 1) * sizeof(wchar_t); bool open = false; for (int i = 0; i < 10 && !(open = OpenClipboard(s_wnd)); i++) Sleep(20);      /* another program may hold it for a moment */
    if (!open) throw Error("The clipboard is in use by another program."); EmptyClipboard(); HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n); if (g) { memcpy(GlobalLock(g), w.c_str(), n); GlobalUnlock(g); if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g); } CloseClipboard();
}
/* The file itself, as if it had been copied in Explorer: it can be pasted into a chat, a mail or a folder. */
static void copy_file(const fs::path& p)
{
    const std::wstring w = p.wstring(); const size_t n = sizeof(DROPFILES) + (w.size() + 2) * sizeof(wchar_t); HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, n); if (!g) throw Error("Not enough memory.");
    DROPFILES* d = (DROPFILES*)GlobalLock(g); d->pFiles = sizeof(DROPFILES); d->fWide = TRUE; memcpy(d + 1, w.c_str(), w.size() * sizeof(wchar_t)); GlobalUnlock(g);
    bool open = false; for (int i = 0; i < 10 && !(open = OpenClipboard(s_wnd)); i++) Sleep(20); if (!open) { GlobalFree(g); throw Error("The clipboard is in use by another program."); }
    EmptyClipboard(); const bool ok = SetClipboardData(CF_HDROP, g) != nullptr; CloseClipboard(); if (!ok) { GlobalFree(g); throw Error("The file could not be copied."); }
}
static std::mutex s_join_lock; static std::string s_join;      /* a player whose room was clicked on in an invitation */
static std::string run(const std::vector<std::string>& a)
{
    const std::string& c = a[1]; auto arg = [&](size_t i) { return a.size() > i + 2 ? a[i + 2] : std::string(); }; auto number = [&](size_t i) { return atoi(arg(i).c_str()); };
    auto given = [&](size_t i) { return !s_dev.empty() && a.size() > i + 2; };     /* tests name the file instead of clicking through the dialog */
    if (c == "state") return backend::state();
    if (c == "words") { std::lock_guard l(s_words_lock); s_words.clear(); for (size_t i = 2; i + 1 < a.size(); i += 2) s_words[wide(a[i])] = wide(a[i + 1]); return "true"; }
    if (c == "set") return backend::set(arg(0), arg(1));
    if (c == "play") return backend::play();
    if (c == "saves") return backend::saves();
    if (c == "trophies") return backend::trophies();
    if (c == "records") return backend::records();
    if (c == "save_keep") return backend::save_keep(arg(0));
    if (c == "save_use") return backend::save_use(arg(0));
    if (c == "save_story") return backend::save_story(number(0), number(1));
    if (c == "save_unlock") return backend::save_unlock();
    if (c == "save_undo") return backend::save_undo();
    if (c == "save_import") { const fs::path p = given(0) ? fs::path(wide(arg(0))) : pick(true, L"Choose the folder of a save (BCES01400-FIXED-)"); return p.empty() ? "null" : backend::save_import(p); }
    if (c == "bench") return backend::bench();
    if (c == "bench_start") return backend::bench_start();
    if (c == "bench_plan") return backend::bench_plans(arg(0), atof(arg(1).c_str()));
    if (c == "bench_apply") return backend::bench_apply(arg(0), atof(arg(1).c_str()), arg(2));
    if (c == "bench_words") return jstr(backend::bench_words(arg(0)));
    if (c == "bench_copy") { copy_text(backend::bench_words(arg(0))); return "true"; }
    if (c == "bench_save") { const std::string t = backend::bench_words(arg(0)); const fs::path p = given(1) ? fs::path(wide(arg(1))) : pick_new(L"Save the result", L"benchmark-" + wide(arg(0)) + L".txt", L"Text (*.txt)", L"*.txt"); if (p.empty()) return "null"; backend::write_whole(p, t); return "true"; }
    if (c == "bench_delete") return backend::bench_delete(arg(0));
    if (c == "profiles") return backend::profiles();
    if (c == "profile_save") return backend::profile_save(arg(0), arg(1) == "over");
    if (c == "profile_rename") return backend::profile_rename(arg(0), arg(1));
    if (c == "profile_delete") return backend::profile_delete(arg(0));
    if (c == "profile_text") return backend::profile_text(arg(0));
    if (c == "profile_look") return backend::profile_look(arg(0));
    if (c == "profile_add") return backend::profile_add(arg(0));
    if (c == "profile_use") return backend::profile_use(arg(0), arg(1));
    if (c == "profile_export") { const fs::path p = given(1) ? fs::path(wide(arg(1))) : pick_new(L"Save the profile", wide(arg(0)) + L".syprofile", L"Profile of settings (*.syprofile)", L"*.syprofile"); if (p.empty()) return "null"; backend::profile_export(arg(0), p); return "true"; }
    if (c == "profile_file") { const fs::path p = given(0) ? fs::path(wide(arg(0))) : pick(false, L"Choose a profile", L"Profile of settings (*.syprofile)", L"*.syprofile"); return p.empty() ? "null" : backend::profile_file(p); }
    if (c == "crosshairs") return backend::crosshairs();
    if (c == "crosshair_save") return backend::crosshair_save(arg(0), arg(1), arg(2) == "new");
    if (c == "crosshair_delete") return backend::crosshair_delete(arg(0));
    if (c == "arenas") return backend::arenas();
    if (c == "arena_save") return backend::arena_save(arg(0), arg(1), arg(2) == "new");
    if (c == "arena_edit") return backend::arena_edit(arg(0));
    if (c == "arena_plan") return backend::arena_plan(arg(0));
    if (c == "arena_places") return backend::arena_places(arg(0));
    if (c == "arena_delete") return backend::arena_delete(arg(0));
    if (c == "arena_import") { const fs::path p = given(0) ? fs::path(wide(arg(0))) : pick(false, L"Choose a design", L"Arena design (*.arena)", L"*.arena"); return p.empty() ? "null" : backend::arena_import(p); }
    if (c == "arena_export") { const fs::path p = given(1) ? fs::path(wide(arg(1))) : pick_new(L"Save the design", wide(arg(0)) + L".arena", L"Arena design (*.arena)", L"*.arena"); if (p.empty()) return "null"; backend::arena_export(arg(0), p); return "true"; }
    if (c == "replays") return backend::replays();
    if (c == "replay_play") return backend::replay_play(arg(0), arg(1) == "1");
    if (c == "replay_keep") return backend::replay_keep(arg(0));
    if (c == "replay_rename") return backend::replay_rename(arg(0), arg(1));
    if (c == "replay_delete") return backend::replay_delete(arg(0), arg(1) == "1");
    if (c == "replay_copy") { copy_file(backend::replay_path(arg(0), arg(1) == "1")); return "true"; }
    if (c == "replay_export") { const fs::path from = backend::replay_path(arg(0), arg(1) == "1"), to = given(2) ? fs::path(wide(arg(2))) : pick_new(L"Save the replay", from.filename().wstring(), L"Replay (*.syreplay)", L"*.syreplay"); if (to.empty()) return "null"; std::error_code ec; if (fs::equivalent(from, to, ec)) return "true"; ec.clear(); fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec); if (ec) throw Error("The replay could not be saved there."); return "true"; }
    if (c == "replay_import") { const fs::path p = given(0) ? fs::path(wide(arg(0))) : pick(false, L"Choose a replay", L"Replay (*.syreplay)", L"*.syreplay"); return p.empty() ? "null" : backend::replay_import(p); }
    if (c == "mods") return backend::mods();
    if (c == "mod_delete") return backend::mod_delete(arg(0));
    if (c == "mod_install") { const fs::path p = given(0) ? fs::path(wide(arg(0))) : pick(false, L"Choose a mod", L"Mod (*.zip)", L"*.zip"); return p.empty() ? "null" : backend::mod_install(p); }
    if (c == "online") return backend::online(arg(0), arg(1));
    if (c == "online_play") return backend::online_play(arg(0));
    if (c == "pings") return backend::pings(arg(0));
    if (c == "invitations") { if (s_dev.empty()) backend::invitations(arg(0) == "1"); return "true"; }
    if (c == "invited") { std::lock_guard g(s_join_lock); const std::string n = s_join; s_join.clear(); return jstr(n); }
    if (c == "copy") { copy_text(arg(0)); return "true"; }
    if (c == "report") return backend::report(arg(0));
    if (c == "made_report") return backend::made_report();
    if (c == "report_copy") { copy_file(backend::report_path(arg(0))); return "true"; }
    if (c == "report_show") { const fs::path p = backend::report_path(arg(0)); if ((INT_PTR)ShellExecuteW(s_wnd, nullptr, L"explorer.exe", (L"/select,\"" + p.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL) <= 32) throw Error("Windows could not open it."); return "true"; }
    if (c == "discord") { if ((INT_PTR)ShellExecuteW(s_wnd, L"open", L"https://discord.gg/f2k4etQpSM", nullptr, nullptr, SW_SHOWNORMAL) <= 32) throw Error("Windows could not open it."); return "true"; }
    if (c == "test_crash" && !s_dev.empty()) *(volatile int*)16 = 1;
    if (c == "setup_folder") { const fs::path p = given(0) ? fs::path(wide(arg(0))) : pick(true, L"Choose a folder for Scrapyard Engine"); return p.empty() ? "null" : backend::setup_folder(!given(0) && _wcsicmp(p.filename().c_str(), L"ScrapyardEngine") ? p / L"ScrapyardEngine" : p); }
    if (c == "setup_install") { backend::setup_install(wide(arg(0)), arg(1) == "1"); PostMessageW(s_wnd, WM_AGAIN, 0, 0); return "true"; }
    if (c == "update_check") return backend::update_check();
    if (c == "update_install") { backend::update_install(); PostMessageW(s_wnd, WM_AGAIN, 0, 0); return "true"; }
    if (c == "verify") return backend::verify();
    if (c == "choose") { const fs::path p = given(1) ? fs::path(wide(arg(1))) : pick(arg(0) != "iso", arg(0) == "iso" ? L"Choose your disc image" : L"Choose the folder that contains PS3_GAME"); return p.empty() ? "null" : backend::check_copy(p); }
    if (c == "choose_eboot") { const fs::path p = given(0) ? fs::path(wide(arg(0))) : pick(false, L"Choose the decrypted EBOOT.elf", L"Game program (*.elf)", L"*.elf"); return p.empty() ? "null" : backend::check_eboot(p); }
    if (c == "tools") return backend::tools();
    if (c == "install") { backend::install(arg(0)); return "true"; }
    if (c == "shaders_ready") return backend::shaders_ready();
    if (c == "job") { backend::job_start(arg(0), a.size() > 3 ? std::vector<std::string>(a.begin() + 3, a.end()) : std::vector<std::string>()); return "true"; }
    if (c == "job_stop") { backend::job_stop(); return "true"; }
    if (c == "open") {
        const fs::path p = backend::place(arg(0)); if (!fs::exists(p)) throw Error("There is nothing there yet.");
        const std::wstring v = p.wstring(); if ((INT_PTR)ShellExecuteW(s_wnd, L"open", fs::is_directory(p) ? v.c_str() : L"notepad.exe", fs::is_directory(p) ? nullptr : (L"\"" + v + L"\"").c_str(), nullptr, SW_SHOWNORMAL) <= 32) throw Error("Windows could not open it.");
        return "true"; }
    throw Error("Unknown command");
}
static void send(const std::string& json) { if (s_web) s_web->PostWebMessageAsJson(wide(json).c_str()); }
static HRESULT on_message(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* e)
{
    LPWSTR src = nullptr, t = nullptr; e->get_Source(&src); const bool ours = src && !wcsncmp(src, HOST, wcslen(HOST)); CoTaskMemFree(src);
    if (!ours || FAILED(e->TryGetWebMessageAsString(&t))) return S_OK;
    auto a = split(utf8(t)); CoTaskMemFree(t); if (a.size() < 2) return S_OK;
    /* on a thread of its own: the window goes on while files are read or a dialog is open */
    std::thread([a] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); std::string o = "{\"id\":" + std::to_string(atoi(a[0].c_str()));
        try { o += ",\"ok\":" + run(a) + "}"; } catch (const std::exception& x) { o += ",\"error\":" + jstr(x.what()) + "}"; }
        CoUninitialize(); if (!PostMessageW(s_wnd, WM_ANSWER, 0, (LPARAM) new std::string(o))) {} }).detach();
    return S_OK;
}

/* ---- the web view ------------------------------------------------------------------------------------------------------------ */
static void fit() { if (s_ctl) s_ctl->put_Bounds(own_bar::page(s_wnd)); if (own_bar::on) InvalidateRect(s_wnd, nullptr, FALSE); }
static void no_window(const wchar_t* why);
static HRESULT on_view(HRESULT hr, ICoreWebView2Controller* c)
{
    if (FAILED(hr) || !c) { no_window(L"The window's web view did not start."); PostQuitMessage(1); return S_OK; }
    s_ctl = c; s_ctl->get_CoreWebView2(&s_web);
    ComPtr<ICoreWebView2Controller2> c2; if (SUCCEEDED(s_ctl.As(&c2))) c2->put_DefaultBackgroundColor({ 255, 233, 229, 223 });
    ComPtr<ICoreWebView2Settings> s; s_web->get_Settings(&s); const BOOL dev = !s_dev.empty();
    s->put_AreDevToolsEnabled(dev); s->put_AreDefaultContextMenusEnabled(dev); s->put_IsStatusBarEnabled(FALSE); s->put_IsZoomControlEnabled(FALSE); s->put_AreDefaultScriptDialogsEnabled(FALSE); s->put_AreHostObjectsAllowed(FALSE);
    ComPtr<ICoreWebView2Settings3> s3; if (SUCCEEDED(s.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(dev);
    EventRegistrationToken t;
    s_web->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    s_web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(on_request).Get(), &t);
    s_web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(on_message).Get(), &t);
    s_web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>([](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) {
        LPWSTR u = nullptr; a->get_Uri(&u); if (!u || wcsncmp(u, HOST, wcslen(HOST))) a->put_Cancel(TRUE); CoTaskMemFree(u); return S_OK; }).Get(), &t);
    s_web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) { return a->put_Handled(TRUE); }).Get(), &t);
    s_web->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>([](ICoreWebView2* w, ICoreWebView2ProcessFailedEventArgs* a) {
        COREWEBVIEW2_PROCESS_FAILED_KIND k; a->get_ProcessFailedKind(&k); if (k == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) w->Reload(); return S_OK; }).Get(), &t);
    fit(); s_web->Navigate((std::wstring(HOST) + L"index.html").c_str()); SetTimer(s_wnd, 1, 500, nullptr);
    s_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    return S_OK;
}

/* This program itself: where it crashed is written down, and at the next start the player gets a report (backend::look_back). */
static LONG WINAPI on_crash(EXCEPTION_POINTERS* e) { char b[40]; snprintf(b, sizeof b, "crash 0x%08lX", e->ExceptionRecord->ExceptionCode); backend::crashed(b, e->ExceptionRecord->ExceptionAddress); return EXCEPTION_EXECUTE_HANDLER; }
static void no_window(const wchar_t* why)      /* no page can say it: made at once */
{
    std::wstring t = why; try { const std::string f = backend::report("(This report was made by itself.) " + utf8(why)); t += L"\n\nThe report is ready, nothing was sent:\n" + (backend::root() / L"reports" / wide(f.substr(1, f.size() - 2))).wstring() + L"\n\nPlease put it into bug-tracker on our Discord: discord.gg/f2k4etQpSM"; } catch (const std::exception&) {} say(t.c_str());
}
/* The game starts: out of its way. The game is over: back again, with how it ended. */
static void watch_game()
{
    static unsigned long long since; unsigned long code = 0; const bool on = backend::running(&code);
    if (on && s_game_on && GetTickCount64() - since < 130000) { static unsigned long long asked; if (GetTickCount64() - asked > 5000) { asked = GetTickCount64(); std::thread([ms = GetTickCount64() - since] { backend::game_goes_on(ms); }).detach(); } }
    if (on == s_game_on) return;
    s_game_on = on; since = GetTickCount64(); if (!on) std::thread([code] { backend::game_over(code); }).detach(); send("{\"event\":\"game\",\"running\":" + std::string(on ? "true" : "false") + ",\"code\":" + std::to_string(code) + "}");
    if (on && s_dev.empty()) ShowWindow(s_wnd, SW_SHOWMINNOACTIVE); else if (IsIconic(s_wnd)) ShowWindow(s_wnd, SW_RESTORE);
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (LRESULT r; own_bar::message(h, m, w, l, TITLE, r)) return r;
    switch (m) {
    case WM_SIZE: if (s_ctl) s_ctl->put_IsVisible(w != SIZE_MINIMIZED); if (w != SIZE_MINIMIZED) fit(); return 0;
    case WM_MOVE: if (s_ctl) s_ctl->NotifyParentWindowPositionChanged(); return 0;
    case WM_SETFOCUS: if (s_ctl) s_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC); return 0;
    case WM_DPICHANGED: { const RECT* r = (RECT*)l; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_GETMINMAXINFO: { const int d = (int)GetDpiForWindow(h); ((MINMAXINFO*)l)->ptMinTrackSize = { MulDiv(1000, d, 96), MulDiv(600, d, 96) }; return 0; }
    case WM_COPYDATA: { const COPYDATASTRUCT* d = (COPYDATASTRUCT*)l; if (!d || d->dwData != 0x4A4F494E || d->cbData > 200) return 0;
        const std::string n = backend::invited(std::string((const char*)d->lpData, d->cbData)); if (n.empty()) return 0; { std::lock_guard g(s_join_lock); s_join = n; } send("{\"event\":\"invited\"}"); return TRUE; }
    case WM_TIMER: { static int beat; if (++beat % 4 == 0 && backend::trophy_news()) send("{\"event\":\"trophies\"}"); }
        if (static int turn; ++turn % 20 == 0) std::thread([] { try { backend::online_results(); } catch (const std::exception&) {} }).detach();
        watch_game(); if (backend::report_waiting()) { if (IsIconic(s_wnd)) ShowWindow(s_wnd, SW_RESTORE); send("{\"event\":\"report\"}"); } if (backend::bench_news()) send("{\"event\":\"bench\"}"); if (backend::job_news()) send("{\"event\":\"job\",\"job\":" + backend::job() + "}"); return 0;
    case WM_ANSWER: { std::string* s = (std::string*)l; send(*s); delete s; return 0; }
    case WM_PICTURE: { Asked* p = (Asked*)l; if (s_env) { hand_out(p->args.Get(), p->name, p->data, p->ok); p->later->Complete(); } delete p; return 0; }
    case WM_SHOWUP: if (IsIconic(h)) ShowWindow(h, SW_RESTORE); SetForegroundWindow(h); return 0;
    case WM_AGAIN: {       /* the new launcher waits for this one to end */
        wchar_t p[MAX_PATH * 4]; GetModuleFileNameW(nullptr, p, MAX_PATH * 4); fs::path exe = backend::root() / L"build" / L"ScrapyardEngine.exe"; if (!fs::exists(exe)) exe = p;
        std::wstring cmd = L"\"" + exe.wstring() + L"\" /after " + std::to_wstring(GetCurrentProcessId()); STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi;
        if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { AllowSetForegroundWindow(pi.dwProcessId); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); DestroyWindow(h); } else say(in_words(L"The update is in place. Please start the launcher again.").c_str());
        return 0; }
    case WM_DISPLAYCHANGE: send("{\"event\":\"screens\"}"); break;      /* one was plugged in or taken away */
    case WM_ERASEBKGND: { RECT r; GetClientRect(h, &r); HBRUSH b = CreateSolidBrush(RGB(233, 229, 223)); FillRect((HDC)w, &r, b); DeleteObject(b); return 1; }
    case WM_CLOSE: if (backend::working() && MessageBoxW(h, in_words(L"The work that is running will be stopped. It goes on from there the next time.\n\nClose the launcher?").c_str(), TITLE, MB_OKCANCEL | MB_ICONQUESTION) != IDOK) return 0; break;
    case WM_DESTROY: if (s_ctl) s_ctl->Close(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* --prepare --game=<image or folder> [--rpcs3] [--eboot=<EBOOT.elf>] [--dlss --accept-nvidia-license] [--fsr] [--xess]: sets the game up;  --play: starts it and
 * waits for its end (with --launcher, a choice in another launcher's settings: opens our window instead). Both without a window and without a question; what they say goes to whoever started this program. */
static int without_window(int& code)
{
    int n = 0; LPWSTR* a = CommandLineToArgvW(GetCommandLineW(), &n); bool prepare = false, play = false, agreed = false, window = false; std::string game, eboot; std::vector<std::string> more;
    for (int i = 1; a && i < n; i++) { const std::wstring v = a[i];
        if (v == L"--prepare") prepare = true; else if (v == L"--launcher") window = true; else if (v == L"--play") play = true; else if (!v.compare(0, 7, L"--game=")) game = utf8(v.substr(7)); else if (!v.compare(0, 8, L"--eboot=")) eboot = utf8(v.substr(8));
        else if (v == L"--accept-nvidia-license") agreed = true; else if (v == L"--rpcs3" || v == L"--dlss" || v == L"--fsr" || v == L"--xess") more.push_back(utf8(v.substr(2))); }
    LocalFree(a); if (!prepare && (!play || window)) return 0;
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE); auto say = [&](const std::string& s) { DWORD w; const std::string l = s + "\n"; if (out && out != INVALID_HANDLE_VALUE) WriteFile(out, l.data(), (DWORD)l.size(), &w, nullptr); };
    backend::init(); if (!agreed && std::erase(more, "dlss")) say("DLSS was left out: NVIDIA's licence was not accepted.");
    code = prepare ? backend::prepare(game, eboot, more, say) : backend::play_and_wait(say); return 1;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR line, int)
{
    if (int code = 0; without_window(code)) ExitProcess((UINT)code);
    if (!wcsncmp(line, L"/after ", 7)) if (HANDLE old = OpenProcess(SYNCHRONIZE, FALSE, wcstoul(line + 7, nullptr, 10))) { WaitForSingleObject(old, 15000); CloseHandle(old); }
    std::string join; if (!wcsncmp(line, L"/join ", 6)) { std::wstring l = line + 6; std::erase(l, L'"'); join = l.size() < 200 ? backend::invited(utf8(l)) : ""; }
    { wchar_t d[1024]; const DWORD n = GetEnvironmentVariableW(L"SCRAPYARD_LAUNCHER_DEV", d, 1024); if (n && n < 1024) s_dev = d; }
    CreateMutexW(nullptr, TRUE, L"ScrapyardEngineLauncher");
    if (s_dev.empty() && GetLastError() == ERROR_ALREADY_EXISTS) {      /* one window; the pages being tried may stand beside it */ if (HWND h = FindWindowW(CLASS, nullptr)) { DWORD p; GetWindowThreadProcessId(h, &p); AllowSetForegroundWindow(p); PostMessageW(h, WM_SHOWUP, 0, 0); if (!join.empty()) { COPYDATASTRUCT d = { 0x4A4F494E, (DWORD)join.size(), join.data() }; DWORD_PTR r; SendMessageTimeoutW(h, WM_COPYDATA, 0, (LPARAM)&d, SMTO_ABORTIFHUNG, 3000, &r); } } return 0; }
    s_join = join; if (FAILED(OleInitialize(nullptr))) return 1;
    SetCurrentProcessExplicitAppUserModelID(L"ScrapyardEngine.Launcher");
    backend::init(); if (backend::setup_info() == "null") { SetUnhandledExceptionFilter(on_crash); std::set_terminate([] { backend::crashed("terminate", nullptr); TerminateProcess(GetCurrentProcess(), 3); }); std::thread([] { try { backend::look_back(); } catch (const std::exception&) {} }).detach(); }
    if (!s_dev.empty()) { wchar_t t[256]; const DWORD n = GetEnvironmentVariableW(L"SCRAPYARD_ACCOUNT_TEST", t, 256); if (n && n < 256) { const std::string v = utf8(t); const size_t a = v.find(' '), b = v.rfind(' '); if (a != b) backend::account_test(v.substr(0, a), atoi(v.c_str() + a), v.substr(b + 1)); } }      /* host port certificate */
    WNDCLASSEXW c = { sizeof c }; c.lpfnWndProc = proc; c.hInstance = inst; c.lpszClassName = CLASS; c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 256, 256, 0); c.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    RegisterClassExW(&c);
    POINT at = {}; GetCursorPos(&at); HMONITOR mon = MonitorFromPoint(at, MONITOR_DEFAULTTOPRIMARY); MONITORINFO mi = { sizeof mi }; GetMonitorInfoW(mon, &mi);
    s_wnd = CreateWindowExW(0, CLASS, TITLE, WS_OVERLAPPEDWINDOW, mi.rcWork.left, mi.rcWork.top, 100, 100, nullptr, nullptr, inst, nullptr);
    { const int dpi = (int)GetDpiForWindow(s_wnd), sw = mi.rcWork.right - mi.rcWork.left, sh = mi.rcWork.bottom - mi.rcWork.top;
      RECT r = { 0, 0, MulDiv(1280, dpi, 96), MulDiv(720, dpi, 96) }; AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, (UINT)dpi); if (own_bar::on) { const SIZE z = own_bar::size_for(s_wnd, 1280, 720); r = { 0, 0, z.cx, z.cy }; }
      const int w = std::min<int>(r.right - r.left, sw), h = std::min<int>(r.bottom - r.top, sh);
      SetWindowPos(s_wnd, nullptr, mi.rcWork.left + (sw - w) / 2, mi.rcWork.top + (sh - h) / 2, w, h, SWP_NOZORDER); }
    BOOL dark = TRUE; DwmSetWindowAttribute(s_wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    ShowWindow(s_wnd, SW_SHOWNORMAL); UpdateWindow(s_wnd);

    PWSTR ad = nullptr; std::wstring data; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &ad))) data = std::wstring(ad) + L"\\ScrapyardEngine\\launcher"; CoTaskMemFree(ad);
    { wchar_t d[MAX_PATH * 2]; const DWORD n = GetEnvironmentVariableW(L"RECOMPLAUNCHER_DATA", d, MAX_PATH * 2); if (n && n < MAX_PATH * 2) data = std::wstring(d) + L"\\cache\\window"; }      /* it wants everything in the game's folder */
    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, data.c_str(), nullptr, Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([](HRESULT r, ICoreWebView2Environment* e) -> HRESULT {
        if (FAILED(r) || !e) { no_window(L"The window's web view did not start."); PostQuitMessage(1); return S_OK; }
        s_env = e; return e->CreateCoreWebView2Controller(s_wnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(on_view).Get()); }).Get());
    if (FAILED(hr)) { say(L"Microsoft Edge WebView2 is missing. It is part of Windows 11; for Windows 10 it can be downloaded from Microsoft."); return 1; }
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    s_web.Reset(); s_ctl.Reset(); s_env.Reset();
    ExitProcess((UINT)m.wParam);     /* a dialog may still be open on its own thread */
}
