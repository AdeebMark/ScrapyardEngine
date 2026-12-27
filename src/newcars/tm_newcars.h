/* From Calypso (github.com/TheEvilMF/Calypso, src/twistedmetal/src/tm_newcars.h), MIT, (c) 2026 Calypso contributors; its addresses and
 * object fields are the US release's with update 1.06, here they are the UK release's (BCES01400 v01.01). No game data in here. */
#pragma once
/*
 * Crazy 8, Yellow Jacket and Twister, three cars that were cut from the game, as cars 925, 926 and 927; and the Dragula, a car of our own, as car 916. BCES01400.
 *
 * Why 916: the lists, tables and messages of the program end behind 927, and the numbers in its code are the players' own compiled copy (our notes, Answers). 916 is a number of the game's
 * for a car that never came, the tanker: nobody can choose it, nothing makes it (2A97D4 says no), and its rows are there in all lists. So nothing goes by "925 + k": tm_newcar_type(k) and tm_newcar_k(type).
 *
 * The player's record, the menus, the messages, the texts and the paint know a car by its own number. The vehicle in the match carries two:
 *   +0x68  the number in the car's file: that of a LENDER, a car of the game. All tables and switches of the program that go by it stay right.
 *   +0x6C  FAR + k: the row of the program's own tables for the car's handling, wheels, camera .. It lands in memory nobody uses (tm_newcars.cpp fills it).
 * Two questions, never to be mixed up:
 *   who is it?                        tm_newcar_of(vehicle)     special attack, hits, health, names: the same on every PC
 *   does he wear our body here?       tm_newcar_body(vehicle)   paint, people, engine sound: only where the car's files are; without them it is the lender's body
 */
#include <cstdint>
#include <string>
#include "ppu_recomp.h"
#include "tm_guest.h"

constexpr uint32_t TM_NEWCARS = 4, TM_NEWCAR_FAR = 0x1F880000u;      /* vehicle+0x6C = FAR + k */
constexpr uint32_t tm_newcar_type(uint32_t k) { return k == 3u ? 916u : 925u + k; }                                 /* k = 0..3: 925, 926, 927, 916 */
constexpr uint32_t tm_newcar_k(uint32_t type) { return type - 925u < 3u ? type - 925u : type == 916u ? 3u : ~0u; }      /* ~0: not one of ours. In the menus a car is its row, type - 900 */
constexpr uint32_t tm_newcar_menu_row(uint32_t k) { return k == 0u ? 3u : k == 1u ? 6u : k == 2u ? 7u : 16u; }                /* where he stands in the 3D world of the menus: its tables have 25 rows, so three get those of cars that never came */

struct TmNewCar {
    uint32_t type, k, lender;            /* 925..927, 916 | 0..3 | the number in the car's files (vehicle+0x68) */
    const char *file, *pre;              /* name of the files (8 letters at most) and of the paint files */
    int people; float size;              /* in the car; how big (the lender's row of 0xF519AC (US 1.06) while they are made) */
    float health, recharge;              /* of the car; seconds of the special */
    const char16_t* name;
    bool files;                          /* all of the car's files are on this PC and right */
    uint32_t ui_main, ui_video;          /* bytes of his ui/<file>.psarc in main memory (.ngp) and in video memory (.vram); 0 = no such file */
};
const TmNewCar* tm_newcar(uint32_t type);              /* by the number 925..927 or 916, else 0 */
const TmNewCar* tm_newcar_of(uint32_t vehicle);        /* by vehicle+0x6C, else 0: also on a PC without his files */
static inline const TmNewCar* tm_newcar_body(uint32_t vehicle) { const TmNewCar* c = tm_newcar_of(vehicle); return c && c->files ? c : nullptr; }
bool tm_newcar_there(uint32_t type);                   /* one of ours, with files */
void tm_newcar_out(uint32_t k, const char* why);        /* he is taken out for the rest of this run, as if his files were not there: one line in the log */
extern bool tm_newcars_not_here;                       /* while this is true ours count as locked: the game's own paint shop opens and must not offer number 916, which has a row there (ours are painted in the launcher) */
bool tm_newcars_menu_paint(ppu_context* ctx);          /* tm_newcars_paint.cpp, the first part of 3C74C0 (row, player), whose function is the paint shop's (tm_designs_car.cpp): true = a row of ours, all is done */
void tm_newcar_look(uint32_t k, uint8_t look[16]);     /* tm_newcars_paint.cpp: what belongs into player+0xE4..0xF3: car RGBA, skin RGBA, wheel RGBA, skin << 24 | record 28 << 16 | sticker << 8 | 0 */

/* A car's own numbers: tm_newcars_rows.inc, made by a tool of ours from handling_rows.json and driver/seats.json. A number that is not finite (NAN) = the lender's stays. */
struct TmNewCarRows {
    float health, recharge, size;                      /* 1CB900 | veh+0x3BBC | people */
    int ram_size;                                      /* 0xF373C4: 0..5 */
    float turbo_use, hack_time;                        /* 0xF3793C | 0xF379A0 */
    float explosion[8];                                /* 0xF37D90 */
    float handling[16], wheels[36], feelers[16];       /* 0xF2ADF4 | 0xF2B400 | 0xF2C960 */
    float camera[48];                                  /* 0xF282AC: 8 views of 6 numbers, +0 what it looks at, +0xC where it stands */
};
const TmNewCarRows& tm_newcar_rows(uint32_t k);
float tm_arena_rule(const char* name, float v);      /* src/arena.cpp: what the rules of the match's design make of a number, by a name like the title's */
extern float (*tm_newcar_balance)(const char* name, float own, bool whole);      /* our names in a mod's balance.csv; what it says, else the own number */

