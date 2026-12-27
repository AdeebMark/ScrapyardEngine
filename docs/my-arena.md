# My Arena: the map editor

A design of the Arena Designer can change the map itself: objects with their collision, pick-ups, start places.
How the parts work together is below; what was tried in the game is under "Tested".

## For the player

Launcher, Arena Designer: choose a design, give it one map. "Edit in the game" starts the game, which goes to a match on that map by itself and opens the editor there (`TM_EDIT_MAP`). "Plan from above": the page shows the map from above: streets (the ways the
opponents drive), objects, pick-ups (round) and start places (triangles). Drag, turn (Q, E), type numbers, undo. The design is shared as before, by code or file.
In the game: CHALLENGE, MAP SELECT goes from a map to your designs of it, each under its name, before the next map. The one set as "Design in use" in the launcher comes first.
In a match F12 (or F1, page GAME) opens the **editor**: the match stands still and the camera flies as in photo mode. What the middle of the picture points
at can be taken (click), carried by looking, turned (R, T), brought nearer or farther (1, 2), put on the ground (G) or back where the map has it (Del); Tab goes
from things to pick-ups to start places. Enter saves it into the design in use, or into a new one ("My Sunsprings"), and loads the match again with it: it says so first and asks for a second Enter (Esc: not now), and our own loading page lies over it until the match runs. Leaving with Esc changes nothing.
Never in the story: it is played on the maps as they are, with the title's own rules, whatever design is in use.

Designs made in the launcher are read when the game starts; one made there while the game runs needs a restart. Only for one player's matches: not in split screen (files of its own) and not with other PCs (everybody needs the same map).

## Lines of a design

    move=ID:dx:dy:dz:turn,...      by how much, degrees round the upright axis (left when positive)
    pickup=ID:x:y:z:type,...       type 0 to 17
    start=ID:x:y:z,...

The ids count the things of the original map in a fixed order, so a design holds nothing of the game. A line has at most 4,000 letters (~150 objects):
all of them go into the head of a replay, which is played again on the same changed map.

## How it works

| Part | What it does |
|---|---|
| `src/arena_map.cpp` | reads `levels/<map>.psarc` (.ngp scene, .hkx collision) and `pts/<map>.pkp`, `.pts`; writes changed copies |
| `src/arena.cpp` `changed_map` | gives the title such a copy instead of its file; made once and kept in `build\arenas\made`, only for the design in use (up to ~300 MB) |
| `src/arena.cpp` `tm_arena_setup` | the designs in MAP SELECT: called for each update of the page between its buttons and its texts (`func_005CD270` called at `003E2B34`), takes a step to the next map back while there are designs left, loads the design and puts its name where the title keeps the map's (`0x00F2F3A0`, by the map's number) |
| `src/editor.cpp` | the editor in the game, on the photo camera (`src/camera.cpp`). The title keeps the `.ngp` of a map in memory in one piece and as it is in the file, so a change is written there word by word (`arena_map::Live`). Collision, pick-ups and start places are read when a match loads: therefore the restart, done through the title's own pause menu |
| `launcher/map_plan.cpp` | draws a map without the game: the ground, every thing from above and from the side, into `build\plans` (made at the first look at a map, about 80 MB for all eight; made of the player's own files, never share them). The format of the shapes is at its top |
| `launcher/ui/mapedit.js` | the page; `arena_places` in `launcher/backend.cpp` hands it the places |
| `tools/arena_map.py` | the same from the command line, into a mod; the file formats are written down at its top |

A file that a mod replaces is left alone. The changed copies are maps of the game: never share or commit them.

| Map | Objects that can be moved |
|---|---|
| Sunsprings 523, park 181, rooftops 128, city 239, canals 257, chase 84, times 480, arena 91 | 144 to 255 pick-ups, 20 to 36 player's and 17 to 21 opponents' starts a map |

## Tested

In the game, one player's challenge matches, 2026-12-26 (second PC):

- By the owner by hand: a design with moved things, played: everything worked.
- Scripted, looked at with the photo camera: one moved thing each in seven maps (all but Sunsprings) stands in its new place, and the old
  place is empty. A fence in Diablo Pass was seen only when put above the road: on the road the opponents had most likely smashed it.
- Stadium: restart, quit and a second match, and a match kept as a replay and opened from its file (it loaded the changed map and ran to its end).
- A changed map is made in 0.6 to 1 s, once for each design.
- Designs by name in MAP SELECT (scripts): stepping both ways; two different designs of Sunsprings one after the other in one session; a design and then the
  plain map, whose name is right again; back to the main menu.
- The editor (scripts, Sunsprings): a building taken, carried, put on the ground, saved, the match started again by itself, the building there and the design opened again
  in the editor. With a pretend controller: turning, undo, back to the map's own place, a pick-up of another kind, a start place, the question before leaving
  without saving, leaving. From the F1 menu too. Black Rock Stadium at 1440p and Diablo Pass at 21:9: take, carry, leave without saving, the match goes on.
- In Diablo Pass the thing taken was not to be seen, only its mark: most likely smashed before the editor was opened. Not looked into.

Tests without the game: `tools/dev/arena_map_test.py`, `arena_points_test.py`, `arena_same_test.py` (C++ against Python, all eight maps),
`launcher/tests/test_mapedit.js`, `launcher/tests/run_tests.py`.

## Good to know

- Most things that can be moved are things that break: a car drives through them.
- A vehicle starts facing the first neighbour of its start point. Which of the player's starts a match takes changes from match to match.
- Things of other kinds of matches (202 in Sunsprings, 34 in park, 201 in city, 156 in times, 66 in arena) are never drawn in a challenge. The page leaves
  them out; their numbers stay counted, so the ids of the others do not depend on it.
- A moved thing is drawn only if every sphere over it in the scene tree still holds it and the distances of its versions reach the new place: `move()` widens
  both, up to the root. If a thing is gone from its old place and not at the new one, look for a node type that `holder()` does not know.
- When the same lines come to make another file, raise the number in `changed_map` (src/arena.cpp), or copies made before are used again.

## Not known, not there

- The editor: not tried with a real controller, nor used by the owner yet.
- Not tried: the story with a design, a real download of a design from somebody else, several matches in a row by hand.

- What stands beside an object (trees, poles, bushes) is an object of its own or part of the ground and stays.
- The opponents' ways do not change with the map. `.fpt`, `.gps`, `.rpp` in `pts/`; start places of kind 3 (and 6 in city).
- The height of a dragged thing follows the nearest way points, not the ground itself.

## Later

1. More objects than the map has (copies). 2. New maps, only from the game's own objects.
