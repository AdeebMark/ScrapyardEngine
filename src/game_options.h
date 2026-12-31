/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The title's own options that are settings of ours (game_options.cpp). Can be changed while playing, from any thread. */
#pragma once
enum tm_game_option {
    TM_SOUND_MUSIC, TM_SOUND_EFFECTS, TM_SOUND_VOICES,      /* 0..100 percent */
    TM_SOUND_FORMAT,                                        /* 0 stereo speakers, 1 headphones, 2 Dolby Pro Logic II, 3 5.1 */
    TM_SUBTITLES,                                           /* 0/1 */
    TM_HUD_RADAR,                                           /* 0 close, 1 partial, 2 medium, 3 full, 4 large map */
    TM_GAME_OPTIONS
};
#ifdef __cplusplus
extern "C" {
#endif
void tm_game_options_init(void);        /* once, before the title runs */
int  tm_game_option_get(int option);
void tm_game_option_set(int option, int value);
#ifdef __cplusplus
}
#endif
