/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* High performance mode: TM_HIGH_PERF=1 (settings.ini; default 0), 2 = the power plan too.
 *
 * On: Windows' per-app graphics choice for this exe = the fast card, and the NVIDIA driver's
 * power management for this exe = prefer maximum performance. What was there before is written
 * to high_perf.ini beside the exe first, so off (0, or the line removed) puts it back at the
 * next start.
 *
 * 2: also the Windows power plan High performance, while the game runs. No gain over Balanced
 * on the second PC (Ryzen 7 7800X3D, switched every 3 s inside a match), so not part of 1; a
 * laptop may differ. It goes back as soon as the game ends, also after a crash: a second,
 * waiting copy of this exe (--restore-plan) does it.
 *
 * Nothing here needs administrator rights. The numbers and layouts of the NVIDIA calls are
 * from NVIDIA's public nvapi headers (github.com/NVIDIA/nvapi, MIT). */
#ifdef _WIN32
#include <windows.h>
#include <powrprof.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static wchar_t s_exe[MAX_PATH], s_ini[MAX_PATH];
static const wchar_t* const REG_GPU = L"Software\\Microsoft\\DirectX\\UserGpuPreferences";
static const wchar_t* const NONE = L"(none)";

static void note(const wchar_t* key, const wchar_t* v) { WritePrivateProfileStringW(L"before", key, v, s_ini); }
static bool noted(const wchar_t* key, wchar_t* v, DWORD n)
{
    GetPrivateProfileStringW(L"before", key, L"", v, n, s_ini);
    return v[0] != 0;
}

/* ---- Windows: Settings > System > Display > Graphics ---- */
static void gpu_choice(bool on)
{
    wchar_t old[256] = L"", rec[256];
    DWORD n = sizeof old - 2;
    const bool have = RegGetValueW(HKEY_CURRENT_USER, REG_GPU, s_exe, RRF_RT_REG_SZ, NULL, old, &n) == ERROR_SUCCESS;
    if (on) {
        if (!noted(L"gpu", rec, 256)) note(L"gpu", have ? old : NONE);
        /* the value holds more than this choice: keep the rest */
        wchar_t now[300] = L"";
        const wchar_t* p = have ? wcsstr(old, L"GpuPreference=") : NULL;
        if (p) {
            const wchar_t* e = wcschr(p, L';');
            swprintf(now, 300, L"%.*lsGpuPreference=2;%ls", (int)(p - old), old, e ? e + 1 : L"");
        } else swprintf(now, 300, L"%lsGpuPreference=2;", old);
        if (!have || wcscmp(now, old))
            RegSetKeyValueW(HKEY_CURRENT_USER, REG_GPU, s_exe, REG_SZ, now, (DWORD)((wcslen(now) + 1) * 2));
    } else if (noted(L"gpu", rec, 256)) {
        if (!wcscmp(rec, NONE)) RegDeleteKeyValueW(HKEY_CURRENT_USER, REG_GPU, s_exe);
        else RegSetKeyValueW(HKEY_CURRENT_USER, REG_GPU, s_exe, REG_SZ, rec, (DWORD)((wcslen(rec) + 1) * 2));
    }
}

/* ---- NVIDIA driver profile ---- */
typedef uint16_t NvStr[2048];
#pragma pack(push, 4)
struct NvSetting {
    uint32_t version; NvStr name; uint32_t id, type, location, is_predefined, predefined_valid;
    union { uint32_t predefined; uint8_t a[4100]; };
    union { uint32_t current; uint8_t b[4100]; };
};
#pragma pack(pop)
struct NvApp { uint32_t version, predefined; NvStr name, friendly, launcher, in_folder; uint32_t flags; NvStr command; };
struct NvProfile { uint32_t version; NvStr name; uint32_t gpu_support, predefined, apps, settings; };
static_assert(sizeof(NvSetting) == 12320 && sizeof(NvProfile) == 4116, "nvapi layouts");
enum : uint32_t { NV_PSTATE = 0x1057EB71, NV_MAX = 1 };

