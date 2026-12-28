/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* Voice chat (voice.cpp) and the text chat with its overlay (chat.cpp). */
enum { VOICE_AWAY /* no match */, VOICE_READY, VOICE_SENDS, VOICE_MUTED, VOICE_NONE /* no microphone */ };
#ifdef __cplusplus
extern "C" {
#endif
int tm_voice_state(void); int tm_voice_open(void) /* 1: the microphone is open, the key switches it */; const char* tm_voice_key(void);
int tm_voice_speakers(int* who, int most);      /* who is heard now: players of the room, 0 to 15 */
void tm_voice_set(const char* mode); void tm_voice_volume(int percent); int tm_voice_key_of(const char* name);      /* a key's or a mouse button's code for Windows, 0 = unknown */
/* text_entry.cpp: a line of text for ourselves. done comes on the window's or a controller's thread. */
int tm_text_entry_ask(const wchar_t* title, unsigned limit, void (*done)(int ok, const unsigned short* text, unsigned n));
#ifdef __cplusplus
}
#endif