/* ---- the parts: each has its own file and is started by tm_newcars_install() ---- */
void tm_newcars_install(void);                         /* once at the start, between tm_prompts_install and tm_mods_install */
void tm_newcars_pictures(void);                        /* once at the start, behind tm_mods_init: the first picture of a name wins, and that is a mod's */
void tm_newcars_make(ppu_context* ctx);                /* a vehicle is made: src/replay_world.cpp */
bool tm_newcars_locked(ppu_context* ctx);              /* src/dlc.cpp: true = one of ours, answered */
bool tm_newcars_text(ppu_context* ctx);                /* src/hle_extra.cpp, before the program looks a text up: true = one of ours, answered */
void tm_newcars_frame(void);                           /* start of every frame, in the menus too */
void tm_newcars_menu_start(void);
void tm_newcars_paint_start(void);
void tm_newcars_crew_start(void);
void tm_newcars_sound_start(void); void tm_newcars_sound_hook(void);
bool tm_newcars_announcer_file(const std::string& key, std::string& ours);      /* a file in the folder of another language that we only have in English: ours is this one */
bool tm_newcar_file(const std::string& key);             /* a file of our cars of this name is there */
void tm_newcar_special_start(void);
void tm_newcar_special_frame(void);
/* The game's texts (34F170, tm_newcars_menu.cpp): a text of our own for (set, number), "notrans" or "trans". Other groups add theirs with the same call. The text stays ours: it is copied into the game's memory once. */
void tm_text_add(const char* set, uint32_t id, const char16_t* text);
/* The game's text for (set, number) as an address, a UTF-16 text of the guest; ours included. */
static inline uint32_t tm_text(Frame& f, const char* set, uint32_t id)
{ const uint32_t a = f.local(0x80); uint32_t i = 0; for (; set[i] && i < 31; i++) vm_write8(a + i, (uint8_t)set[i]); vm_write8(a + i, 0); return f.call(0x0034F170u, a, id); }

/* ---- memory of the program that nobody uses (REGISTER.md 4): only these places are ours ---- */
constexpr uint32_t TM_NC_SPECIAL = 0x00ED1E00u;        /* ..ED35FF tm_newcars_special.cpp */
constexpr uint32_t TM_NC_PORTRAITS = 0x00ED3600u;      /* ..ED389F 28 records of 0x18: the table of the portraits, moved (18301C). This place and the next stand in the program's code (post_lift.py) */
constexpr uint32_t TM_NC_TIPS = 0x00ED38A0u;           /* ..ED390F 28 words: number of tips of each car, moved */
constexpr uint32_t TM_NC_TEXTS = 0x00ED3910u;          /* ..ED44FF the texts of tm_text_add */
constexpr uint32_t TM_NC_UISTACK = 0x00ED4500u;        /* ..ED451F the menu models' MemoryStack */
constexpr uint32_t TM_NC_FRAME = 0x00ED4520u;          /* ..ED45FF tm_newcars.cpp */
constexpr uint32_t TM_NC_PAINT = 0x00ED5E00u;          /* ..ED61BF 4 cars x 5 schemes x 0x30 */
constexpr uint32_t TM_NC_FILES = 0x00ED61C0u;          /* ..ED61FF 4 x 0x10: file names */
constexpr uint32_t TM_NC_NAMES = 0x00ED6200u;          /* ..ED627F 4 x 0x20: the names in 8-bit letters */
constexpr uint32_t TM_NC_RIMS = 0x00ED6280u;           /* ..ED628F one colour a car: rims of a player whose body we do not have */
constexpr uint32_t TM_NC_TIPTEXTS = 0x00ED4E00u;       /* ..ED55FF texts of the tips (part of tm_text_add's room) */
constexpr uint32_t TM_NC_SOUND = 0x00ED5600u;          /* ..ED5DFF tm_newcars_sound.cpp */

/* ---- calls with floats: Frame of tm_guest.h ---- */
static inline float tm_float(uint32_t a) { const uint32_t v = vm_read32(a); float f; __builtin_memcpy(&f, &v, 4); return f; }
static inline void tm_float(uint32_t a, float f) { uint32_t v; __builtin_memcpy(&v, &f, 4); vm_write32(a, v); }
struct FloatFrame : Frame {      /* f1.. are set before run() or call() and come back in f1 */
    using Frame::Frame;
    uint32_t callf(double f1, uint32_t fn, uint32_t a = 0, uint32_t b = 0, uint32_t d = 0, uint32_t e = 0) { c->fpr[1] = f1; return call(fn, a, b, d, e); }
    uint32_t callf(double f1, double f2, double f3, uint32_t fn, uint32_t a = 0, uint32_t b = 0, uint32_t d = 0, uint32_t e = 0) { c->fpr[1] = f1; c->fpr[2] = f2; c->fpr[3] = f3; return call(fn, a, b, d, e); }
    float f1() const { return (float)c->fpr[1]; }
};
