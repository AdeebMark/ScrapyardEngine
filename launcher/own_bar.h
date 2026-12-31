/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Linux (Wine) only: the launcher's own title bar and edges, inside the window. On GNOME Proton's Wine draws the title bar itself and then puts the
 * web view, which belongs to another program, that much too high: over the bar, and clicks land beside what is seen. With no frame of its own the window has
 * nothing to be wrong by, on every desktop. On Windows nothing here does anything. */
#pragma once
namespace own_bar {
static const bool on = [] { const HMODULE n = GetModuleHandleW(L"ntdll.dll"); return n && GetProcAddress(n, "wine_get_version"); }();
static int s_hot = -1, s_down = -1;                                       /* 0 minimise, 1 maximise, 2 close */
static int px(HWND h, int v) { return MulDiv(v, (int)GetDpiForWindow(h), 96); }
static int edge(HWND h) { return IsZoomed(h) ? 0 : px(h, 4); }
static RECT bar(HWND h) { RECT r; GetClientRect(h, &r); r.bottom = std::min<LONG>(r.bottom, px(h, 32)); return r; }
static RECT page(HWND h) { RECT r; GetClientRect(h, &r); if (on) { const int e = edge(h); r.top += px(h, 32); r.left += e; r.right -= e; r.bottom -= e; } return r; }      /* where the web view goes */
static RECT button(HWND h, int i) { RECT r = bar(h); const int w = px(h, 46); r.right -= (2 - i) * w; r.left = r.right - w; return r; }
static int button_at(HWND h, POINT p) { for (int i = 0; i < 3; i++) { const RECT r = button(h, i); if (PtInRect(&r, p)) return i; } return -1; }
static SIZE size_for(HWND h, int w, int ht) { return { px(h, w) + 2 * edge(h), px(h, ht) + px(h, 32) + edge(h) }; }
static void again(HWND h) { const RECT r = bar(h); InvalidateRect(h, &r, FALSE); }
static void paint(HWND h, const wchar_t* title)
{
    PAINTSTRUCT ps; const HDC d = BeginPaint(h, &ps); RECT all; GetClientRect(h, &all); const RECT r = bar(h); const bool front = GetForegroundWindow() == h;
    const auto fill = [&](const RECT& a, COLORREF c) { const HBRUSH b = CreateSolidBrush(c); FillRect(d, &a, b); DeleteObject(b); };
    const RECT below = { 0, r.bottom, all.right, all.bottom }; fill(below, RGB(13, 15, 17)); fill(r, RGB(24, 27, 30));
    const int i16 = px(h, 16); if (const HICON i = (HICON)GetClassLongPtrW(h, GCLP_HICONSM)) DrawIconEx(d, px(h, 10), (r.bottom - i16) / 2, i, i16, i16, 0, nullptr, DI_NORMAL);
    const HFONT f = CreateFontW(-px(h, 13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); const HGDIOBJ had = SelectObject(d, f);
    RECT t = r; t.left = px(h, 34); t.right -= 3 * px(h, 46); SetBkMode(d, TRANSPARENT); SetTextColor(d, front ? RGB(238, 241, 244) : RGB(139, 147, 156)); DrawTextW(d, title, -1, &t, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS); SelectObject(d, had); DeleteObject(f);
    for (int i = 0; i < 3; i++) {
        const RECT b = button(h, i); if (i == s_hot) fill(b, i == 2 ? RGB(196, 43, 28) : RGB(56, 62, 68));
        const HPEN p = CreatePen(PS_SOLID, std::max(1, px(h, 1)), front || i == s_hot ? RGB(238, 241, 244) : RGB(139, 147, 156)); const HGDIOBJ old = SelectObject(d, p), none = SelectObject(d, GetStockObject(NULL_BRUSH));
        const int s = px(h, 5), x = (b.left + b.right) / 2, y = (b.top + b.bottom) / 2; const auto line = [&](int x0, int y0, int x1, int y1) { MoveToEx(d, x0, y0, nullptr); LineTo(d, x1, y1); };
        if (i == 0) line(x - s, y, x + s + 1, y);
        else if (i == 2) { line(x - s, y - s, x + s + 1, y + s + 1); line(x + s, y - s, x - s - 1, y + s + 1); }
        else if (IsZoomed(h)) { const int k = px(h, 2); Rectangle(d, x - s, y - s + k, x + s + 1 - k, y + s + 1); line(x - s + k, y - s, x + s, y - s); line(x + s, y - s, x + s, y + s + 1 - k); }
        else Rectangle(d, x - s, y - s, x + s + 1, y + s + 1);
        SelectObject(d, none); SelectObject(d, old); DeleteObject(p);
    }
    EndPaint(h, &ps);
}
/* true: the message is done with, `r` is the answer */
static bool message(HWND h, UINT m, WPARAM w, LPARAM l, const wchar_t* title, LRESULT& r)
{
    if (!on) return false;
    r = 0; const POINT at = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
    switch (m) {
    case WM_NCCALCSIZE: return true;                                      /* the page's area is the whole window */
    case WM_NCPAINT: return true;
    case WM_NCACTIVATE: again(h); r = TRUE; return true;
    case WM_GETMINMAXINFO: { MONITORINFO i = { sizeof i }; if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &i)) { MINMAXINFO* a = (MINMAXINFO*)l;
        a->ptMaxPosition = { i.rcWork.left - i.rcMonitor.left, i.rcWork.top - i.rcMonitor.top }; a->ptMaxSize = { i.rcWork.right - i.rcWork.left, i.rcWork.bottom - i.rcWork.top }; } return false; }      /* the rest is said by the window */
    case WM_NCHITTEST: { POINT p = at; ScreenToClient(h, &p); RECT c; GetClientRect(h, &c); const int e = edge(h); if (button_at(h, p) >= 0 && p.y >= e) { r = HTCLIENT; return true; }
        const bool up = p.y < e, down = p.y >= c.bottom - e, left = p.x < 2 * e, right = p.x >= c.right - 2 * e, side = p.x < e || p.x >= c.right - e;
        r = up ? left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP : down ? left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM : side ? left ? HTLEFT : HTRIGHT : p.y < bar(h).bottom ? HTCAPTION : HTCLIENT; if (!e && r != HTCAPTION) r = HTCLIENT; return true; }
    case WM_MOUSEMOVE: { const int b = button_at(h, at); if (b != s_hot) { s_hot = b; again(h); TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t); } return true; }
    case WM_MOUSELEAVE: s_hot = -1; again(h); return true;
    case WM_LBUTTONDOWN: s_down = button_at(h, at); return true;
    case WM_LBUTTONUP: { const int b = button_at(h, at); if (b >= 0 && b == s_down) PostMessageW(h, WM_SYSCOMMAND, b == 0 ? SC_MINIMIZE : b == 2 ? SC_CLOSE : IsZoomed(h) ? SC_RESTORE : SC_MAXIMIZE, 0); s_down = -1; return true; }
    case WM_ERASEBKGND: r = 1; return true;                               /* paint() does all of it */
    case WM_PAINT: paint(h, title); return true;
    }
    return false;
}
}
