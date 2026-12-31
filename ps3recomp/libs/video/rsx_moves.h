/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* How far everything in the picture has moved since the last one, for the upscalers (rsx_upscale.cpp). Nothing of the graphics card in here.
 *
 * The title writes a number into the stencil with everything it draws: 0 and 1 are the world, higher ones its cars and drivers. For
 * those it also keeps the way each one went. Wheels, shots, parts that broke off and things that were hit have no number of their own,
 * so they get one here, counted down from 127. In the end there is one matrix for each number. */
#ifndef RSX_MOVES_H
#define RSX_MOVES_H
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace moves {
constexpr int kNumbers = 128;
struct Matrix { double at[4][4]; };      /* a point is a row in front of it, as the title has it */
bool turned_round(const Matrix& of, Matrix& to);
Matrix after(const Matrix& first, const Matrix& then);

/* What the title says about one picture. */
struct Scene {
    uint32_t frame = 0; int views = 0; bool cut = false;
    Matrix shown, back;                  /* world to screen of the first player, and back */
    float eye[3], look[3][3], x, y, w, h, fov, nearest, farthest;
    std::array<bool, kNumbers> goes{};   /* this number's object is not where it was, */
    float way[kNumbers][4][3];           /* and this brings it there */
    int highest = 1; bool any = false;
    bool stands_like(const Scene& before) const;      /* a stopped game leaves the last way where it is */
};
class Moves;
class Table {                            /* the four places the title writes them to in turn */
public:
    enum Answer { none, here, torn };
    /* Of the picture that `drawn` holds. frame: the number it should have. */
    Answer read(const uint8_t* memory, uint32_t frame, const Moves& drawn, Scene& to);
private:
    uint32_t place_ = 0;
};

struct Result {
    float px[kNumbers][4][4];            /* screen point (x, y, z as the card has it, 1) to: how much further it was (x, y in points, and by how much w differed) */
    int drawn, alone, unnumbered, given; /* for the log: draws, those that went their own way, those of them without a number, numbers given */
};
class Moves {
public:
    Moves(); ~Moves();
    void begin();                        /* the scene starts */
    void title_draws(uint32_t number);
    /* A thing is drawn with this one matrix (object to screen). The number to write for it. */
    uint32_t thing(uint64_t shape, uint32_t number, const uint32_t matrix[16]);
    /* The scene is complete: now, and how the world was shown in the last picture. */
    void end(const Scene& now, const Matrix& last, bool stopped, float seconds, float points_w, float points_h, Result& to);
    void forget();                       /* the last picture is not to be compared with */
    bool drawn_with(const float matrix[16]) const;      /* a part of the world in this scene */
    int stands_for(uint32_t number) const;      /* the title's number behind one of ours, -1: not ours */
private:
    struct Inside; std::unique_ptr<Inside> in_;
};
}
#endif
