/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* A film file of ours: H.264 and AAC in an .mp4, written and read with what Windows has (Media Foundation).
 * One thread owns a writer or a reader. Times in seconds from the start. */
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
struct FilmWriter {
    struct Impl; std::unique_ptr<Impl> d; FilmWriter(); ~FilmWriter();
    bool open(const std::wstring& path, int w, int h, int fps);          /* w a multiple of 16, h even */
    bool video(const uint8_t* nv12, double at);
    bool sound(const float* stereo, int frames, double at);              /* 48 kHz */
    bool close();                                                        /* the file can be played only after it */
    std::string how;                                                     /* which encoder, or why not */
};
struct FilmReader {
    struct Impl; std::unique_ptr<Impl> d; FilmReader(); ~FilmReader();
    int w = 0, h = 0; double length = 0;
    struct Piece { enum { END, PICTURE, SOUND, NOTHING } kind = NOTHING; double at = 0; std::vector<uint8_t> nv12; std::vector<float> stereo; };
    bool open(const std::wstring& path);
    bool seek(double at);                                                /* to the picture before it that can start (one a second) */
    bool next(Piece& p, bool picture = true);                            /* picture false: a picture is decoded, but not copied */
};
