// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
#ifndef RSX_SCREENS_H
#define RSX_SCREENS_H
/* The connected screens, and which one the window opens on: PS3_SCREEN=<name>. Part of rsx_null_backend.c.
 *
 * Windows' own numbers (DISPLAY1, ...) change with the order the screens wake up in. The name here is made of the model and the
 * socket it is plugged into, "GSM5B09-5-2a3f1c-0-UID4352"; the launcher makes the same one (launcher/backend.cpp, screens()).
 * The order is from left to right, as they stand in Windows' settings. A screen that is not connected counts as none asked for. */

typedef struct { char id[96]; RECT all, work; int main; } RsxScreen;
#define RSX_SCREENS 16
typedef struct { RsxScreen s[RSX_SCREENS]; int n; } RsxScreenList;

static BOOL CALLBACK screens_one(HMONITOR m, HDC dc, LPRECT rc, LPARAM to)
{
    RsxScreenList* l = (RsxScreenList*)to; MONITORINFOEXA mi; DISPLAY_DEVICEA d; (void)dc; (void)rc;
    memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi; memset(&d, 0, sizeof d); d.cb = sizeof d;
    if (l->n >= RSX_SCREENS || !GetMonitorInfoA(m, (MONITORINFO*)&mi)) return TRUE;
    RsxScreen* s = &l->s[l->n++]; s->all = mi.rcMonitor; s->work = mi.rcWork; s->main = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    /* "...DISPLAY#GSM5B09#5&2a3f1c&0&UID4352#{...}" with the flag 1, EDD_GET_DEVICE_INTERFACE_NAME; without one, the number has to do */
    const char* at = EnumDisplayDevicesA(mi.szDevice, 0, &d, 1) ? strstr(d.DeviceID, "DISPLAY#") : NULL;
    const char* from = at ? at + 8 : strstr(mi.szDevice, "DISPLAY") ? strstr(mi.szDevice, "DISPLAY") : mi.szDevice; size_t k = 0;
    for (; *from && !(from[0] == '#' && from[1] == '{') && k + 1 < sizeof s->id; from++)
        s->id[k++] = (*from >= '0' && *from <= '9') || (*from >= 'A' && *from <= 'Z') || (*from >= 'a' && *from <= 'z') ? *from : '-';
    s->id[k] = 0;
    return TRUE;
}
static int screens_order(const void* a, const void* b)
{
    const RECT *x = &((const RsxScreen*)a)->all, *y = &((const RsxScreen*)b)->all;
    return x->left != y->left ? (x->left < y->left ? -1 : 1) : x->top != y->top ? (x->top < y->top ? -1 : 1) : 0;
}
static void screens_read(RsxScreenList* l)
{
    memset(l, 0, sizeof *l); EnumDisplayMonitors(NULL, NULL, screens_one, (LPARAM)l);
    qsort(l->s, (size_t)l->n, sizeof l->s[0], screens_order);
}
static int screens_find(const char* id, RsxScreen* out)
{
    RsxScreenList l; if (!id || !*id) return 0;
    screens_read(&l);
    for (int i = 0; i < l.n; i++) if (!_stricmp(l.s[i].id, id)) { *out = l.s[i]; return 1; }
    return 0;
}
/* A framed window of this size in the middle of that screen, never larger than its free part. */
static RECT screens_middle(const RsxScreen* s, int w, int h)
{
    const int fw = s->work.right - s->work.left, fh = s->work.bottom - s->work.top; RECT r;
    if (w > fw) w = fw;
    if (h > fh) h = fh;
    r.left = s->work.left + (fw - w) / 2; r.top = s->work.top + (fh - h) / 2; r.right = r.left + w; r.bottom = r.top + h;
    return r;
}
#endif
