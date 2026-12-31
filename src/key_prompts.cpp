/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Button prompts that follow the device in use: the PS3 symbols while a
 * controller plays, the keyboard's own keys (SPACE for cross and so on) while
 * the keyboard does. TM_KEY_PROMPTS=pad or kb pins one of them, =flip swaps
 * every 5 s (tests), =off leaves the game's files alone.
 *
 * TM_PAD_STYLE=xbox names the controller's buttons as an Xbox one does (A, B, X,
 * Y, LB, RT ...); =ps, the default, keeps the game's own. It is read once at the
 * start: "the controller's face" below is then the Xbox one.
 *
 * The title draws buttons in three ways, so there are three parts:
 *
 * 1. Menus: vector shapes in the Scaleform movie ui/gfx/ui.gfx. When the title
 *    opens it, a copy is made in which each button shape is a sprite with two
 *    faces, and a few ActionScript bytes in the sprite pick the face from a
 *    number stored in the script itself. That number is what gets rewritten in
 *    guest memory (found by its marker) when the device changes, so menus
 *    already on screen change too.
 * 2. Textures: the symbols of the game's own font (specials.rtt) and the small
 *    round buttons in the match HUD's atlas. A second version is drawn here with
 *    the keys, and the texture is overwritten in guest memory.
 * 3. Words in the localised text ("TAP R2 BUTTON TO USE"): replaced as the
 *    title looks the string up, so text already on screen keeps its wording.
 *
 * Everything is made from the player's own copy at run time and stays on their
 * PC (keyprompts\ next to the exe); nothing of it is part of this repository.
 *
 * The keys are those of ps3recomp's PAD_KEYBOARD_LAYOUT=twin (cellPad.c), as
 * PAD_KEYS remaps them. With PAD_BUTTONS the controller's face shows, for every
 * button of the game, the one on the player's controller that presses it. */
#if defined(_WIN32) && defined(TM_TITLE_BCES01400)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "hud.h"
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

extern "C" uint8_t* vm_base;
extern "C" const char* ppu_vfs_root;
extern "C" int cellPad_keyboard_active(void);
extern "C" const char* cellPad_key_name(const char* action);
extern "C" int cellPad_button_from(const char* action);
extern "C" int cellPad_first_kind(void);
extern "C" int cellPad_has_motion(uint32_t port);
extern "C" const char* (*g_ppu_fs_override_hook)(const char* guest_path);
extern "C" int tm_inflate(uint8_t* out, uint32_t out_cap, const uint8_t* src, uint32_t src_len);

extern "C" volatile int g_tm_roam_row = 0;      /* the page behind SINGLE PLAYER has a button for FREE ROAM (free_roam.cpp) */
extern "C" volatile int g_tm_setup_lines = 0;   /* the settings of a challenge have four lines more (match_cars.cpp) */
extern "C" volatile int g_tm_exit_row = 0;      /* the main menu has a button for EXIT (main_menu.cpp) */
extern "C" int tm_menu_mouse_on(void);      /* src/menu_mouse.cpp */
extern "C" void tm_menu_mouse_init(void);

