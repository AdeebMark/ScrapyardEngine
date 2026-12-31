/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Special weapons of our own vehicles (our_cars.cpp). In the match such a vehicle has its base's weapons, so the base's shot flies, with its aim, count, controls and network messages; what it looks like and what comes after it is ours.
 *
 * Trapper: the red monkey. Vermin's rat rocket, straight or steered, wears our model (a scene in the vehicle's own files, car_model.py --shot). Where it ends it splits: four small ones leap out, each after another opponent.
 * They are the title's swarmers (4 damage each, 3 s), fired here and not told to anyone: every PC splits its own copy of the shot, as it does with all that follows from one. The 3D replay fires the recorded shot and it splits again.
 *
 * Spectre: the ghost missile. The title still has the numbers of a weapon nobody fires any more, "Laughing Ghost" (kind 32, SPECTRE_MISSILE_DAMAGE): it meets vehicles only and flies through walls and ground. The straight rocket goes out as that kind,
 * in our model. The title steers it only towards what lies ahead; what brings it round to an opponent beside or behind it is here (hunt). The steered one stays Vermin's kind, for its camera and controls, and what it meets that is no vehicle is left out (func_001F02D0).
 *
 * Crazy 8: the electric arc, as Twisted Metal Black has it. Nothing flies: for two and a half seconds an arc stands between the middle of the vehicle and the nearest opponent on whichever side, follows both and strikes in pulses, while arcs leap round the vehicle from one of its four electrodes to the next. When
 * nobody is near, the arc sweeps round the vehicle, once round in the one second it has, and takes whoever comes near; when its opponent is wrecked it leaps to the next one. The second weapon, violet, comes out of the front or the back, to whoever lies there, strikes half as hard again, and only that side's electrodes glow.
 * While it is ready, small sparks jump at the electrodes. The shot that Vermin's rocket would be stands still in the vehicle (kind 67, "not used", with the numbers of the ghost and no effects), meets nothing, and what it draws is a bolt one long that is stretched (arc); the arcs between the electrodes are such shots too, for every PC to
 * fire by itself. Each pulse is a small shot right beside the opponent (kinds 61 and 85, "not used"), so damage, points and messages are the title's, on every PC.
 *
 * Brimstone: the man with the dynamite, as in Twisted Metal Black. While the weapon is ready he hangs on the stake before the bumper and throws himself about. Fired he flies as Vermin's rocket would (or steered as the rat), and when he meets a vehicle he does not
 * explode: he clings to it, on the hood with his face to the driver or behind, lifts the trigger and presses it; a second and a half after he landed he goes off. On anything else he goes off at once. Hanging and clinging he is a shot that stands still; to go off he is put a little
 * above the vehicle and flown into it, so explosion, damage and messages are the title's. He moves because the points of his model are written anew in every step, between the poses that lie behind it in the vehicle's file (car_model.py, tools/cars/brimstone_man.py).
 *
 * Manslaughter: the rock slide, as in Twisted Metal Black. The bed tips up, its back over the cab or, with the second weapon, its front over the tail, and ten glowing rocks go out in a spread. They follow nobody: they fall, hop along the ground, go off on vehicles and
 * on walls, slow down, and lie there for a moment, still dangerous. The shot that Vermin's rocket would be is let go at once; every PC tips the bed and throws the rocks by itself (kind 44, "not used", with the numbers of a swarmer). Bed and load are objects of the body that hang
 * under scene nodes of their own (car_model.py, moves); the load is gone with the rocks and comes up again when there is another one to throw.
 *
 * A shot (640 of them, 0xC90 bytes each): +100 place, +110 speed as the shot sees it (y ahead), +180 how it lies (up, 0, round), +3BC the numbers of its kind, +3C4 whom it follows, +3CC who fired it, +3D4 the thing that is drawn
 * (+0 its scene, +5C its size), +880 how long it lives, +998 how fast it turns, +C52 kind, +C54 800000 = in use. The scenes of all kinds: 0x014B9300. Off with the vehicle itself (TM_DLC=0). TM_SHOT_LOG=<file>: testing, every shot and every split. */
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include "our_cars.h"
#include "our_sounds.h"
#include "our_weapons.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <share.h>
#include <string>
#include <vector>
void func_001EBD80_lifted(ppu_context* ctx); void func_001FAB18_lifted(ppu_context* ctx); void func_001F02D0_lifted(ppu_context* ctx); void func_0013F298(ppu_context* ctx); void func_009860F0(ppu_context* ctx);
namespace {
constexpr uint32_t POOL = 0x012AB3E0u, SHOTS = POOL + 0x7340u, EACH = 0xC90u, ROOM = 640, CLOCK = 0x017B0CF0u, CARS = 0x012A2290u, RECORDS = 0x01667B80u, RECORD = 0x180u;
constexpr uint32_t SHOT_SOUNDS = 0x01906024u;
enum { SWARMER = 18, GHOST = 32, ROCK = 44, PULSE = 61, ARC = 67, PULSE_STRONG = 85, RAT_ROCKET = 52, RAT_STEERED = 53, RAT_STEERED_FAST = 54 };
constexpr uint32_t KINDS = 0x014A8F20u, KIND = 0x210, OUR_WORDS = 0x5FFFE800u /* our_cars.cpp has the 2 KB before it */;
constexpr int SMALL = 4; constexpr float BIG_SIZE = 1.25f, SMALL_SIZE = .8f, GHOST_LIFE = 7, GHOST_TURN = 3.2f /* a second */;
constexpr float ARC_LIFE = 2.5f, ARC_SEEKS = 1, ARC_REACH = 200, ARC_SWEEP = 31, ARC_EVERY = .35f, ARC_HURTS = 4, ARC_STRONG = 6;      /* times and proportions of Twisted Metal Black: 150 and 60 frames, a pulse every 21, reach 300 and sweep 50 with vehicles 20 long, damage 2 and 3 */
struct Flying { uint32_t car, target; int player; float at[3], way[3], gone; bool small, ghost; double seen; float age, life; int sound = -1; uint32_t scene = 0; float size = 1; bool arc = false, strong = false; double born = 0, next = 0, turn = 0; float roll = 0, wide = 1, last = 0; bool turned = false; int side = 0 /* 1 front, 2 back */, ring = -1 /* 0 to 3: from this electrode to the next; 4: a spark at one */, of = -1 /* the arc it belongs to */; int man = 0 /* WAITS and so on */; bool behind = false; float from[4][3] = {}; float low = 0; int rock = 0 /* FALLS, LIES */; float v[3] = {}; };      /* car 0: nothing of ours in this place */
Flying s_fly[ROOM]; int s_ours; double s_mine = -99;      /* when the player's own monkey split */
FILE* s_log = [] { const char* e = getenv("TM_SHOT_LOG"); if (!e || !*e) return (FILE*)nullptr; FILE* f = _fsopen(e, "w", _SH_DENYWR); return f ? f : fopen((std::string(e) + ".2").c_str(), "w"); }();      /* .2: the second copy of a LAN test */
float rf(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }
void wf(uint32_t a, float f) { uint32_t v; memcpy(&v, &f, 4); vm_write32(a, v); }
double now() { const uint64_t v = vm_read64(CLOCK); double d; memcpy(&d, &v, 8); return d; }
bool there(uint32_t p) { return p >= 0x10000u && p < 0x50000000u; }
bool here(uint32_t car) { const uint32_t who = there(car) ? vm_read32(car + 0x4218) : 0; return there(who) && (vm_read32(who + 0x8E84) & 0x13u) == 0x11u; }      /* driven by a player of this PC: two in split screen */
uint32_t s_last;      /* which of them fired a special weapon of this kind last */
uint32_t my_car() { const uint32_t me = vm_read32(0x015416D4u); return here(s_last) ? s_last : vm_read32(CARS + 4 * (me < 16 ? me : 0)); }      /* without a network: -1 */
void say_vec(const char* n, uint32_t p) { if (there(p)) fprintf(s_log, " %s (%.2f %.2f %.2f %.2f)", n, rf(p), rf(p + 4), rf(p + 8), rf(p + 12)); else fprintf(s_log, " %s -", n); }

/* The scene of the vehicle's own shot: it lies in the vehicle's file under a number the title does not use. The body the vehicle is drawn with (+8, the thing, +0) is a copy the title puts behind the file. */
uint32_t model_of(uint32_t car, uint32_t which = 0 /* 1: that of the second weapon, where there is one */)
{
    const uint32_t MARK = 0x53590000u + (which << 16); constexpr uint32_t NODE = 0x04010000u, FILE_END = 0x333330u; static struct { uint32_t body, scene; } known[16]; static int next;
    const auto is = [MARK](uint32_t p) { return vm_read32(p) == NODE && vm_read32(p + 4) == MARK; }; const uint32_t thing = vm_read32(car + 8), body = there(thing) ? vm_read32(thing) & ~15u : 0; if (!there(body) || body < 0x40400000u) return 0;
    for (const auto& k : known) if (k.body == body && is(k.scene)) return k.scene;
    for (uint32_t d = 16; d < FILE_END; d += 16) if (is(body - d)) { known[next++ & 15] = { body, body - d }; return body - d; }
    if (s_log) fprintf(s_log, "no model for %08X\n", car); return 0;
}
/* The figure on the roof: the title hangs a scene node of its own for each vehicle (type 4) into the body's tree, and lets it lead to what is in the kind's scene. Ours leads to our model. The words that point at the node are found once a body: the bodies with less detail (rcars: opponents, split screen) have one for each distance. */
uint32_t to(uint32_t word) { const uint32_t v = vm_read32(word), at = word + v; return v && there(at) && !(at & 3) ? at : 0; }      /* a place in a tree counts from its own word */
struct Words { uint32_t at[4]; int n; };
void hangs(uint32_t node, uint32_t what, Words& found, int deep = 0)
{
    if (!node || deep > 40) return; const uint32_t kind = vm_read8(node), n = vm_read8(node + 1); uint32_t first = 0, many = 1;
    switch (kind) { case 2: first = 0x18; break; case 3: case 5: first = 0x10; break; case 4: case 0xC: case 0xF: case 0x10: first = 0xC; break; case 7: first = 8; break; case 0xE: first = 0x38; break; case 0x11: first = 0x28; break;
        case 9: first = 8; many = n; break; case 0xA: first = 8; many = n + !vm_read8(node + 2); break; case 0xB: case 0x1A: first = 8; many = n + 1; break; case 0xD: first = 0x10; many = n ? n : 1; break; case 1: first = 0x18; many = n; break; default: return; }
    for (uint32_t k = 0; k < many; k++) {
        uint32_t word = node + first + 4 * k; if (kind == 1) word += vm_read32(word) + 12;      /* by distance: { .., as far as, .., link } */
        const uint32_t kid = there(word) ? to(word) : 0; if (!kid) continue;
        if (!deep || vm_read8(kid) != 4) hangs(kid, what, found, deep + 1); else if (to(kid + 0xC) == what && found.n < 4) found.at[found.n++] = word; }
}
void roof(uint32_t car, bool bare = false /* nothing up there: the weapon is shown another way */)
{
    static struct { uint32_t body, again; Words words; } known[16]; static int next; const uint32_t thing = vm_read32(car + 8), body = there(thing) ? vm_read32(thing) : 0, title = vm_read32(0x014B9300u + 4 * RAT_ROCKET), scene = bare ? title : model_of(car); if (!scene || !there(title)) return;
    const uint32_t rat = to(title + 0xC), ours = to(scene + 0xC); auto* k = std::find_if(known, known + 16, [&](const auto& x) { return x.body == body; }); if (k == known + 16) { k = &known[next++ & 15]; *k = { body, 0, {} }; }
    if (!k->words.n) { if (k->again++ % 30) return; hangs(body, rat, k->words); if (!k->words.n) return; if (s_log) fprintf(s_log, "%.3f roof of %08X: the word %08X, %d in all\n", now(), car, k->words.at[0], k->words.n); }
    if (!bare) for (int i = 0; i < k->words.n; i++) if (const uint32_t node = to(k->words.at[i]); node && node != title && vm_read32(node) == 0x04010000u && to(node + 0xC) == rat) vm_write32(node + 0xC, ours - node - 0xC);
    /* The title takes the figure away only when it can raise the next one from inside: after the last shot it stays. So with none left the group it hangs in (type 9, one link, 8 bytes before the word) has no link, as the title does with other parts. */
    const uint32_t weapon = vm_read32(car + 0x188); if (!there(weapon)) return; const bool none = bare || (int32_t)vm_read32(weapon + 0x11C) < 1;
    for (int i = 0; i < k->words.n; i++) if (const uint32_t group = k->words.at[i] - 8, n = vm_read8(group + 1); vm_read8(group) == 9 && n < 2 && n != !none) if (const uint32_t node = to(k->words.at[i]); node && to(node + 0xC) == ours) vm_write8(group + 1, !none);
}
/* The next pose of a model that moves, t of the way from a to b: into the points it is drawn with. */
std::vector<int16_t> s_poses; uint32_t s_points;      /* weapon/poses.bin of the vehicle whose weapon moves */
void pose(uint32_t scene, int a, int b, float t)
{
    const uint32_t head = scene + 0x80; if (!scene || vm_read32(head) != 0x53594D50u) return; const uint32_t n = 3u * vm_read16(head + 4), many = vm_read16(head + 6), out = head + vm_read32(head + 8); if ((uint32_t)a >= many || (uint32_t)b >= many || n != 3 * s_points || s_poses.size() < (size_t)n * many) return;
    const int16_t *const A = &s_poses[(size_t)n * a], *const B = &s_poses[(size_t)n * b]; const int w = (int)(4096 * std::clamp(t, 0.f, 1.f)); for (uint32_t k = 0; k < n; k++) { const int x = A[k], y = B[k]; vm_write16(out + 2 * k, (uint16_t)(int16_t)(x + (y - x) * w / 4096)); }
}
float soft(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3 - 2 * t); }
/* The names in the messages about a hit: the title reads the texts once, a pointer for each kind of shot (+1D4 of its numbers). While the player drives ours, his monkeys go by their own name. */
void names()
{
    /* A steered one bursts (+118) into the pieces of Vermin's rocket: with one of ours in the match as the straight one does (and func_000E55A0). */
    bool any = false; for (uint32_t k = 0; k < 16; k++) { const uint32_t c = vm_read32(CARS + 4 * k); any |= there(c) && tm_our_car_arm(c) != TM_ARM_NONE; }
    static uint32_t pieces; const uint32_t bursts = KINDS + KIND * RAT_STEERED + 0x118, clean = vm_read32(KINDS + KIND * RAT_ROCKET + 0x118);
    if (const uint32_t is = vm_read32(bursts); any && is != clean) { pieces = is; vm_write32(bursts, clean); vm_write32(bursts + KIND, clean); } else if (!any && pieces && is == clean) { vm_write32(bursts, pieces); vm_write32(bursts + KIND, pieces); }
    static const char* const say[5] = { "Little Monkeys", "Red Monkey", "Ghost Missile", "" /* the arc has its own */, "Dynamite Man" }; static uint32_t had[5]; static const int kinds[5] = { SWARMER, RAT_ROCKET, RAT_STEERED, RAT_STEERED_FAST, GHOST };
    const uint32_t car = my_car(); const int arm = there(car) ? tm_our_car_arm(car) : TM_ARM_NONE; const double t = now() - s_mine;
    for (int i = 0; i < 5; i++) {
        const int word = i == 4 || arm == TM_ARM_GHOST ? 2 : arm == TM_ARM_MAN ? 4 : i ? 1 : 0; const uint32_t at = KINDS + KIND * kinds[i] + 0x1D4, ours = OUR_WORDS + 0x40u * word, is = vm_read32(at); const bool was = is >= OUR_WORDS && is < OUR_WORDS + 0x140u;
        const bool want = i == 4 ? tm_our_car_here(920) : arm == TM_ARM_ARC || arm == TM_ARM_ROCKS ? false : arm == TM_ARM_MAN ? i > 0 : arm == TM_ARM_GHOST ? i > 1 /* the straight one is GHOST; a RAT_ROCKET is another's */ : arm == TM_ARM_MONKEY && (i || (t >= 0 && t < 5));      /* else a swarmer is one the player picked up */
        if (want && is != ours) { for (uint32_t k = 0; k < 32; k++) { vm_write16(ours + 2 * k, (uint16_t)say[word][k]); if (!say[word][k]) break; } if (!was) had[i] = is; vm_write32(at, ours); }
        if (!want && was && had[i]) vm_write32(at, had[i]); }
}
void dress(uint32_t shot, uint32_t scene, float size)
{
    const uint32_t thing = vm_read32(shot + 0x3D4); if (!there(thing) || !scene) return;
    vm_write32(thing, scene); vm_write8(thing + 0xF, (uint8_t)(vm_read8(thing + 0xF) & ~0x20u | (vm_read16(scene + 0x20) >> 1 & 1) << 5));      /* func_0098F9A4 */ wf(thing + 0x5C, size);
}
void look(Flying& f, uint32_t shot)      /* where it is, which way it goes */
{
    float d[3], l = 0; for (int k = 0; k < 3; k++) { d[k] = rf(shot + 0x100 + 4 * k) - f.at[k]; l += d[k] * d[k]; } l = std::sqrt(l);
    if (l > .01f) for (int k = 0; k < 3; k++) f.way[k] = d[k] / l;
    f.gone += l; for (int k = 0; k < 3; k++) f.at[k] += d[k]; tm_our_sound_at(f.sound, f.at); f.seen = now(); f.age = rf(shot + 0x87C); f.life = rf(shot + 0x880); if (const uint32_t t = vm_read32(shot + 0x3C4)) f.target = t;
}
void keep(int slot, uint32_t car, uint32_t target, int player, bool small, bool ghost = false)
{
    const uint32_t shot = SHOTS + EACH * slot; Flying& f = s_fly[slot]; if (!f.car) s_ours++;
    f = {}; f.car = car; f.target = target; f.player = player; f.small = small; f.ghost = ghost; f.seen = now(); for (int k = 0; k < 3; k++) f.at[k] = rf(shot + 0x100 + 4 * k);
    const float up = rf(shot + 0x180), round = rf(shot + 0x188); f.way[0] = std::sin(round) * std::cos(up); f.way[1] = std::cos(round) * std::cos(up); f.way[2] = std::sin(up);
}
int team(uint32_t car) { const uint32_t who = vm_read32(car + 0x4218); return there(who) ? (int)vm_read32(RECORDS + RECORD * (vm_read32(who + 0x950C) & 15) + 0x50) : 2; }
/* The opponents near a place, nearest first. */
int near_to(const float* at, uint32_t owner, uint32_t* out, int most, float far_ = 500)
{
    struct One { float far_; uint32_t car; } all[16]; int n = 0; const int mine = team(owner);
    for (uint32_t i = 0; i < 16 && i < vm_read32(CARS + 0x4C); i++) {
        const uint32_t car = vm_read32(CARS + 4 * i), body = there(car) ? vm_read32(car + 0x5A78) : 0; if (car == owner || !there(body) || rf(car + 0x28) <= 0 || (mine != 2 && team(car) == mine)) continue;
        float d = 0; for (int k = 0; k < 3; k++) { const float x = rf(body + 0x120 + 4 * k) - at[k]; d += x * x; }
        if (d < far_ * far_) all[n++] = { d, car }; }
    std::sort(all, all + n, [](const One& a, const One& b) { return a.far_ < b.far_; }); n = std::min(n, most); for (int i = 0; i < n; i++) out[i] = all[i].car; return n;
}
bool alive(uint32_t car) { return there(car) && there(vm_read32(car + 0x5A78)) && rf(car + 0x28) > 0; }
/* Whom a ghost goes for when the title names nobody: the one ahead of it that is nearest, one beside or behind only when nobody is. */
uint32_t prey_of(const float* at, float round, uint32_t owner)
{
    uint32_t all[16], best = 0; float least = 1e9f; const int n = near_to(at, owner, all, 16, 1500);
    for (int i = 0; i < n; i++) { const uint32_t b = vm_read32(all[i] + 0x5A78); const float x = rf(b + 0x120) - at[0], y = rf(b + 0x124) - at[1], l = std::sqrt(x * x + y * y), ahead = l > 1 ? (x * std::sin(round) + y * std::cos(round)) / l : 1, cost = l * (2.2f - 1.2f * ahead); if (cost < least) { least = cost; best = all[i]; } }
    return best;
}
/* Brings a ghost round to its opponent, wherever that one is; close to the right way the title's own steering does the rest. By the time that went by, so the same at every frame rate. */
void hunt(Flying& f, uint32_t shot, float dt)
{
    float round = rf(shot + 0x188), up = rf(shot + 0x180); uint32_t t = vm_read32(shot + 0x3C4);
    if (!alive(t)) { t = prey_of(f.at, round, f.car); vm_write32(shot + 0x3C4, t); } f.target = t; if (!t) return;
    const uint32_t b = vm_read32(t + 0x5A78); const float x = rf(b + 0x120) - f.at[0], y = rf(b + 0x124) - f.at[1], z = rf(b + 0x128) + 1 - f.at[2], l = std::sqrt(x * x + y * y), pi = 3.14159265f;
    const float off = std::remainder(std::atan2(x, y) - round, 2 * pi), most = GHOST_TURN * dt; round = std::remainder(round + std::clamp(off, -most, most), 2 * pi);
    const float want = std::fabs(off) < 1.f ? std::atan2(z, l + 1) : std::clamp(z * .02f, -.35f, .35f), rise = want - up; up += std::clamp(rise, -most, most);      /* turned away it only finds the height */
    wf(shot + 0x188, round); wf(shot + 0x180, up); const float sr = std::sin(round), cr = std::cos(round), su = std::sin(up), cu = std::cos(up), way[3][3] = { { cr, -sr, 0 }, { sr * cu, cr * cu, su }, { -sr * su, -cr * su, cu } };
    const uint32_t thing = vm_read32(shot + 0x3D4); if (there(thing) && f.scene && vm_read32(thing) == f.scene) for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) wf(thing + 0x10 + 16 * r + 4 * k, way[r][k]);      /* it flies the way it is drawn: the title makes this out of the angles only while it steers itself */
    const float calm = std::exp(-3 * dt); wf(shot + 0x110, rf(shot + 0x110) * calm); wf(shot + 0x118, rf(shot + 0x118) * calm);      /* what it had from a vehicle that slid sideways */
}
/* How a ghost looks besides its model: a violet trail (5) with fine threads of light (0x86), a pale blue light. In the numbers of the kind; Vermin's own get theirs back as soon as the shot is made. */
struct Paint { uint32_t at, was; }; constexpr int PAINTS = 6;
int pale(uint32_t kind, Paint* old)
{
    const uint32_t row = KINDS + KIND * kind, c = vm_read32(row + 0x1E0), d = vm_read32(row + 0x1E4); const Paint want[PAINTS] = { { row + 0x110, 5 }, { row + 0x114, 0x86 }, { row + 0x178, 0 }, { row + 0x17C, 0 } /* the glare about it, which hid the ghost */, { row + 0x1E0, (c & 0xFFFF0000u) | 0x8CC8u }, { row + 0x1E4, (d & 0x00FFFFFFu) | 0xFF000000u } };
    int n = 0; for (const Paint& w : want) { old[n++] = { w.at, vm_read32(w.at) }; vm_write32(w.at, w.was); } return n;
}
/* The numbers of the three kinds the arc needs. The title has rows for them and fires none. */
void arc_kinds()
{
    const uint32_t bolt = KINDS + KIND * ARC, small = KINDS + KIND * PULSE, strong = KINDS + KIND * PULSE_STRONG, name = OUR_WORDS + 0xC0u, from = KINDS + KIND * GHOST; if (vm_read32(bolt + 0x1D4) == name && vm_read32(strong + 0x1D4) == name) return;
    for (const int k : { ARC, PULSE, PULSE_STRONG }) vm_write32(SHOT_SOUNDS + 0xE0 * k, 0xC0000000u);      /* WeaponSound::Launch (func_00624E70), a row a kind: these make no sound of the title's. Kind 67 has one for its start and its flight, and every small spark of the waiting weapon began both: a roar seven times as loud as a standing vehicle (owner, 2026-12-30) */
    static const char say[] = "Electric Arc"; for (uint32_t k = 0; k < sizeof say; k++) vm_write16(name + 2 * k, (uint16_t)say[k]);
    memcpy(vm_base + bolt, vm_base + from, KIND); vm_write32(0x014B9300u + 4 * ARC, vm_read32(0x014B9300u + 4 * GHOST));
    for (const uint32_t at : { 0x110u, 0x114u, 0x118u }) vm_write32(bolt + at, 0xFFFFFFFFu); for (const uint32_t at : { 0x24u, 0x128u, 0x138u, 0x178u, 0x17Cu }) vm_write32(bolt + at, 0); vm_write32(bolt + 0x1D4, name);
    for (const uint32_t at : { 0x110u, 0x114u, 0x178u }) vm_write32(small + at, at == 0x178u ? 0 : 0xFFFFFFFFu); vm_write32(small + 0x118, 0x0B);      /* blue flashes creep over what it hits */ wf(small + 0x24, ARC_HURTS); vm_write32(small + 0x1D4, name);
    memcpy(vm_base + strong, vm_base + small, KIND); vm_write32(strong + 0x118, 0x0C) /* violet ones */; wf(strong + 0x24, ARC_STRONG);
}
/* A point of the vehicle (across, ahead, up) in the world. */
void of_car(uint32_t car, const float* p, float* out) { const uint32_t t = vm_read32(car + 8); for (int k = 0; k < 3; k++) out[k] = rf(t + 0x40 + 4 * k) + p[0] * rf(t + 0x10 + 4 * k) + p[1] * rf(t + 0x20 + 4 * k) + p[2] * rf(t + 0x30 + 4 * k); }      /* as it is drawn: a little lower than its hull */
constexpr float TIPS[4][3] = { { -3.13f, 6.21f, .1f }, { 3.13f, 6.21f, .1f }, { 2.2f, -6.12f, .46f }, { -2.2f, -6.12f, .46f } } /* the balls of the four electrodes: tools/cars/crazy8.py */, FROM[3][3] = { { 0, 0, .7f }, { 0, 6.1f, .2f }, { 0, -6.1f, .4f } };      /* where an arc comes out: the middle, front, back */
float chance() { static uint32_t s = 0x2545F491u; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s >> 8) / 16777216.f; }      /* for what is seen only */
bool middle(uint32_t car, float* out) { const uint32_t b = there(car) ? vm_read32(car + 0x5A78) : 0; if (!there(b)) return false; for (int k = 0; k < 3; k++) out[k] = rf(b + 0x120 + 4 * k); return true; }
/* Whom the arc takes: the nearest. The strong one only what lies within 45 degrees of the front, or else of the back (side). */
uint32_t struck_by(uint32_t car, int* side)
{
    float at[3]; if (!middle(car, at)) return 0; const uint32_t b = vm_read32(car + 0x5A78); uint32_t all[16]; const int n = near_to(at, car, all, 16, ARC_REACH); if (!side) return n ? all[0] : 0;
    for (const int s : { 1, 2 }) for (int i = 0; i < n; i++) { float o[3]; middle(all[i], o); const float x = o[0] - at[0], y = o[1] - at[1], l = std::hypot(x, y); if ((x * rf(b + 0x100) + y * rf(b + 0x104)) * (s == 1 ? 1 : -1) > .707f * l) { *side = s; return all[i]; } }
    return 0;
}
bool fire_small(ppu_context* ctx, int kind, uint32_t car, int player, uint32_t target, const float* from, float up, float round, float fast, int* slot);
/* The bolt that a shot draws, from one point to the other: each time another one, for the same is turned round, made wider and led from the other end. */
void stretch(Flying& f, uint32_t shot, const float* from, const float* to_, float thick = 1)
{
    float d[3], len = 0; for (int k = 0; k < 3; k++) { d[k] = to_[k] - from[k]; len += d[k] * d[k]; } len = std::max(std::sqrt(len), .3f);
    if (now() >= f.turn || now() < f.turn - 1) { f.turn = now() + .033; f.roll = 6.2832f * chance(); f.wide = .7f + .6f * chance(); f.turned = chance() < .5f; }
    const float w = f.wide * thick * std::clamp(len / 50, .3f, 1.5f); const float* start = f.turned ? to_ : from; float y[3], x[3], z[3]; for (int k = 0; k < 3; k++) y[k] = (f.turned ? -d[k] : d[k]) / len;
    const float side = std::hypot(y[0], y[1]), a[3] = { side > .01f ? y[1] / side : 1, side > .01f ? -y[0] / side : 0, 0 }, b[3] = { a[1] * y[2] - a[2] * y[1], a[2] * y[0] - a[0] * y[2], a[0] * y[1] - a[1] * y[0] };
    for (int k = 0; k < 3; k++) { x[k] = w * (a[k] * std::cos(f.roll) + b[k] * std::sin(f.roll)); z[k] = w * (b[k] * std::cos(f.roll) - a[k] * std::sin(f.roll)); }
    for (int k = 0; k < 3; k++) { wf(shot + 0x100 + 4 * k, from[k]); wf(shot + 0x110 + 4 * k, 0); } f.seen = now();
    if (const uint32_t thing = vm_read32(shot + 0x3D4); there(thing) && f.scene && vm_read32(thing) == f.scene) for (int k = 0; k < 3; k++) { wf(thing + 0x10 + 4 * k, x[k]); wf(thing + 0x20 + 4 * k, y[k] * len); wf(thing + 0x30 + 4 * k, z[k]); wf(thing + 0x40 + 4 * k, start[k]); }
}
/* One step of an arc. False: it is over. */
bool arc(ppu_context* ctx, Flying& f, uint32_t shot)
{
    const double t = now() - f.born; if (t < 0 || !alive(f.car)) return false; float from[3], to_[3];
    if (f.ring == 4) { if (t > .13) return false; const float* p = TIPS[f.of]; float q[3]; for (int k = 0; k < 3; k++) q[k] = p[k] + .8f * std::cos(6.2832f * (f.last + k * .31f)); of_car(f.car, p, from); of_car(f.car, q, to_); stretch(f, shot, from, to_, .4f); return true; }
    if (f.ring >= 0) { const Flying& m = s_fly[f.of]; if (!m.arc || m.ring >= 0 || m.car != f.car || m.born != f.born) return false; of_car(f.car, TIPS[f.ring], from); of_car(f.car, m.side && f.ring != (m.side == 1 ? 0 : 2) ? TIPS[f.ring] : TIPS[(f.ring + 1) & 3], to_); stretch(f, shot, from, to_, .7f); return true; }
    if (t > f.life) return false;
    if (f.target && !alive(f.target)) { f.target = 0; f.side = 0; }
    if (!f.target && (f.target = struck_by(f.car, nullptr))) f.side = 0;
    of_car(f.car, FROM[f.side], from);
    if (f.target) { middle(f.target, to_); to_[2] += .8f; float d = 0; for (int k = 0; k < 3; k++) d += (to_[k] - from[k]) * (to_[k] - from[k]); if (d > ARC_REACH * ARC_REACH) return false; }
    else { const float a = f.last + 6.2832f * (float)t; for (int k = 0; k < 3; k++) to_[k] = from[k] + (k == 0 ? ARC_SWEEP * std::sin(a) : k == 1 ? ARC_SWEEP * std::cos(a) : 0); }
    stretch(f, shot, from, to_, f.strong ? 1.35f : 1); memcpy(f.at, from, sizeof from); tm_our_sound_at(f.sound, f.target ? to_ : from);
    if (f.target && t >= f.next) {
        f.next = std::max(f.next + ARC_EVERY, t); float d[3], len = 0; for (int k = 0; k < 3; k++) { d[k] = to_[k] - from[k]; len += d[k] * d[k]; } len = std::max(std::sqrt(len), .5f); for (int k = 0; k < 3; k++) from[k] = to_[k] - d[k] / len * std::min(5.f, len * .5f); int slot;
        fire_small(ctx, f.strong ? PULSE_STRONG : PULSE, f.car, f.player, f.target, from, std::asin(std::clamp(d[2] / len, -1.f, 1.f)), std::atan2(d[0], d[1]), 150, &slot); tm_our_sound("zap", to_, .64f, (f.strong ? .8f : .92f) + .2f * chance(), 0);
        if (s_log) { fprintf(s_log, "%.3f pulse %d on %08X, %.1f long, health %.1f\n", now(), slot, f.target, len, rf(f.target + 0x28)); fflush(s_log); } }
    return true;
}
/* An arc of the vehicle's own, seen only: a piece of the ring (ring 0 to 3, of the arc `of`) or a spark at the electrode `of` (ring 4). */
void leap(ppu_context* ctx, uint32_t car, int player, int ring, int of, bool strong)
{
    float at[3]; of_car(car, TIPS[ring < 4 ? ring : of], at); int slot; const float down[3] = { at[0], at[1], at[2] - 900 };      /* where a shot is born the title throws a fountain of orange sparks: not seen down there */
    if (!fire_small(ctx, ARC, car, player, 0, down, 0, 0, 0, &slot)) return;
    const uint32_t shot = SHOTS + EACH * slot; keep(slot, car, 0, player, false); Flying& f = s_fly[slot]; f.arc = true; f.strong = strong; f.ring = ring; f.of = of; f.born = ring < 4 ? s_fly[of].born : now(); f.last = chance(); f.scene = model_of(car, strong); dress(shot, f.scene, 1); wf(shot + 0x880, ARC_LIFE + 1); arc(ctx, f, shot); if (ring == 4) tm_our_sound("tick", at, .285f, .85f + .3f * chance(), 0);      /* the weapon only waits: a quarter of what it was at first (owner, 2026-12-30) */
}
/* The title has ended the shot before its time (a hit from outside does that): the same arc goes on in another. */
bool again(ppu_context* ctx, int was)
{
    const Flying f = s_fly[was]; const double t = now() - f.born; if (f.ring >= 0 || t < 0 || t > f.life - .05 || !alive(f.car)) return false; float at[3]; of_car(f.car, FROM[f.side], at); int slot; if (!fire_small(ctx, ARC, f.car, f.player, f.target, at, 0, 0, 0, &slot)) return false;
    if (slot != was) { s_fly[was].car = 0; s_ours--; if (!s_fly[slot].car) s_ours++; } s_fly[slot] = f; const uint32_t shot = SHOTS + EACH * slot; dress(shot, f.scene, 1); wf(shot + 0x880, ARC_LIFE + 1); for (Flying& r : s_fly) if (r.car == f.car && r.arc && r.ring >= 0 && r.ring < 4 && r.of == was) r.of = slot;
    if (s_log) { fprintf(s_log, "%.3f arc %d goes on as %d\n", now(), was, slot); fflush(s_log); } return true;
}
/* While the weapon is ready, a spark now and then at one of the electrodes. */
void sparks(ppu_context* ctx, uint32_t car, uint32_t place)
{
    static double again[16]; const double t = now(); if (t < again[place] && again[place] < t + 1) return; again[place] = t + .06 + .34 * chance(); const uint32_t w = vm_read32(car + 0x188), who = vm_read32(car + 0x4218); if (!alive(car) || !there(w) || !there(who) || (int32_t)vm_read32(w + 0x11C) < 1) return;
    for (const Flying& f : s_fly) if (f.car == car && f.arc && f.ring < 4) return;
    arc_kinds(); leap(ctx, car, (int)(vm_read32(who + 0x950C) & 15), 4, std::min(3, (int)(4 * chance())), false);
}
/* ---- the man with the dynamite ---- */
enum { WAITS = 1, FLIES, CLINGS, GOES_OFF };
constexpr float TIP[3] = { 0, 8.75f, .75f } /* his belly on the stake: tools/cars/brimstone.py */, HANGS_ABOUT = 5, COMES_UP = 1, CLINGS_FOR = 1.5f, MAN_HURTS = 23;
/* Where he holds on: ahead of the vehicle's middle, how high its skin is there, how steeply it rises towards the driver. First on the hood, then behind (he looks ahead). Measured on the bodies of all vehicles along their middle. */
struct Hold { float ahead, high, steep; }; struct Holds { int car; Hold hood, back; };
constexpr Holds HOLDS[] = { { 910, { 5, 1.4f, .15f }, { -5.3f, 1.7f, .2f } }, { 900, { 15.3f, 3.35f, .05f }, { -10, -.5f, 0 } }, { 901, { 4.5f, 1, .33f }, { -5.6f, 1.9f, .15f } }, { 902, { 1.9f, .5f, .9f }, { -2.6f, .2f, .4f } }, { 904, { 6.7f, 2.9f, .95f }, { -11.5f, 4.1f, 0 } }, { 905, { 7, 2.4f, .1f }, { -8.2f, 4.3f, 0 } },
    { 908, { 8.3f, 4.25f, .2f }, { -8, 2.6f, .3f } }, { 909, { 15.3f, 3.35f, .05f }, { -10, -.5f, 0 } }, { 912, { 6.7f, 2.4f, .18f }, { -6.5f, 4.4f, 0 } }, { 913, { 6.3f, 2.2f, .1f }, { -6.3f, 1.9f, .2f } }, { 914, { 6, 1.85f, 0 }, { -8.3f, 1.9f, .15f } }, { 915, { 4.9f, 1.05f, .2f }, { -5, 1.65f, .25f } }, { 917, { 6.8f, .5f, .1f }, { -8, 3.3f, .1f } },
    { 918, { 7, 1.2f, .6f }, { -7, 3.5f, 0 } }, { 919, { 7, .6f, .1f }, { -8.5f, 3.2f, 0 } }, { 921, { 1.6f, .8f, .9f }, { -1, 1.2f, .5f } }, { 924, { 8, 2.4f, .6f }, { -8.5f, 2, 0 } }, { 916, { 7.6f, 1.35f, .15f }, { -8.4f, 1.4f, 0 } }, { 920, { 4.8f, .95f, .2f }, { -5, 1.5f, .35f } }, { 906, { 3.9f, 1.05f, .2f }, { -4.4f, .9f, .6f } }, { 922, { 4.6f, 1.35f, .05f }, { -5.2f, .35f, 0 } }, { 923, { 12.9f, 6.9f, .2f }, { -7.5f, 8.9f, 0 } } };
