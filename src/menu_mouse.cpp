/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The mouse in the menus, while the keyboard is the device in use: the selection
 * follows the pointer, the left button confirms (cross), the right one goes back
 * (circle), the wheel steps up and down. TM_MENU_MOUSE=0 turns it off.
 *
 * The title has no pointer input of its own, so this presses the pad's buttons:
 *  - a small script added to the menu movie (key_prompts.cpp) reports where the
 *    items of every page on screen are (fscommand "tmMenu");
 *  - the title's own menu stack says which page takes input, and its updateFocus
 *    which item is selected;
 *  - a D-pad press then moves the selection to the item under the pointer. If it
 *    is further away, the title's own setIndex first puts the selection next to
 *    it, unseen. The title makes the last step itself, so its sounds and rules
 *    stay as they are.
 * The menus inside a match (pause, quit, options) are not in that movie: the title
 * draws them from its own widgets. func_005BD56C, which draws every widget, tells
 * where their tabs, option rows and sliders are; see in_game() below.
 * TM_MENU_MOUSE=log prints what is reported. */
#if defined(_WIN32) && defined(TM_TITLE_BCES01400)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "ppu_recomp.h"

extern "C" uint8_t* vm_base;
extern "C" void (*g_rsx_window_mouse_hook)(unsigned msg, int x, int y, int w, int h, int wheel);
extern "C" volatile int g_rsx_window_pointer;
extern "C" uint16_t (*g_cellPad_keyboard_extra)(uint16_t held);
extern "C" void cellPad_note_mouse(void);
extern "C" int tm_replay_mouse(unsigned msg, int x, int y, int w, int h, int wheel);      /* replay.cpp: 1 = its own */
extern "C" void tm_world_setup(uint32_t page);        /* replay_world.cpp */
extern "C" void tm_arena_setup(uint32_t page);        /* arena.cpp */
extern "C" int cellPad_keyboard_active(void);
extern "C" int (*cellPad_in_match)(void);
extern "C" int (*cellPad_unplugged_hook)(uint32_t port);
extern "C" volatile int tm_match_loaded;             /* hle_extra.cpp */
static volatile int s_no_page;                       /* the match runs, no pause page is open */

extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
void func_005E0DF8(ppu_context* ctx);
void tm_game_options_frame(ppu_context* ctx, const char* page);      /* game_options.cpp */
void func_005CD270_lifted(ppu_context* ctx);
void func_005B37E8_lifted(ppu_context* ctx);
void func_005BD56C_lifted(ppu_context* ctx);

