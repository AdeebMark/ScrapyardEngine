/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
struct ppu_context;
struct TmShownPoses { uint32_t at = 0, points = 0; float org[3] = {}, step = 0, stands[3] = {}, pose_step = 0; };      /* the figure in vehicle select: tools/dev/car_model.py, menu */
void tm_our_shown_pose(const TmShownPoses& m, uint32_t points);
void tm_our_poses_load(const wchar_t* path);      /* a file that may be missing: the poses of a model that moves (vehicles/<name>/weapon/poses.bin) */
void tm_our_shot(ppu_context* ctx, void (*fire)(ppu_context*));      /* around the title's "fire a shot" (replay_world.cpp has its hook) */