const Holds& holds(uint32_t car) { const int n = (int)tm_our_car_number(car); for (const Holds& h : HOLDS) if (h.car == n) return h; return HOLDS[0]; }
/* He stands still at a place of the vehicle he hangs on: m = his own directions and his place, in the vehicle's. */
void stands(Flying& f, uint32_t shot, uint32_t car, const float (*m)[3], float size = 1)
{
    const uint32_t t = vm_read32(car + 8), thing = vm_read32(shot + 0x3D4); if (!there(t)) return; float w[4][3]; for (int r = 0; r < 4; r++) for (int k = 0; k < 3; k++) { w[r][k] = r == 3 ? rf(t + 0x40 + 4 * k) : 0; for (int c = 0; c < 3; c++) w[r][k] += m[r][c] * rf(t + 0x10 + 16 * c + 4 * k); }
    for (int k = 0; k < 3; k++) { wf(shot + 0x100 + 4 * k, w[3][k]); wf(shot + 0x110 + 4 * k, 0); f.at[k] = w[3][k]; } f.seen = now(); tm_our_sound_at(f.sound, f.at);
    if (there(thing) && f.scene) { if (vm_read32(thing) != f.scene) dress(shot, f.scene, size); else wf(thing + 0x5C, size); for (int r = 0; r < 4; r++) for (int k = 0; k < 3; k++) wf(thing + 0x10 + 16 * r + 4 * k, w[r][k]); }
}
/* He has met a vehicle: where that was, seen from it. */
void clings(Flying& f, uint32_t shot, uint32_t car)
{
    const uint32_t t = vm_read32(car + 8), thing = vm_read32(shot + 0x3D4); if (!there(t) || !there(thing)) return; float d[3]; for (int k = 0; k < 3; k++) d[k] = rf(shot + 0x100 + 4 * k) - rf(t + 0x40 + 4 * k);
    for (int r = 0; r < 4; r++) for (int c = 0; c < 3; c++) { f.from[r][c] = 0; for (int k = 0; k < 3; k++) f.from[r][c] += (r == 3 ? d[k] : rf(thing + 0x10 + 16 * r + 4 * k)) * rf(t + 0x10 + 16 * c + 4 * k); }
    const Holds& h = holds(car); f.behind = f.from[3][1] < .35f * h.back.ahead + .1f * h.hood.ahead; f.man = CLINGS; f.target = car; f.born = now(); vm_write32(shot + 0x3C4, car);
    tm_our_sound("fuse", f.at, .55f, 1, 0); if (s_log) { fprintf(s_log, "%.3f the man clings to %08X (%d) from %.1f %.1f %.1f, health %.1f\n", now(), car, h.car, f.from[3][0], f.from[3][1], f.from[3][2], rf(car + 0x28)); fflush(s_log); }
}
/* One step of a man. False: the shot is to end. */
bool man(Flying& f, uint32_t shot)
{
    const double t = now() - f.born; if (t < 0) return false;
    if (f.man == WAITS) {
        const uint32_t w = vm_read32(f.car + 0x188); if (!alive(f.car) || !there(w) || (int32_t)vm_read32(w + 0x11C) < 1) return false;
        const float up = soft((float)t / COMES_UP), m[4][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { TIP[0], TIP[1], TIP[2] - 1.3f * (1 - up) } }; if (t < COMES_UP) pose(f.scene, 6, 0, up); else { const float a = (float)std::fmod((t - COMES_UP) / HANGS_ABOUT, 1.) * 6; const int i = std::min((int)a, 5); pose(f.scene, i, (i + 1) % 6, soft(a - i)); }
        stands(f, shot, f.car, m, std::clamp((float)t * 5, .05f, 1.f)); wf(shot + 0x880, rf(shot + 0x87C) + 3); return true; }
    if (f.man == FLIES) { const float a = (float)std::fmod(t / .9, 1.) * 2; pose(f.scene, a < 1 ? 7 : 8, a < 1 ? 8 : 7, soft(a < 1 ? a : a - 1)); return true; }
    if (!there(f.target) || !there(vm_read32(f.target + 8))) return false; const Holds& all = holds(f.target); const Hold& h = f.behind ? all.back : all.hood; const float c = std::cos(h.steep), s = std::sin(h.steep), way = f.behind ? 1.f : -1.f;
    if (f.man == CLINGS) {
        const float to_[4][3] = { { way, 0, 0 }, { 0, way * c, s }, { 0, -way * s, c }, { 0, h.ahead, h.high } }, e = soft((float)t / .35f); float m[4][3]; for (int r = 0; r < 4; r++) for (int k = 0; k < 3; k++) m[r][k] = f.from[r][k] + (to_[r][k] - f.from[r][k]) * e; m[3][2] += 1.2f * std::sin(3.14159f * e);      /* a leap */
        for (int r = 0; r < 3; r++) { const float l = std::max(.1f, std::sqrt(m[r][0] * m[r][0] + m[r][1] * m[r][1] + m[r][2] * m[r][2])); for (int k = 0; k < 3; k++) m[r][k] /= l; }
        const float x = (float)t; if (x < .3f) pose(f.scene, 7, 9, soft(x / .3f)); else if (x < .55f) pose(f.scene, 9, 9, 0); else if (x < 1) pose(f.scene, 9, 10, soft((x - .55f) / .35f)); else pose(f.scene, 10, 11, soft((x - 1.05f) / .2f));
        stands(f, shot, f.target, m); wf(shot + 0x880, rf(shot + 0x87C) + 3); if (t < CLINGS_FOR && alive(f.target)) return true; f.man = GOES_OFF; f.next = 0; }
    /* Into it: from a little above the place where he kneels. */
    if (t > f.next) {
        if (f.last++ > 5) return false; f.next = t + .12; const float a[3] = { 0, h.ahead - way * s * 3, h.high + c * 3 }, b[3] = { 0, h.ahead + way * .8f, h.high - 1.2f }; float from[3], to_[3], d[3], len = 0; of_car(f.target, a, from); of_car(f.target, b, to_); for (int k = 0; k < 3; k++) { d[k] = to_[k] - from[k]; len += d[k] * d[k]; } len = std::max(std::sqrt(len), .1f);
        for (int k = 0; k < 3; k++) wf(shot + 0x100 + 4 * k, from[k]); wf(shot + 0x110, 0); wf(shot + 0x114, 110); wf(shot + 0x118, 0); wf(shot + 0x180, std::asin(std::clamp(d[2] / len, -1.f, 1.f))); wf(shot + 0x188, std::atan2(d[0], d[1])); }
    f.seen = now(); return true;
}
/* The numbers of a kind while a man is made: no smoke, no glare, no light. A rocket's light flies in its middle; in a man's middle it shone on
 * everything but him: he was a black figure in a white pool (owner's match, 2026-12-31). */