/* false: something recorded could not be put back */
static bool nvidia(bool on)
{
    wchar_t rec[64];
    if (!on && !noted(L"nvidia", rec, 64)) return true;
    HMODULE dll = LoadLibraryExW(L"nvapi64.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return true;                                  /* no NVIDIA card */
    auto q = (void* (*)(uint32_t))(void*)GetProcAddress(dll, "nvapi_QueryInterface");
    if (!q) return true;
    typedef void* H;
    auto init = (int (*)())q(0x0150E828);
    auto create = (int (*)(H*))q(0x0694D52E);
    auto destroy = (int (*)(H))q(0xDAD9CFF8), load = (int (*)(H))q(0x375DBD6B), save = (int (*)(H))q(0xFCBC7E14);
    auto find = (int (*)(H, const wchar_t*, H*, NvApp*))q(0xEEE566B2);
    auto new_profile = (int (*)(H, NvProfile*, H*))q(0xCC176068);
    auto new_app = (int (*)(H, H, NvApp*))q(0x4347A9DE);
    auto set = (int (*)(H, H, NvSetting*))q(0x577DD202);
    auto get = (int (*)(H, H, uint32_t, NvSetting*))q(0x73BF8338);
    auto unset = (int (*)(H, H, uint32_t))q(0xE4A26362);
    auto del_profile = (int (*)(H, H))q(0x17093206);
    if (!init || !create || !destroy || !load || !save || !find || !new_profile || !new_app || !set || !get || !unset || !del_profile) return true;

    H ses = NULL, prof = NULL;
    int rc = init();
    if (rc || (rc = create(&ses)) != 0) { fprintf(stderr, "[high-perf] NVIDIA settings not available (%d)\n", rc); return false; }
    NvApp* app = (NvApp*)calloc(1, sizeof *app);
    NvSetting* s = (NvSetting*)calloc(1, sizeof *s);
    NvProfile* np = (NvProfile*)calloc(1, sizeof *np);
    wchar_t path[2048] = L"";
    wcscpy(path, s_exe);
    for (wchar_t* c = path; *c; c++) if (*c == L'\\') *c = L'/';
    app->version = (uint32_t)sizeof *app | 4u << 16;
    s->version = (uint32_t)sizeof *s | 1u << 16;
    np->version = (uint32_t)sizeof *np | 1u << 16;
    const char* did = NULL;
    if ((rc = load(ses)) == 0) {
        const int found = find(ses, path, &prof, app);
        if (on) {
            if (found != 0) {                               /* a profile of our own */
                swprintf((wchar_t*)np->name, 2048, L"Scrapyard Engine (%ls)", path);   /* names must differ between copies */
                app->version = (uint32_t)sizeof *app | 4u << 16; app->predefined = 0; app->flags = 0;
                wcscpy((wchar_t*)app->name, path);
                wcscpy((wchar_t*)app->friendly, L"Scrapyard Engine");
                if ((rc = new_profile(ses, np, &prof)) == 0 && (rc = new_app(ses, prof, app)) == 0 && !noted(L"nvidia", rec, 64))
                    note(L"nvidia", L"profile");
            } else {
                const int g = get(ses, prof, NV_PSTATE, s);
                /* location 0 = set in this profile; anything else is inherited */
                if (!noted(L"nvidia", rec, 64)) {
                    if (g == 0 && s->location == 0 && !s->is_predefined) swprintf(rec, 64, L"%u", s->current);
                    else wcscpy(rec, NONE);
                    note(L"nvidia", rec);
                }
                if (g == 0 && s->current == NV_MAX) did = "already at maximum performance";
            }
            if (rc == 0 && !did) {
                memset(s, 0, sizeof *s); s->version = (uint32_t)sizeof *s | 1u << 16;
                s->id = NV_PSTATE; s->current = NV_MAX;
                if ((rc = set(ses, prof, s)) == 0 && (rc = save(ses)) == 0) did = "maximum performance";
            }
        } else if (found == 0) {
            if (!wcscmp(rec, L"profile")) rc = del_profile(ses, prof);
            else if (!wcscmp(rec, NONE)) { rc = unset(ses, prof, NV_PSTATE); if (rc == -160) rc = 0; }
            else {
                s->id = NV_PSTATE; s->current = (uint32_t)wcstoul(rec, NULL, 10);
                rc = set(ses, prof, s);
            }
            if (rc == 0 && (rc = save(ses)) == 0) did = "back as it was";
        }
    }
    if (did) fprintf(stderr, "[high-perf] NVIDIA power management: %s\n", did);
    else if (rc) fprintf(stderr, "[high-perf] NVIDIA power management not changed (%d)\n", rc);
    destroy(ses);
    free(app); free(s); free(np);
    return rc == 0;
}

/* ---- Windows power plan ---- */
static const GUID PLAN_HIGH = { 0x8c5e7fda, 0xe8bf, 0x4a96, { 0x9a, 0x85, 0xa6, 0xe2, 0x3a, 0x8c, 0x63, 0x5c } };

static void power_plan(void)
{
    GUID* now = NULL;
    if (PowerGetActiveScheme(NULL, &now) != ERROR_SUCCESS || !now) return;
    const GUID before = *now;
    LocalFree(now);
    if (IsEqualGUID(before, PLAN_HIGH)) { fprintf(stderr, "[high-perf] power plan: already High performance\n"); return; }
    /* the waiting copy first: without it the plan would stay after a crash */
    wchar_t cmd[2 * MAX_PATH];
    swprintf(cmd, 2 * MAX_PATH, L"\"%ls\" --restore-plan %lu %08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", s_exe,
             GetCurrentProcessId(), before.Data1, before.Data2, before.Data3, before.Data4[0], before.Data4[1], before.Data4[2],
             before.Data4[3], before.Data4[4], before.Data4[5], before.Data4[6], before.Data4[7]);
    STARTUPINFOW si = {}; si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(s_exe, cmd, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &si, &pi)) return;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    const DWORD rc = PowerSetActiveScheme(NULL, &PLAN_HIGH);
    fprintf(stderr, "[high-perf] power plan: High performance until the game ends%s\n", rc ? " (refused by Windows)" : "");
}