namespace {

typedef std::vector<uint8_t> Bytes;

enum { KP_OFF, KP_AUTO, KP_PAD, KP_KB, KP_FLIP };

bool kp_xbox()
{
    static const bool v = [] {
        const char* e = getenv("TM_PAD_STYLE");
        if (e && *e && _stricmp(e, "auto")) return !_stricmp(e, "xbox");
        int kind = 0;                                /* a pad read directly answers after a moment */
        for (int i = 0; i < 16 && !(kind = cellPad_first_kind()); i++) Sleep(25);
        fprintf(stderr, "[keys] controller at the start: %s\n", kind == 1 ? "Xbox" : kind ? "PlayStation or Switch" : "none");
        return kind == 1;
    }();
    return v;
}

/* The colours of the Xbox letters. */
const uint32_t XB_A = 0x6CC24A, XB_B = 0xE8483F, XB_X = 0x46A5F0, XB_Y = 0xF2C230, XB_GREY = 0xE6E0D2;

/* A controller's buttons, in the order cellPad_button_from() counts them: how
 * each is called and coloured. ps_text is what the localised text calls it. */
struct PadButton { const char* action; const char* ps; const char* ps_text; uint32_t ps_rgb; const char* xbox; const char* xbox_text; uint32_t xbox_rgb; bool disc; };
const PadButton PAD_BUTTON[16] = {
    { "up", "UP", "up", XB_GREY, "UP", "up", XB_GREY, false }, { "down", "DOWN", "down", XB_GREY, "DOWN", "down", XB_GREY, false },
    { "left", "LEFT", "left", XB_GREY, "LEFT", "left", XB_GREY, false }, { "right", "RIGHT", "right", XB_GREY, "RIGHT", "right", XB_GREY, false },
    { "cross", "\x01", "x", 0x98A4D8, "A", "A", XB_A, true }, { "circle", "\x02", "circle", 0xE8646C, "B", "B", XB_B, true },
    { "square", "\x03", "square", 0xD886BC, "X", "X", XB_X, true }, { "triangle", "\x04", "triangle", 0x39CC98, "Y", "Y", XB_Y, true },
    { "l1", "L1", "L1", XB_GREY, "LB", "LB", XB_GREY, false }, { "r1", "R1", "R1", XB_GREY, "RB", "RB", XB_GREY, false },
    { "l2", "L2", "L2", XB_GREY, "LT", "LT", XB_GREY, false }, { "r2", "R2", "R2", XB_GREY, "RT", "RT", XB_GREY, false },
    { "l3", "L3", "L3", XB_GREY, "LS", "LS", XB_GREY, false }, { "r3", "R3", "R3", XB_GREY, "RS", "RS", XB_GREY, false },
    { "start", "START", "start", XB_GREY, "MENU", "Menu", XB_GREY, false }, { "select", "SELECT", "select", XB_GREY, "VIEW", "View", XB_GREY, false } };

int pad_index(const char* action)
{
    for (int i = 0; i < 16; i++) if (!strcmp(PAD_BUTTON[i].action, action)) return i;
    return -1;
}
/* The button that presses `action`, "-" (index -1) when none does. The four
 * signs are the characters 1 to 4: only sign_mask() can draw them. */
const PadButton& pad_for(const char* action)
{
    static const PadButton none = { "", "-", "-", XB_GREY, "-", "-", XB_GREY, false };
    const int i = cellPad_button_from(action);
    return i < 0 ? none : PAD_BUTTON[i];
}
bool pad_moved(const char* action) { return cellPad_button_from(action) != pad_index(action); }
bool pad_remapped()
{
    static const bool v = [] { for (const PadButton& b : PAD_BUTTON) if (pad_moved(b.action)) return true; return false; }();
    return v;
}

int kp_setting()
{
    static const int v = [] {
        const char* e = getenv("TM_KEY_PROMPTS");
        const char* l = getenv("PAD_KEYBOARD_LAYOUT");
        if (e && !strcmp(e, "pad"))  return (int)KP_PAD;
        if (e && !strcmp(e, "kb"))   return (int)KP_KB;
        if (e && !strcmp(e, "flip")) return (int)KP_FLIP;
        if (e && (!strcmp(e, "off") || !strcmp(e, "0"))) return (int)KP_OFF;
        if (!l || strcmp(l, "twin")) return kp_xbox() || pad_remapped() ? (int)KP_PAD : (int)KP_OFF;   /* the names below are that layout's */
        return (int)KP_AUTO;
    }();
    return v;
}

bool kp_want_keyboard()
{
    switch (kp_setting()) {
    case KP_KB:   return true;
    case KP_FLIP: return (GetTickCount64() / 5000) & 1;
    case KP_AUTO: return cellPad_keyboard_active() != 0;
    default:      return false;
    }
}

volatile LONG s_keyboard;            /* what is shown now */
volatile LONG s_scan_until_tick;     /* GetTickCount: look for new copies until then */

bool read_file(const std::string& path, Bytes& out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? (size_t)n : 0);
    const bool ok = n > 0 && fread(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

/* ---- 1. the Scaleform movie ------------------------------------------- */

const uint32_t KP_MAGIC = 0x424B4D54u;   /* "TMKB", little-endian in the script */

struct Bits {
    Bytes b; int left = 0;
    void put(uint32_t v, int n) {
        while (n--) {
            if (!left) { b.push_back(0); left = 8; }
            b.back() |= (uint8_t)(((v >> n) & 1u) << --left);
        }
    }
    void align() { left = 0; }
};

void u16le(Bytes& o, uint32_t v) { o.push_back((uint8_t)v); o.push_back((uint8_t)(v >> 8)); }
void u32le(Bytes& o, uint32_t v) { u16le(o, v); u16le(o, v >> 16); }
void append(Bytes& o, const Bytes& a) { o.insert(o.end(), a.begin(), a.end()); }
void tag(Bytes& o, int code, const Bytes& body)
{
    if (body.size() < 63) {
        u16le(o, (uint32_t)code << 6 | (uint32_t)body.size());
    } else {
        u16le(o, (uint32_t)code << 6 | 63u);
        u32le(o, (uint32_t)body.size());
    }
    append(o, body);
}

int sbits(int v) { int n = 1; while (v < -(1 << (n - 1)) || v >= (1 << (n - 1))) n++; return n; }

Bytes rect(int x0, int x1, int y0, int y1)
{
    const int n = std::max(std::max(sbits(x0), sbits(x1)), std::max(sbits(y0), sbits(y1)));
    Bits w;
    w.put((uint32_t)n, 5);
    w.put((uint32_t)x0, n); w.put((uint32_t)x1, n); w.put((uint32_t)y0, n); w.put((uint32_t)y1, n);
    return w.b;
}

/* DefineShape2: a filled, outlined key cap with cut corners, or a disc. Twips. */
Bytes key_shape(uint16_t id, int x0, int x1, int y0, int y1, int cx, int cy, int line, uint32_t rgb, bool disc)
{
    Bytes o;
    u16le(o, id);
    append(o, rect(x0 - line, x1 + line, y0 - line, y1 + line));
    const uint8_t fill[] = { 1, 0x00, 0x1E, 0x1E, 0x1E };
    o.insert(o.end(), fill, fill + sizeof fill);
    o.push_back(1); u16le(o, (uint32_t)line);
    const uint8_t edge[] = { (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb };
    o.insert(o.end(), edge, edge + sizeof edge);
    Bits w;
    w.put(1, 4); w.put(1, 4);                      /* one fill bit, one line bit */
    std::vector<int> px = { x0 + cx, x1 - cx, x1, x1, x1 - cx, x0 + cx, x0, x0, x0 + cx };
    std::vector<int> py = { y0, y0, y0 + cy, y1 - cy, y1, y1, y1 - cy, y0 + cy, y0 };
    if (disc) {
        const int N = 32;
        px.assign(N + 1, 0); py.assign(N + 1, 0);
        for (int i = 0; i <= N; i++) {             /* clockwise on screen: y points down */
            const float a = (float)(i % N) * 6.2831853f / N;
            px[i] = (int)((x0 + x1) / 2 + (x1 - x0) / 2 * cosf(a));
            py[i] = (int)((y0 + y1) / 2 + (y1 - y0) / 2 * sinf(a));
        }
    }
    /* style change: move, fill1 = 1, line = 1 (fill1 is right of a clockwise edge) */
    w.put(0, 1); w.put(0x0D, 5);
    const int n = std::max(sbits(px[0]), sbits(py[0]));
    w.put((uint32_t)n, 5); w.put((uint32_t)px[0], n); w.put((uint32_t)py[0], n);
    w.put(1, 1); w.put(1, 1);
    for (size_t i = 1; i < px.size(); i++) {
        const int dx = px[i] - px[i - 1], dy = py[i] - py[i - 1];
        const int k = std::max(2, std::max(sbits(dx), sbits(dy)));
        w.put(3, 2); w.put((uint32_t)(k - 2), 4);  /* straight edge, general form */
        w.put(1, 1); w.put((uint32_t)dx, k); w.put((uint32_t)dy, k);
    }
    w.put(0, 6);
    append(o, w.b);
    return o;
}

/* DefineEditText, centred, in the movie's own font (character 1). */
Bytes key_text(uint16_t id, int x0, int x1, int y0, int y1, int height, const char* s, uint32_t rgb)
{
    Bytes o;
    u16le(o, id);
    append(o, rect(x0, x1, y0, y1));
    o.push_back(0x8D); o.push_back(0x31);
    u16le(o, 1); u16le(o, (uint32_t)height);
    o.push_back((uint8_t)(rgb >> 16)); o.push_back((uint8_t)(rgb >> 8)); o.push_back((uint8_t)rgb); o.push_back(0xFF);
    o.push_back(2);                                /* centre */
    for (int i = 0; i < 4; i++) u16le(o, 0);
    o.push_back(0);
    o.insert(o.end(), s, s + strlen(s) + 1);
    return o;
}

struct Fit { float sx, sy; int tx, ty; };         /* scale, then move (twips) */

Bytes place(int depth, uint16_t id, const char* name = nullptr, const Fit* fit = nullptr)
{
    Bytes o;
    o.push_back(name ? 0x26 : 0x06); u16le(o, (uint32_t)depth); u16le(o, id);
    if (fit) {
        const int sx = (int)(fit->sx * 65536), sy = (int)(fit->sy * 65536);
        const int n = std::max(sbits(sx), sbits(sy)), m = std::max(sbits(fit->tx), sbits(fit->ty));
        Bits w;
        w.put(1, 1); w.put((uint32_t)n, 5); w.put((uint32_t)sx, n); w.put((uint32_t)sy, n);
        w.put(0, 1);
        w.put((uint32_t)m, 5); w.put((uint32_t)fit->tx, m); w.put((uint32_t)fit->ty, m);
        append(o, w.b);
    } else {
        o.push_back(0);                            /* identity matrix */
    }
    if (name) o.insert(o.end(), name, name + strlen(name) + 1);
    return o;
}

struct Face {
    uint16_t id;          /* the shape in the movie */
    const char* key;      /* nullptr: nothing in keyboard mode */
    float cx, cy;         /* its centre, in its own pixels */
    float sx, sy;         /* the scale the movie usually places it with */
    float left, right;    /* cap from the centre, in pixels on the stage; 0,0 = no cap */
    uint32_t rgb;
};
Face FACES[] = {
    {  48, nullptr, 0, 0, 1, 1, 0, 0, 0 },                              /* disc behind the four */
    {  54, "SPACE", 0.5f,   0.0f, 0.60f, 0.61f, -38, 9,  0xE6E0D2 },    /* cross */
    {  49, "E",     0.0f,   0.0f, 0.38f, 0.40f, -12, 12, 0xE6E0D2 },    /* circle */
    {  68, "F",    -7.75f, -0.9f, 0.76f, 0.92f, -12, 12, 0xE6E0D2 },    /* triangle */
    { 102, "SHIFT",-6.0f,   0.0f, 1.08f, 1.12f, -36, 9,  0xE6E0D2 },    /* square */
    {  66, "TAB",  -5.95f,  0.0f, 2.085f,2.085f,-16, 16, 0xE6E0D2 },    /* select */
    { 225, "ENTER",-5.75f,  0.0f, 1.875f,1.875f,-35,  8, 0xE6E0D2 },    /* start; only on the story's two pages, which show it 1.5 times as large and the other caps at 0.8 */
    { 821, "2",    54.9f,  25.7f, 1.0f,  1.0f,    0,  0, 0x000000 },    /* "R2" on a pad drawing */
    { 823, "1",    52.4f,  25.7f, 1.0f,  1.0f,    0,  0, 0x000000 },    /* "L2" */
};
/* The same shapes on an Xbox controller, in the same order. */
struct XboxFace { const char* key; float left, right; uint32_t rgb; bool disc; };
const XboxFace XBOX_FACES[] = {
    { nullptr, 0, 0, 0, false },
    { "A", -12, 12, XB_A, true }, { "B", -12, 12, XB_B, true },
    { "Y", -12, 12, XB_Y, true }, { "X", -12, 12, XB_X, true },
    { "VIEW", -19, 19, XB_GREY, false }, { "MENU", -29, 11, XB_GREY, false },
    { "RT", 0, 0, 0x000000, false }, { "LT", 0, 0, 0x000000, false },
};
static_assert(sizeof XBOX_FACES / sizeof XBOX_FACES[0] == sizeof FACES / sizeof FACES[0], "one per shape");
/* The buttons those shapes stand for, in the same order. */
const char* const FACE_ACTION[] = { nullptr, "cross", "circle", "triangle", "square", "select", "start", "r2", "l2" };
const uint16_t KP_NEW_ID = 0x4000;
int s_scripts;    /* scripts with a flag in the movie */

const Face* face_of(uint32_t id)
{
    for (const Face& f : FACES) if (f.id == id) return &f;
    return nullptr;
}

/* The names of the keys as bound now. A cap drawn for another name than the
 * default one keeps its right edge and takes the width the name needs. */
void name_faces()
{
    static const char* const usual[] = { nullptr, "SPACE", "E", "F", "SHIFT", "TAB", "ENTER", "2", "1" };
    for (size_t i = 1; i < sizeof FACES / sizeof FACES[0]; i++) {
        Face& f = FACES[i];
        const char* name = cellPad_key_name(FACE_ACTION[i]);
        if (!strcmp(name, usual[i])) continue;
        f.key = name;
        if (f.left == f.right) continue;
        const size_t n = strlen(name);
        if (n == 1) { const float mid = (f.left + f.right) / 2; f.left = mid - 12; f.right = mid + 12; }
        else f.left = f.right - (12.0f + 7.0f * (float)n);
    }
}

struct TagRef { int code; uint32_t start, body, len; };
bool next_tag(const Bytes& b, uint32_t p, uint32_t end, TagRef& t)
{
    if (p + 2 > end) return false;
    const uint32_t h = b[p] | b[p + 1] << 8;
    t.start = p; t.code = (int)(h >> 6); t.len = h & 63; t.body = p + 2;
    if (t.len == 63) {
        if (p + 6 > end) return false;
        memcpy(&t.len, &b[p + 2], 4);
        t.body = p + 6;
    }
    return t.len <= end - t.body;
}

/* A placement that swaps the character at a depth in place (move + character)
 * is written as remove + place: a button is a sprite now, and players only
 * promise the in-place swap for shapes. */
void copy_sprite(Bytes& o, const Bytes& b, const TagRef& t)
{
    bool ours = false;
    TagRef k;
    for (uint32_t p = t.body + 4; next_tag(b, p, t.body + t.len, k); p = k.body + k.len)
        if (k.code == 26 && k.len >= 5 && (b[k.body] & 2) && face_of(b[k.body + 3] | b[k.body + 4] << 8)) ours = true;
    if (!ours) { o.insert(o.end(), b.begin() + t.start, b.begin() + t.body + t.len); return; }
    Bytes s(b.begin() + t.body, b.begin() + t.body + 4);
    for (uint32_t p = t.body + 4; next_tag(b, p, t.body + t.len, k); p = k.body + k.len) {
        const Bytes body(b.begin() + k.body, b.begin() + k.body + k.len);
        if (k.code == 26 && k.len >= 5 && (body[0] & 7) == 7) {
            tag(s, 28, Bytes(body.begin() + 1, body.begin() + 3));
            Bytes q = body;
            q[0] &= (uint8_t)~1u;
            tag(s, 26, q);
        } else {
            s.insert(s.end(), b.begin() + k.start, b.begin() + k.body + k.len);
        }
    }
    tag(o, t.code, s);
}

uint32_t dim(uint32_t rgb, float k) { return (uint32_t)((rgb >> 16 & 255) * k) << 16 | (uint32_t)((rgb >> 8 & 255) * k) << 8 | (uint32_t)((rgb & 255) * k); }
/* The characters of one drawn face: a cap (`id`) and its text (`id` + 1). */
void define_face(Bytes& o, uint16_t id, const Face& f, bool disc)
{
    const bool cap = f.key && f.left != f.right;
    if (cap) {
        const float x = 20.0f / f.sx, y = 20.0f / f.sy;
        const int x0 = (int)(f.cx * 20 + f.left * x), x1 = (int)(f.cx * 20 + f.right * x);
        const float half = disc ? 12.0f : 11.0f;
        const int y0 = (int)(f.cy * 20 - half * y), y1 = (int)(f.cy * 20 + half * y);
        tag(o, 22, key_shape(id, x0, x1, y0, y1, (int)(3 * x), (int)(3 * y), (int)(1.4f * std::min(x, y)),
                             disc ? f.rgb : dim(f.rgb, 0.87f), disc));
        /* a field keeps 2 px on every side: let it reach past the cap */
        const int h = (int)(16 * y);
        const int yc = (y0 + y1) / 2;
        tag(o, 37, key_text((uint16_t)(id + 1), x0 - (int)(6 * x), x1 + (int)(6 * x),
                            yc - (int)(h * 0.62f) - 40, yc + (int)(h * 0.80f), h, f.key, f.rgb));
    } else if (f.key) {
        const int xc = (int)(f.cx * 20), yc = (int)(f.cy * 20), h = 48 * 20;
        tag(o, 37, key_text((uint16_t)(id + 1), xc - 60 * 20, xc + 60 * 20,
                            yc - (int)(h * 0.62f) - 40, yc + (int)(h * 0.80f), h, f.key, f.rgb));
    }
}
/* One face as a sprite of its own: a script can hide a sprite but not a bare
 * shape. `shape` is a face with no parts of ours, the movie's own. */
void face_sprite(Bytes& o, uint16_t sprite, uint16_t id, const Face* f, uint16_t shape, const Fit* fit = nullptr)
{
    Bytes s;
    u16le(s, sprite); u16le(s, 1);
    if (!f) tag(s, 26, place(1, shape, nullptr, fit));
    else {
        if (f->key && f->left != f->right) tag(s, 26, place(1, id));
        if (f->key) tag(s, 26, place(2, (uint16_t)(id + 1)));
    }
    tag(s, 1, {});
    tag(s, 0, {});
    tag(o, 39, s);
}

struct As {                  /* a few ActionScript instructions */
    Bytes b;
    As& op(int c) { b.push_back((uint8_t)c); return *this; }
    As& s(const char* t) { op(0x96); u16le(b, (uint32_t)strlen(t) + 2); op(0); b.insert(b.end(), t, t + strlen(t) + 1); return *this; }
    As& i(int v) { op(0x96); u16le(b, 5); op(7); u32le(b, (uint32_t)v); return *this; }
    As& var(const char* n) { return s(n).op(0x1C); }
    As& dot(const char* n) { return s(n).op(0x4E); }
    As& add() { return op(0x47); }
    As& set() { return op(0x1D); }
    As& inc(const char* n) { return s(n).var(n).op(0x50).set(); }
    size_t unless() { op(0x12).op(0x9D); u16le(b, 2); u16le(b, 0); return b.size(); }   /* jump if false */
    As& undef() { op(0x96); u16le(b, 1); return op(3).op(0x49); }        /* is it undefined? */
    As& flag(bool set)                                                   /* the number after "TMKB" */
    {
        op(0x96); u16le(b, 5); op(7); u32le(b, KP_MAGIC);
        return op(0x17).i(set ? 1 : 0);
    }
    void here(size_t at) { patch(at, b.size()); }
    void back(size_t to) { op(0x99); u16le(b, 2); u16le(b, 0); patch(b.size(), to); }
    void patch(size_t at, size_t to) { const int d = (int)to - (int)at; b[at - 2] = (uint8_t)d; b[at - 1] = (uint8_t)(d >> 8); }
};

/* Which face the buttons show is a number after the marker "TMKB" in the
 * scripts below, which the prompts thread rewrites in memory. A button sets its
 * faces once, when it appears, and enters its path in _global.tmkb; one watcher
 * sees the number change and goes through that list. (Every button used to look
 * for itself every other frame, also on the hidden pages: game setup ran at 37
 * fps instead of 59.) */
void faces(As& a, const char* clip)      /* clip.p._visible = !v; clip.k._visible = v */
{
    for (const bool kb : { false, true }) {
        a.var(clip).dot(kb ? "k" : "p").s("_visible").var("v");
        if (!kb) a.op(0x12);
        a.op(0x4F);
    }
}

Bytes button_script(bool set)
{
    As a;
    a.s("v").flag(set).set();
    a.var("_global").dot("tmkv").undef().op(0x12);
    const size_t first = a.unless();
    a.s("v").var("_global").dot("tmkv").set();
    a.here(first);
    faces(a, "this");
    a.var("_global").dot("tmkb").undef();
    const size_t have = a.unless();
    a.var("_global").s("tmkb").i(0).s("Object").op(0x40).op(0x4F);
    a.var("_global").s("tmkn").i(0).op(0x4F);
    a.here(have);
    a.var("_global").dot("tmkb").var("this").op(0x45).i(1).op(0x4F);
    a.var("_global").s("tmkn").var("_global").dot("tmkn").op(0x50).op(0x4F);
    a.op(0);
    return a.b;
}

/* Walk the list when the number changed, or when it has grown (it is then also
 * cleared of buttons that are gone; limit = twice what is left + 400). */
Bytes watcher_script(bool set)
{
    As a;
    a.s("v").flag(set).set();
    a.var("v").var("_global").dot("tmkv").op(0x49).op(0x12);
    a.var("_global").dot("tmkn").var("limit").op(0x67).op(0x11);          /* or tmkn > limit */
    const size_t idle = a.unless();
    a.var("_global").s("tmkv").var("v").op(0x4F);
    a.s("n").i(0).set();
    a.var("_global").dot("tmkb").op(0x55);                               /* the names, null below them */
    const size_t next = a.b.size();
    a.s("q").op(0x4D).set();
    a.var("q").op(0x96); u16le(a.b, 1); a.op(2).op(0x49).op(0x12);
    const size_t end = a.unless();
    a.s("c").var("q").op(0x1C).set();
    a.var("c").undef();
    const size_t alive = a.unless();
    a.var("_global").dot("tmkb").var("q").op(0x3A).op(0x17);
    a.back(next);
    a.here(alive);
    faces(a, "c");
    a.inc("n").back(next);
    a.here(end);
    a.var("_global").s("tmkn").var("n").op(0x4F);
    a.s("limit").var("n").var("n").add().i(400).add().set();
    a.here(idle);
    a.op(0);
    return a.b;
}

void add_watcher(Bytes& o, bool keyboard)
{
    const uint16_t id = 0x4801;
    Bytes s;
    u16le(s, id); u16le(s, 3);
    tag(s, 12, watcher_script(keyboard));
    for (int f = 0; f < 3; f++) tag(s, 1, {});
    tag(s, 0, {});
    tag(o, 39, s);
    tag(o, 26, place(60001, id));
    s_scripts += 1;
}

/* A button is a sprite of one frame with both faces placed in it. */
void add_button(Bytes& o, const Bytes& b, const TagRef& t, const Face& f, bool keyboard, const TagRef* shapes)
{
    const size_t at = (size_t)(&f - FACES);
    const uint16_t base = (uint16_t)(KP_NEW_ID + at * 8);
    const XboxFace& xf = XBOX_FACES[at];
    Face pad = f;
    pad.key = xf.key; pad.left = xf.left; pad.right = xf.right; pad.rgb = xf.rgb;
    const bool pale = f.id == 225;               /* the legend beside it is drawn faded by the movie, this button is not */
    bool ours = kp_xbox(), disc = xf.disc;
    uint16_t shape = base;                       /* the movie's own shape, or another button's */
    Fit fit = {};
    if (FACE_ACTION[at] && pad_moved(FACE_ACTION[at])) {
        const PadButton& now = pad_for(FACE_ACTION[at]);
        size_t from = 0;
        for (size_t i = 1; i < sizeof FACES / sizeof FACES[0]; i++)
            if (!strcmp(FACE_ACTION[i], now.action) && FACES[i].left != FACES[i].right) from = i;
        const bool cap = pad.left != pad.right;
        if (!kp_xbox() && from && cap) {
            const Face& g = FACES[from];
            const TagRef& r = shapes[from];
            Bytes copy(b.begin() + r.body, b.begin() + r.body + r.len);
            shape = (uint16_t)(base + 7);
            copy[0] = (uint8_t)shape; copy[1] = (uint8_t)(shape >> 8);
            tag(o, r.code, copy);
            fit.sx = g.sx / f.sx; fit.sy = g.sy / f.sy;
            fit.tx = (int)((f.cx - g.cx * fit.sx) * 20); fit.ty = (int)((f.cy - g.cy * fit.sy) * 20);
        } else {
            static const char* const sign[] = { "", "X", "O", "SQ", "TRI" };     /* on the pad drawing */
            ours = true;
            pad.key = kp_xbox() ? now.xbox : now.ps[0] <= 4 ? sign[(int)now.ps[0]] : now.ps;
            disc = cap && kp_xbox() && now.disc;
            if (cap) {
                const float mid = (pad.left + pad.right) / 2, n = (float)strlen(pad.key);
                const float half = n < 2 ? 12.0f : (12.0f + 7.0f * n) / 2;
                pad.left = mid - half; pad.right = mid + half;
                pad.rgb = kp_xbox() ? now.xbox_rgb : now.ps_rgb;
            }
        }
    }
    Bytes orig(b.begin() + t.body, b.begin() + t.body + t.len);
    orig[0] = (uint8_t)base; orig[1] = (uint8_t)(base >> 8);
    tag(o, t.code, orig);
    Face key = f;
    if (pale) { key.rgb = dim(key.rgb, 0.62f); pad.rgb = dim(pad.rgb, 0.62f); }
    define_face(o, (uint16_t)(base + 1), key, false);
    if (ours) define_face(o, (uint16_t)(base + 3), pad, disc);
    face_sprite(o, (uint16_t)(base + 5), (uint16_t)(base + 3), ours ? &pad : nullptr, shape, shape == base ? nullptr : &fit);
    face_sprite(o, (uint16_t)(base + 6), (uint16_t)(base + 1), &f, 0);
    Bytes s;
    u16le(s, f.id); u16le(s, 1);
    tag(s, 26, place(1, (uint16_t)(base + 5), "p"));
    tag(s, 26, place(2, (uint16_t)(base + 6), "k"));
    tag(s, 12, button_script(keyboard));
    tag(s, 1, {});
    tag(s, 0, {});
    tag(o, 39, s);
    s_scripts += 1;
}

/* ---- 1b. where the menu items are, for the mouse (menu_mouse.cpp) ------- */


/* Every page on screen as "|name,focus;index,x0,y0,x1,y1,v;..." in pixels of the
 * 1280x720 stage (v: the left arrow of an item that has a value; disabled items
 * are left out), sent as fscommand "tmMenu" when it changes. */
Bytes layout_script()
{
    As a;
    a.s("o").s("").set().s("i").i(0).set();
    a.s("k").var("EspManager").dot("m_pageNames").set();
    const size_t pages = a.b.size();
    a.var("i").var("k").dot("length").op(0x48);
    const size_t done = a.unless();
    a.s("p").var("EspManager").dot("m_pages").var("k").var("i").op(0x4E).op(0x4E).set();
    a.var("p").dot("_visible");
    const size_t hidden = a.unless();
    a.s("o").var("o").s("|").add().var("p").dot("_name").add().s(",").add().var("p").dot("m_currentFocus").add().set();
    a.s("n").var("p").dot("m_childNames").set().s("j").i(0).set();
    const size_t items = a.b.size();
    a.var("j").var("n").dot("length").op(0x48);
    const size_t last = a.unless();
    a.s("c").var("p").dot("m_child").var("n").var("j").op(0x4E).op(0x4E).set();
    a.var("c").dot("_visible");
    const size_t skip = a.unless();
    a.var("c").dot("enabled");
    const size_t disabled = a.unless();
    a.s("r").var("_root").i(1).var("c").s("getBounds").op(0x52).set();
    a.s("o").var("o").s(";").add().var("j").add();
    for (const char* e : { "xMin", "yMin", "xMax", "yMax" }) a.s(",").add().var("r").dot(e).op(0x18).add();
    a.set();
    a.var("c").dot("m_text1");
    const size_t plain = a.unless();
    a.s("r").var("_root").i(1).var("c").dot("m_text1").dot("Xbtn_icon").s("getBounds").op(0x52).set();
    a.s("o").var("o").s(",").add().var("r").dot("xMin").op(0x18).add().set();
    a.here(plain);
    a.here(skip);
    a.here(disabled);
    a.inc("j").back(items);
    a.here(last);
    a.here(hidden);
    a.inc("i").back(pages);
    a.here(done);
    a.var("o").var("was").op(0x49).op(0x12);
    const size_t same = a.unless();
    a.s("was").var("o").set();
    a.s("FSCommand:tmMenu").var("o").op(0x9A); u16le(a.b, 1); a.op(0);
    a.here(same);
    a.op(0);
    return a.b;
}

void add_layout_reporter(Bytes& o)
{
    const uint16_t id = 0x4800;
    Bytes s;
    u16le(s, id); u16le(s, 4);
    tag(s, 12, layout_script());
    for (int f = 0; f < 4; f++) tag(s, 1, {});
    tag(s, 0, {});
    tag(o, 39, s);
    tag(o, 26, place(60000, id));
}

bool s_exit_row, s_roam_row, s_setup_lines;    /* patch_movie: this copy has it */
/* ---- 1c. EXTRAS and EXIT, two more rows of the main menu (main_menu.cpp) -- */

/* A placement's matrix moved down by `down` twips; false = not as expected. end: where the matrix ends. */
bool lower(Bytes& body, int down, size_t* end = nullptr)
{
    size_t bit = (3 + (body[0] & 2 ? 2 : 0)) * 8;
    const auto get = [&](int n) { uint32_t v = 0; for (; n > 0; n--, bit++) v = v << 1 | (bit / 8 < body.size() ? body[bit / 8] >> (7 - bit % 8) & 1u : 0u); return v; };
    for (int i = 0; i < 2; i++) if (get(1)) { const int n = (int)get(5); bit += 2 * (size_t)n; }
    const int n = (int)get(5); bit += n; const size_t at = bit; if (n < 2 || (at + n + 7) / 8 > body.size()) return false;
    if (end) *end = (at + n + 7) / 8;
    int v = (int)get(n); if (v >> (n - 1)) v -= 1 << n;
    v += down; if (v >= 1 << (n - 1) || v < -(1 << (n - 1))) return false;
    for (int i = 0; i < n; i++) { uint8_t& b = body[(at + i) / 8]; const uint8_t m = (uint8_t)(0x80 >> (at + i) % 8); b = (uint8_t)(v >> (n - 1 - i) & 1 ? b | m : b & ~m); }
    return true;
}
/* The page: every placement of btn3 (depth 22) twice more, as btn4 and btn5 at depths nothing uses. Six rows would reach into the line of buttons at the
 * bottom, so the title's four stand a row higher and only btn5 is below them all: there is room under the logo. */
bool more_rows(const Bytes& in, Bytes& out)
{
    constexpr uint8_t ROWS[4] = { 154, 110, 66, 22 }, OURS[2] = { 20, 21 }; constexpr int ROW = 757; int made = 0; TagRef k;
    out.assign(in.begin(), in.begin() + 4);
    for (uint32_t p = 4; next_tag(in, p, (uint32_t)in.size(), k); p = k.body + k.len) {
        const uint8_t depth = k.code == 26 && k.len >= 8 && !in[k.body + 2] ? in[k.body + 1] : 0; const bool title = depth && std::find(ROWS, ROWS + 4, depth) != ROWS + 4;
        if (depth && (depth == OURS[0] || depth == OURS[1])) return false;
        if (!title) { out.insert(out.end(), in.begin() + k.start, in.begin() + k.body + k.len); continue; }
        const Bytes was(in.begin() + k.body, in.begin() + k.body + k.len); if (!(was[0] & 4)) return false;
        Bytes up = was; if (!lower(up, -ROW)) return false; tag(out, 26, up); made++;
        if (depth == ROWS[3]) for (int i = 0; i < 2; i++) {
            Bytes b = was; b[1] = OURS[i]; if (!lower(b, i * ROW)) return false;
            if (b[0] & 32) { if (b.size() < 6 || memcmp(&b[b.size() - 5], "btn3", 5)) return false; b[b.size() - 2] = (uint8_t)('4' + i); }
            tag(out, 26, b); made++; }
    }
    return made == 18;      /* six rows: outside the picture, in it, outside again */
}
/* The page behind SINGLE PLAYER: btn3 (depth 1652) once more, a row lower, as btn4. Two of its three placements only change the light. */
bool mode_row(const Bytes& in, Bytes& out)
{
    constexpr uint16_t BTN3 = 1652, OURS = 1690; constexpr int ROW = 800; int made = 0; TagRef k;
    out.assign(in.begin(), in.begin() + 4);
    for (uint32_t p = 4; next_tag(in, p, (uint32_t)in.size(), k); p = k.body + k.len) {
        out.insert(out.end(), in.begin() + k.start, in.begin() + k.body + k.len);
        if (k.code != 26 || k.len < 4) continue;
        const int depth = in[k.body + 1] | in[k.body + 2] << 8; if (depth == OURS) return false; if (depth != BTN3) continue;
        Bytes b(in.begin() + k.body, in.begin() + k.body + k.len); b[1] = OURS & 255; b[2] = OURS >> 8;
        if (b[0] & 4 && !lower(b, ROW)) return false;
        if (b[0] & 32) { if (b.size() < 6 || memcmp(&b[b.size() - 5], "btn3", 5)) return false; b[b.size() - 2] = '4'; }
        tag(out, 26, b); made++;
    }
    return made == 3;
}
/* The names in vehicle select are drawings: sprite 495, a frame for each vehicle (number - 899). Those of ours are empty: their names go there. */
struct Corner { int8_t x, y; };
struct Card { uint32_t number; const char* word; int left; uint8_t fill[3], edge[3]; int speed, armour, special; int emblem = 0, size = 100; };      /* one of our vehicles in vehicle select: its name's letters, where they begin, colours; the dial's steps, which have to agree with src/our_cars.cpp */
constexpr Card CARDS[] = { { 916, "TRAPPER", -138, { 0xD8, 0xBE, 0x86 }, { 0x1E, 0x0E, 0x06 }, 3, 4, 3 } /* sand with a dark edge */, { 920, "SPECTRE", -87, { 0xE6, 0xF0, 0xFA }, { 0x10, 0x2A, 0x6E }, 4, 1, 4, 1, 90 } /* white with a blue edge */, { 906, "CRAZY", -133, { 0xF0, 0x74, 0x1E }, { 0x24, 0x0C, 0x06 }, 3, 3, 4, 2 } /* its orange with a dark edge */, { 922, "BRIMS+ONE", -176, { 0xE6, 0xDC, 0xC4 }, { 0x3A, 0x08, 0x06 }, 4, 3, 4, 3, 80 } /* old bone with an edge like dried blood */, { 923, "MANSLAUGHTER", -231, { 0xCB, 0xB8, 0x78 }, { 0x24, 0x18, 0x0A }, 2, 5, 4, 4, 62 } /* its worn khaki with a dark edge */ };
/* the 8 is a letter and the emblem of Crazy 8 */
const std::vector<Corner> EIGHT = { {9,0},{27,0},{35,7},{35,21},{31,28},{36,35},{36,49},{28,57},{8,57},{0,49},{0,35},{5,28},{1,21},{1,7} }, UPPER = { {13,11},{13,22},{23,22},{23,11} }, LOWER = { {13,34},{13,46},{23,46},{23,34} };
using Outline = std::vector<std::pair<int, int>>;      /* in twips */
/* One drawing of one colour; edge null: none round it. */
Bytes drawing(uint16_t id, const uint8_t* colour, const uint8_t* edge, const std::vector<Outline>& forms)
{
    Bytes o; u16le(o, id); append(o, rect(-3600, 3600, -900, 900)); const uint8_t fill[] = { 1, 0x00, colour[0], colour[1], colour[2], (uint8_t)(edge ? 1 : 0) }; o.insert(o.end(), fill, fill + sizeof fill);
    if (edge) { const uint8_t line[] = { 84, 0, edge[0], edge[1], edge[2] }; o.insert(o.end(), line, line + sizeof line); }
    Bits w; w.put(1, 4); w.put(edge ? 1 : 0, 4); bool first = true;
    for (const Outline& f : forms) {
        const int n = std::max(sbits(f[0].first), sbits(f[0].second)); w.put(first ? edge ? 13 : 5 : 1, 6); w.put((uint32_t)n, 5); w.put((uint32_t)f[0].first, n); w.put((uint32_t)f[0].second, n); if (first) w.put(edge ? 3 : 1, edge ? 2 : 1); first = false;      /* move; the first time: fill on the right, and the edge */
        for (size_t i = 1; i <= f.size(); i++) { const int dx = f[i % f.size()].first - f[i - 1].first, dy = f[i % f.size()].second - f[i - 1].second, k = std::max(2, std::max(sbits(dx), sbits(dy))); w.put(3, 2); w.put((uint32_t)(k - 2), 4); w.put(1, 1); w.put((uint32_t)dx, k); w.put((uint32_t)dy, k); } }
    w.put(0, 6); append(o, w.b); return o;
}
/* A name: its word, and over it the layers of its emblem (owner, 2026-12-30: as the cross of Meat Wagon): 1 the ghost that flies before SPECTRE, 2 the number plate of Crazy 8 behind CRAZY, 3 the cross in the place of the T of BRIMSTONE, 4 cracks through MANSLAUGHTER and the stones that break off it. */
constexpr size_t LAYERS = 5;
std::vector<Bytes> card_name(uint16_t id, const Card& card)
{
    static const std::vector<Corner> T = { {0,2},{38,0},{36,14},{25,13},{24,50},{19,64},{13,50},{14,14},{2,16} }, HOLE = { {13,11},{13,25},{22,25},{22,11} },
        R = { {0,0},{26,0},{35,8},{35,24},{27,33},{38,58},{25,56},{16,36},{13,36},{13,52},{7,60},{0,52} }, A = { {13,0},{26,0},{40,52},{34,58},{27,54},{25,42},{14,42},{12,54},{5,58},{-1,52} }, EYE = { {19,14},{16,31},{23,31} },
        P = { {0,0},{26,0},{35,8},{35,27},{26,36},{13,36},{13,52},{7,60},{0,52} }, E = { {0,0},{31,0},{29,12},{13,12},{13,22},{26,22},{25,33},{13,33},{13,43},{32,43},{34,56},{0,55} };
    static const std::vector<Corner> S = { {8,0},{33,0},{31,13},{16,13},{13,17},{16,22},{28,24},{35,31},{34,46},{26,56},{1,56},{3,43},{19,43},{22,39},{19,35},{7,33},{0,26},{0,9} }, C = { {9,0},{33,0},{31,13},{16,13},{13,17},{13,38},{17,43},{33,43},{35,55},{8,57},{0,48},{0,9} },
        Z = { {0,0},{34,0},{34,12},{16,43},{35,43},{33,56},{0,55},{0,45},{18,13},{1,13} }, Y = { {-1,0},{13,0},{20,20},{27,0},{40,0},{26,34},{26,54},{20,61},{13,53},{13,34} };
    static const std::vector<Corner> B = { {0,0},{25,0},{33,7},{33,20},{28,27},{36,33},{36,47},{27,57},{0,56} }, B1 = { {13,11},{13,22},{21,22},{21,11} }, B2 = { {13,33},{13,46},{23,46},{23,33} }, I = { {0,0},{13,0},{13,52},{7,60},{0,53} }, M = { {0,2},{11,0},{23,24},{35,0},{46,2},{46,52},{40,60},{33,53},{33,28},{23,46},{13,28},{13,53},{6,60},{0,52} },
        O = { {8,0},{28,0},{36,8},{36,48},{28,57},{8,57},{0,48},{0,8} }, RING = { {13,12},{13,45},{23,45},{23,12} }, N = { {0,2},{11,0},{25,30},{25,0},{38,0},{38,53},{31,60},{25,55},{13,29},{13,53},{6,60},{0,52} };
    static const std::vector<Corner> L = { {0,0},{13,0},{13,43},{31,43},{33,56},{0,55} }, U = { {0,0},{13,0},{13,42},{17,45},{23,45},{23,0},{36,0},{36,48},{28,57},{8,57},{0,48} }, G = { {9,0},{34,0},{32,13},{16,13},{13,17},{13,40},{17,45},{23,45},{23,35},{18,35},{18,25},{36,25},{36,57},{8,57},{0,48},{0,9} }, H = { {0,0},{13,0},{13,22},{24,22},{24,0},{37,0},{37,53},{31,60},{24,53},{24,34},{13,34},{13,53},{6,60},{0,53} };
    static const struct { char c; const std::vector<Corner>* form, * hole; int wide; const std::vector<Corner>* second; } LETTERS[] = { { 'T', &T, nullptr, 38 }, { 'R', &R, &HOLE, 38 }, { 'A', &A, &EYE, 40 }, { 'P', &P, &HOLE, 35 }, { 'E', &E, nullptr, 34 }, { 'S', &S, nullptr, 35 }, { 'C', &C, nullptr, 35 }, { 'Z', &Z, nullptr, 35 }, { 'Y', &Y, nullptr, 39 }, { '8', &EIGHT, &UPPER, 36, &LOWER }, { ' ', nullptr, nullptr, 14 }, { 'B', &B, &B1, 36, &B2 }, { 'I', &I, nullptr, 13 }, { 'M', &M, nullptr, 46 }, { 'O', &O, &RING, 36 }, { 'N', &N, nullptr, 38 }, { '+', nullptr, nullptr, 37 }, { 'L', &L, nullptr, 32 }, { 'U', &U, nullptr, 36 }, { 'G', &G, nullptr, 36 }, { 'H', &H, nullptr, 37 } };
    std::vector<Bytes> made; std::vector<Outline> forms; const double unit = card.size / 5.; int left = card.left; const int left_ = left; const auto at = [&](double x, double y) { return std::pair<int, int>{ (int)lround(x * unit), (int)lround((y - 28) * unit) }; };
    const auto layer = [&](std::initializer_list<uint8_t> colour, const uint8_t* edge, const std::vector<Outline>& f) { made.push_back(drawing((uint16_t)(id + made.size()), colour.begin(), edge, f)); };
    int cross = 0; for (const char* c_ = card.word; *c_; c_++) for (const auto& l : LETTERS) if (l.c == *c_) {
        if (*c_ == '+') cross = left;
        for (const auto* form : { l.form, l.hole, l.second }) if (form) { Outline f; for (const Corner& c : *form) f.push_back(at(left + c.x + (28 - c.y) * .15, c.y)); forms.push_back(f); }
        left += l.wide + 3; }
    layer({ card.fill[0], card.fill[1], card.fill[2] }, card.edge, forms);
    if (card.emblem == 1) {      /* rounded through its points; a point written twice is a corner */
        static const std::vector<Corner> GHOST = { {-34,48},{-34,48},{-20,47},{-8,42},{-1,33},{-6,29},{-15,27},{-15,27},{-10,22},{-4,20},{3,21},{8,8},{19,-2},{33,-4},{45,4},{48,18},{52,17},{60,11},{60,11},{60,20},{55,29},{46,34},{43,45},{47,58},{47,58},{38,54},{34,49},{31,55},{30,64},{30,64},{22,58},{18,51},{12,57},{3,63},{3,63},{5,57},{5,52},{-6,56},{-20,57},{-20,57},{-13,53},{-10,50} },
            SHADE = { {-34,48},{-34,48},{-20,47},{-8,42},{-1,33},{3,21},{6,12},{12,4},{12,4},{10,20},{15,36},{26,50},{26,50},{18,51},{12,57},{3,63},{3,63},{5,57},{5,52},{-6,56},{-20,57},{-20,57},{-13,53},{-10,50} },
            FACE[] = { { {17,8},{17,8},{24,10},{31,16},{31,16},{28,22},{22,21},{18,16} }, { {46,8},{46,8},{42,10},{37,16},{37,16},{39,21},{43,20},{46,14} }, { {20,29},{20,29},{25,31},{25,31},{28,28},{28,28},{32,31},{32,31},{36,28},{36,28},{39,31},{39,31},{44,27},{44,27},{42,37},{34,43},{25,39} } };
        const auto round = [&](const std::vector<Corner>& p) { Outline f; const size_t m = p.size(); for (size_t i = 0; i < m; i++) { const Corner a = p[(i + m - 1) % m], b = p[i], c = p[(i + 1) % m], d = p[(i + 2) % m]; if (b.x == c.x && b.y == c.y) continue;
            for (int k = 0; k < 6; k++) { const double t = k / 6., q = t * t, u = q * t; const auto v = [&](int A, int B, int C, int D) { return .5 * (2 * B + (C - A) * t + (2 * A - 5 * B + 4 * C - D) * q + (3 * B - A - 3 * C + D) * u); }; f.push_back(at(v(a.x, b.x, c.x, d.x) - 148, v(a.y, b.y, c.y, d.y))); } } return f; };
        layer({ card.fill[0], card.fill[1], card.fill[2] }, card.edge, { round(GHOST) }); layer({ 0xA8, 0xBC, 0xE6 }, nullptr, { round(SHADE) }); layer({ card.edge[0], card.edge[1], card.edge[2] }, nullptr, { round(FACE[0]), round(FACE[1]), round(FACE[2]) }); }
    if (card.emblem == 2) {      /* as on its doors */
        const auto disc = [&](double r) { Outline f; for (int i = 0; i < 48; i++) f.push_back(at(103 + r * cos(i * 3.14159265358979 / 24), 29 + r * sin(i * 3.14159265358979 / 24))); return f; };
        const auto part = [&](const std::vector<Corner>& p) { Outline f; for (const Corner& c : p) f.push_back(at(103 + (c.x - 18) * .76, 29 + (c.y - 28.5) * .76)); return f; };
        layer({ 0xF4, 0xEC, 0xDC }, card.edge, { disc(32) }); layer({ card.edge[0], card.edge[1], card.edge[2] }, nullptr, { disc(28.8) }); layer({ 0xF4, 0xEC, 0xDC }, nullptr, { disc(27.2) }); layer({ 0x1A, 0x12, 0x10 }, nullptr, { part(EIGHT), part(UPPER), part(LOWER) }); }
    if (card.emblem == 3) {      /* the cross of Brimstone's doors stands for the T: two boards, the upright with a point, a cord where they meet */
        const auto part = [&](std::initializer_list<Corner> p) { Outline f; for (const Corner& c : p) f.push_back(at(cross + c.x + (28 - c.y) * .15, c.y)); return f; };
        layer({ 0x8E, 0x4A, 0x2C }, card.edge, { part({ {12,-14},{26,-15},{26,62},{19,84},{12,63} }) }); layer({ 0xA6, 0x5E, 0x38 }, card.edge, { part({ {-3,2},{41,0},{42,15},{-2,17} }) }); layer({ 0xD8, 0xC0, 0x92 }, nullptr, { part({ {8,-2},{12,-3},{30,19},{26,20} }), part({ {30,-3},{26,-3},{8,19},{12,20} }) }); }
    if (card.emblem == 4) {
        const auto piece = [&](double x, double y, double k, std::initializer_list<Corner> p) { Outline f; for (const Corner& c : p) f.push_back(at(left_ + x + k * c.x + (28 - y - k * c.y) * .15, y + k * c.y)); return f; };
        layer({ card.edge[0], card.edge[1], card.edge[2] }, nullptr, { piece(52, 0, 1, { {14,-1},{18,10},{12,18},{20,30},{17,30},{8,18},{14,10} }), piece(150, 0, 1, { {4,57},{9,44},{3,36},{11,24},{14,25},{7,36},{13,45},{8,58} }), piece(236, 0, 1, { {2,-1},{8,12},{2,20},{9,33},{5,33},{-3,20},{3,12} }), piece(318, 0, 1, { {10,57},{6,46},{13,40},{8,27},{12,27},{18,40},{11,47},{14,57} }), piece(410, 0, 1, { {6,-1},{12,9},{7,17},{15,28},{11,29},{2,17},{8,9} }) });
        const auto stone = [&](double x, double y, double k) { return piece(x, y, k, { {4,0},{13,1},{18,8},{15,15},{5,16},{0,8} }); }; const auto light = [&](double x, double y, double k) { return piece(x, y, k, { {4,1},{12,2},{9,7},{2,8} }); };
        layer({ 0x8C, 0x86, 0x7C }, card.edge, { stone(-20, 46, 1.25), stone(-28, 26, .8), stone(466, 48, 1.2), stone(478, 24, .75), stone(462, 6, .55) }); layer({ 0xC4, 0xBE, 0xB2 }, nullptr, { light(-20, 46, 1.25), light(-28, 26, .8), light(466, 48, 1.2), light(478, 24, .75) }); }
    return made;
}
constexpr uint32_t NAMES = 495, NAME_FRAMES = 30; constexpr uint16_t OUR_NAME = 62000 /* + LAYERS * its place in CARDS + the layer */;
uint16_t name_id(const Card& c) { return (uint16_t)(OUR_NAME + LAYERS * (size_t)(&c - CARDS)); }
const Card* card_at(uint32_t row) { for (const Card& c : CARDS) if (c.number == 900 + row) return &c; return nullptr; }
size_t layers(const Card& c) { return c.emblem == 1 || c.emblem == 3 ? 4 : c.emblem == 2 ? 5 : c.emblem == 4 ? 3 : 1; }
bool name_frame(const Bytes& in, Bytes& out)
{
    constexpr int DEPTH = 900; uint32_t frame = 1; TagRef k; if (in.size() < 4 || (in[2] | in[3] << 8) != NAME_FRAMES) return false;
    out.assign(in.begin(), in.begin() + 4);
    for (uint32_t p = 4; next_tag(in, p, (uint32_t)in.size(), k); p = k.body + k.len) {
        if (k.code == 26 && ((frame && card_at(frame - 1)) || k.len < 5 || (uint32_t)((in[k.body + 1] | in[k.body + 2] << 8) - DEPTH) < LAYERS)) return false;      /* not empty: not the movie we know */
        if (k.code == 1) { if (const Card* const c = card_at(frame - 1)) for (size_t i = 0; i < layers(*c); i++) tag(out, 26, place((uint16_t)(DEPTH + i), (uint16_t)(name_id(*c) + i))); frame++; }
        out.insert(out.end(), in.begin() + k.start, in.begin() + k.body + k.len);
        if (const Card* const c = k.code == 1 ? card_at(frame - 2) : nullptr) for (size_t i = 0; i < layers(*c); i++) { Bytes gone; u16le(gone, (uint16_t)(DEPTH + i)); tag(out, 28, gone); }
    }
    return frame == NAME_FRAMES + 1;
}
/* The dial in vehicle select, sprite 310: ten frames for each vehicle, at the end of them (19 + 10 * row) its red fields stand still. Those of ours are empty. The title's fields: a middle of (2.3, -11.7), five steps of 16.4. */
Bytes dial(uint16_t id, int speed, int armour, int special)
{
    Bytes o; u16le(o, id); append(o, rect(-1700, 1740, -1960, 1500)); const uint8_t fill[] = { 1, 0x00, 0x99, 0x00, 0x00, 0 }; o.insert(o.end(), fill, fill + sizeof fill);
    Bits w; w.put(1, 4); w.put(0, 4); bool first = true;
    const struct { int steps, from; } FIELD[] = { { armour, -90 }, { special, 30 }, { speed, 150 } };      /* degrees, clockwise; each a third of the round */
    for (const auto& f : FIELD) {
        std::vector<std::pair<int, int>> at{ { 46, -234 } }; for (int a = 0; a <= 120; a += 5) { const double t = (f.from + a) * 3.14159265358979 / 180, r = f.steps * 328.0; at.push_back({ 46 + (int)lround(r * cos(t)), -234 + (int)lround(r * sin(t)) }); }
        const int n = std::max(sbits(46), sbits(-234)); w.put(first ? 5 : 1, 6); w.put((uint32_t)n, 5); w.put(46, n); w.put((uint32_t)-234, n); if (first) w.put(1, 1); first = false;
        for (size_t i = 1; i <= at.size(); i++) { const int dx = at[i % at.size()].first - at[i - 1].first, dy = at[i % at.size()].second - at[i - 1].second, k = std::max(2, std::max(sbits(dx), sbits(dy))); w.put(3, 2); w.put((uint32_t)(k - 2), 4); w.put(1, 1); w.put((uint32_t)dx, k); w.put((uint32_t)dy, k); } }
    w.put(0, 6); append(o, w.b); return o;
}
constexpr uint32_t DIALS = 310, DIAL_FRAMES = 280, SPREAD = 10; constexpr uint16_t OUR_DIAL = 61000 /* + the number */;
const Card* dial_at(uint32_t frame) { return frame >= 19 && (frame - 19) % SPREAD == 0 ? card_at((frame - 19) / SPREAD) : nullptr; }
bool dial_frame(const Bytes& in, Bytes& out)
{
    constexpr int DEPTH = 4; uint32_t frame = 1, made = 0; TagRef k; if (in.size() < 4 || (uint32_t)(in[2] | in[3] << 8) != DIAL_FRAMES) return false;
    out.assign(in.begin(), in.begin() + 4); bool there = true;
    for (uint32_t p = 4; next_tag(in, p, (uint32_t)in.size(), k); p = k.body + k.len) {
        const int depth = k.code == 26 && k.len >= 3 ? in[k.body + 1] | in[k.body + 2] << 8 : k.code == 28 && k.len >= 2 ? in[k.body] | in[k.body + 1] << 8 : 0;
        if (depth == DEPTH) { if (k.code == 28) there = false; else if (in[k.body] & 2) there = true; }
        if (depth == DEPTH && dial_at(frame)) return false;      /* not empty: not the movie we know */
        if (k.code == 1) { if (const Card* const c = dial_at(frame)) { if (there) return false; made++; tag(out, 26, place(DEPTH, (uint16_t)(OUR_DIAL + c->number))); tag(out, 26, Bytes{ 9, 7, 0, 4 }); } frame++; }      /* depth 7, the special weapons' names: seen again, as at the title's vehicles */
        out.insert(out.end(), in.begin() + k.start, in.begin() + k.body + k.len);
        if (k.code == 1 && dial_at(frame - 1)) { Bytes gone; u16le(gone, DEPTH); tag(out, 28, gone); }
    }
    return frame == DIAL_FRAMES + 1 && made == sizeof CARDS / sizeof CARDS[0];
}
/* The settings of a challenge: line8 (depth 23, the one the title does not use) three times more, as line9 to line11 at depths nothing uses; with it there are the four of match_cars.cpp. */
bool setup_lines(const Bytes& in, Bytes& out)
{
    constexpr uint8_t LINE8 = 23, OURS[3] = { 11, 10, 9 }; static const char* const NAMES[3] = { "line9", "line10", "line11" }; int made = 0; TagRef k;
    out.assign(in.begin(), in.begin() + 4);
    for (uint32_t p = 4; next_tag(in, p, (uint32_t)in.size(), k); p = k.body + k.len) {
        out.insert(out.end(), in.begin() + k.start, in.begin() + k.body + k.len);
        if (k.code != 26 || k.len < 4) continue;
        const int depth = in[k.body + 1] | in[k.body + 2] << 8; if (depth >= OURS[2] && depth <= OURS[0]) return false; if (depth != LINE8) continue;
        for (int i = 0; i < 3; i++) {
            Bytes b(in.begin() + k.body, in.begin() + k.body + k.len); b[1] = OURS[i];
            if (b[0] & 32) { if (b.size() < 7 || memcmp(&b[b.size() - 6], "line8", 6)) return false; b.resize(b.size() - 6); b.insert(b.end(), NAMES[i], NAMES[i] + strlen(NAMES[i]) + 1); }
            tag(out, 26, b); }
        made++;
    }
    return made == 4;      /* it comes, and goes out in three steps */
}
/* The sprite that stands in the movie under this name. */
uint32_t sprite_named(const Bytes& b, uint32_t first, const char* name)
{
    const size_t n = strlen(name) + 1; TagRef t;
    for (uint32_t p = first; next_tag(b, p, (uint32_t)b.size(), t); p = t.body + t.len)
        if (t.code == 26 && t.len > n + 5 && (b[t.body] & 34) == 34 && !memcmp(&b[t.body + t.len - n], name, n)) {      /* not StoryMainMenu: the name begins right behind the matrix */
            Bytes one(b.begin() + t.body, b.begin() + t.body + t.len); size_t at = 0; if (lower(one, 0, &at) && at == t.len - n) return b[t.body + 3] | b[t.body + 4] << 8; }
    return ~0u;
}

/* ---- 1f. the drops of blood on the pages of modes; ONLINE and LAN are one row -- */
constexpr uint32_t DROPS = 438 /* a clip of the title: blood flies in from the left and fades within three seconds */; constexpr uint8_t DROPS_AT = 2 /* a depth nothing uses on mpMenu */, FIRST_ROW = 107, TITLE = 151; constexpr int LINE = 880;
uint32_t id_of(const Bytes& b, const TagRef& t) { return t.len >= 2 ? (uint32_t)(b[t.body] | b[t.body + 1] << 8) : 0; }
/* The title puts the clip into a page's first frame. A page stands in that frame from the start of the game, unseen, so at its first opening the blood had long faded; only a page left and opened again had it
 * (owner, 2026-12-31: "sometimes they show, sometimes not"). In the second frame it begins with the page, every time. Nothing changes its length. */
void drops_late(Bytes& b, uint32_t first)
{
    TagRef s, t; int n = 0;
    for (uint32_t p = first; next_tag(b, p, (uint32_t)b.size(), s); p = s.body + s.len) if (s.code == 39 && s.len > 8) {
        uint32_t from = 0, to = 0;
        for (uint32_t q = s.body + 4; next_tag(b, q, s.body + s.len, t); q = t.body + t.len) {
            if (t.code == 26 && t.len >= 5 && (b[t.body] & 3) == 2 && (uint32_t)(b[t.body + 3] | b[t.body + 4] << 8) == DROPS) { from = t.start; to = t.body + t.len; }
            if (t.code == 1) { if (from) { std::rotate(b.begin() + from, b.begin() + to, b.begin() + t.body); n++; } break; } } }
    if (n != 4) fprintf(stderr, "[keys] the drops of blood: %d pages, 4 known\n", n);
}
/* MULTI-PLAYER MODE SELECT (owner, 2026-12-31): its row ONLINE led to servers that are gone and is not shown; LAN, which our online play goes through, says ONLINE/LAN (main_menu.cpp), and the page has the drops like its neighbours.
 * The row stays in the title's list, switched off, so all others keep their numbers. The page's heading comes down into its place. */
bool one_row(const Bytes& in, Bytes& out)
{
    TagRef k; int rows = 0, titles = 0, frames = 0; out.assign(in.begin(), in.begin() + 4);
    for (uint32_t p = 4; next_tag(in, p, (uint32_t)in.size(), k); p = k.body + k.len) {
        const uint8_t depth = k.code == 26 && k.len >= 4 && !in[k.body + 2] ? in[k.body + 1] : 0; if (depth == DROPS_AT) return false;
        if (depth == FIRST_ROW) { rows++; continue; }
        if (depth == TITLE && in[k.body] & 4) { Bytes t(in.begin() + k.body, in.begin() + k.body + k.len); if (!lower(t, LINE)) return false; tag(out, 26, t); titles++; continue; }
        out.insert(out.end(), in.begin() + k.start, in.begin() + k.body + k.len);
        if (k.code == 1 && !frames++) { Bits m; m.put(0, 2); const int x = -5513, y = 242, n = sbits(x); m.put((uint32_t)n, 5); m.put((uint32_t)x, n); m.put((uint32_t)y, n);      /* where they are on _1pModes */
            Bytes d = { 6, DROPS_AT, 0, (uint8_t)DROPS, (uint8_t)(DROPS >> 8) }; append(d, m.b); tag(out, 26, d); }
    }
    return rows && titles;
}
bool patch_movie(const Bytes& in, Bytes& out, bool keyboard)
{
    if (in.size() < 16 || memcmp(in.data(), "CFX\x08", 4)) return false;
    uint32_t len;
    memcpy(&len, &in[4], 4);
    if (len < 64 || len > 64u << 20) return false;
    Bytes b(len - 8);
    if (tm_inflate(b.data(), (uint32_t)b.size(), &in[8], (uint32_t)in.size() - 8) != (int)b.size()) return false;
    const uint32_t first = (5 + (b[0] >> 3) * 4 + 7) / 8 + 4;
    drops_late(b, first);
    if (const uint32_t many = sprite_named(b, first, "mpMenu"); many != ~0u) { TagRef s; Bytes page;
        for (uint32_t q = first; next_tag(b, q, (uint32_t)b.size(), s); q = s.body + s.len) if (s.code == 39 && id_of(b, s) == many) {
            if (one_row(Bytes(b.begin() + s.body, b.begin() + s.body + s.len), page)) { Bytes whole; tag(whole, 39, page); b.erase(b.begin() + s.start, b.begin() + s.body + s.len); b.insert(b.begin() + s.start, whole.begin(), whole.end()); } else fprintf(stderr, "[keys] mpMenu: not the page this knows\n");
            break; } }
    Bytes o(b.begin(), b.begin() + first);
    s_scripts = 0;
    size_t done = 0;
    bool reporter = !tm_menu_mouse_on();
    bool watcher = kp_setting() == KP_OFF;
    const bool faces = kp_setting() != KP_OFF;
    uint32_t p = first;
    TagRef t, shapes[sizeof FACES / sizeof FACES[0]] = {};
    for (; faces && next_tag(b, p, (uint32_t)b.size(), t); p = t.body + t.len) {
        if (t.code == 0) break;
        const bool shape = t.code == 83 || t.code == 22 || t.code == 32 || t.code == 11;
        const Face* f = shape && t.len >= 2 ? face_of((uint32_t)(b[t.body] | b[t.body + 1] << 8)) : nullptr;
        if (f) shapes[f - FACES] = t;
    }
    for (const TagRef& s : shapes) if (faces && !s.len) return false;
    const uint32_t menu = sprite_named(b, first, "MainMenu"), modes = sprite_named(b, first, "_1pModes"), setup = sprite_named(b, first, "GameSetup_1P"); s_exit_row = s_roam_row = s_setup_lines = false;
    for (p = first; next_tag(b, p, (uint32_t)b.size(), t); p = t.body + t.len) {
        const uint32_t id = t.len >= 2 ? (uint32_t)(b[t.body] | b[t.body + 1] << 8) : 0;
        const bool shape = t.code == 83 || t.code == 22 || t.code == 32 || t.code == 11;
        const Face* f = shape && faces ? face_of(id) : nullptr;
        if (t.code == 1 && !reporter) { add_layout_reporter(o); reporter = true; }
        if (t.code == 1 && !watcher) { add_watcher(o, keyboard); watcher = true; }
        if (Bytes page; t.code == 39 && id == menu && more_rows(Bytes(b.begin() + t.body, b.begin() + t.body + t.len), page)) { tag(o, 39, page); s_exit_row = true; continue; }      /* no button of a controller stands in it */
        if (Bytes page; t.code == 39 && id == modes && mode_row(Bytes(b.begin() + t.body, b.begin() + t.body + t.len), page)) { tag(o, 39, page); s_roam_row = true; continue; }
        if (Bytes page; t.code == 39 && id == setup && setup_lines(Bytes(b.begin() + t.body, b.begin() + t.body + t.len), page)) { tag(o, 39, page); s_setup_lines = true; continue; }
        if (Bytes page; t.code == 39 && id == NAMES && name_frame(Bytes(b.begin() + t.body, b.begin() + t.body + t.len), page)) { for (const Card& c : CARDS) for (const Bytes& l : card_name(name_id(c), c)) tag(o, 22, l); tag(o, 39, page); continue; }
        if (Bytes page; t.code == 39 && id == DIALS && dial_frame(Bytes(b.begin() + t.body, b.begin() + t.body + t.len), page)) { for (const Card& c : CARDS) tag(o, 22, dial((uint16_t)(OUR_DIAL + c.number), c.speed, c.armour, c.special)); tag(o, 39, page); continue; }
        if (f)                 { add_button(o, b, t, *f, keyboard, shapes); done++; }
        else if (t.code == 39 && faces) copy_sprite(o, b, t);
        else                   o.insert(o.end(), b.begin() + t.start, b.begin() + t.body + t.len);
        if (t.code == 0) break;
    }
    if (faces && done != sizeof FACES / sizeof FACES[0]) return false;
    out = { 'G', 'F', 'X', 8 };
    u32le(out, (uint32_t)o.size() + 8);
    append(out, o);
    return true;
}

const char* fs_override(const char* guest)
{
    static const char SUFFIX[] = "/PS3_GAME/USRDIR/ui/gfx/ui.gfx";
    const size_t n = strlen(guest), k = sizeof SUFFIX - 1;
    if (strstr(guest, "levels/"))                     /* a match loads: its HUD comes with it */
        InterlockedExchange(&s_scan_until_tick, (LONG)(GetTickCount() + 60000));
    if (n < k || strcmp(guest + n - k, SUFFIX)) return nullptr;
    static std::mutex m;
    static std::string path;
    static bool tried;
    std::lock_guard<std::mutex> lock(m);
    if (!tried) {
        tried = true;
        char exe[MAX_PATH];
        GetModuleFileNameA(NULL, exe, sizeof exe);
        std::string dir(exe);
        dir.resize(dir.find_last_of("\\/") + 1);
        dir += "keyprompts";
        CreateDirectoryA(dir.c_str(), NULL);
        const std::string file = dir + "\\ui.gfx";
        Bytes in, out, there;
        FILE* f = nullptr;
        /* Another copy of the game may be reading this file: it is never written over in place. (It was: of two
         * copies started together one read half a movie and stood at the logo for ever.) */
        if (read_file(std::string(ppu_vfs_root) + SUFFIX, in) && patch_movie(in, out, s_keyboard != 0)) {
            const std::string fresh = dir + "\\ui_" + std::to_string(GetCurrentProcessId()) + ".gfx";
            if (read_file(file, there) && there == out) path = file;
            else if ((f = fopen(fresh.c_str(), "wb"))) {
                const bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
                if (fclose(f) == 0 && ok)
                    path = MoveFileExA(fresh.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING) ? file : fresh;
            }
        }
        g_tm_exit_row = !path.empty() && s_exit_row; g_tm_roam_row = !path.empty() && s_roam_row; g_tm_setup_lines = !path.empty() && s_setup_lines;
        fprintf(stderr, path.empty() ? "[keys] ui.gfx not recognised: menus keep the PS3 buttons\n"
                                     : "[keys] menus: key names added to a copy of ui.gfx\n");
    }
    InterlockedExchange(&s_scan_until_tick, (LONG)(GetTickCount() + 60000));
    return path.empty() ? nullptr : path.c_str();
}

/* ---- 2. the font texture ---------------------------------------------- */

const int TEX_W = 2048, TEX_H = 64, CELL = 64, SS = 8;
Bytes s_tex_game, s_tex_pad, s_tex_kb;    /* DXT5, all mip levels: the game's, and the two faces */

struct TexKey { int cell; const char* key; bool cap; uint32_t disc; };   /* disc: its colour, 0 = no disc */

struct Px { float r, g, b, a; };

/* One 64x64 cell, drawn 8 times larger with GDI and averaged down. */
void draw_cell(std::vector<Px>& img, const TexKey& k)
{
    const int cell = k.cell;
    const char* const key = k.key;
    const bool cap = k.cap;
    const int S = CELL * SS;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = S; bi.bmiHeader.biHeight = -S;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!dc || !bmp) { if (bmp) DeleteObject(bmp); if (dc) DeleteDC(dc); return; }
    HGDIOBJ old_bmp = SelectObject(dc, bmp);
    memset(bits, 0, (size_t)S * S * 4);
    /* colour codes: 0 nothing, red fill, green edge, blue text */
    const bool wide = strlen(key) > 1;
    const int mx = cap ? (wide ? 1 : 9) * SS : 0;
    if (cap) {
        HBRUSH br = CreateSolidBrush(RGB(255, 0, 0));
        HPEN pen = CreatePen(PS_INSIDEFRAME, 3 * SS, RGB(0, 255, 0));
        HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
        if (k.disc) Ellipse(dc, 6 * SS, 6 * SS, S - 6 * SS, S - 6 * SS);
        else        RoundRect(dc, mx, 9 * SS, S - mx, 55 * SS, 12 * SS, 12 * SS);
        SelectObject(dc, ob); SelectObject(dc, op);
        DeleteObject(br); DeleteObject(pen);
    }
    const int th = cap ? (wide ? 30 : 38) * SS : 46 * SS;
    const int room = cap ? S - 2 * mx - 10 * SS : S * 3 / 4;
    int w = 0;                                     /* narrow the font until it fits */
    for (int pass = 0; pass < 2; pass++) {
        HFONT font = CreateFontA(-th, w, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 NONANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, "Arial");
        HGDIOBJ of = SelectObject(dc, font);
        SIZE sz = {};
        GetTextExtentPoint32A(dc, key, (int)strlen(key), &sz);
        if (pass == 0 && sz.cx > room) {
            TEXTMETRICA tm;
            GetTextMetricsA(dc, &tm);
            w = std::max(1, (int)(tm.tmAveCharWidth * (long long)room / sz.cx));
            SelectObject(dc, of); DeleteObject(font);
            continue;
        }
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0, 0, 255));
        RECT rc = { 0, 0, S, S };
        DrawTextA(dc, key, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, of); DeleteObject(font);
        break;
    }
    GdiFlush();
    const uint32_t* src = (const uint32_t*)bits;
    const float text = cap ? 235.0f : 255.0f;
    for (int y = 0; y < CELL; y++)
        for (int x = 0; x < CELL; x++) {
            Px c = { 0, 0, 0, 0 };
            for (int j = 0; j < SS; j++)
                for (int i = 0; i < SS; i++) {
                    const uint32_t v = src[(y * SS + j) * S + x * SS + i] & 0xFFFFFF;
                    if (!v) continue;
                    c.a += 1;
                    if (k.disc && (v & 0xFFFF)) {
                        c.r += (float)(k.disc >> 16); c.g += (float)(k.disc >> 8 & 255); c.b += (float)(k.disc & 255);
                        continue;
                    }
                    const float l = v & 0xFF ? text : v & 0xFF00 ? 150.0f : 30.0f;
                    c.r += l; c.g += l; c.b += l;
                }
            const float dark = cap ? 30.0f : 255.0f;
            if (c.a > 0) { c.r /= c.a; c.g /= c.a; c.b /= c.a; } else c.r = c.g = c.b = dark;
            c.a = c.a * 255.0f / (SS * SS);
            img[(size_t)y * TEX_W + (size_t)cell * CELL + x] = c;
        }
    SelectObject(dc, old_bmp);
    DeleteObject(bmp); DeleteDC(dc);
}