int plain(uint32_t kind, Paint* old)
{
    const uint32_t row = KINDS + KIND * kind; const Paint want[PAINTS] = { { row + 0x110, 0xFFFFFFFFu }, { row + 0x114, 0xFFFFFFFFu }, { row + 0x178, 0 }, { row + 0x17C, 0 }, { row + 0x1E0, vm_read32(row + 0x1E0) & 0xFFFF0000u }, { row + 0x1E4, vm_read32(row + 0x1E4) & 0x00FFFFFFu } }; int n = 0; for (const Paint& w : want) { old[n++] = { w.at, vm_read32(w.at) }; vm_write32(w.at, w.was); } return n;
}
/* While the weapon is ready and nobody hangs there, the next one comes up; after a shot a moment later. */
double s_free[16];
void waits(ppu_context* ctx, uint32_t car, uint32_t place)
{
    const double t = now(); if (t < s_free[place] && s_free[place] < t + 5) return; const uint32_t w = vm_read32(car + 0x188), who = vm_read32(car + 0x4218); if (!alive(car) || !there(w) || !there(who) || (int32_t)vm_read32(w + 0x11C) < 1) return;
    for (const Flying& f : s_fly) if (f.car == car && f.man == WAITS) return;
    const uint32_t scene = model_of(car); if (!scene) { s_free[place] = t + 1; return; }
    arc_kinds(); float at[3]; of_car(car, TIP, at); const float down[3] = { at[0], at[1], at[2] - 900 }; const int player = (int)(vm_read32(who + 0x950C) & 15); int slot; Paint old[PAINTS]; const int painted = plain(ARC, old); const bool made = fire_small(ctx, ARC, car, player, 0, down, 0, 0, 0, &slot); for (int i = 0; i < painted; i++) vm_write32(old[i].at, old[i].was); if (!made) { s_free[place] = t + .5; return; }
    const uint32_t shot = SHOTS + EACH * slot; keep(slot, car, 0, player, false); Flying& f = s_fly[slot]; f.man = WAITS; f.born = t; f.scene = scene; dress(shot, scene, .05f); man(f, shot); if (s_log) { fprintf(s_log, "%.3f a man waits on %08X, shot %d\n", t, car, slot); fflush(s_log); }
}
void gone(uint32_t car)      /* the one that hung there has been thrown */
{
    for (uint32_t i = 0; i < 16; i++) if (vm_read32(CARS + 4 * i) == car) s_free[i] = now() + .7;
    for (int i = 0; i < (int)ROOM; i++) if (s_fly[i].car == car && s_fly[i].man == WAITS) { const uint32_t shot = SHOTS + EACH * i, thing = vm_read32(shot + 0x3D4); wf(shot + 0x880, 0); if (there(thing) && vm_read32(thing) == s_fly[i].scene) wf(thing + 0x5C, .001f); s_fly[i].car = 0; s_ours--; }
}
bool fire_small(ppu_context* ctx, int kind, uint32_t car, int player, uint32_t target, const float* from, float up, float round, float fast, int* slot)      /* a shot of ours that is told to nobody: every PC fires its own */
{
    static thread_local ppu_context keep_; memcpy(&keep_, ctx, sizeof keep_); const uint32_t sp = ((uint32_t)ctx->gpr[1] - 0x400u) & ~15u, place = sp + 0x200u, lies = sp + 0x210u, speed = sp + 0x220u;
    for (int k = 0; k < 3; k++) wf(place + 4 * k, from[k]); wf(place + 12, 1); wf(lies, up); wf(lies + 4, 0); wf(lies + 8, round); wf(lies + 12, 1); wf(speed, 0); wf(speed + 4, fast); wf(speed + 8, 0); wf(speed + 12, 1);
    vm_write64(sp, keep_.gpr[1]); for (uint32_t o = 0x70; o < 0xB0; o += 8) vm_write64(sp + o, 0); vm_write64(sp + 0x70, lies); vm_write64(sp + 0x78, speed);
    ctx->gpr[1] = sp; ctx->gpr[3] = POOL; ctx->gpr[4] = kind; ctx->gpr[5] = car; ctx->gpr[6] = (uint64_t)(int64_t)player; ctx->gpr[7] = target; ctx->gpr[8] = 0; ctx->gpr[9] = 0; ctx->gpr[10] = place; ctx->fpr[1] = 1; ctx->fpr[2] = 0;
    func_001EBD80_lifted(ctx); *slot = (int32_t)ctx->gpr[3]; memcpy(ctx, &keep_, sizeof keep_); return *slot >= 0 && *slot < (int)ROOM;
}
/* The vehicle a shot met (a row of +550), or 0. */
uint32_t met(ppu_context* ctx, uint32_t hit)
{
    static thread_local ppu_context keep_; memcpy(&keep_, ctx, sizeof keep_); ctx->gpr[1] = keep_.gpr[1] - 0x100; ctx->gpr[3] = vm_read16(hit + 0xA); func_0013F298(ctx); uint32_t who = (uint32_t)ctx->gpr[3]; if (there(who)) { ctx->gpr[3] = who; func_009860F0(ctx); who = (uint32_t)ctx->gpr[3]; } memcpy(ctx, &keep_, sizeof keep_);
    for (uint32_t k = 0; k < 16 && there(who); k++) if (vm_read32(CARS + 4 * k) == who) return who; return 0;
}
/* ---- the rocks ---- */
enum { FALLS = 1, LIES };
constexpr float ROCK_FAST = 105, ROCK_FALL = 80 /* a second and second */, ROCK_HURTS = 5, ROCK_OVER = 2.3f /* the title's distance from the ground is that much more than a rock's half */, ROCK_LIVES = 6.5f, ROCK_BIG = .75f /* its half */, TIPS_FOR = .85f, THROWS_AT = .29f;
/* Where the ten leave (across, ahead, up from the vehicle's middle), first over the cab, then over the tail; the way the bed goes: part of the time, degrees; what it turns about (ahead, up). Measured in Twisted Metal Black, .72 of its size; there it takes half a second. */
constexpr float THROWN[2][10][3] = { { { 2.2f, .5f, 11.6f }, { -.4f, 3.3f, 10.2f }, { -.2f, -1.5f, 12 }, { .1f, 5.3f, 8.8f }, { -2.4f, 4.1f, 9.9f }, { -1.6f, .1f, 11.9f }, { 3.3f, -.8f, 12 }, { 1.1f, -.5f, 12 }, { -3.1f, .3f, 11.7f }, { 3, 4, 9.7f } },
                                     { { 2.2f, -8.5f, 8.6f }, { .4f, -6.8f, 10.3f }, { -.2f, -11.5f, 6 }, { .1f, -4, 11.6f }, { -2.4f, -6.5f, 10.7f }, { -1.8f, -10.2f, 7.9f }, { 3.3f, -5.3f, 11.4f }, { 1.1f, -7.6f, 9.6f }, { -3.1f, -9.3f, 8.2f }, { 3, -5.9f, 10.8f } } };
