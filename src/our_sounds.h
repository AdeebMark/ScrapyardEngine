/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* Sounds of our own in the match (our_sounds.cpp). `name`: a file weapon\<name>.wav in the vehicle's folder. */
void tm_our_sounds_load(const wchar_t* folder);
int tm_our_sound(const char* name, const float* at, float loud, float pitch, float wait);      /* begins it there after `wait` seconds; its number, or -1 */
void tm_our_sound_at(int sound, const float* at);      /* it moves along */
void tm_our_sound_end(int sound);                      /* fades out */
void tm_our_sounds_step();                             /* once a step of the match: where the ear is; without steps (pause) they wait */
void tm_our_sounds_mix(float* stereo, float* front, unsigned frames);      /* the sound's thread */