/* DXT5 for art in one colour: the end points are the block's darkest and lightest. */
void encode_block(const Px* p, int stride, int w, int h, uint8_t* o)
{
    auto light = [](const Px& c) { return (c.r + 2 * c.g + c.b) / 4; };
    float lo = 256, hi = -1; int a0 = 0, a1 = 255, ilo = 0, ihi = 0;
    Px t[16];
    for (int i = 0; i < 16; i++) {
        t[i] = p[(size_t)std::min(i / 4, h - 1) * stride + std::min(i % 4, w - 1)];
        const float l = light(t[i]);
        if (l < lo) { lo = l; ilo = i; }
        if (l > hi) { hi = l; ihi = i; }
        const int a = (int)(t[i].a + 0.5f);
        a0 = std::max(a0, a); a1 = std::min(a1, a);
    }
    memset(o, 0, 16);
    o[0] = (uint8_t)a0; o[1] = (uint8_t)a1;
    if (a0 > a1) {
        uint64_t idx = 0;
        for (int i = 0; i < 16; i++) {
            const int s = (int)((a0 - t[i].a) * 7.0f / (a0 - a1) + 0.5f);     /* 0 = a0 .. 7 = a1 */
            const uint64_t c = s <= 0 ? 0 : s >= 7 ? 1 : (uint64_t)s + 1;
            idx |= c << (3 * i);
        }
        memcpy(o + 2, &idx, 6);
    }
    auto c565 = [](const Px& c) { return (uint16_t)((int)(c.r * 31 / 255 + 0.5f) << 11 | (int)(c.g * 63 / 255 + 0.5f) << 5 |
                                                    (int)(c.b * 31 / 255 + 0.5f)); };
    const uint16_t c0 = c565(t[ihi]), c1 = c565(t[ilo]);
    memcpy(o + 8, &c0, 2); memcpy(o + 10, &c1, 2);
    if (c0 != c1) {
        uint32_t idx = 0;
        static const uint32_t code[4] = { 0, 2, 3, 1 };
        for (int i = 0; i < 16; i++) {
            const int s = std::min(3, std::max(0, (int)((hi - light(t[i])) * 3.0f / (hi - lo) + 0.5f)));
            idx |= code[s] << (2 * i);
        }
        memcpy(o + 12, &idx, 4);
    }
}

