# Scrapyard Engine: rights to our own parts

Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved.

The parts listed below were made for Scrapyard Engine. They are **not** under the MIT License of the rest of
this repository. Without written permission given beforehand by the owner (AdeebMark on GitHub) you may not:

- copy them, or parts of them, into another project,
- translate, convert or change them for use elsewhere,
- publish or pass them on, changed or not, alone or inside something else.

You may play with Scrapyard Engine, and build it on your own PC for that. To use a part elsewhere, ask first.
Wherever permission is given, this notice and the name Scrapyard Engine stay with the part.

## The parts

- **The same game at any frame rate:** `src/rate_fix.cpp`, `src/rate_fix.h`, `src/rate_probe.cpp`, `tools/rate_fix.py`, `tools/rate_places_uk.txt`, `tools/dev/rate_*.py`
- **Finding a place of another build of the game in ours:** `tools/dev/match_elf.py`
- **The launcher:** `launcher/*.cpp`, `launcher/*.h`, `launcher/ui/*`, `launcher/tests/*`
- **The pictures of the README:** `tools/dev/make_art.py`, `docs/images/*`
- **My Arena, the map editor:** `src/arena_map.*`, `src/editor.*`, `launcher/map_plan.*`, `tools/arena_map.py`
- **The replays, as a film and in 3D:** `src/replay*`
- **The crosshair of the player's own:** `src/crosshair*`
- **The online part:** `server/*` but not `server/room-server.patch` (a change of Calypso's server, under its licence), `src/online_go.cpp`, `src/online_people.cpp`, `docs/online.md`
- **Building without other programs:** `src/code_link.*`, `src/code_inc/*`, `tools/kit_link.py`, `tools/player_build.py`, `tools/make_kit.py`, `tools/iso_read.py`
- **The keyboard for the game's text fields:** `src/text_entry.cpp`
- **The HUD options:** `src/hud.cpp`, `src/hud.h`, `src/hud_parts.h`
- **Driving the game through its pages for tests:** `tools/dev/drive_steps.py`
- Any other file that says so in its first lines.

## Not covered

- What others made stays under their own licences, with their names: sp00nznet (`LICENSE`), ps3recomp, Calypso
  (`docs/licenses/Calypso-MIT.txt`), WebView2 and the Oswald font (`docs/licenses/`), and all else under
  "Credits" in `README.md`. Nothing here takes away a right those licences give, also where a listed file holds a piece of such work.
- Ideas are not claimed. That a high frame rate needs corrections in many single places we learned from Calypso
  and its list by Simon SAR; the places in `tools/rate_places_uk.txt`, their code and the measurements are our own.
- The 307 places in `tools/rate_places_calypso_uk.txt` are Simon SAR's and Calypso's, moved to our release of the game; they and
  `src/rate_calypso.*` stay under Calypso's licence (`docs/licenses/Calypso-MIT.txt`).
- *Twisted Metal* and everything of the game belong to their owners.
- A copy received earlier under the MIT License keeps that licence.