constexpr float TIPPING[8][3] = { { 0, 0, 0 }, { .1f, 1.6f, -1.6f }, { .3f, -22, 23 }, { .4f, -42, 43.5f }, { .5f, -42, 43.5f }, { .7f, -20, 21 }, { .82f, -9, 9 }, { 1, 0, 0 } }, ABOUT[2][2] = { { 5.05f, 5.67f }, { -7.1f, 3.83f } };
struct Bed { uint32_t car = 0, body = 0, node[4] = {}; int n = 0, player = 0; double start = -99, again = 0; bool back = false, thrown = true; float at[3] = {}, v[3] = {}, load = 1; } s_bed[16];
/* The nodes the bed hangs under, in the tree this vehicle is drawn with (its own copy). */
void beds(uint32_t node, Bed& b, int deep = 0)
{
    if (!node || deep > 40 || b.n > 3) return; const uint32_t kind = vm_read8(node), n = vm_read8(node + 1); uint32_t first = 0, many = 1;
    switch (kind) { case 0xE: if (vm_read32(node + 0x3C) == 0x53594D56u) { if (std::find(b.node, b.node + b.n, node) == b.node + b.n) b.node[b.n++] = node; return; } first = 0x38; break; case 2: first = 0x18; break; case 3: case 5: first = 0x10; break; case 4: case 0xC: case 0xF: case 0x10: first = 0xC; break; case 7: first = 8; break; case 0x11: first = 0x28; break;
        case 9: first = 8; many = n; break; case 0xA: first = 8; many = n + !vm_read8(node + 2); break; case 0xB: case 0x1A: first = 8; many = n + 1; break; case 0xD: first = 0x10; many = n ? n : 1; break; case 1: first = 0x18; many = n; break; default: return; }
    for (uint32_t k = 0; k < many; k++) { uint32_t word = node + first + 4 * k; if (kind == 1) word += vm_read32(word) + 12; if (there(word)) beds(to(word), b, deep + 1); }
}
void rock_kind()
{
    const uint32_t row = KINDS + KIND * ROCK, name = OUR_WORDS + 0x140u; if (vm_read32(row + 0x1D4) == name) return; static const char say[] = "Rock Slide"; for (uint32_t k = 0; k < sizeof say; k++) vm_write16(name + 2 * k, (uint16_t)say[k]);
    arc_kinds(); vm_write32(SHOT_SOUNDS + 0xE0 * ROCK, 0xC0000000u); memcpy(vm_base + row, vm_base + KINDS + KIND * SWARMER, KIND); vm_write32(0x014B9300u + 4 * ROCK, vm_read32(0x014B9300u + 4 * SWARMER));
    for (const uint32_t at : { 0x110u, 0x114u }) vm_write32(row + at, 0xFFFFFFFFu); for (const uint32_t at : { 0x178u, 0x17Cu }) vm_write32(row + at, 0); for (const uint32_t at : { 0x158u, 0x15Cu, 0x160u }) vm_write32(row + at, 0); vm_write32(row + 0x208, 0x09000000u);      /* 8F: a swarmer keeps to the ground, up and down with it, and weaves */ wf(row + 0x24, ROCK_HURTS); vm_write32(row + 0x1D4, name);
}
void steer(uint32_t shot, const float* v)      /* the title moves it: this way, this fast */
{
    const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); wf(shot + 0x110, 0); wf(shot + 0x114, l); wf(shot + 0x118, 0); if (l > .1f) { wf(shot + 0x180, std::asin(std::clamp(v[2] / l, -1.f, 1.f))); wf(shot + 0x188, std::atan2(v[0], v[1])); }
}
void slide(ppu_context* ctx, const Bed& b)
{
    const uint32_t car = b.car, t = vm_read32(car + 8), scene = model_of(car); if (!scene || !there(t)) return; const float way = b.back ? -1.f : 1.f, fx = rf(t + 0x20) * way, fy = rf(t + 0x24) * way, round = std::atan2(fx, fy); rock_kind(); int out = 0;
    for (int i = 0; i < 10; i++) {
        const float* p = THROWN[b.back][i]; float from[3]; of_car(car, p, from); const float fast = ROCK_FAST * (.86f + .035f * ((i * 7) % 9)), r = round + way * p[0] * .034f, up = -.28f + .028f * ((i * 3) % 10); int slot; if (!fire_small(ctx, ROCK, car, b.player, 0, from, up, r, fast, &slot)) continue;
        const uint32_t shot = SHOTS + EACH * slot; keep(slot, car, 0, b.player, true); Flying& f = s_fly[slot]; f.rock = FALLS; f.born = now(); f.scene = scene; f.size = .85f + .06f * ((i * 5) % 8); f.last = .7f * i; f.v[0] = std::sin(r) * std::cos(up) * fast + b.v[0]; f.v[1] = std::cos(r) * std::cos(up) * fast + b.v[1]; f.v[2] = std::sin(up) * fast + std::clamp(b.v[2], -20.f, 20.f);
        dress(shot, scene, f.size); steer(shot, f.v); wf(shot + 0x880, ROCK_LIVES + 2); wf(shot + 0x998, 0); out++; }
    tm_our_sound("slide", b.at, .7f, .96f + .08f * chance(), 0); if (s_log) { fprintf(s_log, "%.3f %d rocks from %08X to the %s, the vehicle goes %.1f %.1f %.1f\n", now(), out, car, b.back ? "back" : "front", b.v[0], b.v[1], b.v[2]); fflush(s_log); }
}
/* One step of a rock. False: it is over. */
bool rock(Flying& f, uint32_t shot, float dt)
{
    const float t = (float)(now() - f.born); if (t < 0 || t > ROCK_LIVES || !there(vm_read32(CARS))) return false; f.seen = now(); wf(shot + 0x880, rf(shot + 0x87C) + 3);
    const uint32_t thing = vm_read32(shot + 0x3D4); if (!there(thing)) return true; for (int k = 0; k < 3; k++) f.at[k] = rf(thing + 0x40 + 4 * k); if (vm_read32(thing) != f.scene) dress(shot, f.scene, f.size); wf(thing + 0x5C, f.size * std::clamp((ROCK_LIVES - t) / .5f, .02f, 1.f));      /* at the end it crumbles away */
    /* The title keeps every shot well above the ground and tells nobody: a rock that is higher than it was put has met it. It is drawn lower, so that it touches. */
    if (f.rock == FALLS && f.gone > 0 && f.v[2] < 0 && f.at[2] - f.wide > .02f) {
        const float in = -f.v[2], l = std::hypot(f.v[0], f.v[1]), slower = in > 12 ? .84f : std::max(0.f, l - 45 * dt) / std::max(l, .1f); f.v[0] *= slower; f.v[1] *= slower; f.v[2] = in > 12 ? in * .45f : 0; if (in > 12) tm_our_sound("knock", f.at, std::min(.5f, in * .010f), .8f + .4f * chance(), 0);
        if (s_log && in > 12) fprintf(s_log, "%.3f rock %d after %.2f hops at %.1f %.1f %.1f, fell %.1f, goes on %.1f\n", now(), (int)(&f - s_fly), t, f.at[0], f.at[1], f.at[2], in, l * slower); if (in < 12 && l * slower < 6) f.rock = LIES; }
    f.gone = 0; f.low = ROCK_OVER * std::min(1.f, t * 4); wf(thing + 0x48, f.at[2] - f.low);
    if (f.rock == FALLS) { f.v[2] -= ROCK_FALL * dt; const float l = std::hypot(f.v[0], f.v[1], f.v[2]); f.last += std::min(l * .11f, 14.f) * dt; if (f.at[2] < -900) return false; }
    else {      /* whoever drives over it: it flies up into the vehicle, so that the title sees them meet */
        f.v[0] = f.v[1] = f.v[2] = 0; uint32_t who; if (near_to(f.at, f.car, &who, 1, 9)) { const uint32_t c = vm_read32(who + 8), b = vm_read32(who + 0x5A78); float d[3], in[3]; if (there(c) && there(b)) { for (int k = 0; k < 3; k++) d[k] = f.at[k] - rf(c + 0x40 + 4 * k); for (int r = 0; r < 3; r++) { in[r] = 0; for (int k = 0; k < 3; k++) in[r] += d[k] * rf(c + 0x10 + 16 * r + 4 * k); }
            if (std::fabs(in[0]) < 3.6f && std::fabs(in[1]) < 7.5f && std::fabs(in[2]) < 4) { float l = 0; for (int k = 0; k < 3; k++) { d[k] = rf(b + 0x120 + 4 * k) - f.at[k]; l += d[k] * d[k]; } l = std::max(.1f, std::sqrt(l)); for (int k = 0; k < 3; k++) f.v[k] = d[k] / l * 70; } } } }
    steer(shot, f.v); const float a = f.last, c = std::cos(a), s = std::sin(a), h = std::atan2(f.way[0], f.way[1]), ch = std::cos(h), sh = std::sin(h), m[3][3] = { { ch, -sh, 0 }, { sh * c, ch * c, -s }, { sh * s, ch * s, c } }; for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) wf(thing + 0x10 + 16 * r + 4 * k, m[r][k]);      /* it rolls */
    if (f.rock == FALLS && std::hypot(f.v[0], f.v[1]) > 1) { const float l = std::hypot(f.v[0], f.v[1]); f.way[0] = f.v[0] / l; f.way[1] = f.v[1] / l; } return true;
}
/* What a rock has met: a vehicle and a wall stay, the ground throws it up again. */
void hops(ppu_context* ctx, Flying& f, uint32_t shot)
{
    const uint32_t n = std::min(vm_read32(shot + 0x870), 10u); bool hopped = false;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t hit = shot + 0x550 + 0x50 * i; if (!vm_read8(hit)) continue; if (const uint32_t who = met(ctx, hit)) { if (who == f.car) vm_write8(hit, 0); continue; }
        float up[3]; for (int k = 0; k < 3; k++) up[k] = rf(hit + 0x30 + 4 * k); if (up[2] < .55f && now() - f.born > .12) continue; vm_write8(hit, 0); if (hopped || up[2] < .55f) continue; hopped = true;
        if (const uint32_t thing = vm_read32(shot + 0x3D4); there(thing)) for (int k = 0; k < 3; k++) wf(thing + 0x40 + 4 * k, rf(hit + 0x20 + 4 * k) + up[k] * ROCK_BIG * f.size); f.gone = 0; if (f.rock != FALLS) continue; const float in = f.v[0] * up[0] + f.v[1] * up[1] + f.v[2] * up[2]; if (in >= 0) continue;
        for (int k = 0; k < 3; k++) f.v[k] = (f.v[k] - in * up[k]) * .8f - in * .42f * up[k]; const float l = std::hypot(f.v[0], f.v[1], f.v[2]); if (-in > 9) tm_our_sound("knock", f.at, std::min(.5f, -in * .012f), .8f + .4f * chance(), 0); if (-in < 9 && l < 16) f.rock = LIES; }
}
/* The bed of one vehicle, in every step. */
void bed(ppu_context* ctx, uint32_t car, uint32_t place, float dt)
{
    Bed& b = s_bed[place]; const uint32_t thing = vm_read32(car + 8), body = there(thing) ? vm_read32(thing) : 0; if (!there(body)) return; if (b.car != car) { b = {}; b.car = car; }
    if (b.body != body || (b.n && vm_read32(b.node[0] + 0x3C) != 0x53594D56u)) { b.body = body; b.n = 0; b.again = 0; } if (!b.n && now() >= b.again) { b.again = now() + 1; beds(body, b); if (s_log && b.n) { fprintf(s_log, "%.3f the bed of %08X: %d nodes, %08X\n", now(), car, b.n, b.node[0]); fflush(s_log); } }
    if (dt > 0) for (int k = 0; k < 3; k++) { const float is = rf(thing + 0x40 + 4 * k), v = (is - b.at[k]) / dt; b.at[k] = is; b.v[k] = std::fabs(v) < 160 ? b.v[k] + (v - b.v[k]) * std::min(1.f, 12 * dt) : 0; }
    const float t = (float)(now() - b.start); const uint32_t w = vm_read32(car + 0x188); const bool full = there(w) && (int32_t)vm_read32(w + 0x11C) >= 1, live = alive(car); if (!b.thrown && t >= THROWS_AT) { b.thrown = true; if (live) slide(ctx, b); }
    if (!live) b.thrown = true; b.load = !b.thrown ? 1.f : t < TIPS_FOR && t >= 0 ? 0.f : std::clamp(b.load + (full && live ? dt * 2.2f : -dt * 4), 0.f, 1.f); float a = 0; if (t > 0 && t < TIPS_FOR) for (int i = 1; i < 8; i++) if (t / TIPS_FOR <= TIPPING[i][0]) { const float *const p = TIPPING[i - 1], *const q = TIPPING[i]; a = p[1 + b.back] + (q[1 + b.back] - p[1 + b.back]) * soft((t / TIPS_FOR - p[0]) / (q[0] - p[0])); break; }
    const float c = std::cos(a * .0174533f), s = std::sin(a * .0174533f), y = ABOUT[b.back][0], z = ABOUT[b.back][1], m[12] = { 1, 0, 0, 0, c, s, 0, -s, c, 0, y - y * c + z * s, z - y * s - z * c }, e = soft(b.load), wide = b.load > 0 ? .8f + .2f * e : 0, l[12] = { wide, 0, 0, 0, wide, 0, 0, 0, e, 0, -2.6f * (1 - wide), 6.2f * (1 - e) };
    for (int i = 0; i < b.n; i++) { for (uint32_t k = 0; k < 12; k++) wf(b.node[i] + 8 + 4 * k, m[k]); const uint32_t group = to(b.node[i] + 0x38); if (group && vm_read8(group) == 9 && vm_read8(group + 1) > 1) if (const uint32_t load = to(group + 0xC); load && vm_read8(load) == 0xE) for (uint32_t k = 0; k < 12; k++) wf(load + 8 + 4 * k, l[k]); }
}
void split(ppu_context* ctx, const Flying& f)
{
    if (!vm_read32(CARS + 0x4C) || tm_our_car_arm(f.car) != TM_ARM_MONKEY) return;      /* the match is over */
    if (here(f.car)) s_mine = now();
    const uint32_t scene = model_of(f.car); uint32_t prey[SMALL]; const int n = near_to(f.at, f.car, prey, SMALL);
    const float back = std::min(7.f, f.gone * .5f), from[3] = { f.at[0] - f.way[0] * back, f.at[1] - f.way[1] * back, f.at[2] - f.way[2] * back + 2.5f };      /* the way it came is free */
    for (int i = 0; i < SMALL; i++) {
        const uint32_t target = n ? prey[i % n] : 0; float up = 0, fan = .7f, round = std::atan2(-f.way[0], -f.way[1]);      /* nobody near: back from the wall */
        if (target) { const uint32_t body = vm_read32(target + 0x5A78); const float x = rf(body + 0x120) - from[0], y = rf(body + 0x124) - from[1]; round = std::atan2(x, y); const float l = std::sqrt(x * x + y * y); up = std::atan2(rf(body + 0x128) - from[2], l + 1.f); fan = .3f * std::clamp(l / 90.f, .3f, 1.f); }
        round += (i - (SMALL - 1) * .5f) * fan; up += target ? fan * (.4f + .33f * (i & 1)) : .15f;      /* the title steers a shot only towards what lies within 70 degrees of its way */
        int slot; if (fire_small(ctx, SWARMER, f.car, f.player, target, from, up, round, 120, &slot)) { const uint32_t shot = SHOTS + EACH * slot; dress(shot, scene, SMALL_SIZE);  wf(shot + 0x880, target ? 4.f : 2.1f);      /* a swarmer's age begins at 1 */ wf(shot + 0x998, rf(shot + 0x998) * 2); keep(slot, f.car, target, f.player, true); s_fly[slot].scene = scene; s_fly[slot].size = SMALL_SIZE; if (i < 3) s_fly[slot].sound = tm_our_sound("chatter", f.at, .5f, 1.f + .17f * i, .11f * i); }
        if (s_log) fprintf(s_log, "%.3f small one %d after %08X\n", now(), slot, target); }
    if (s_log) { fprintf(s_log, "%.3f split at %.1f %.1f %.1f after %.1f, %d opponents near\n", now(), f.at[0], f.at[1], f.at[2], f.gone, n); fflush(s_log); }
}
void ended(ppu_context* ctx, int slot)
{
    const Flying f = s_fly[slot]; if (!f.small) tm_our_sound_end(f.sound); s_fly[slot].car = 0; s_ours--; if (s_log && f.ring < 0 && f.man != WAITS) { fprintf(s_log, "%.3f %s one %d ended after %.1f at %.1f %.1f %.1f, age %.2f of %.2f, flags %08X, target %08X", now(), f.arc ? "arc" : f.rock ? "rock" : f.man ? "man" : f.ghost ? "ghost" : f.small ? "small" : "big", slot, f.gone, f.at[0], f.at[1], f.at[2], f.age, f.life, vm_read32(SHOTS + EACH * slot + 0xC54), f.target);
        if (const uint32_t body = there(f.target) ? vm_read32(f.target + 0x5A78) : 0; there(body)) fprintf(s_log, " %.1f away, health %.1f", std::hypot(rf(body + 0x120) - f.at[0], rf(body + 0x124) - f.at[1], rf(body + 0x128) - f.at[2]), rf(f.target + 0x28)); fprintf(s_log, "\n"); fflush(s_log); }
    if (const uint32_t thing = vm_read32(SHOTS + EACH * slot + 0x3D4); there(thing) && f.small) wf(thing + 0x5C, 1);
    const double t = now() - f.seen; if (!f.small && !f.ghost && !f.arc && !f.man && !f.rock && t >= 0 && t < .5) split(ctx, f);
}
}
void tm_our_shot(ppu_context* ctx, void (*fire)(ppu_context*))
{
    uint32_t kind = (uint32_t)ctx->gpr[4]; const uint32_t car = (uint32_t)ctx->gpr[5], aimed = (uint32_t)ctx->gpr[7]; uint32_t target = aimed; const int player = (int32_t)ctx->gpr[6];
    if (s_log) { const uint32_t sp = (uint32_t)ctx->gpr[1]; fprintf(s_log, "%.3f kind %u lr %08X car %08X (%u) player %d target %08X r8 %08X weapon %08X", now(), kind, (unsigned)ctx->lr, car, there(car) ? vm_read32(car + 0x68) : 0, player, target, (unsigned)ctx->gpr[8], (unsigned)ctx->gpr[9]);
        say_vec("place", (uint32_t)ctx->gpr[10]); say_vec("lies", vm_read32(sp + 0x74)); say_vec("speed", vm_read32(sp + 0x7C)); say_vec("v8c", vm_read32(sp + 0x8C)); fprintf(s_log, " s84 %X s9c %X sac %X f1 %.3f f2 %.3f", vm_read32(sp + 0x84), vm_read32(sp + 0x9C), vm_read32(sp + 0xAC), ctx->fpr[1], ctx->fpr[2]); }
    if (kind >= RAT_ROCKET && kind <= RAT_STEERED_FAST && here(car)) s_last = car;
    const int arm = kind >= RAT_ROCKET && kind <= RAT_STEERED_FAST && there(car) ? tm_our_car_arm(car) : TM_ARM_NONE; Paint old[PAINTS]; int painted = 0;
    if (arm == TM_ARM_GHOST) {
        if (kind == RAT_ROCKET) { ctx->gpr[4] = kind = GHOST; if (!target) { const uint32_t place = (uint32_t)ctx->gpr[10], lies = vm_read32((uint32_t)ctx->gpr[1] + 0x74); const float at[3] = { rf(place), rf(place + 4), rf(place + 8) }; target = prey_of(at, there(lies) ? rf(lies + 8) : 0, car); ctx->gpr[7] = target; } }
        painted = pale(kind, old); }
    Flying held = {}; uint32_t place = 0; float was[3];
    if (arm == TM_ARM_MAN) {      /* he leaves from the stake, not from the roof; one that is let go already clings, perhaps */
        painted = plain(kind, old); if (kind == RAT_STEERED_FAST) { for (const Flying& f : s_fly) if (f.car == car && f.man > FLIES) held = f; } else { gone(car); place = (uint32_t)ctx->gpr[10]; float at[3]; const float lead[3] = { TIP[0], TIP[1] + 1.2f, TIP[2] + .4f }; of_car(car, lead, at); for (int k = 0; k < 3; k++) { was[k] = rf(place + 4 * k); wf(place + 4 * k, at[k]); } } }
    if (arm == TM_ARM_ROCKS) { rock_kind(); ctx->gpr[4] = ARC; ctx->gpr[7] = 0; }
    const bool strong = arm == TM_ARM_ARC && kind != RAT_ROCKET; int side = 0; if (arm == TM_ARM_ARC) { arc_kinds(); ctx->gpr[4] = kind = ARC; ctx->gpr[7] = target = struck_by(car, strong ? &side : nullptr); }
    fire(ctx); const int slot = (int32_t)ctx->gpr[3]; for (int i = 0; i < painted; i++) vm_write32(old[i].at, old[i].was); if (place) for (int k = 0; k < 3; k++) wf(place + 4 * k, was[k]);
    if (s_log) { fprintf(s_log, " -> %d\n", slot); fflush(s_log); }
    if (slot < 0 || slot >= (int)ROOM) return;
    int screams = -1; if (kind == RAT_STEERED_FAST) for (const Flying& f : s_fly) if (f.car == car && !f.small) screams = f.sound;
    if (s_fly[slot].car) { if (!s_fly[slot].small && s_fly[slot].sound != screams) tm_our_sound_end(s_fly[slot].sound); s_fly[slot].car = 0; s_ours--; }      /* another took the place */
    if (arm == TM_ARM_NONE) return; const bool ghost = arm == TM_ARM_GHOST; const uint32_t shot = SHOTS + EACH * slot;
    if (kind == RAT_STEERED_FAST) for (int i = 0; i < (int)ROOM && s_ours; i++) if (s_fly[i].car == car && !s_fly[i].small && i != slot) { s_fly[i].car = 0; s_ours--; }      /* the steered one is let go: the same monkey under another number */
    if (arm == TM_ARM_ARC) {
        keep(slot, car, target, player, false); Flying& f = s_fly[slot]; f.arc = true; f.strong = strong; f.side = side; f.born = now(); f.next = .03; f.life = target ? ARC_LIFE : ARC_SEEKS; f.last = 6.2832f * chance(); f.scene = model_of(car, strong); dress(shot, f.scene, 1); wf(shot + 0x880, ARC_LIFE + 1); f.sound = tm_our_sound("arc", f.at, .48f, strong ? .85f : 1.f, 0);
        for (int i = 0; i < 4; i++) leap(ctx, car, player, i, slot, strong);
        return; }
    if (arm == TM_ARM_ROCKS) {      /* the bed throws them; this one is seen by nobody and over at once */
        for (uint32_t i = 0; i < 16; i++) if (vm_read32(CARS + 4 * i) == car && kind != RAT_STEERED_FAST) { Bed& b = s_bed[i]; if (b.car != car) { b = {}; b.car = car; } b.start = now(); b.back = kind != RAT_ROCKET; b.thrown = false; b.player = player; tm_our_sound("tip", b.at, .6f, 1, 0); }
        if (const uint32_t thing = vm_read32(shot + 0x3D4); there(thing)) wf(thing + 0x5C, .001f); wf(shot + 0x880, 0); return; }
    if (arm == TM_ARM_MAN) {
        keep(slot, car, target, player, false); Flying& f = s_fly[slot]; if (held.man) { f = held; f.seen = now(); } else { f.man = FLIES; f.born = now(); f.scene = model_of(car, 1); f.sound = screams >= 0 ? screams : tm_our_sound("yell", f.at, .8f, 1, 0); } dress(shot, f.scene, 1); return; }
    const uint32_t scene = model_of(car); dress(shot, scene, BIG_SIZE); if (kind == GHOST) wf(shot + 0x880, GHOST_LIFE); keep(slot, car, target, player, false, ghost); s_fly[slot].scene = scene; s_fly[slot].size = BIG_SIZE; s_fly[slot].sound = screams >= 0 ? screams : tm_our_sound(ghost ? "wail" : "screech", s_fly[slot].at, .8f, 1, 0);
}
void func_001FAB18(ppu_context* ctx)      /* moves all shots of the pool r3, once a step */
{
    static double last; float step = 0; if ((uint32_t)ctx->gpr[3] == POOL) { const double t = now(); step = (float)std::clamp(t - last, 0., .1); last = t; names(); }
    if ((uint32_t)ctx->gpr[3] == POOL) for (uint32_t i = 0; i < 16 && i < vm_read32(CARS + 0x4C); i++) if (const uint32_t car = vm_read32(CARS + 4 * i); there(car) && tm_our_car_arm(car) != TM_ARM_NONE) { const int arm = tm_our_car_arm(car); roof(car, arm != TM_ARM_MONKEY); if (arm == TM_ARM_ARC) sparks(ctx, car, i); if (arm == TM_ARM_MAN) waits(ctx, car, i); if (arm == TM_ARM_ROCKS) bed(ctx, car, i, step); }
    const float dt = step; const bool ours = s_ours > 0 && (uint32_t)ctx->gpr[3] == POOL; if ((uint32_t)ctx->gpr[3] == POOL) tm_our_sounds_step(); func_001FAB18_lifted(ctx); if (!ours) return;
    for (int i = 0; i < (int)ROOM && s_ours > 0; i++) if (s_fly[i].car) { const uint32_t shot = SHOTS + EACH * i;
        if (s_fly[i].arc) { if (!(vm_read32(shot + 0xC54) & 0x800000u)) { if (!again(ctx, i)) ended(ctx, i); } else if (!arc(ctx, s_fly[i], shot)) { if (s_log && s_fly[i].ring < 0) fprintf(s_log, "%.3f arc %d let go after %.2f, health %.1f\n", now(), i, now() - s_fly[i].born, s_fly[i].target ? rf(s_fly[i].target + 0x28) : 0); wf(shot + 0x880, 0); if (const uint32_t thing = vm_read32(shot + 0x3D4); there(thing) && vm_read32(thing) == s_fly[i].scene) wf(thing + 0x5C, .001f); } continue; }
        if (s_fly[i].rock) { if (!(vm_read32(shot + 0xC54) & 0x800000u)) ended(ctx, i); else if (!rock(s_fly[i], shot, dt)) { vm_write8(shot + 0xC52, ARC); vm_write32(shot + 0x3BC, KINDS + KIND * ARC); wf(shot + 0x880, 0); if (const uint32_t thing = vm_read32(shot + 0x3D4); there(thing) && vm_read32(thing) == s_fly[i].scene) wf(thing + 0x5C, .001f); } continue; }      /* the numbers of a kind that ends without a sound or a flash */
        if (s_fly[i].man && (s_fly[i].man != FLIES) | !(vm_read32(shot + 0xC54) & 0x800000u)) { if (!(vm_read32(shot + 0xC54) & 0x800000u)) ended(ctx, i); else if (!man(s_fly[i], shot)) { wf(shot + 0x880, 0); if (const uint32_t thing = vm_read32(shot + 0x3D4); there(thing) && vm_read32(thing) == s_fly[i].scene) wf(thing + 0x5C, .001f); } continue; }
        if (vm_read32(shot + 0xC54) & 0x800000u) { look(s_fly[i], shot); if (s_fly[i].man) man(s_fly[i], shot); if (const uint32_t thing = vm_read32(shot + 0x3D4), title = vm_read32(0x014B9300u + 4 * vm_read8(shot + 0xC52)); there(thing) && s_fly[i].scene && title && vm_read32(thing) == title) { dress(shot, s_fly[i].scene, s_fly[i].size); if (s_log) fprintf(s_log, "%.3f shot %d dressed again\n", now(), i); }      /* seen once: the title's own rocket. Only that one: a thing that holds anything else is no longer this shot's */
            if (s_fly[i].ghost && vm_read8(shot + 0xC52) != RAT_STEERED) hunt(s_fly[i], shot, dt); } else ended(ctx, i); }
}
/* A thing breaks (r3 = into what, r4 = the thing): Vermin's rocket, 12, falls into its own pieces, ours do not. */
void func_000E55A0_lifted(ppu_context* ctx);
void func_000E55A0(ppu_context* ctx)
{
    if ((uint32_t)ctx->gpr[3] == 12) for (uint32_t i = 0; i < ROOM; i++) if (s_fly[i].car && vm_read32(SHOTS + EACH * i + 0x3D4) == (uint32_t)ctx->gpr[4]) return;
    func_000E55A0_lifted(ctx);
}
/* Vermin's special weapon (r3, its vehicle +13C) comes into a state (r4). 1 = ready, asked for in every frame: a flame starts (+154) at the tail of the rocket on the roof, if there is none. A vehicle with the ghost or the arc has no
 * rocket up there, so none may start: while the title looks, the place of the flame is taken. Ending it afterwards is no way: it was lit anew in every frame, each time with its sound. */