/* The game's texture with these cells redrawn; the rest keeps the game's own blocks. */
Bytes redraw(const std::vector<TexKey>& keys)
{
    Bytes tex = s_tex_game;
    std::vector<Px> img((size_t)TEX_W * TEX_H);
    for (const TexKey& k : keys) draw_cell(img, k);
    uint8_t* o = tex.data();
    int cell = CELL;
    for (int w = TEX_W, h = TEX_H; cell >= 4; w /= 2, h /= 2, cell /= 2) {
        for (const TexKey& k : keys)
            for (int y = 0; y < h; y += 4)
                for (int x = k.cell * cell; x < (k.cell + 1) * cell; x += 4)
                    encode_block(&img[(size_t)y * w + x], w, w - x, h - y, o + ((size_t)(y / 4) * (w / 4) + x / 4) * 16);
        o += (size_t)(w / 4) * (h / 4) * 16;
        std::vector<Px> half((size_t)(w / 2) * (h / 2));
        for (int y = 0; y < h / 2; y++)
            for (int x = 0; x < w / 2; x++) {
                Px c = { 0, 0, 0, 0 };
                float plain = 0;
                for (int i = 0; i < 4; i++) {
                    const Px& q = img[(size_t)(y * 2 + i / 2) * w + x * 2 + i % 2];
                    c.r += q.r * q.a; c.g += q.g * q.a; c.b += q.b * q.a; c.a += q.a; plain += q.g;
                }
                if (c.a > 0) { c.r /= c.a; c.g /= c.a; c.b /= c.a; } else c.r = c.g = c.b = plain / 4;
                c.a /= 4;
                half[(size_t)y * (w / 2) + x] = c;
            }
        img.swap(half);
    }
    return tex;
}

