# Scrapyard Engine: rights to our own parts

Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved.

The parts listed below were made for Scrapyard Engine. They are **not** under the MIT License of the rest of
this repository. Without permission you may not:

- copy them, or parts of them, into another project,
- translate, convert or change them for use elsewhere,
- publish or pass them on, changed or not, alone or inside something else.

You may play with Scrapyard Engine, and build it on your own PC for that.

## Asking for permission

Ask **first, on our Discord: <https://discord.gg/f2k4etQpSM>**. Say which part you want and what for. Only a written yes from the owner
(AdeebMark), given there before you use the part, is permission; no answer is a no. It holds for what was asked and for nobody else.
Wherever permission is given, this notice and the name Scrapyard Engine stay with the part.

## The parts

- **The same game at any frame rate:** `src/rate_fix.cpp`, `src/rate_fix.h`, `src/rate_probe.cpp`, `tools/rate_fix.py`, `tools/rate_places_uk.txt`, `tools/dev/rate_*.py`
- **Finding a place of another build of the game in ours:** `tools/dev/match_elf.py`
- **The launcher:** `launcher/*.cpp`, `launcher/*.h`, `launcher/ui/*`, `launcher/tests/*`
- **The pictures of the README:** `tools/dev/make_art.py`, `docs/images/*`
- **My Arena, the map editor:** `src/arena_map.*`, `src/editor.*`, `launcher/map_plan.*`, `tools/arena_map.py`
- **The replays, as a film and in 3D:** `src/replay*`
- **The crosshair of the player's own:** `src/crosshair*`
- **Photo mode and its free camera:** in `src/camera.cpp`, all but the part "wide windows and field of view" there
- **Arena designs, cheats, mods, local records, extra content:** `src/arena.cpp`, `src/cheats.cpp`, `src/mods.*`, `src/records.cpp`, `src/dlc.cpp`
- **The menu in the game, the performance display, settings:** `src/game_menu.*`, `src/perf_panel.*`, `src/settings_file.*`
- **Mouse in the menus, button prompts, window icon:** `src/menu_mouse.cpp`, `src/key_prompts.cpp`, `src/window_icon.cpp`
- **Draw distance, detailed textures, high performance mode:** `src/draw_distance.cpp`, `src/tex_pages.cpp`, `src/high_perf.cpp`
- **The decoder for the films' sound:** `src/ac3_dec.*`
- **Post-processing on the graphics card, and more of the renderer:** in ps3recomp (`docs/ps3recomp-uk-menu.patch`) `rsx_postfx_hlsl.h`, `rsx_live_hud.h`, `rsx_live_memo.h`, `rsx_prepare.h`, `rsx_tape.h`
- **Set-up, releases, saves:** `tools/setup_game.py`, `tools/make_release.py`, `tools/publish_public.py`, `tools/save_tool.py`, `tools/get_dlss.py`, `tools/shader_list.py`, `tools/make_exe_icon.py`
- **Test and measuring tools:** the programs in `tools/dev`
- **The online part:** `server/*` but not `server/room-server.patch` (a change of Calypso's server, under its licence), `src/online_go.cpp`, `src/online_people.cpp`, `src/main_menu.cpp`, `docs/online.md`
- **Building without other programs:** `src/code_link.*`, `src/code_inc/*`, `tools/kit_link.py`, `tools/player_build.py`, `tools/make_kit.py`, `tools/iso_read.py`
- **The keyboard for the game's text fields:** `src/text_entry.cpp`
- **Voice and text chat:** `src/voice.*` (the Opus library it uses keeps its own licence, `docs/licenses/Opus.txt`), `src/chat.cpp`
- **The trophies:** `src/trophies.cpp`, `src/trophy_set.h`, `src/ranked.cpp`
- **The benchmark and its recordings:** `src/bench.*`, `data/bench/*`
- **The HUD options:** `src/hud.cpp`, `src/hud.h`, `src/hud_parts.h`
- **Driving the game through its pages for tests:** `tools/dev/drive_steps.py`
- Any other file that says so in its first lines.

## Not covered

- What others made stays under their own licences, with their names: sp00nznet (`LICENSE`), ps3recomp, Calypso
  (`docs/licenses/Calypso-MIT.txt`), WebView2 and the Oswald font (`docs/licenses/`), and all else under
  "Credits" in `README.md`. Nothing here takes away a right those licences give, also where a listed file holds a piece of such work.
- Ideas are not claimed: our code, texts and pictures are, not the thought behind them.
- `tools/rate_places_calypso_uk.txt` and `src/rate_calypso.*` are not ours (mostly Simon SAR's work); the files say so.
- *Twisted Metal* and everything of the game belong to their owners.
- A copy received earlier under the MIT License keeps that licence.
