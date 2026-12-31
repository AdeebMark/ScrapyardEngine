/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* A port of the title's sound as the one sees it who takes the blocks out: which are written, what to do while one is not, and what is heard instead.
 * Nothing here knows of threads, devices or Windows; libs/audio/tests/test_sound_ring.cpp tries it.
 *
 * The title and the reader know each other's place only within the ring. A ring that was read empty in one go looks to the title like a full one, it writes nothing,
 * and a whole round is lost, sometimes two. On the console that cannot happen, there nothing holds the title's sound thread up. Here it can, so from a title that keeps
 * its ring filled the last written block is not taken before the next one is there. The title then always finds a place to go on, no block is lost, and
 * the way to the loudspeakers does not get longer. */
#ifndef SOUND_RING_H
#define SOUND_RING_H
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace sound {
constexpr uint32_t kFrames = 256, kRate = 48000;                    // a block
constexpr uint64_t kSecond = 1000000000, kBlock = kSecond * kFrames / kRate;      // ns
constexpr double kBlockMs = 1e3 * kFrames / kRate;

/* A block that was taken is silence again, as on the console, with a mark in the last word of every 128 bytes, which is what an SPU writes in one go. The mark is
 * the float 3e-41: nobody hears it, SPU and VMX take it for 0, and no mixer writes it. As long as one is left the block is not finished. */
constexpr uint32_t kLine = 128, kMark = 0x0C5A0000;      // 0x00005A0C as the title would read it
inline void clear(void* block, uint32_t bytes)
{
    memset(block, 0, bytes); for (uint32_t at = kLine; at <= bytes; at += kLine) memcpy((char*)block + at - 4, &kMark, 4);
}
inline bool written(const void* block, uint32_t bytes)
{
    for (uint32_t at = bytes, v; at >= kLine; at -= kLine) { memcpy(&v, (const char*)block + at - 4, 4); if (v == kMark) return false; }      // the end is written last
    return true;
}

enum class Step { take, patch, drop };      // patch: something of ours in its place, the ring stays as it is; drop: taken, but too old to be heard
enum class Was { nothing, silence, sound };

struct Port {
    char* ring = nullptr; uint32_t channels = 0, blocks = 0;      // blocks: 8, 16 or 32
    uint64_t taken = 0;
    uint32_t ready = 0;               // written blocks in a row from the next one on
    uint32_t full_for = 0; bool keeps_full = false;
    uint64_t late_since = 0; Was last = Was::nothing;

    uint32_t bytes() const { return kFrames * channels * 4; }
    char* block(uint64_t n) const { return ring + n % blocks * bytes(); }
    /* What to do with the next block, and whether it is worth waiting for as long as the device has something to play. */
    struct Plan { Step step; bool wait; };
    Plan plan(uint64_t now, bool hold)
    {
        while (ready < blocks && written(block(taken + ready), bytes())) ready++;      // what was found once stays: only the reader clears
        const bool filled = hold && keeps_full;
        if (ready >= (filled ? 2u : 1u) || (filled && left_one_out())) { late_since = 0; return { Step::take, false }; }
        if (!filled && !late_since && last == Was::nothing) return { Step::take, false };                                  // it has not begun, or stopped a while ago
        if (!late_since) late_since = now;
        const uint64_t late = now - late_since;
        if (filled) {      // silence needs no waiting: a film's port may have to play meanwhile
            if (late < kSecond) return { Step::patch, last == Was::sound };
            keeps_full = false; full_for = 0; late_since = 0; return { Step::drop, false };      // the title stands still
        }
        /* A mixer that writes the very block that is read next, as Sony's does for films. After 300 ms the film is over. */
        if (late < 3 * kSecond / 10) return { Step::take, true };
        if (last == Was::nothing) late_since = 0;
        return { Step::take, false };
    }
    void gone(Was what)      // the block is taken and heard
    {
        full_for = ready > blocks / 2 ? full_for + 1 : 0; if (full_for >= blocks) keeps_full = true;      // for a whole round: not just a ring that was cleared once
        clear(block(taken), bytes()); taken++; if (ready) ready--; last = what;
    }
private:
    bool left_one_out() const { for (uint32_t i = ready + 1; i < blocks; i++) if (written(block(taken + i), bytes())) return true; return false; }
};

/* Something for the ear while a block is missing: the last few milliseconds go on in the period they have, and fade away within 21 ms. The first block that is there
 * again fades in over it. */
class Patch {
public:
    explicit Patch(uint32_t width) : width_(width), past_(kPast * width) {}
    void heard(float* block)
    {
        if (gone_) for (uint32_t i = 0; i < kJoin; i++) {
            const float in = (float)(i + 1) / (kJoin + 1); for (uint32_t c = 0; c < width_; c++) { float& s = block[i * width_ + c]; s = s * in + tail(gone_ + i, c) * (1 - in); }
        }
        gone_ = 0; memmove(past_.data(), past_.data() + kFrames * width_, (kPast - kFrames) * width_ * sizeof(float)); memcpy(past_.data() + (kPast - kFrames) * width_, block, kFrames * width_ * sizeof(float));
    }
    void missing(float* block)
    {
        if (!gone_) period_ = find();
        for (uint32_t i = 0; i < kFrames; i++) for (uint32_t c = 0; c < width_; c++) block[i * width_ + c] = tail(gone_ + i, c);
        gone_ = std::min(gone_ + kFrames, kPast);
    }
    bool running() const { return gone_; }
private:
    static constexpr uint32_t kPast = 1024, kJoin = 128, kLook = 256, kLeast = 96, kMost = 768, kMelt = 95, kBend = 8;
    uint32_t width_, gone_ = 0, period_ = kMost; std::vector<float> past_;
    float at(uint32_t i, uint32_t c) const { return past_[i * width_ + c]; }
    /* The end of a period does not quite lead to its beginning: that step would be heard as a click. So each round starts from where the sound was, and the difference melts away. */
    float tail(uint32_t i, uint32_t c) const
    {
        if (i >= kPast) return 0;
        const uint32_t in = i % period_, end = kPast - 1, was = end - period_; float v = at(kPast - period_ + in, c);
        if (in < kMelt) { const float left = 1 - in / (float)kMelt; v += (at(end, c) - at(was, c)) * left * left; }
        if (in < kBend) { const float left = 1 - in / (float)kBend; v += (at(end, c) - at(end - 1, c) - at(was, c) + at(was - 1, c)) * left * left * (in + 1); }      // and its direction
        return v * (1 - (float)i / kPast);
    }
    /* How far back it sounded most like now. */
    uint32_t find() const
    {
        float mono[kPast]; for (uint32_t i = 0; i < kPast; i++) mono[i] = at(i, 0) + at(i, 1);
        const float* const now = mono + kPast - kLook; float best = 0; uint32_t which = kMost;
        for (uint32_t back = kLeast; back <= kMost; back++) {
            float same = 0, power = 1e-9f; for (uint32_t i = 0; i < kLook; i++) { const float p = now[(int)i - (int)back]; same += now[i] * p; power += p * p; }
            if (const float like = same / std::sqrt(power); like > best) { best = like; which = back; }
        }
        return which;
    }
};

/* When the device comes for more, and for how much: a period at a time, or several at once after it left some out, as virtual devices do now and then. */
struct Pulls {
    uint32_t period = 480, size = 0, left = 0; uint64_t last = 0, soonest = 0;
    void begin(uint32_t p, uint32_t s, uint64_t now) { period = p; size = s; left = 0; last = now; soonest = p * kSecond / kRate; }
    void saw(uint32_t queued, uint64_t now)
    {
        if (queued < left) { const uint64_t took = now - last; soonest = took < soonest ? took : soonest + (took - soonest) / 1024; last = now; }
        left = queued;
    }
    void gave(uint32_t frames) { left += frames; }
    /* Can it do without another block for the next two milliseconds? */
    bool can_wait(uint32_t queued, uint64_t now) const
    {
        const uint64_t since = now > last ? now - last : 0, one = period * kSecond / kRate; if (since + kSecond / 333 < soonest) return true;
        const uint32_t times = std::max(1u, (uint32_t)((since + one / 5) / one));
        return queued >= std::min(std::max(times * period, 240u), size - 2 * kFrames);
    }
};
}
#endif