/* One cell of the game's font over another, at every mip level. */
void copy_font_cell(Bytes& tex, int to, int from)
{
    const uint8_t* s = s_tex_game.data();
    uint8_t* o = tex.data();
    for (int w = TEX_W, h = TEX_H, cell = CELL; cell >= 4; w /= 2, h /= 2, cell /= 2) {
        const size_t row = (size_t)(w / 4) * 16, n = (size_t)(cell / 4) * 16;
        for (int y = 0; y < h / 4; y++) memcpy(o + y * row + to * n, s + y * row + from * n, n);
        o += row * (h / 4); s += row * (h / 4);
    }
}

void make_texture()
{
    Bytes f;
    if (!read_file(std::string(ppu_vfs_root) + "/PS3_GAME/USRDIR/globals/rt/textures/specials.rtt", f)) return;
    static const uint8_t DIM[4] = { TEX_W >> 8, TEX_W & 255, TEX_H >> 8, TEX_H & 255 };
    size_t need = 0;
    for (int w = TEX_W, h = TEX_H;; w = std::max(1, w / 2), h = std::max(1, h / 2)) {
        need += (size_t)((w + 3) / 4) * ((h + 3) / 4) * 16;
        if (w == 1 && h == 1) break;
    }
    if (f.size() != 128 + need || memcmp(&f[8], DIM, 4) || (f[4] & 0x9F) != 0x08) {
        fprintf(stderr, "[keys] specials.rtt not recognised: in-game symbols stay\n");
        return;
    }
    s_tex_game.assign(f.begin() + 128, f.end());
    s_tex_pad = s_tex_game;
    const auto k = cellPad_key_name;
    s_tex_kb = redraw({ { 0, k("cross"), true }, { 1, k("circle"), true }, { 2, k("triangle"), true },
                        { 3, k("square"), true }, { 8, k("l1"), false }, { 9, k("l2"), false },
                        { 10, k("r1"), false }, { 11, k("r2"), false },
                        { 20, k("select"), true }, { 21, k("start"), true } });
    static const struct { int cell; const char* action; bool cap; } CELLS[] = {
        { 0, "cross", true }, { 1, "circle", true }, { 2, "triangle", true }, { 3, "square", true },
        { 8, "l1", false }, { 9, "l2", false }, { 10, "r1", false }, { 11, "r2", false },
        { 20, "select", true }, { 21, "start", true } };
    std::vector<TexKey> draw;
    for (const auto& c : CELLS) {
        const PadButton& now = pad_for(c.action);
        if (kp_xbox()) { draw.push_back({ c.cell, now.xbox, c.cap || now.disc, now.disc ? now.xbox_rgb : 0 }); continue; }
        if (!pad_moved(c.action)) continue;
        bool known = false;
        for (const auto& d : CELLS) known |= !strcmp(d.action, now.action);
        if (!known) draw.push_back({ c.cell, now.ps, c.cap, 0 });
    }
    if (!draw.empty()) s_tex_pad = redraw(draw);
    if (!kp_xbox())
        for (const auto& c : CELLS)
            for (const auto& d : CELLS)
                if (&c != &d && !strcmp(d.action, pad_for(c.action).action)) copy_font_cell(s_tex_pad, c.cell, d.cell);
}