void func_002CD0D8_lifted(ppu_context* ctx); void func_00681FA8(ppu_context* ctx);
void func_002CD0D8(ppu_context* ctx)
{
    const uint32_t weapon = (uint32_t)ctx->gpr[3], car = vm_read32(weapon + 0x13C);
    if ((int32_t)ctx->gpr[4] != 1 || !there(car) || tm_our_car_arm(car) < TM_ARM_GHOST) { func_002CD0D8_lifted(ctx); return; }
    if (vm_read32(weapon + 0x154)) { static thread_local ppu_context keep_; memcpy(&keep_, ctx, sizeof keep_); ctx->gpr[1] = keep_.gpr[1] - 0x100; ctx->gpr[3] = weapon + 0x154; func_00681FA8(ctx); memcpy(ctx, &keep_, sizeof keep_); }      /* one from before */
    vm_write32(weapon + 0x154, 1); func_002CD0D8_lifted(ctx); vm_write32(weapon + 0x154, 0);
}
/* Hangs and throws himself about, once round in HANGS_ABOUT seconds, straight into the points of the body he is part of there. */
void tm_our_shown_pose(const TmShownPoses& m, uint32_t points)
{
    const size_t n = 3 * (size_t)m.points; if (m.points != s_points || s_poses.size() < 6 * n || m.step <= 0) return;
    const float a = (float)std::fmod(std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() / HANGS_ABOUT, 1.) * 6; const int i = std::min((int)a, 5); const float t = soft(a - i); const int16_t *const A = &s_poses[n * i], *const B = &s_poses[n * ((i + 1) % 6)];
    for (size_t k = 0; k < n; k++) vm_write16(points + 2 * (uint32_t)k, (uint16_t)(int16_t)std::lround(((A[k] + (B[k] - A[k]) * t) * m.pose_step + m.stands[k % 3] - m.org[k % 3]) / m.step));
}
void tm_our_poses_load(const wchar_t* path)
{
    FILE* f = _wfopen(path, L"rb"); if (!f) return; uint16_t h[2];
    if (fread(h, 2, 2, f) == 2 && h[0] && h[1]) { std::vector<int16_t> p((size_t)3 * h[0] * h[1]); if (fread(p.data(), 2, p.size(), f) == p.size()) { s_poses = std::move(p); s_points = h[0]; } }
    fclose(f);
}
int tm_our_arm_here(void) { const uint32_t car = my_car(); return there(car) ? tm_our_car_arm(car) : TM_ARM_NONE; }
/* What a shot met (+550, 50 bytes each, how many at +870: +0 counts, +A who, +20 place, +30 which way the surface looks), before the title goes through it. A ghost meets vehicles only; the steered one stays above the ground, for the camera's sake. */
void func_001F02D0(ppu_context* ctx)
{
    const uint32_t shot = (uint32_t)ctx->gpr[3], slot = (shot - SHOTS) / EACH;
    if (s_ours > 0 && shot >= SHOTS && slot < ROOM && s_fly[slot].car && s_fly[slot].arc) { vm_write32(shot + 0x870, 0); return; }      /* an arc meets nothing: the title looks along its way in there too */
    if (s_ours > 0 && shot >= SHOTS && slot < ROOM && s_fly[slot].car && s_fly[slot].rock) hops(ctx, s_fly[slot], shot);
    if (s_ours > 0 && shot >= SHOTS && slot < ROOM && s_fly[slot].car && s_fly[slot].ghost) {
        const uint32_t n = std::min(vm_read32(shot + 0x870), 10u);
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t hit = shot + 0x550 + 0x50 * i; if (!vm_read8(hit) || met(ctx, hit)) continue; vm_write8(hit, 0);
            if (rf(hit + 0x38) > .6f && vm_read8(shot + 0xC52) == RAT_STEERED) { wf(shot + 0x108, std::max(rf(shot + 0x108), rf(hit + 0x28) + 2.5f)); wf(shot + 0x180, std::max(rf(shot + 0x180), .02f)); } } }
    if (s_ours > 0 && shot >= SHOTS && slot < ROOM && s_fly[slot].car && s_fly[slot].man) {
        Flying& f = s_fly[slot]; if (f.man == WAITS || f.man == CLINGS) { vm_write32(shot + 0x870, 0); return; }
        const uint32_t hurts = KINDS + KIND * vm_read8(shot + 0xC52) + 0x24; const float is = rf(hurts); wf(hurts, MAN_HURTS); func_001F02D0_lifted(ctx); wf(hurts, is); return; }
    func_001F02D0_lifted(ctx);
}
/* A shot (r3) goes on by one step: from where its drawn thing is (+40, kept in +100 as the place before) to a new one there; between the two the title looks what it meets. It goes along the rows of the thing's matrix, and by kind; a rock turns
 * over and over while it falls, so it goes by its own speed. */