namespace {

/* CELL_PAD_CTRL_* as cellPad.c combines them. */
enum : uint16_t { START = 0x0008, UP = 0x0010, RIGHT = 0x0020, DOWN = 0x0040, LEFT = 0x0080, CIRCLE = 0x2000, CROSS = 0x4000, SQUARE = 0x8000, TRIANGLE = 0x1000 };

int setting()
{
    static const int v = [] {
        const char* e = getenv("TM_MENU_MOUSE");
        return !e ? 1 : !strcmp(e, "log") ? 2 : atoi(e) != 0 || getenv("TM_REPLAY_OPEN") || getenv("TM_EDIT_MAP");      /* a replay goes through the menus with it */
    }();
    return v;
}

enum Kind { MOVIE, TAB, MORE, ROW, SLIDER };      /* all but the first: a match's own widgets */
struct Item { int index, x0, y0, x1, y1, v = -1; Kind kind = MOVIE; uint32_t ea = 0; float x = 0, scale = 1; };
                                                 /* v: the left arrow of its value */
struct Page { int focus = 0, reported = -1; std::vector<Item> items, tabs, more; bool buttons = false; };
                                                 /* tabs: above the rows in use; more: << and >>;
                                                  * buttons: nothing but the ones named at the bottom */
struct Legend { uint16_t button; int x0, x1; };

std::mutex s_lock;
std::unordered_map<std::string, Page> s_pages;   /* the pages on screen */
std::string s_active;                            /* the one that takes input */
ULONGLONG s_active_ms;

int s_mx = -1, s_my = -1;                        /* the pointer, on the 1280x720 stage */
bool s_moved;                                    /* since the last look */
bool s_click;                                    /* confirm once the selection has arrived */
int s_jump = -1;                                 /* put the selection here first ... */
ULONGLONG s_jump_ms;                             /* ... asked for, */
int s_unseen = -1;                               /* and do not show it there */
ULONGLONG s_unseen_ms;
int s_blocked = -1;                              /* an item the selection cannot reach */
std::vector<uint16_t> s_queue;                   /* buttons to tap */
std::vector<Item> s_drawn;                       /* widgets drawn since the last update */
std::vector<uint32_t> s_drawn_focus;             /* and those with the focus */
uint32_t s_open;                                 /* a tab clicked while another one's rows are in use */
int s_border[4];                                 /* of the picture: left, right, top, bottom */
uint32_t s_slider;                               /* the slider being dragged ... */
std::vector<Legend> s_legend;                    /* the buttons named along the bottom ... */
int s_legend_y0, s_legend_y1;
bool s_legend_drawn;                             /* ... since the last update */
float s_slider_x, s_slider_scale, s_slider_to = -1;   /* ... and the value it gets next */
uint32_t s_menu;                                 /* the menu object that takes input */

/* A slider's rail starts 6 pixels into the widget and is 158 long. */
void slide(void)
{
    const float v = (s_mx - s_slider_x - 6 * s_slider_scale) / (158 * s_slider_scale);
    s_slider_to = (float)(int)(std::min(1.0f, std::max(0.0f, v)) * 100 + 0.5f) / 100;
}

uint32_t rd32(uint32_t ea) { const uint8_t* p = vm_base + ea; return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

bool ends(const std::string& s, const char* t) { const size_t n = strlen(t); return s.size() >= n && !s.compare(s.size() - n, n, t); }

/* Rows of the title that are switched off (owner, 2026-12-27): DISPLAY OPTIONS has the television's brightness and borders, which do
 * nothing good here. The focus never rests on a row before this one, so no device can change them (tm_menu_mouse_rows).
 * Row 2 is one the title does not show; the radar's is 3. */
int first_row(const char* page) { return !strcmp(page, "displayMenu") ? 3 : !strcmp(page, "mpMenu") ? 1 /* ONLINE is not in the movie any more: key_prompts.cpp, one_row */ : 0; }

void report(const char* s)
{
    if (setting() == 2) fprintf(stderr, "[mouse] %s\n", s);
    std::unordered_map<std::string, Page> pages;
    Page* p = nullptr; int least = 0, most = 1000;
    while (*s) {
        const char* e = s + 1;
        while (*e && *e != '|' && *e != ';') e++;
        const std::string part(s + 1, e);
        if (*s == '|') {
            const size_t c = part.find(',');
            p = &pages[part.substr(0, c)]; least = first_row(part.substr(0, c).c_str()); most = part.substr(0, c) == "OptionsMenu" ? 2 : 1000;      /* main_menu.cpp */
            if (c != std::string::npos) p->focus = p->reported = atoi(part.c_str() + c + 1);
        } else if (p) {
            Item i;
            if (sscanf(part.c_str(), "%d,%d,%d,%d,%d,%d", &i.index, &i.x0, &i.y0, &i.x1, &i.y1, &i.v) >= 5 && i.index >= least && i.index < most)
                p->items.push_back(i);
        }
        s = e;
    }
    std::lock_guard<std::mutex> g(s_lock);
    for (const auto& q : s_pages) if (q.first[0] == '#') pages.insert(q);   /* not the movie's */
    for (auto& q : pages) {                      /* updateFocus knows it first */
        const auto old = s_pages.find(q.first);
        if (old != s_pages.end() && old->second.reported == q.second.reported) q.second.focus = old->second.focus;
    }
    s_pages.swap(pages);
}

/* Rows that lie on one another: the room's settings hold those of every kind of match, each at the place it would have, and the title shows
 * only some. The movie calls them all visible; the title's own widgets know better. s_sel: the object behind the focus of each page (Selector:
 * its widgets at +0x1C, their number at +0x20, the chosen one at +0x30). */
std::unordered_map<std::string, uint32_t> s_sel;
bool hidden(uint32_t w);
Page shown(const std::string& name, const Page& p)
{
    Page q = p;
    const auto it = s_sel.find(name);
    const uint32_t sel = it == s_sel.end() ? 0 : it->second, list = sel ? rd32(sel + 0x1C) : 0;
    const auto at = [&](int i) { const uint32_t w = i >= 0 && i < vm_base[sel + 0x20] ? rd32(list + 4 * i) : 0; return w >= 0x10000 && w < 0x50000000u ? w : 0; };
    if (list < 0x10000 || list >= 0x50000000u || (int8_t)vm_base[sel + 0x30] != p.focus || !at(p.focus) || hidden(at(p.focus))) return q;   /* not this page's any more */
    q.items.erase(std::remove_if(q.items.begin(), q.items.end(), [&](const Item& i) { return i.kind == MOVIE && at(i.index) && hidden(at(i.index)); }), q.items.end());
    return q;
}

const Item* by_index(const Page& p, int index)
{
    for (const Item& i : p.items) if (i.index == index) return &i;
    return nullptr;
}

/* The item under the pointer; where they overlap, the one whose middle is nearest. */
const Item* under(const Page& p)
{
    const Item* best = nullptr;
    int bd = 0;
    for (const Item& i : p.items) {
        if (i.index == s_blocked || s_mx < i.x0 || s_mx >= i.x1 || s_my < i.y0 || s_my >= i.y1) continue;
        const int d = abs(s_my * 2 - i.y0 - i.y1) * 4 + abs(s_mx * 2 - i.x0 - i.x1);
        if (!best || d < bd) { best = &i; bd = d; }
    }
    return best;
}

uint16_t toward(const Item& a, const Item& b, bool other)
{
    const int dx = (b.x0 + b.x1) - (a.x0 + a.x1), dy = (b.y0 + b.y1) - (a.y0 + a.y1);
    const uint16_t h = dx < 0 ? LEFT : RIGHT, v = dy < 0 ? UP : DOWN;
    if (a.v > a.x0) return v;                   /* left and right would change its value */
    const bool vertical = abs(dy) > 16 && abs(dy) * 4 >= abs(dx);
    return vertical != other ? v : h;
}

/* The front end's own sliders: the movie draws them, but the value is in the same kind
 * of widget, behind a pointer in the menu. The rail's ends as seen on the 1280x720 stage. */
bool movie_slider(const Item& i)
{
    static const struct { const char* page; int items; uint32_t vtable, first; float x0, x1; } all[] = {
        { "audioMenu",   3, 0x00CEFE28, 0x10C, 486, 804 },   /* music, effects, voices */
    };
    for (const auto& a : all) {
        if (s_active != a.page || i.index >= a.items || !s_menu || rd32(s_menu) != a.vtable) continue;
        const uint32_t w = rd32(s_menu + a.first + 4 * i.index) + 4;
        if (w < 0x10000 || w >= 0x50000000u || vm_base[w] != 0x14 || s_mx < a.x0 - 12 || s_mx > a.x1 + 12) return false;
        s_slider = w;
        s_slider_scale = (a.x1 - a.x0) / 158;
        s_slider_x = a.x0 - 6 * s_slider_scale;
        slide();
        return true;
    }
    return false;
}

/* The buttons named along the bottom of the front end's option pages. */
uint16_t movie_legend(void)
{
    static const struct { const char* page; int save0, save1, def0, def1, back0, back1; } all[] = {
        { "audioMenu",       535, 630, 655, 770, 895,  970 },
        { "displayMenu",     572, 668, 692, 794, 922,  984 },
        { "controller_menu", 572, 668, 692, 816, 924,  998 },
        { "customizeMenu",   496, 592, 646, 770, 954, 1030 },
        { "OptionsMenu",       0,   0,   0,   0, 874,  944 },
        { "moviesMenu",        0,   0,   0,   0, 874,  944 },
        { "_1pModes",          0,   0,   0,   0, 874,  944 },
        { "carsel_MP",         0,   0,   0,   0, 842,  914 },
        { "_pane_carsel",    394, 504,   0,   0, 734,  824 },
        { "carsel_story2",   572, 682,   0,   0, 798,  870 },
        { "StoryMainMenu",   482, 592, 630, 766, 936, 1010 },   /* select, objective */
        { "mpMenu",          504, 612,   0,   0, 872,  944 },
        { "_lanLobby",       412, 522,   0,   0, 874,  944 },   /* refresh: below */
        { "_gameRoom",       394, 504, 978, 1116,  0,    0 },   /* select; keyboard (CHAT) */
        { "_pane_unrankedSettings", 394, 580, 0, 0, 734, 824 },   /* apply settings; cancel; advanced: below */
        { "_pane_roomSettings", 394, 718, 0, 0, 734,  824 },   /* keyboard, or apply settings and create room; cancel */
    };
    if (s_my < 620 || s_my >= 710) return 0;
    if (s_active == "StorySaveMenu") {
        /* two rows for a used save: resume, replay, back; delete (asks first). For an empty
         * one the first row is difficulty, start new game, back: START does nothing there. */
        if (s_my >= 652) return s_mx >= 494 && s_mx < 692 ? TRIANGLE : 0;
        return s_mx >= 350 && s_mx < 544 ? START : s_mx >= 550 && s_mx < 816 ? CROSS
             : s_mx >= 836 && s_mx < 906 ? CIRCLE : 0;
    }
    if (s_active == "_gameRoom" && s_mx >= 978 && s_pages["_gameRoom"].focus != 5) return 0;
    if (s_active == "_pane_unrankedSettings" && s_mx >= 864 && s_mx < 984) return TRIANGLE;
    if (s_active == "_lanLobby" && s_mx >= 714 && s_mx < 824) return TRIANGLE;
    for (const auto& a : all)
        if (s_active == a.page)
            return s_mx >= a.save0 && s_mx < a.save1 ? CROSS : s_mx >= a.def0 && s_mx < a.def1 ? SQUARE
                 : s_mx >= a.back0 && s_mx < a.back1 ? CIRCLE : 0;
    return 0;
}

/* What a click on this item presses: the arrows of a value, or confirm. */
uint16_t click_on(const Item& i)
{
    if (i.kind == MOVIE && movie_slider(i)) return 0;
    if (i.kind == TAB) return CROSS;
    if (i.kind == SLIDER) {
        if (s_mx < i.x) return CROSS;            /* its name */
        s_slider = i.ea; s_slider_x = i.x; s_slider_scale = i.scale;
        slide();
        return 0;
    }
    if (i.index < 3 && (!s_active.compare(0, 6, "carsel") || !s_active.compare(0, 6, "carSel") || !s_active.compare(0, 3, "cs_") || !s_active.compare(0, 12, "_pane_carsel"))) {      /* the last: a room's, LAN and online */
        /* vehicle select: vehicle, sidearm and faction have an arrow at each end */
        const int w = i.x1 - i.x0, end = i.index ? w * 3 / 10 : w / 4;      /* the lower two: their boxes are wider than what is drawn */
        return s_mx < i.x0 + end ? LEFT : s_mx >= i.x1 - end ? RIGHT : CROSS;
    }
    if (s_active == "controller_menu" || (s_active == "customizeMenu" && i.index == 0))
        return s_mx < i.x0 + (i.x1 - i.x0) / 4 ? LEFT : RIGHT;   /* an arrow at each end; between them: next */
    if (s_active == "StorySaveMenu" && s_mx >= 424) return s_mx < 490 ? LEFT : RIGHT;   /* the difficulty */
    if (s_active == "StoryMainMenu") {           /* the event: a banner with an arrow at each end; its box is larger */
        if (i.index == 1 && (s_my < i.y0 + 25 || s_my >= i.y0 + 90)) return 0;
        return s_mx < 180 ? LEFT : s_mx >= 800 && s_mx < 920 ? RIGHT : s_mx < 920 ? CROSS : 0;
    }
    if (s_active == "customizeMenu" && i.index == 1)
        return s_mx < i.v ? CROSS : s_mx < 1024 ? LEFT : RIGHT;  /* paint scheme: its arrow is further right */
    if (i.v <= i.x0 || s_mx < i.v - 10) return CROSS;
    return s_mx < i.v + 64 ? LEFT : RIGHT;
}

/* The story's vehicle select goes step by step (three vehicles, sidearm, start) and has no
 * rows: only the red box at the lower right takes a click, with an arrow at each end. */
uint16_t story_step(const Page& p)
{
    const Item *vehicle = by_index(p, 3), *sidearm = by_index(p, 2), *start = by_index(p, 1);
    const Item* i = vehicle ? vehicle : sidearm ? sidearm : start;
    if (!i || s_mx < 700 || s_mx >= 1226 || s_my < i->y0 || s_my >= i->y1) return 0;
    if (i == start) return CROSS;
    return s_mx < (i == vehicle ? 766 : 824) ? LEFT : s_mx >= (i == vehicle ? 1166 : 1124) ? RIGHT : CROSS;
}

/* One poll of the pad: the buttons to hold now. */
uint16_t poll(uint16_t held)
{
    static ULONGLONG down_until, next;
    static uint16_t button;
    static int target = -1, from, tries;
    static std::vector<int> seen;
    const ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> g(s_lock);
    const bool menu = !s_active.empty() && now - s_active_ms < 500;
    g_rsx_window_pointer = menu;
    if (!menu) { target = -1; button = 0; s_click = s_moved = false; s_queue.clear(); s_open = s_slider = 0; return 0; }
    if (held) { target = s_jump = -1; button = 0; s_click = false; s_queue.clear(); return 0; }   /* a key goes first */
    if (button && now < down_until) return button;
    if (button) { button = 0; next = now + 60; }

    const auto it = s_pages.find(s_active);
    const Page now_shown = it == s_pages.end() ? Page() : shown(s_active, it->second);
    const Page* p = it == s_pages.end() ? nullptr : &now_shown;
    if (s_open && p && p->tabs.empty()) {        /* its tab is up: go there and open it */
        s_open = 0;
        s_click = s_moved = true;
    }
    const bool steps = s_active == "carsel_story2";
    if (steps) s_moved = false;                  /* pointing selects nothing there */
    if (p && s_blocked >= 0 && s_moved) {        /* try it again after a click, or once the pointer left it */
        const Item* b = by_index(*p, s_blocked);
        if (s_click || !b || s_mx < b->x0 || s_mx >= b->x1 || s_my < b->y0 || s_my >= b->y1) s_blocked = -1;
    }
    if (p && s_moved && !s_slider) {
        const Item* i = under(*p);
        if (i && i->index != p->focus) { if (target != i->index) { target = i->index; s_jump = -1; tries = 0; from = -1; seen.clear(); } }
        else target = -1;
    }
    s_moved = false;
    if (now < next) return 0;

    if (target >= 0) {
        const Item *a = p ? by_index(*p, p->focus) : nullptr, *b = p ? by_index(*p, target) : nullptr;
        if (!p || !b || p->focus == target) target = -1;
        else if (a) {
            /* the last press did nothing yet: give it time, then try the other axis, then stop */
            if (from == p->focus) {
                if (now < next + 240) return 0;
                tries++;
            } else tries = 0;
            /* back where it has been: the item takes no focus */
            const bool lost = tries > 2 || (from != p->focus && std::find(seen.begin(), seen.end(), p->focus) != seen.end());
            if (from != p->focus) seen.push_back(p->focus);
            if (lost) { s_blocked = target; target = -1; s_click = false; }
            else {
                button = toward(*a, *b, tries == 1);
                const Item* n = nullptr;            /* the row before it on the way, in the same column; numbers may be left out */
                if (button == DOWN || button == UP)
                    for (const Item& i : p->items)
                        if (i.x0 == b->x0 && (button == DOWN ? i.index < target && i.y0 < b->y0 - 8 : i.index > target && i.y0 > b->y0 + 8)
                            && (!n || (button == DOWN ? i.index > n->index : i.index < n->index))) n = &i;
                const int near_ = n ? n->index : p->focus;
                if (b->kind == MOVIE && from == -1 && near_ != p->focus) {
                    if (s_jump != near_) { s_jump = near_; s_jump_ms = now; return button = 0; }
                    if (now - s_jump_ms < 250) return button = 0;   /* the title's next update does it */
                    s_jump = -1;                                    /* this menu cannot: step there */
                }
                from = p->focus;
            }
        } else target = -1;
    }
    if (!button && target < 0) {
        if (s_click) {
            const Item* i = p ? under(*p) : nullptr;
            s_click = false;
            if (steps) i = nullptr;
            const Item* tab = nullptr;
            if (p) for (const Item& t : p->tabs)
                if (s_mx >= t.x0 && s_mx < t.x1 && s_my >= t.y0 && s_my < t.y1) tab = &t;
            if (p) for (const Item& m : p->more)     /* bring the tabs behind << or >> in */
                if (s_mx >= m.x0 && s_mx < m.x1 && s_my >= m.y0 && s_my < m.y1)
                    s_queue.assign(m.v == LEFT ? p->focus + 1 : p->items.size() - p->focus, (uint16_t)m.v);
            if (!s_queue.empty()) ;
            else if (tab) { button = CIRCLE; if (tab->index) s_open = tab->ea; }   /* index 0: the open one */
            else if (!p || p->items.empty()) button = CROSS;
            else if (steps) button = story_step(*p);
            else if (i && i->index == p->focus) button = click_on(*i);
        }
        else if (!s_queue.empty()) { button = s_queue.front(); s_queue.erase(s_queue.begin()); }
    }
    /* the paint shop's scheme goes on for every frame the button is held */
    if (button) down_until = now + (s_active == "customizeMenu" && p && p->focus == 1 && (button & (LEFT | RIGHT)) ? 20 : 60);
    return button;
}

void mouse(unsigned msg, int x, int y, int w, int h, int wheel)
{
    if (w <= 0 || h <= 0 || tm_replay_mouse(msg, x, y, w, h, wheel)) return;
    /* A click, the wheel or a real move hands the game to the keyboard side
     * (a controller takes it back with any button). The first report only says
     * where the pointer already is, and a resting mouse may tremble. */
    {
        static int lx = -10000, ly;
        if (msg != WM_MOUSEMOVE) cellPad_note_mouse();
        else if (lx == -10000 || abs(x - lx) + abs(y - ly) >= 8) {
            if (lx != -10000) cellPad_note_mouse();
            lx = x; ly = y;
        }
    }
    /* the picture keeps 16:9 inside the window (rsx_live_draw.c ld_output_rect) */
    int pw = w, ph = (int)((long long)w * 720 / 1280);
    if (ph > h) { ph = h; pw = (int)((long long)h * 1280 / 720); }
    if (pw <= 0 || ph <= 0) return;
    int gx = (int)((long long)(x - (w - pw) / 2) * 1280 / pw), gy = (int)((long long)(y - (h - ph) / 2) * 720 / ph);
    std::lock_guard<std::mutex> g(s_lock);
    if (s_active[0] == '#') {                    /* the title's screen border shrinks these */
        const int bw = 1280 - s_border[0] - s_border[1], bh = 720 - s_border[2] - s_border[3];
        if (bw > 640 && bw < 1280) gx = (gx - s_border[0]) * 1280 / bw;
        if (bh > 360 && bh < 720) gy = (gy - s_border[2]) * 720 / bh;
    }
    if (gx != s_mx || gy != s_my) { s_mx = gx; s_my = gy; s_moved = true; }
    if (s_slider && msg == WM_MOUSEMOVE) {
        if (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) slide();
        else s_slider = 0;
    }
    if (s_active.empty() || GetTickCount64() - s_active_ms >= 500) return;
    const auto it = s_pages.find(s_active);
    const Page now_shown = msg != WM_LBUTTONDOWN || it == s_pages.end() ? Page() : shown(s_active, it->second);
    switch (msg) {
    case WM_LBUTTONDOWN:
        s_slider = 0;
        if (s_active[0] == '#' && s_my >= s_legend_y0 && s_my < s_legend_y1) {
            for (const Legend& l : s_legend)
                if (l.button && s_mx >= l.x0 && s_mx < l.x1 && s_queue.size() < 4) { s_queue.push_back(l.button); break; }
            break;
        }
        if (it != s_pages.end() && it->second.buttons) {   /* a message with one button: anywhere will do */
            if (s_legend.size() == 1 && s_legend[0].button && s_queue.size() < 4) s_queue.push_back(s_legend[0].button);
            break;
        }
        if (it != s_pages.end() && !under(now_shown)) {
            const uint16_t b = movie_legend();
            if (b) { if (s_queue.size() < 4) s_queue.push_back(b); break; }
        }
        if (it == s_pages.end() || it->second.items.empty() || under(now_shown) || s_blocked >= 0 || !it->second.tabs.empty() || !it->second.more.empty()) { s_click = true; s_moved = true; }
        break;
    case WM_RBUTTONDOWN:
        if (s_queue.size() < 4) s_queue.push_back(CIRCLE);
        break;
    case WM_MOUSEWHEEL:
        if (wheel && s_queue.size() < 4) s_queue.push_back(wheel > 0 ? UP : DOWN);
        break;
    }
}

float rdf(uint32_t ea) { const uint32_t v = rd32(ea); float f; memcpy(&f, &v, 4); return f; }
int rd16(uint32_t ea) { return vm_base[ea] << 8 | vm_base[ea + 1]; }

bool hidden(uint32_t w) { const int mask = rd16(w + 6); return mask && (rd16(w + 2) & mask) == rd16(w + 4); }

/* A row of tabs: its Selector at +8 (count at +0x20), at +0x10 three words a tab, the
 * second one its button (box at +0x14 from the row's corner), the row's size and corner
 * at +0x14, the first and last tab shown at +0x28, the one selected at +0x4A, the width
 * of << and >> at +0x66. */
void tabs(uint32_t w, uint32_t place)
{
    const uint32_t sel = rd32(w + 8), list = rd32(w + 0x10);
    if (!sel || !list) return;
    const int first = (int16_t)rd16(w + 0x28), last = (int16_t)rd16(w + 0x2A), cur = (int8_t)vm_base[w + 0x4A];
    const float s = rdf(place + 12), x = rdf(place + 4) + s * (int)rd32(w + 0x1C), y = rdf(place + 8) + s * (int)rd32(w + 0x20);
    std::lock_guard<std::mutex> g(s_lock);
    if (s_drawn.size() > 200) return;
    for (int k = 0; k < 4; k++) s_border[k] = (int)rd32(0x00F710D4 + 4 * k);
    bool before = false, after = false;
    int y0 = 0, y1 = 0;
    for (int n = 0; n < vm_base[sel + 0x20]; n++) {
        const uint32_t b = rd32(list + 12 * n + 4);
        if (!b || hidden(b) || rd16(b + 2) & 4) continue;
        if (n < first) { before = true; continue; }
        if (n > last) { after = true; continue; }
        Item i{0, (int)(x + s * rd16(b + 0x14)), (int)(y + s * rd16(b + 0x16)), 0, 0};
        i.x1 = i.x0 + (int)(s * rd16(b + 0x18)); y0 = i.y0;
        i.y1 = y1 = i.y0 + (int)(s * rd16(b + 0x1A));
        i.kind = TAB; i.ea = b;
        s_drawn.push_back(i);
        if (n == cur) s_drawn_focus.push_back(b);
    }
    const int side = (int)(s * (rd16(w + 0x66) + 8)), x1 = (int)(x + s * (int)rd32(w + 0x14));
    Item m{0, (int)x, y0, (int)x + side, y1};
    m.kind = MORE;
    if (before) { m.v = LEFT; s_drawn.push_back(m); }
    if (after) { m.x0 = x1 - side; m.x1 = x1; m.v = RIGHT; s_drawn.push_back(m); }
}

/* The buttons named along the bottom: at +8 the text as drawn (UTF-16, a button is a control
 * character), centred in the box at +0x4D8. Widths in letters, as seen on screen: a button
 * 1.8, a space 0.7; a letter is 0.39 of the box's height. */
void legend(uint32_t w, uint32_t place)
{
    std::vector<Legend> all;
    const float s = rdf(place + 12), y = rdf(place + 8) + s * rd16(w + 0x4DA), h = s * rd16(w + 0x4DE);
    const float letter = 0.39f * h;
    float x = 0, end = 0;
    for (int i = 0; i < 0x80; i++) {
        const int c = rd16(w + 8 + 2 * i);
        if (!c) break;
        if (c < 0x20) {
            if (!all.empty()) all.back().x1 = (int)end;
            all.push_back({(uint16_t)(c == 0x0E ? CROSS : c == 0x0F ? CIRCLE : c == 0x10 ? TRIANGLE : 0), (int)x, 0});
            x += 1.8f * letter;
        } else x += c == ' ' ? 0.7f * letter : letter;
        if (c != ' ') end = x;
    }
    if (all.empty()) return;
    all.back().x1 = (int)end;
    const int left = (int)(rdf(place + 4) + s * (rd16(w + 0x4D8) + rd16(w + 0x4DC) * 0.5f) - (all[0].x0 + end) / 2), pad = (int)(0.6f * letter);
    for (Legend& l : all) { l.x0 += left - pad; l.x1 += left + pad; }
    std::lock_guard<std::mutex> g(s_lock);
    for (int k = 0; k < 4; k++) s_border[k] = (int)rd32(0x00F710D4 + 4 * k);
    s_legend = all;                              /* a message over a menu is drawn last */
    s_legend_y0 = (int)y - 4; s_legend_y1 = (int)(y + h) + 4;
    s_legend_drawn = true;
}

/* A widget: its type, then at +2 its state (1 and 2: has the focus, 4: disabled),
 * and at +4/+6 when it is hidden (state & [+6] == [+4]).
 * A place: opacity, x, y, scale; what a widget draws goes to x + scale * its own. */
void drawn(uint32_t w, uint32_t place)
{
    const int type = vm_base[w], state = rd16(w + 2);
    if (hidden(w)) return;
    if (setting() == 2) {
        static std::unordered_map<uint32_t, int> seen;
        int& n = seen[w];
        if (n != (type << 16 | state) + 1) {
            n = (type << 16 | state) + 1;
            fprintf(stderr, "[mouse-w] %08X type %02X state %04X at %.1f,%.1f *%.3f op %.2f:", w, type, state, rdf(place + 4), rdf(place + 8), rdf(place + 12), rdf(place));
            for (int i = 0; i < 0x30; i += 4) fprintf(stderr, " %08X", rd32(w + i));
            fprintf(stderr, "\n");
        }
    }
    if (type == 0x1D) { legend(w, place); return; }
    if (type == 0x1A) { tabs(w, place); return; }
    if ((type != 0x2A && type != 0x14) || state & 4) return;
    const float s = rdf(place + 12), x = rdf(place + 4) + s * rd16(w + 8), y = rdf(place + 8) + s * rd16(w + 10);
    Item i{0, (int)x, (int)y, (int)(x + s * rd16(w + 12)), (int)(y + s * rd16(w + 14))};
    i.ea = w; i.x = x; i.scale = s;
    if (type == 0x2A) { i.kind = ROW; i.v = (int)(x + s * rd16(w + 0x20)); }
    else { i.kind = SLIDER; i.x0 -= (int)(200 * s); i.v = i.x1; }   /* its name is on the left */
    std::lock_guard<std::mutex> g(s_lock);
    if (s_drawn.size() > 200) return;            /* no menu update for long: not a menu */
    for (int k = 0; k < 4; k++) s_border[k] = (int)rd32(0x00F710D4 + 4 * k);
    s_drawn.push_back(i);
    if ((state & 3) == 3) s_drawn_focus.push_back(w);
}

/* The page of a menu made of widgets: its rows or sliders once one of them has the
 * focus, else its tabs. Empty when nothing has the focus (the HUD). s_lock is held. */
std::string in_game(uint32_t menu)
{
    char name[16];
    snprintf(name, sizeof name, "#%08X", menu);
    static ULONGLONG last, last_legend;
    static std::string shown;
    const ULONGLONG now = GetTickCount64();
    std::vector<Item> all;
    std::vector<uint32_t> focus;
    all.swap(s_drawn);
    focus.swap(s_drawn_focus);
    const auto has = [&](const Item& i) { return std::find(focus.begin(), focus.end(), i.ea) != focus.end(); };
    bool rows = false;
    for (const Item& i : all) rows |= i.kind > MORE && has(i);
    Page p;
    p.focus = -1;
    for (Item i : all) {
        if (rows && i.kind == TAB) { i.index = has(i) ? 0 : 1; p.tabs.push_back(i); continue; }
        if (i.kind == MORE) { if (!rows) p.more.push_back(i); continue; }
        if (!rows && i.kind != TAB) continue;
        i.index = (int)p.items.size();
        if (has(i)) p.focus = i.index;
        p.items.push_back(i);
    }
    if (s_legend_drawn) last_legend = now;
    s_legend_drawn = false;
    /* a message, the results: only buttons */
    if (p.focus < 0 && !s_legend.empty() && now - last_legend < 150 && !(shown == name && !s_pages[name].buttons && now - last < 150)) {
        if (shown != name && !shown.empty()) s_pages.erase(shown);
        Page& q = s_pages[name] = Page();
        q.buttons = true;
        if (setting() == 2 && (shown != name)) {
            fprintf(stderr, "[mouse] %s buttons y %d..%d:", name, s_legend_y0, s_legend_y1);
            for (const Legend& l : s_legend) fprintf(stderr, " %04X:%d..%d", l.button, l.x0, l.x1);
            fprintf(stderr, "\n");
        }
        last = now;
        return shown = name;
    }
    if (p.focus < 0) {                           /* an update without a picture in between */
        if (shown == name && now - last < 150) return shown;
        if (!shown.empty()) s_pages.erase(shown);
        shown.clear();
        return shown;
    }
    if (shown != name && !shown.empty()) s_pages.erase(shown);
    const auto old = s_pages.find(name);
    if (old == s_pages.end() || old->second.items.size() != p.items.size() || old->second.tabs.size() != p.tabs.size()
        || old->second.items[0].ea != p.items[0].ea) {
        s_blocked = -1;                          /* another list: the pointer may be on something */
        if (old != s_pages.end()) s_moved = true;
        if (setting() == 2) {
            fprintf(stderr, "[mouse] %s focus %d tabs %d:", name, p.focus, (int)p.tabs.size());
            for (const Item& i : p.items) fprintf(stderr, " %d:%d,%d,%d,%d,%d", i.index, i.x0, i.y0, i.x1, i.y1, i.v);
            fprintf(stderr, "\n");
        }
    }
    s_pages[name] = p;
    last = now;
    return shown = name;
}

} // namespace

/* The list of the title's own pages (pause, its questions) that has the focus: which one is chosen and how many stand there; -1: none. */
static std::atomic<int> s_list{ -1 };
int tm_menu_list(int& count) { const int v = s_list; count = v < 0 ? 0 : v >> 8; return v < 0 ? -1 : v & 255; }

/* Is this a match with players on other machines? The title's own word (0x01205868: 0 none, 1 LAN, 2 and 3 online) is set on the way into
 * the LAN lobby and stays when the player goes back, so a match alone after that still looked like one: no records, no replay, no
 * editor, no cheats. ONE PLAYER, the split screen's modes and the story's saves can only be reached from the main menu, and
 * nobody from outside can be in what follows them; the main menu and the network's own pages end that again. */
static std::atomic<bool> s_alone{ false }, s_story{ false };
extern "C" int tm_network_match(void) { return vm_read32(0x01205868u) != 0 && !s_alone; }
extern "C" int tm_story_match(void) { return s_story; }
static void which_mode(const char* movie)
{
    if (!movie[0]) return;
    if (!strcmp(movie, "StorySaveMenu") || !strcmp(movie, "StoryMainMenu")) s_story = true; else if (!strcmp(movie, "MainMenu") || !strcmp(movie, "_1pModes") || !strcmp(movie, "mpMenu") || !strcmp(movie, "_2pModes")) s_story = false;
    const bool alone = !strcmp(movie, "_1pModes") || !strcmp(movie, "_2pModes") || !strcmp(movie, "StorySaveMenu"), open = !strcmp(movie, "MainMenu") || !strcmp(movie, "mpMenu") || !strncmp(movie, "_lan", 4) || !strncmp(movie, "_gameRoom", 9);
    if (alone && !s_alone.exchange(true) && vm_read32(0x01205868u)) fprintf(stderr, "[mode] page %s: no network match from here on (the title still says %u)\n", movie, vm_read32(0x01205868u)); else if (open) s_alone = false;
}

/* MenuMgr::update(this): 4 stacks of 10 menus from +0x14, their depths at +0x2A10;
 * a menu's page name is at +0x5D. */
extern "C" int tm_roam_on(void);
extern "C" void tm_menu_mouse_manager(uint32_t mgr)   /* after each update (hle_extra.cpp) */
{
    if (!mgr) return;
    const uint32_t depth = rd32(mgr + 0x2A10);
    if (depth < 1 || depth > 10) return;
    const uint32_t menu = rd32(mgr + 0x10 + depth * 4);
    if (!menu) return;
    char movie[33] = {};
    memcpy(movie, vm_base + menu + 0x5D, 32);
    which_mode(movie);
    if (!strcmp(movie, "GameSetup_1P")) { if (!tm_roam_on()) tm_world_setup(menu); } else tm_arena_setup(!strcmp(movie, "_1pModes") || !strcmp(movie, "MainMenu") ? ~0u : 0);
    if (!setting()) return;
    std::lock_guard<std::mutex> g(s_lock);
    const std::string widgets = in_game(menu), name = movie[0] ? movie : widgets;
    { const auto it = s_pages.find(widgets); s_list = it == s_pages.end() || widgets.empty() || it->second.focus < 0 || it->second.items.empty() ? -1 : (int)it->second.items.size() << 8 | (it->second.focus & 255); }
    if (s_slider_to >= 0) {
        if (s_slider && vm_base[s_slider] == 0x14) {
            uint32_t v;
            memcpy(&v, &s_slider_to, 4);
            for (int i = 0; i < 4; i++) vm_base[s_slider + 0x38 + i] = (uint8_t)(v >> (24 - 8 * i));
        }
        s_slider_to = -1;
    }
    if (!cellPad_keyboard_active()) g_rsx_window_pointer = 0;   /* a controller plays: no pointer */
    s_menu = menu;
    if (s_active != name) {
        if (setting() == 2) fprintf(stderr, "[mouse] active menu: %s (depth %u)\n", name.c_str(), depth);
        s_active = name;
        s_no_page = name.empty();
        s_blocked = -1;
    }
    s_active_ms = GetTickCount64();
}

/* Selector::setIndex(this, index), on this thread's own context, not on a copy: stwcx/stdcx fail forever in any other (the paint shop froze on that). */
static void set_index(ppu_context* ctx, uint32_t sel, int index)
{
    const ppu_context regs = *ctx;
    ctx->gpr[1] -= 0x100;
    ctx->gpr[3] = sel;
    ctx->gpr[4] = (uint64_t)index;
    func_005E0DF8(ctx);
    while (g_trampoline_fn) { void (*tf)(void*) = g_trampoline_fn; g_trampoline_fn = 0; tf(ctx); }
    const uint64_t ra = ctx->reserve_addr, rv = ctx->reserve_value;
    const int rok = ctx->reserve_valid;
    *ctx = regs;
    ctx->reserve_addr = ra; ctx->reserve_value = rv; ctx->reserve_valid = rok;
}

/* After each update of the menus (hle_extra.cpp): off a row that is switched off (first_row). Here and not in updateFocus: the page compares
 * its row with that of its last update, and only then shows the new one's text. */
void tm_roam_frame(ppu_context* ctx, uint32_t menu, const char* page);      /* free_roam.cpp */
void tm_match_cars_frame(uint32_t menu, const char* page);      /* match_cars.cpp */
extern "C" void tm_menu_mouse_rows(ppu_context* ctx, uint32_t mgr)
{
    const uint32_t depth = mgr ? rd32(mgr + 0x2A10) : 0, menu = depth >= 1 && depth <= 10 ? rd32(mgr + 0x10 + depth * 4) : 0;
    char page[33] = {}; if (menu) memcpy(page, vm_base + menu + 0x5D, 32);
    tm_game_options_frame(ctx, page); tm_roam_frame(ctx, menu, page); tm_match_cars_frame(menu, page);
    if (!menu || rd32(menu) != 0x00CEFEA8u) return;      /* DISPLAY OPTIONS */
    const uint32_t sel = rd32(menu + 0xFC); const int first = first_row("displayMenu");
    if (sel >= 0x10000 && sel < 0x50000000u && vm_base[menu + 0x178] && (int8_t)vm_base[sel + 0x30] < first) set_index(ctx, sel, first);
}

/* The object behind `focus`: every menu reads it with lwz r4,off(menu) and
 * lbz r4,0x30(r4) just before the call. */
static uint32_t selector(ppu_context* ctx, int focus)
{
    uint32_t pc = (uint32_t)ctx->lr - 4;
    bool byte = false;
    for (int i = 0; i < 6; i++) {
        const uint32_t w = rd32(pc -= 4), ra = w >> 16 & 31;
        if (!byte) { byte = w == 0x88840030u; continue; }
        if (w >> 21 != (32u << 5 | 4u)) continue;
        const uint32_t sel = rd32((uint32_t)ctx->gpr[ra] + (uint32_t)(int32_t)(int16_t)w);
        return ra != 4 && sel > 0x10000 && sel < 0x50000000u && (int8_t)vm_base[sel + 0x30] == focus ? sel : 0;
    }
    return 0;
}

void func_005CD270(ppu_context* ctx)
{
    const uint32_t menu = (uint32_t)ctx->gpr[3];
    const int focus = (int8_t)ctx->gpr[4];
    if ((uint32_t)ctx->lr == 0x003E2B34u) tm_arena_setup(menu);      /* the setup page of a challenge, between its buttons and its texts */
    if (setting() && menu && focus >= 0) {
        char name[33] = {};
        memcpy(name, vm_base + menu + 0x5D, 32);
        int jump = -1;
        const uint32_t own = selector(ctx, focus);
        {
            std::lock_guard<std::mutex> g(s_lock);
            s_sel[name] = own;
            const auto it = s_pages.find(name);
            if (s_jump >= 0 && s_active == name) jump = s_jump;
            else if (focus == s_unseen && GetTickCount64() - s_unseen_ms < 200) return;
            else if (it != s_pages.end()) { it->second.focus = focus; if (s_active == name) s_unseen = -1; }
        }
        const uint32_t sel = jump >= 0 ? own : 0;
        if (sel && jump < vm_base[sel + 0x20]) {
            set_index(ctx, sel, jump);
            std::lock_guard<std::mutex> g(s_lock);
            const auto it = s_pages.find(name);
            if (it != s_pages.end()) it->second.focus = jump;
            s_unseen = jump; s_unseen_ms = GetTickCount64();
            s_jump = -1;
            return;
        }
    }
    func_005CD270_lifted(ctx);
}

void func_005B37E8(ppu_context* ctx)
{
    const uint32_t cmd = (uint32_t)ctx->gpr[5], arg = (uint32_t)ctx->gpr[6];
    if (cmd && !strcmp((const char*)vm_base + cmd, "tmMenu")) { if (arg) report((const char*)vm_base + arg); return; }
    func_005B37E8_lifted(ctx);
}

void func_005BD56C(ppu_context* ctx)
{
    const uint32_t w = (uint32_t)ctx->gpr[3], place = (uint32_t)ctx->gpr[4];
    if (setting() && w && place) drawn(w, place);
    func_005BD56C_lifted(ctx);
}

extern "C" int tm_menu_mouse_on(void) { return setting() != 0; }
/* Which part of the page in front has the focus, from 0; -1 = not known (replay.cpp). */
extern "C" int tm_menu_mouse_focus(void) { std::lock_guard<std::mutex> g(s_lock); const auto it = s_pages.find(s_active); return s_active.empty() || it == s_pages.end() || it->second.items.empty() ? -1 : it->second.focus; }
/* The name of the page that takes input now, "" = none (replay.cpp). */
extern "C" void tm_menu_mouse_page(char* name, int size) { std::lock_guard<std::mutex> g(s_lock); snprintf(name, size, "%s", GetTickCount64() - s_active_ms < 500 ? s_active.c_str() : ""); }
extern "C" void tm_menu_mouse_init(void)
{
    if (!setting()) return;
    g_rsx_window_mouse_hook = mouse;
    g_cellPad_keyboard_extra = poll;
    cellPad_in_match = [] { return (int)tm_match_loaded; };
    /* The controller somebody plays with is gone: START, which opens the pause page (and would close an open one). */
    cellPad_unplugged_hook = [](uint32_t port) {
        const int pause = tm_match_loaded && s_no_page;
        fprintf(stderr, "[pad] the controller of player %u is gone%s\n", port + 1, pause ? ": pause" : "");
        return pause; };
}

#else   /* other systems and releases: no menu mouse (the hooks exist only in the UK lift) */
extern "C" int tm_network_match(void) { return 0; }
extern "C" int tm_story_match(void) { return 0; }
extern "C" int tm_menu_mouse_on(void) { return 0; }
extern "C" int tm_menu_mouse_focus(void) { return -1; }
extern "C" void tm_menu_mouse_init(void) {}
extern "C" void tm_menu_mouse_manager(unsigned) {}
extern "C" void tm_menu_mouse_rows(struct ppu_context*, unsigned) {}
#endif