/* ---- 2b. the round buttons in the match HUD ---------------------------- */

/* The HUD atlas is 256x256 DXT5 without mip levels, stored upside down, part of
 * the level's data. There is more than one packing of it, so a button is
 * recognised by its colours at four points: ring, centre, and two on the sign.
 * Only what is inside the ring is redrawn, in the button's own colours; an Xbox
 * button takes the ring's colour along. */
const int HUD_W = 256, HUD_CELL = 7;
struct HudButton { int bx, by, x, y; float cx, cy; char key; uint8_t fill[3], ink[3], ring[3], centre[3], low[3], high[3]; };
const HudButton HUD[] = {
    { 9, 0, 49, 13, 49.5f, 13.0f, 'F', { 0, 0, 0 }, { 24, 146, 99 }, { 24, 146, 99 }, { 0, 0, 0 }, { 24, 138, 90 }, { 0, 0, 0 } },    /* triangle */
    { 0, 12, 13, 63, 13.5f, 63.0f, ' ', { 0, 0, 0 }, { 152, 160, 202 }, { 156, 162, 206 }, { 148, 158, 198 }, { 148, 154, 198 }, { 148, 158, 198 } },    /* cross */
    { 9, 12, 49, 63, 49.5f, 62.5f, 'F', { 36, 134, 80 }, { 64, 220, 156 }, { 57, 231, 173 }, { 33, 129, 76 }, { 57, 207, 148 }, { 33, 121, 66 } },    /* triangle, lit */
    { 9, 27, 49, 122, 49.5f, 122.0f, 'C', { 0, 4, 0 }, { 24, 146, 99 }, { 24, 182, 132 }, { 0, 0, 0 }, { 24, 146, 99 }, { 24, 146, 99 } },    /* R3 */
    { 9, 34, 49, 150, 49.5f, 150.0f, 'C', { 41, 154, 99 }, { 66, 231, 165 }, { 66, 255, 189 }, { 33, 146, 90 }, { 66, 231, 165 }, { 66, 231, 165 } },    /* R3, lit */
};