/* the waiting copy: twistedmetal.exe --restore-plan <pid> <plan> */
extern "C" int tm_restore_plan(int argc, char** argv)
{
    if (argc != 4 || strcmp(argv[1], "--restore-plan")) return 0;
    GUID g; unsigned a, b, c, d[8];
    if (sscanf(argv[3], "%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x", &a, &b, &c, d, d + 1, d + 2, d + 3, d + 4, d + 5, d + 6, d + 7) != 11) return 1;
    g.Data1 = a; g.Data2 = (WORD)b; g.Data3 = (WORD)c;
    for (int i = 0; i < 8; i++) g.Data4[i] = (BYTE)d[i];
    HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, strtoul(argv[2], NULL, 10));
    if (p) { WaitForSingleObject(p, INFINITE); CloseHandle(p); }
    GUID* now = NULL;                       /* the player chose another plan meanwhile: leave it */
    if (PowerGetActiveScheme(NULL, &now) == ERROR_SUCCESS && now) {
        if (IsEqualGUID(*now, PLAN_HIGH)) PowerSetActiveScheme(NULL, &g);
        LocalFree(now);
    }
    return 1;
}

/* before anything touches the graphics card */
extern "C" void tm_high_perf_init(void)
{
    const DWORD n = GetModuleFileNameW(NULL, s_exe, MAX_PATH);
    if (!n || n >= MAX_PATH - 16) return;
    wcscpy(s_ini, s_exe);
    wcscpy(wcsrchr(s_ini, L'\\') + 1, L"high_perf.ini");
    const char* e = getenv("TM_HIGH_PERF");
    if (e && (*e == '1' || *e == '2')) { gpu_choice(true); nvidia(true); if (*e == '2') power_plan(); }
    else if (GetFileAttributesW(s_ini) != INVALID_FILE_ATTRIBUTES) {
        gpu_choice(false);
        if (!nvidia(false)) return;                         /* keep the record, try again next time */
        DeleteFileW(s_ini);
        fprintf(stderr, "[high-perf] off: the PC's own settings are back\n");
    }
}
#endif