void func_001F3AB0_lifted(ppu_context* ctx);
void func_001F3AB0(ppu_context* ctx)
{
    const uint32_t shot = (uint32_t)ctx->gpr[3], slot = (shot - SHOTS) / EACH, thing = s_ours > 0 && shot >= SHOTS && slot < ROOM && s_fly[slot].car && s_fly[slot].rock ? vm_read32(shot + 0x3D4) : 0; if (!there(thing)) { func_001F3AB0_lifted(ctx); return; }
    const float dt = rf(CLOCK + 0x18) * rf(CLOCK + 0x24); wf(thing + 0x48, rf(thing + 0x48) + s_fly[slot].low); s_fly[slot].low = 0; for (int k = 0; k < 3; k++) { const float is = rf(thing + 0x40 + 4 * k); wf(shot + 0x100 + 4 * k, is); wf(thing + 0x40 + 4 * k, is + s_fly[slot].v[k] * dt); } s_fly[slot].wide = rf(thing + 0x48); s_fly[slot].gone = 1;
}
/* One of the things a shot (r3) has just met (r4, a row of +550); with +0 cleared the title goes on as if it had not been there. That function finds them itself, so here is the place to tell a man that he has reached a vehicle. */
void func_001E36B0_lifted(ppu_context* ctx);
void func_001E36B0(ppu_context* ctx)
{
    const uint32_t shot = (uint32_t)ctx->gpr[3], hit = (uint32_t)ctx->gpr[4], slot = (shot - SHOTS) / EACH;
    if (s_ours > 0 && shot >= SHOTS && slot < ROOM && s_fly[slot].car && s_fly[slot].man && s_fly[slot].man != GOES_OFF) {
        Flying& f = s_fly[slot]; const uint32_t who = f.man == FLIES ? met(ctx, hit) : 0; if (f.man == FLIES && who && who != f.car && alive(who)) clings(f, shot, who);
        if (f.man != FLIES || who == f.car) { vm_write8(hit, 0); return; } }
    if (s_ours > 0 && shot >= SHOTS && slot < ROOM && s_fly[slot].car && s_fly[slot].rock) { const uint32_t who = met(ctx, hit); if (s_log && who) fprintf(s_log, "%.3f rock %u after %.2f reaches vehicle %08X\n", now(), slot, now() - s_fly[slot].born, who); if (who == s_fly[slot].car) { vm_write8(hit, 0); return; } }
    func_001E36B0_lifted(ctx);
}
#endif