bool near_colour(const uint8_t* q, int x, int y, const uint8_t* want)
{
    const uint8_t* blk = q + (size_t)(y / 4 * (HUD_W / 4) + x / 4) * 16 + 8;
    uint16_t c[2]; uint32_t idx;
    memcpy(c, blk, 4); memcpy(&idx, blk + 4, 4);
    static const int w[4] = { 3, 0, 2, 1 };                /* thirds of the first end point */
    const int a = w[idx >> (2 * (y % 4 * 4 + x % 4)) & 3];
    for (int j = 0; j < 3; j++) {
        const int sh = j == 0 ? 11 : j == 1 ? 5 : 0, m = j == 1 ? 63 : 31;
        const int v = (a * (c[0] >> sh & m) + (3 - a) * (c[1] >> sh & m)) * 255 / (3 * m);
        if (v < want[j] - 24 || v > want[j] + 24) return false;
    }
    return true;
}
bool is_button(const uint8_t* q, const HudButton& b)
{
    return near_colour(q, b.x - 11, b.y, b.ring) && near_colour(q, b.x, b.y, b.centre) &&
           near_colour(q, b.x - 6, b.y - 5, b.low) && near_colour(q, b.x - 6, b.y + 5, b.high);
}

struct HudCell { uint8_t* at; Bytes game, pad, kb; };

Bytes get_cell(const uint8_t* at)
{
    Bytes o;
    for (int r = 0; r < HUD_CELL; r++, at += HUD_W / 4 * 16) o.insert(o.end(), at, at + HUD_CELL * 16);
    return o;
}
void put_cell(uint8_t* at, const Bytes& b)
{
    for (int r = 0; r < HUD_CELL; r++, at += HUD_W / 4 * 16) memcpy(at, &b[(size_t)r * HUD_CELL * 16], HUD_CELL * 16);
}

/* How much of each pixel of a 24x24 square the key's sign covers, 0..1.
 * ' ' is drawn as the open box used for the space bar; 1 to 4 are the signs
 * cross, circle, square and triangle. */
void sign_mask(const char* key, float* out)
{
    const int N = 24, S = N * SS;
    std::fill(out, out + N * N, 0.0f);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = S; bi.bmiHeader.biHeight = -S;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!dc || !bmp) { if (bmp) DeleteObject(bmp); if (dc) DeleteDC(dc); return; }
    HGDIOBJ old_bmp = SelectObject(dc, bmp);
    memset(bits, 0, (size_t)S * S * 4);
    if (*key == ' ') {
        const RECT bar[3] = { { 5, 11, 7, 17 }, { 17, 11, 19, 17 }, { 5, 15, 19, 17 } };
        for (RECT rc : bar) {
            rc.left *= SS; rc.top *= SS; rc.right *= SS; rc.bottom *= SS;
            FillRect(dc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
        }
    } else if (*key > 0 && *key <= 4) {
        HPEN pen = CreatePen(PS_SOLID, 2 * SS + SS / 2, RGB(255, 255, 255));
        HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        if (*key == 1) {
            MoveToEx(dc, 7 * SS, 7 * SS, NULL);  LineTo(dc, 17 * SS, 17 * SS);
            MoveToEx(dc, 17 * SS, 7 * SS, NULL); LineTo(dc, 7 * SS, 17 * SS);
        } else if (*key == 2) {
            Ellipse(dc, 6 * SS, 6 * SS, 18 * SS, 18 * SS);
        } else if (*key == 3) {
            Rectangle(dc, 7 * SS, 7 * SS, 17 * SS, 17 * SS);
        } else {
            const POINT tri[3] = { { 12 * SS, 5 * SS }, { 18 * SS, 16 * SS }, { 6 * SS, 16 * SS } };
            Polygon(dc, tri, 3);
        }
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(pen);
    } else {
        const bool two = key[1] != 0;
        HFONT font = CreateFontA((two ? -13 : -17) * SS, 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 NONANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, "Arial");
        HGDIOBJ of = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        RECT rc = { 0, 0, S, S };
        DrawTextA(dc, key, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, of); DeleteObject(font);
    }
    GdiFlush();
    const uint32_t* src = (const uint32_t*)bits;
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++)
            if (src[y * S + x] & 0xFFFFFF) out[y / SS * N + x / SS] += 1.0f / (SS * SS);
    SelectObject(dc, old_bmp);
    DeleteObject(bmp); DeleteDC(dc);
}

/* Redraw the inside of the ring with `sign`, and give the whole button the colour
 * `rgb` (0 = keep it), as bright as it was: decode a block's colours, replace the pixels
 * inside, encode. Alpha is left as it is (the button is opaque there). */
Bytes draw_button(const HudButton& b, const Bytes& pad, const char* sign, uint32_t rgb)
{
    const float col[3] = { (float)(rgb >> 16), (float)(rgb >> 8 & 255), (float)(rgb & 255) };
    auto tint = [&](float* q) {
        if (!rgb) return;
        const float k = q[1] / b.ring[1];
        for (int j = 0; j < 3; j++) q[j] = std::min(255.0f, col[j] * k);
    };
    float fill[3], ink[3];
    for (int j = 0; j < 3; j++) { fill[j] = b.fill[j]; ink[j] = b.ink[j]; }
    tint(fill); tint(ink);
    float mask[24 * 24];
    sign_mask(sign, mask);
    Bytes out = pad;
    for (int k = 0; k < HUD_CELL * HUD_CELL; k++) {
        uint8_t* blk = &out[(size_t)k * 16 + 8];
        uint16_t c[2]; uint32_t idx;
        memcpy(c, blk, 4); memcpy(&idx, blk + 4, 4);
        float pal[4][3], px[16][3];
        for (int i = 0; i < 2; i++) {
            pal[i][0] = (float)((c[i] >> 11) * 255) / 31; pal[i][1] = (float)((c[i] >> 5 & 63) * 255) / 63;
            pal[i][2] = (float)((c[i] & 31) * 255) / 31;
        }
        for (int j = 0; j < 3; j++) {
            pal[2][j] = (2 * pal[0][j] + pal[1][j]) / 3; pal[3][j] = (pal[0][j] + 2 * pal[1][j]) / 3;
        }
        bool inside = false;
        int lo = 0, hi = 0;
        float llo = 1e9f, lhi = -1;
        for (int i = 0; i < 16; i++) {
            memcpy(px[i], pal[idx >> (2 * i) & 3], sizeof px[i]);
            const float x = (float)((b.bx + k % HUD_CELL) * 4 + i % 4) + 0.5f - b.cx;
            const float y = (float)((b.by + k / HUD_CELL) * 4 + i / 4) + 0.5f - b.cy;
            if (x * x + y * y < 9.6f * 9.6f) {
                inside = true;
                const int mx = (int)floorf(x + 12), my = (int)floorf(12 - y);   /* upside down */
                const float m = mx < 0 || my < 0 || mx > 23 || my > 23 ? 0 : std::min(1.0f, mask[my * 24 + mx]);
                for (int j = 0; j < 3; j++) px[i][j] = fill[j] + (ink[j] - fill[j]) * m;
            } else if (rgb && x * x + y * y < 13.5f * 13.5f) {
                inside = true;
                tint(px[i]);
            }
            const float l = px[i][0] + 2 * px[i][1] + px[i][2];
            if (l < llo) { llo = l; lo = i; }
            if (l > lhi) { lhi = l; hi = i; }
        }
        if (!inside) continue;
        auto pack = [](const float* q) { return (uint16_t)((int)(q[0] * 31 / 255 + 0.5f) << 11 | (int)(q[1] * 63 / 255 + 0.5f) << 5 |
                                                           (int)(q[2] * 31 / 255 + 0.5f)); };
        c[0] = pack(px[hi]); c[1] = pack(px[lo]);
        idx = 0;
        static const uint32_t code[4] = { 0, 2, 3, 1 };
        if (lhi > llo)
            for (int i = 0; i < 16; i++) {
                const float l = px[i][0] + 2 * px[i][1] + px[i][2];
                idx |= code[std::min(3, std::max(0, (int)((lhi - l) * 3 / (lhi - llo) + 0.5f)))] << (2 * i);
            }
        memcpy(blk, c, 4); memcpy(blk + 4, &idx, 4);
    }
    return out;
}

/* ---- finding them in guest memory ------------------------------------- */

std::vector<uint8_t*> s_flags;    /* the number in each script */
std::vector<uint8_t*> s_texs;
std::vector<HudCell> s_hud;

/* No button at all (TM_HUD_BUTTONS=0): alpha 0 everywhere, and colours that say it is ours. */
const Bytes& unseen()
{
    static const Bytes b = [] { Bytes o((size_t)HUD_CELL * HUD_CELL * 16, 0); for (size_t i = 0; i < o.size(); i += 16) memcpy(&o[i + 8], "TMnohud", 8); return o; }();
    return b;
}
bool is_hud(const HudCell& c) { const Bytes b = get_cell(c.at); return b == c.pad || b == c.kb || b == c.game || b == unseen(); }

const char* hud_action(char which) { return which == 'F' ? "triangle" : which == 'C' ? "r3" : "cross"; }

/* The sign for a HUD button's key: at most two letters fit, and the space bar
 * has a symbol of its own. */
std::string hud_sign(char which)
{
    const std::string name = cellPad_key_name(hud_action(which));
    return name == "SPACE" ? std::string(" ") : name.substr(0, 2);
}

/* A HUD atlas at q? Either still the game's, or one whose buttons we redrew. */
void find_hud(uint8_t* q, std::vector<HudCell>& out)
{
    if (!is_button(q, HUD[0]) || !is_button(q, HUD[2])) return;   /* the triangle, dark and lit */
    for (const HudButton& b : HUD) {
        if (!is_button(q, b)) continue;
        HudCell c;
        c.at = q + (size_t)(b.by * (HUD_W / 4) + b.bx) * 16;
        bool known = false;
        for (const HudCell& o : out) known |= o.at == c.at;
        if (known) continue;                                      /* kept from the last scan */
        c.game = get_cell(c.at);
        c.kb = draw_button(b, c.game, hud_sign(b.key).c_str(), 0);
        const PadButton& now = pad_for(hud_action(b.key));
        c.pad = kp_xbox() ? draw_button(b, c.game, std::string(now.xbox).substr(0, 2).c_str(), now.xbox_rgb)
              : pad_moved(hud_action(b.key)) ? draw_button(b, c.game, std::string(now.ps).substr(0, 2).c_str(), now.ps_rgb)
              : c.game;
        out.push_back(c);
    }
}

const uint8_t SCRIPT[9] = { 'T', 'M', 'K', 'B', 0x17, 0x96, 5, 0, 7 };

bool is_script(const uint8_t* flag) { return !memcmp(flag - sizeof SCRIPT, SCRIPT, sizeof SCRIPT); }
bool is_texture(const uint8_t* p)
{
    return !memcmp(p, s_tex_pad.data(), s_tex_pad.size()) || !memcmp(p, s_tex_game.data(), s_tex_game.size()) || !memcmp(p, s_tex_kb.data(), s_tex_kb.size());
}

/* Committed pages of the guest's main memory and video memory. A region is
 * only ever committed, never released, so reading it is safe. */
void scan_memory()
{
    s_flags.clear();
    s_texs.clear();
    std::vector<HudCell> hud;
    for (const HudCell& c : s_hud) if (is_hud(c)) hud.push_back(c);   /* redrawn ones are not recognised again */
    const uint8_t* const end = vm_base + 0xD0000000ull;
    const size_t tn = s_tex_pad.size();
    for (uint8_t* p = vm_base; p < end;) {
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery(p, &mi, sizeof mi)) break;
        uint8_t* const e = std::min((uint8_t*)mi.BaseAddress + mi.RegionSize, (uint8_t*)end);
        if (mi.State == MEM_COMMIT && mi.Protect == PAGE_READWRITE) {
            for (uint8_t* q = p; q + sizeof SCRIPT + 4 <= e; q++) {
                q = (uint8_t*)memchr(q, 'T', (size_t)(e - q) - sizeof SCRIPT - 3);
                if (!q) break;
                if (!memcmp(q, SCRIPT, sizeof SCRIPT)) s_flags.push_back(q + sizeof SCRIPT);
            }
            if (tn) {
                /* textures are 128-byte aligned; both versions share the cells
                 * that are not redrawn, so compare one of those first */
                const size_t probe = 4 * 16 * 16;         /* first row of the up arrow's cell */
                for (uint8_t* q = (uint8_t*)(((uintptr_t)p + 127) & ~(uintptr_t)127); q + tn <= e; q += 128)
                    if (!memcmp(q + probe, s_tex_pad.data() + probe, 1024) && is_texture(q)) s_texs.push_back(q);
            }
        }
        if (mi.State == MEM_COMMIT && mi.Protect == PAGE_READWRITE && e > vm_base + 0xC0000000ull) {
            for (uint8_t* q = std::max((uint8_t*)(((uintptr_t)p + 127) & ~(uintptr_t)127), vm_base + 0xC0000000ull);
                 q + HUD_W * HUD_W <= e; q += 128)
                find_hud(q, hud);
        }
        p = e;
    }
    s_hud.swap(hud);
}

void apply(bool keyboard)
{
    const uint8_t v[4] = { (uint8_t)keyboard, 0, 0, 0 };
    for (uint8_t* p : s_flags) if (is_script(p) && memcmp(p, v, 4)) memcpy(p, v, 4);
    const Bytes& t = keyboard ? s_tex_kb : s_tex_pad;
    for (uint8_t* p : s_texs) if (is_texture(p) && memcmp(p, t.data(), t.size())) memcpy(p, t.data(), t.size());
    for (const HudCell& c : s_hud) if (is_hud(c)) put_cell(c.at, !tm_hud_get(TM_HUD_BUTTONS) ? unseen() : keyboard ? c.kb : c.pad);
}

DWORD WINAPI prompts_thread(void*)
{
    make_texture();
    DWORD last_scan = 0, last_check = 0;
    size_t seen_f = 0, seen_t = 0, seen_h = 0;
    for (;; Sleep(30)) {
        const DWORD now = GetTickCount();
        const bool kb = kp_want_keyboard();
        static int hud_was = 1; const int hud_now = tm_hud_get(TM_HUD_BUTTONS);
        const bool changed = kb != (s_keyboard != 0) || hud_now != hud_was;
        hud_was = hud_now;
        if (changed) {
            InterlockedExchange(&s_keyboard, kb);
            apply(kb);
        }
        /* Look again for a minute after the movie or a level was opened, and whenever a
         * known copy is gone (a menu reloaded, a texture moved). */
        bool scan = (LONG)(s_scan_until_tick - (LONG)now) > 0 && now - last_scan > 2000;
        if (!scan && now - last_check > 1000) {
            last_check = now;
            size_t good = 0;
            for (uint8_t* p : s_flags) good += is_script(p);
            for (uint8_t* p : s_texs)  good += is_texture(p);
            for (const HudCell& c : s_hud) good += is_hud(c);
            scan = good != s_flags.size() + s_texs.size() + s_hud.size() ||
                   (s_texs.empty() && !s_tex_pad.empty() && now - last_scan > 10000);
        }
        if (scan) {
            scan_memory();
            last_scan = GetTickCount();
            apply(kb);
            if (s_flags.size() != seen_f || s_texs.size() != seen_t || s_hud.size() != seen_h) {
                seen_f = s_flags.size(); seen_t = s_texs.size(); seen_h = s_hud.size();
                fprintf(stderr, "[keys] %zu menu switches (%d in the movie), %zu font textures, %zu HUD buttons, %lu ms\n",
                        seen_f, s_scripts, seen_t, seen_h, (unsigned long)(last_scan - now));
            }
        }
        if (changed) fprintf(stderr, "[keys] prompts: %s\n", kb ? "keyboard" : kp_xbox() ? "controller (Xbox)" : "controller");
    }
}

/* ---- 3. words in the text --------------------------------------------- */

typedef std::basic_string<char16_t> U16;

bool is_word(char16_t c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

/* `from` in any of the cases the game writes it in; `to` follows its case. */
bool swap_at(const U16& s, size_t& i, U16& o, const char* from, const char* to, bool any_case)
{
    const size_t n = strlen(from);
    if (i + n > s.size() || (i && is_word(s[i - 1])) || (i + n < s.size() && is_word(s[i + n]))) return false;
    bool upper = true;
    for (size_t k = 0; k < n; k++) {
        const char16_t c = s[i + k];
        const char f = from[k];
        if (c != (char16_t)f && !(any_case && c < 128 && tolower((int)c) == tolower((unsigned char)f))) return false;
        if (c >= 'a' && c <= 'z') upper = false;
    }
    for (const char* t = to; *t; t++) o.push_back((char16_t)(upper ? toupper((unsigned char)*t) : *t));
    i += n;
    return true;
}

struct Word { const char* from; const char* to; bool any_case; };
/* Built from the bound keys. The keyboard's words are longer lived than any use. */
const Word* kb_words()
{
    static const std::vector<Word> words = [] {
        static std::vector<std::string> text;
        text.reserve(32);                           /* c_str()s must stay put */
        auto keep = [](const std::string& s) { text.push_back(s); return text.back().c_str(); };
        auto key = [](const char* a) { return std::string(cellPad_key_name(a)); };
        auto four = [&](const char* u, const char* l, const char* d, const char* r) {
            const std::string a = key(u), b = key(l), c = key(d), e = key(r);
            const bool letters = a.size() == 1 && b.size() == 1 && c.size() == 1 && e.size() == 1;
            return letters ? a + b + c + e : a + "/" + b + "/" + c + "/" + e;
        };
        std::string arrows = four("up", "left", "down", "right");
        arrows = arrows == "UP/LEFT/DOWN/RIGHT" ? "arrow keys" : arrows + " keys";
        const char* const dpad = keep(arrows);
        std::vector<Word> w = {
            { "directional buttons", dpad, true }, { "directional button", dpad, true },
            { "directional pad", dpad, true },
            { "left stick", keep(four("lup", "lleft", "ldown", "lright")), true },
            { "right stick", keep(four("rup", "rleft", "rdown", "rright")), true } };
        static const char* const buttons[][2] = {
            { "triangle button", "triangle" }, { "circle button", "circle" }, { "square button", "square" },
            { "x button", "cross" }, { "select button", "select" }, { "start button", "start" } };
        for (const auto& b : buttons) w.push_back({ b[0], keep(key(b[1]) + " key"), true });
        w.push_back({ "triangle +", keep(key("triangle") + " +"), true });
        static const char* const shoulders[][2] = {
            { "L1", "l1" }, { "R1", "r1" }, { "L2", "l2" }, { "R2", "r2" }, { "L3", "l3" }, { "R3", "r3" } };
        for (const auto& s : shoulders) w.push_back({ s[0], keep(key(s[1])), false });
        w.push_back({ nullptr, nullptr, false });
        return w;
    }();
    return words.data();
}
/* The controller's: the names of an Xbox one, or of the buttons PAD_BUTTONS chose. */
const Word* pad_words()
{
    static const std::vector<Word> words = [] {
        static std::vector<std::string> text;
        text.reserve(32);
        auto keep = [](const std::string& s) { text.push_back(s); return text.back().c_str(); };
        auto name = [](const char* a) { const PadButton& b = pad_for(a); return std::string(kp_xbox() ? b.xbox_text : b.ps_text); };
        static const char* const buttons[][2] = {
            { "triangle", "triangle" }, { "circle", "circle" }, { "square", "square" },
            { "x", "cross" }, { "select", "select" }, { "start", "start" } };
        std::vector<Word> w;
        for (const auto& b : buttons)
            if (kp_xbox() || pad_moved(b[1])) w.push_back({ keep(std::string(b[0]) + " button"), keep(name(b[1]) + " button"), true });
        if (kp_xbox() || pad_moved("triangle")) w.push_back({ "triangle +", keep(name("triangle") + " +"), true });
        static const char* const shoulders[][2] = {
            { "L1", "l1" }, { "R1", "r1" }, { "L2", "l2" }, { "R2", "r2" }, { "L3", "l3" }, { "R3", "r3" } };
        for (const auto& s : shoulders)
            if (kp_xbox() || pad_moved(s[1])) w.push_back({ s[0], keep(name(s[1])), false });
        w.push_back({ nullptr, nullptr, false });
        return w;
    }();
    return words.data();
}

/* The turbo dash without a motion sensor: two quick pushes of the left stick, or of its key (cellPad.c). */
const Word* dash_words(bool keyboard)
{
    static const Word pad[] = {
        { "flick wireless controller forward", "push left stick forward twice", true },
        { "flick wireless controller", "left stick forward twice", true },
        { "flip forward", "Left Stick", true }, { "motion sensor", "Forward Twice", true }, { nullptr, nullptr, false } };
    static const std::string key = cellPad_key_name("lup"), tap = "tap " + key + " twice";
    static const Word kb[] = {
        { "flick wireless controller forward", tap.c_str(), true }, { "flick wireless controller", tap.c_str(), true },
        { "flip forward", key.c_str(), true }, { "motion sensor", "Twice", true }, { nullptr, nullptr, false } };
    return keyboard ? kb : pad;
}

bool prompt_text(const U16& s, U16& o, bool keyboard, bool still)
{
    bool any = false, key = false;       /* key: the last word was a key name */
    for (size_t i = 0; i < s.size();) {
        bool hit = false;
        for (const Word* w = dash_words(keyboard); still && !hit && w->from; w++) hit = swap_at(s, i, o, w->from, w->to, w->any_case);
        if (hit) { any = true; continue; }
        for (const Word* w = keyboard ? kb_words() : pad_words(); w->from; w++)
            if ((hit = swap_at(s, i, o, w->from, w->to, w->any_case))) { key = keyboard && strlen(w->from) == 2; break; }
        if (hit) { any = true; continue; }
        if (key && (swap_at(s, i, o, "buttons", "keys", true) || swap_at(s, i, o, "button", "key", true))) { key = false; continue; }
        if (is_word(s[i])) key = false;
        o.push_back(s[i++]);
    }
    return any;
}

} // namespace

/* From func_0034F060 (stringTable::get, src/hle_extra.cpp): the string at `ea`
 * (UTF-16BE), or a keyboard or Xbox version of it in memory the title does not use. */
extern "C" uint32_t tm_key_prompt_text(uint32_t ea)
{
    const bool kb = s_keyboard != 0;
    const bool still = kb || !cellPad_has_motion(0);
    if (!ea || (!still && !kp_xbox() && !pad_remapped()) || kp_setting() == KP_OFF) return ea;
    struct Entry { U16 text; uint32_t alt; };
    static std::mutex m;
    static std::unordered_map<uint32_t, Entry> caches[3];
    std::unordered_map<uint32_t, Entry>& cache = caches[kb ? 0 : still ? 1 : 2];
    static uint32_t next = 0x5FF00000u;              /* unused by the title; pages appear on first touch */
    static const uint32_t limit = 0x5FFF0000u;
    U16 s;
    const uint8_t* p = vm_base + ea;
    for (; (p[0] | p[1]) && s.size() < 2048; p += 2) s.push_back((char16_t)(p[0] << 8 | p[1]));
    std::lock_guard<std::mutex> lock(m);
    auto it = cache.find(ea);
    if (it != cache.end() && it->second.text == s) return it->second.alt;
    U16 o;
    uint32_t alt = ea;
    if (prompt_text(s, o, kb, still) && next + o.size() * 2 + 2 <= limit) {
        alt = next;
        uint8_t* q = vm_base + alt;
        for (char16_t c : o) { *q++ = (uint8_t)(c >> 8); *q++ = (uint8_t)c; }
        *q++ = 0; *q++ = 0;
        next += ((uint32_t)o.size() * 2 + 2 + 15) & ~15u;
    }
    cache[ea] = Entry{ s, alt };
    return alt;
}

/* From main(), before the title starts. */
extern "C" void tm_key_prompts_init(void)
{
    tm_menu_mouse_init();
    if (kp_setting() == KP_OFF) {
        if (tm_menu_mouse_on()) g_ppu_fs_override_hook = fs_override;
        return;
    }
    name_faces();
    InterlockedExchange(&s_keyboard, kp_want_keyboard());
    InterlockedExchange(&s_scan_until_tick, (LONG)GetTickCount());
    g_ppu_fs_override_hook = fs_override;
    CreateThread(NULL, 0, prompts_thread, NULL, 0, NULL);
}

#else   /* other systems and releases: the game's own prompts */
#include <stdint.h>
extern "C" uint32_t tm_key_prompt_text(uint32_t ea) { return ea; }
extern "C" void tm_key_prompts_init(void) {}
#endif
