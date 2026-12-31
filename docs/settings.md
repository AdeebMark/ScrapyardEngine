# Run-time settings

> The same names can be put in `settings.ini` beside the exe (`build\settings.ini`), one `NAME=value` a line, `#` for a comment. A variable set in the environment wins over the file, and `run_uk.bat` sets some itself.
>
> Environment variables read by the game. `tools\dev\run_uk.bat` already sets the working defaults; set one of these first only to change something.

## Playing

| Setting | Default in `run_uk.bat` | What it does |
|---|---|---|
| `GCM_SEMA_ACQUIRE` | `1` | Waits for the SPU post-processing each frame, which draws the 3D menu background. `0` is a faster mode with a black background. |
| `TM_JQ_WORKERS` / `TM_JQ_EXTRA` | `6` / `6` | SPU job threads (12 in total, measured best on a 16-thread CPU). Fewer cores: try `4` / `0`. |
| `TM_EDGE_OWN` | `1` | The geometry job sorts out triangles that cannot be seen with our own code (`src/compat/spu_edge.h`), eight at a time, with the same result bit for bit. `0` = the title's lifted code. |
| `PS3_BORDERLESS` | `1` | Starts full screen without a window frame; `0` = in a window. `F11` or `Alt`+`Enter` switches while playing. |
| `RSX_RENDER_SCALE` | `1` | Resolution the game is drawn in: `1` = 1280x720 as on the PS3, `2` = 2560x1440, `3` = 3840x2160. It is then fitted to the window or screen, so `2` also suits a 1920x1080 screen. Costs graphics card time and memory, hardly any processor time: on an RTX 4060 Ti `2` is as fast as `1` on most maps, but the snow in Metro Square fell to 30-43 fps. |
| `RSX_FSR` | on | AMD FSR 1: a sharper picture when it is shown larger than it was drawn (`RSX_RENDER_SCALE`). `0` = plain stretch. `F9` switches while playing. |
| `PS3_WINDOW` | `1280x720` | Size of the window when borderless is off, e.g. `1920x1080`. The picture is scaled into it. |
| `TM_SOUND_MUSIC`, `TM_SOUND_EFFECTS`, `TM_SOUND_VOICES` | `100` | Volumes in percent. These and the next three were in the game's own OPTIONS, which has no CONTROLS, DISPLAY and AUDIO any more. A setting that was never made takes over what the save says; what is changed on the pause page becomes the setting. |
| `TM_SOUND_FORMAT` | `3` | What the game mixes its sound for: `0` stereo speakers, `1` headphones, `2` Dolby Pro Logic II, `3` 5.1. |
| `TM_SUBTITLES` | `0` | `1` = subtitles. |
| `TM_HUD_RADAR` | `0` | How the map in a match looks: `0` close, `1` partial, `2` medium, `3` full, `4` a large map over the picture. `TM_HUD_MAP=0` hides it. |
| `PS3_SCREEN` | Windows chooses | The connected screen the game opens on. The launcher (Graphics, Display) and the game's menu (F1, DISPLAY) write its name, such as `GSM5B09-5-2a3f1c-0-UID4352`; the log names it (`[window] opens on screen ...`). A screen that is not connected is passed over. |
| `TM_LAUNCHER_LANG` | as Windows | Language of the launcher: `en`, `ar`, `fr`, `es`, `de` or `tr`. |
| `TM_RENDERER` | `directx`, on Linux `vulkan` | `vulkan` = the picture is drawn with Vulkan 1.3 instead of Direct3D 12 ([vulkan.md](vulkan.md)). From the next start. Without a card that can, DirectX is used and the log and F1 say why. |
| `VK12_CHECK` | off | Vulkan, for tests: `1` = Khronos' validation layer looks at every call, `2` = also at the synchronisation. Needs the Vulkan SDK (`VK_ADD_LAYER_PATH`). `VK12_DUMP=<folder>` writes every shader's text and its SPIR-V. |
| `LD_GPU` | fastest | Part of a graphics card's name (`4060`, `Radeon`) to use that card. |
| `RSX_SHOW_FPS` | off | The performance display. `1` = frames a second; `2` = also the slowest 1 % (of the last half minute, without the loading before a match), a graph of the last frames, processor, graphics card and memory. `F10` goes through off, 1 and 2 while playing. |
| `RSX_PERF_CORNER` | `tl` | Its corner: `tl`, `tr`, `bl` or `br`. |
| `RSX_VSYNC` | `off` | `off` = a frame is shown as soon as it is ready, whole pictures only. `on` = with the screen's step. `half` = with every second step. `vrr` = the screen follows the game (G-Sync, FreeSync); a screen without it shows torn pictures. |
| `RSX_FPS_LIMIT` | off | At most this many frames a second (20 or more), on top of `TM_FPS`; `TM_FPS` alone is enough. With `vrr` the game stays a little under the screen's rate by itself, so that no picture comes before the screen is ready: 59 at 60 Hz, 137 at 144, 222 at 240. |
| `RSX_REFLEX` | `0` | NVIDIA Reflex on GeForce cards: `1` = each frame starts as late as it can, `2` = also keeps the card's clock up. Other cards: moves the wait of `RSX_FPS_LIMIT` to the start of the frame. `RSX_REFLEX_LOG=1` logs the delay. |
| `PAD_KEYS` | see README | New keys: `cross=K;square=SHIFT+X`. Actions: `up down left right cross circle square triangle l1 r1 l2 r2 l3 r3 start select lup ldown lleft lright rup rdown rleft rright`. Keys: `A`-`Z`, `0`-`9`, `SPACE SHIFT CTRL ENTER TAB UP DOWN LEFT RIGHT BACK CAPS INS DEL HOME END PGUP PGDN NUM0`-`NUM9`, `NONE`. On-screen prompts follow. |
| `PAD_BUTTONS` | as printed | New controller buttons, PS3 name first: `cross=B;circle=A`. Buttons: `A B X Y LB RB LT RT LS RS START BACK UP DOWN LEFT RIGHT`. The on-screen symbols follow. |
| `PAD_PLAYERS` | `shared` | Who plays with what, for split screen on one PC. `shared` = keyboard and controller are the same player (the one used last). `keyboard1` = keyboard is player 1, controller player 2. `keyboard2` = the reverse. |
| `PAD_VIBRATION` | `100` | Strength of the vibration in percent, `0` = off, up to `200`. |
| `PAD_DEADZONE_LEFT`, `PAD_DEADZONE_RIGHT` | `0` | Middle of a stick that does nothing, in percent. The game has a dead zone of its own (29%), so `0` is right for a healthy stick; raise it if the car steers by itself. `fine` = the smallest movement already counts. |
| `PAD_STICK_CURVE` | `1.0` | Over 1 = finer near the middle, under 1 = quicker. |
| `PAD_SENS_RIGHT`, `PAD_INVERT_RIGHT_Y` | `100`, `0` | Speed of the right stick in percent; `1` = up and down swapped. |
| `PAD_TRIGGER` | `30` | How far L2/R2 must be pulled to count (0-254). |
| `PAD_DASH` | `1` | The turbo dash (a flick of the controller on the PS3): push the left stick forward twice, quickly. A controller read directly that has a motion sensor is flicked as on the PS3. `0` = only the real flick. |
| `PAD_LIGHT_BAR` | `1` | DualShock 4 / DualSense: the light shows the player's colour. `0` = left alone. |
| `PAD_TOUCH` | off | `select` = pressing the touch pad is SELECT. |
| `PAD_TWINS` | `1` | One controller that Windows shows twice (Steam, DS4Windows) plays once. `0` = off. |
| `RSX_FSR_SHARPNESS` | `0.2` | FSR sharpening: `0` = strongest, `2` = soft. |
| `RSX_ZPASS` | on | The graphics card counts how much of the sun or a lamp can be seen, and its lens flare is as strong as that, as on the PS3. `0` = always fully seen: white discs, through mountains too. `RSX_ZPASS_LOG=1` writes the counts to the log. |
| `TM_ARENA` | off | Name of an arena made in the launcher (Arena): `arenas\<name>.arena` beside the exe. Light, sky and rules of a map; for challenge matches, never in the story (since 2026-12-27). Also moved objects, pick-ups and start places of one map (`docs/my-arena.md`). `TM_TUNE_LIST=<file>` writes all the numbers that can be changed into a file, each with its address. |
| `TM_ARENA_LIST` | on | The player's designs of one map stand in the game's own MAP SELECT (challenge, one player), each under its name, after the map they belong to. The design of `TM_ARENA` comes first, then the map as it is, then the others by name. `=0`: only `TM_ARENA`. `drive_match.py` sets 0. |
| `TM_MOOD` | off | Time of day and weather for every match: `Night`, `Sunset`, `Thick fog`, `Winter morning`, `Blood moon`, `Toxic`, or `random` (another one each match). A design with a look of its own comes first |
| `TM_CHEATS` | off | Cheats for the players of this PC, `name\|name`: `health` (no damage), `damage` (killer weapons: the first hit destroys), `ammo` (never runs out), `guns` (mega guns: about four times the damage), `turbo` (always full), `special` (loaded again at once). The opponents get none of it; off in a match over a network. The launcher's Cheats page writes this. `TM_CHEATS_LOG=1` lists the vehicles. |
| `TM_WIDE` | off | The view of a match in another shape: `auto` = the window's, `21:9`, `32:9`, or a number such as `2.389`. As high as before and wider to the sides; the menus, the films and split screen stay 16:9. Needs the effects on the graphics card (`TM_GPU_POSTFX`, on by default). |
| `TM_FOV` | `100` | How much of the world the camera sees, in percent (60-160). |
| `TM_HUD` | on | `0` = nothing over the picture in a match. |
| `TM_HUD_MAP`, `_HEALTH`, `_WEAPONS`, `_SCORES`, `_AIM`, `_NAMES`, `_MESSAGES` | on | `0` hides that part of the HUD: map, health and turbo, weapons, scores (opponents left, clock, energy), crosshair and hit marks, the opponents' names and arrows with the marks on pick-ups, messages. |
| `TM_HUD_BUTTONS` | on | `0` = no button names on the weapons (the menus keep theirs). Needs `TM_KEY_PROMPTS` on. |
| `TM_HUD_SIZE`, `TM_HUD_ALPHA`, `TM_HUD_EDGE` | `100`, `100`, `0` | Size (50-150) and opacity (10-100) of the HUD in percent, and how far it moves inwards from the edges (0 to 25, percent of the picture's width). Size and distance: only with one view on the screen, not for names, messages and the crosshair. The opacity holds for the 3D gauges too. |
| `TM_CROSSHAIR` | not set | Another crosshair than the game's own: the name of a ready-made one (`Cross`, `Dot`, `Circle and cross` ...; list in `src/crosshair_draw.h`) or of a file `build\crosshairs\<name>.crosshair` (one line, `SYX1:...`; made on the launcher's page HUD: change, draw, use a picture, share as text). Also F1, page CROSSHAIR. Only with one player's view on the screen, and only instead of the common ring; weapons with a crosshair of another kind keep theirs. |
| `TM_CROSSHAIR_SIZE` | `100` | Its size in percent, 50 to 300. |
| `TM_CROSSHAIR_TEST` | off | `1` = draws both, ours over the game's own, to compare their places. |
| `F2` (key) | | Hides and shows the HUD of a match, until the game ends. |
| `TM_RECORDS` | on | Won story events are kept in `records.txt` beside the exe, and the place among them is shown on the results screen where the online rank was. Challenge matches of one player are kept there too: map, won or lost, kills, deaths, time. The launcher's Saves page shows both. `0` = off. |
| `TM_FILM` | off | `1` = every match is filmed, picture and sound, into `replays\last.mp4` beside the exe (H.264, 60 pictures a second, at most 1080 rows; needs an encoder in the graphics card or Windows); F4 on the results screen plays it. The next match takes its place. Costs up to a quarter of the frames (measured: 84 to 62 at 1440p on an RTX 4060 Ti). Until 2026-12-31 it was on with `TM_REPLAY`. |
| `TM_REPLAY` | on | A challenge match of one player is recorded for the 3D replay: F3 (triangle on a controller) on the results screen starts the same match again with the same vehicles and plays the recording in it. While it runs: Space pause, C / V next / previous vehicle, F free camera (W A S D, Q E, mouse), 1 / 2 slower / faster (0.25 to 4 times), Esc end; controller: cross, R1 / L1, triangle, left / right, circle. `0` = off, but only from the environment: in `settings.ini` it is passed over, because up to 0.3.0 it was the switch of the films there. |
| `TM_REPLAY_SAVE` | on | Keeps every recorded challenge match as a file of its own, `replays\matches\<time> <map> <result>.syreplay` (~0.6 MB a minute with 7 vehicles; format: `src/replay_file.cpp`). It holds movements, shots and choices, nothing of the game and no names. `0` = off; F3 still works until the next match. |
| `TM_TROPHY_NOTE` | 1 | The message in the game when a trophy is unlocked: `1` with a sound, `2` without, `0` none. F1, page GAME, and the launcher's page Trophies. The set comes from your own `PS3_GAME\TROPDIR`, what is unlocked stands in `gamedata\trophies`. None is given with cheats, with a mod that changes numbers, by the rules of an arena design, or in a replay. |
| `TM_TEST_TROPHY` | off | For tests: `<id>[,<id>..]` are unlocked 20 s after the start. Only with `PS3_GAMEDATA_ROOT` set to a copy. |
| `TM_BENCH` | off | The benchmark: a file for its numbers. The game plays the three recorded matches of `data/bench` (inside the exe), measures every frame, writes the file and ends; Esc stops it. The launcher sets it for one start (Performance, Benchmark), together with no limit, no film, no cheats, mods or designs; `settings.ini` is not touched. `TM_BENCH_FILES=<replay>;<replay>`: other recordings, for tests. |
| `TM_TEST_CRASH` | off | For tests of the reports the launcher makes by itself: `crash:<s>`, `abort:<s>` or `end:<s>` (the process just ends) after that many seconds. |
| `TM_REPLAY_KEEP` | 10 | How many of them stay; after a new one is saved the oldest are deleted. `0` = all. `replays\kept` is never touched. |
| `TM_EDIT_MAP` | off | A map's short name (`suburbs`, `park`, `rooftops`, `city`, `canals`, `chase`, `times`, `arena`): the game goes to a match on it by itself and opens the map editor, with the design of `TM_ARENA`. The launcher sets it (Arenas, "Edit in the game"). |
| `TM_REPLAY_OPEN` | off | A replay file (whole path, or inside `replays`): the game goes through the menus by itself and plays it. The launcher sets it (Replays, Watch). |
| `TM_TEXPAGE_FIX` | on | Corrects the title's pager of detailed textures, which at high frame rates could write over the map's own textures (pink or purple ground). `0` = as the title does. |
| `PS3_NP_ONLINE_ID` | `Player` | The name other players see: 3 to 16 letters, digits, `-`, `_`, a letter first. The launcher sets it (Online): any name without an account, the account's name when signed in and playing online. |
| `TM_ONLINE`, `TM_ONLINE_SERVER` | on | `0` = off. `host[:port]` (standard port 36110; left out = our own server): LAN GAMES in the menu shows the games on that server instead of those in the PC's own network. The server only introduces the players; matches run directly between them. Only the same version of Scrapyard Engine gets in. |
| `PS3_NET_LAN` | off | What the two above set: the server's address for the players' network (`src/net/players_net.h`). `PS3_NET_DOOR=0` leaves the router alone, `PS3_NET_LOG=1` logs the connections. With it `TM_RATE_FIX` is always on. In every network game cheats, the rules of an Arena design and the numbers of mods are off. |
| `PS3_NET_RELAY` | on | Two players who find no direct way, also not through the room's host, play through the server (both need this version). `0` = never; tests: `only` = always, `deaf` = the other ways are tried in vain |
| `TM_ONLINE_GO` | off | Where the game goes by itself with `PS3_NET_LAN`: `quick` (a random match), `host` (a room of one's own), `join:10.77.x.y` (the room of the player with this address). The launcher sets it (Online). |
| `PS3_NET_TICKET` | off | Proves to the room server that the name belongs to the player's account. The launcher sets it for one start; it is never kept in a file. |
| `TM_ONLINE_PEOPLE` | on | `0` = no places and pings of the other players in a room and in LAN GAMES |
| `TM_VOICE` | `ptt` | Voice chat in the rooms and matches of `PS3_NET_LAN`: `ptt` (speak while the key is held), `open` (the microphone is always on, quiet sounds are left out), `off` (neither speak nor hear). Launcher: Controls; in the game F1 > CONTROLS |
| `TM_VOICE_KEY` | `V` | The key to speak: a letter, a digit, a key name as in `TM_KEYS`, `MOUSE3` to `MOUSE5`, or `NONE` |
| `TM_VOICE_VOLUME` | `100` | How loud the others are, in percent |
| `TM_CHAT_KEY` | `T` | Opens the line to write to the others, in the room and in the match. `NONE` = no key |
| `TM_VOICE_TEST`, `TM_CHAT_TEST`, `TM_GO_ALONE` | off | For tests: `tone` = a tone instead of the microphone (`tone,key`: by turns with quiet noise, treated as a microphone, so the key and the mode count); a file whose first line is sent (and lines are logged); after how many seconds alone Quick play looks again |
| `TM_ONLINE_ACCOUNTS` | our server | `host:port:certificate` (SHA-256): another account service for the places in a room, for tests |
| `TM_PING` | off | `1`: no game and no window, measures the way to players (the launcher uses it, see `src/online_people.cpp`) |
| `TM_ONLINE_LINKS` | on | A setting of the launcher: links `scrapyard://join/<name>` open it (this Windows user only, once online play is on) |
| `PS3_HDD1_ROOT` | the game folder | Where the game keeps its file cache (`cache\`, about 2 GB). A second copy running on the same PC gets one of its own, `cache_copy_2`. A damaged cache is made anew at the next start. |
| `TM_NET_POS`, `TM_NET_MEET` | off | Tests of network games: a file that gets every vehicle's place and health ten times a second; a file that, when it appears, puts this player (while driving) behind the other one. |
| `TM_WORLD_LOG` | off | Testing the 3D replay: a file that gets every shot, every wreck and how far each vehicle was from its recorded place. |
| `F4` (key) | | On the results screen: watch the match again (also SELECT, or a click). Space pause, left / right 5 s, up / down next / last wreck, Q / E slower / faster, S keep a copy, Esc close. Controller: cross, left / right, up / down, L1 / R1, square, circle. |
| `F5` (key) | | Photo mode in a match of one player: the match stands still and the camera flies. W A S D, E / Q up and down, mouse or arrows turn, Z / X zoom, Shift faster, Ctrl slower, Enter or P takes a picture (`pictures\` beside the exe). Controller: sticks, L1 / R1, L2 / R2, cross = picture, circle = end. A line on the picture names these for the device in use; it is never in the saved picture. |
| `F12` (key) | | The map editor in a challenge match of one player (`docs/my-arena.md`). Fly as in photo mode. Click or Space takes a thing and puts it down, R / T turn it (a pick-up: another kind), 1 / 2 nearer and farther, G on the ground, Del as the map has it, U undo, Tab things / pick-ups / start places, Enter saves and starts the match again, Esc leaves. Controller (open it from the menu, L3 + R3): cross, d-pad, square, select, L1, R1, triangle, circle |
| `TM_MODS` | off | Mods in use, `name\|name`: folders in `mods\` beside the exe, the first wins. `files\<path under USRDIR>` takes the place of a game file, `balance.csv` (NAME,VALUE) sets numbers of the game, `textures\<name>.dds` takes the place of a texture (names and format as in `hd\pack`; works without the pack, `F7` switches both). The launcher's Mods page writes this. |
| `TM_UPDATE_CHECK` | on | Launcher only: look for a new version when it starts. Does nothing while `launcher/version.h` has no address. |
| `TM_UPSCALER` | off | `dlss` = NVIDIA DLSS (GeForce RTX), `fsr` = AMD FSR, `xess` = Intel XeSS (both for every card): smoother edges, or a smaller scene enlarged. Needs the maker's files first: `python tools\setup_game.py --build-only --dlss` (or `--fsr`, `--xess`), or the launcher (Graphics). With Vulkan too; files fetched before 29 December 2026 lack its part: fetch them again. `F6` switches it while playing (the size of the scene stays). In split screen the smaller scene is used, the upscaler itself is not. If it cannot run, the picture says why; if the game stopped while it made its first pictures, it stays off at the next start until `F6`. |
| `TM_UPSCALE` | `native` | With `TM_UPSCALER`: `native` = the scene at full size; `quality` = with `RSX_RENDER_SCALE=3`, the scene in 1440p; `performance` = with `RSX_RENDER_SCALE=2` or `3`, the scene in 720p. A step that does not exist at a resolution means `native`. |
| `TM_HDR` | `auto` | `auto` = the picture is HDR10 while HDR is switched on in Windows for the screen the window is on (Windows key + Alt + B, also while playing); otherwise as always. `off` = never. Menus and HUD stay at the brightness of white; fire, lamps and sun go beyond it. Split screen is shown without the extra light. |
| `TM_HDR_WHITE` | `200` | How bright white is, in nits (80 to 400). |
| `TM_HDR_HIGHLIGHTS` | `100` | How far bright light goes beyond white, in percent (0 to 200). |
| `TM_HDR_PEAK` | the screen's own | The brightest the screen can show, in nits (200 to 4000). |
| `TM_DLSS` | off | The older name, DLSS only: `native`, `quality`, `performance`. `TM_UPSCALER` goes before it. |
| `TM_GAME_MENU` | on | The settings menu in the game: `F1`, or both sticks pressed together (L3 + R3). It says for every option whether it works at once or needs a restart, and can restart or close the game. `0` = none. |
| `TM_MENU_OPACITY` | 90 | How solid that menu is, in percent (25 to 100). |
| `TM_MENU_SIZE` | 100 | Its size in percent (75 to 150). |
| `TM_MENU_FULL` | off | `1` = the menu fills the screen. |
| `LD_SHOW_AT_FLIP` | on | A finished frame is shown when the game flips. `0` = as before (at high rates frames were shown in pairs, which made the 1% low poor). |
| `TM_HD` | off | `1` = the HD textures in `hd\pack`, made on this PC by `tools\hd\setup_hd.py` or the launcher (Graphics). `F7` switches while playing. |
| `TM_UNLOCK_ALL` | off | `1` = every vehicle, sidearm and special weapon can be chosen (European version only). Nothing of it goes into the save: without it the locks are back. |
| `TM_DLC` | on | The extra content that is locked on the disc: the vehicle Axel and the eight extra paint packs, and our own vehicles Trapper, Spectre, Crazy 8, Brimstone and Manslaughter (European version only), and what is added later. `0` = locked. Also in the settings menu (`F1`) and the launcher; open the vehicle page again to see a change. Nothing of it goes into the save. |
| `TM_EXTRAS_OFF` | none | Parts of the extra content that are off while the rest is on, with `\|` between: `trapper`, `spectre`, `crazy8`, `brimston`, `manslaug`, `axel`, `paints`. Such a vehicle is not in vehicle select and no opponent drives it; brought by another player online or by a replay it is still seen. Read at the start; the launcher sets it (Extras, Vehicles). |
| `TM_SHOT_LOG` | - | For tests: a file that gets every shot of a match, and where the red monkeys split and end. The second copy of a LAN test writes `<file>.2`. |
| `TM_OPPONENT_CAR` | - | For tests: all but the first player drive this vehicle (`916` = Trapper, `920` = Spectre, `906` = Crazy 8, `922` = Brimstone, `923` = Manslaughter), or several in turn (`920,921` = Spectre and Axel). Without it opponents get it by chance, as any other. `924` = Talon: they only hover, the title's opponents cannot fly. |
| `TM_OUR_XFX` | on | `0`: our vehicles load their own `.xfx` in the middle of a match, as before 2026-12-30 (freezes with Axel among the opponents). For tests. |
| `TM_HIGH_PERF` | off | `1` = Windows gives the game the fast graphics card, and the NVIDIA driver keeps that card at full speed for it. `2` = also the Windows power plan High performance while the game runs. `0` puts back what was there before (kept in `high_perf.ini` beside the exe). No administrator rights needed. |
| `TM_SKIP_INTRO` | `1` | Skips the legal screens at boot. |
| `SPURS_IDLE_PROBE` / `PS3RECOMP_SPURS_STORE_WAKE` | `0` / `1` | The sound mix starts when the game asks for it. |
| `SPURS_PM_PRIO` | `1` | Windows priority of the sound mix's thread (`0` = normal). |
| `TM_PFX_CAPTURE` | off | Developer tool: a folder; creating the file `go` in it records one post-processing pass (docs/postfx.md). |
| `TM_JQ_PRIO` | `1` | The jobs the game's main thread waits for go first (about 2% shorter frames in a fight). `0` = plain order; `ab` = both in turn, with the frame times in the log. |
| `TM_JQ_WAKE1` | `1` | A pushed job wakes one worker thread, which wakes the next one if there is more to do. `0` = every push wakes all of them; `ab` = both in turn. |
| `TM_JQ_CIRCLE_MS` | `4` | When the game waits for its geometry jobs, they wait for the drawing and the drawing waits for the game, the drawing gets its commands after this many milliseconds. `0` = never: a match can then stand still for 30 s, above all with few job threads. |
| `TM_JQ_SYNC_NB` | `1` | The game's main thread goes on while its jobs reach a sync point instead of waiting there. `0` = wait; `ab` = both in turn. |
| `TM_SWEEP` | `1` | Boxes come into the physics with our own faster code, same result (`src/sweep.cpp`). `0` = the title's way; `check` = both for every box, compared, with a count in the log. |
| `TM_NOSLEEP` | on | Leaves out two short sleeps of the game's main thread. `0` = off; `ab` = both in turn. |
| `TM_SOUND_CORE` | on with 4+ cores | One processor core only for the sound mix; the SPU job threads use the others. `0` = off. |
| `TM_TIMER_KEEP` | on | Keeps the 1 ms timer when the window is covered or minimized. `0` = Windows decides (loading can take four times as long). |
| `AUDIO_HOLD` | on | The game may hand over a sound block late: the output waits for it as long as the sound card still has enough. `0` = off. |
| `SOUND_FIRST` | on | The threads between the game's sound code and the sound card run before the others. `0` = off. |
| `TM_SOUND_WAKE` | on | The sound driver goes on as soon as the mix is done, not at its next 1 ms check. `0` = off. |
| `TM_SOUND_AHEAD` | on | Music, voices and other sound streams are read ahead into Windows' file cache as soon as the game opens them (`src/read_ahead.cpp`): a slow or busy disk holds up neither the sound nor the game. `0` = off. |
| `TM_DISK_SLOW=<ms>` | off | A test: every read of a sound stream takes so much longer, except of what was read ahead. |
| `LV2_TIMER_EXACT` | on | The game's timers fire at the exact time. `0` = rounded to Windows' own steps. |
| `TM_JOIN_TASK2` | on | The physics waits for its SPU tasks and cleans up after each match, as on the PS3. `0` = old. |
| `PS3_VSCR_NJ` | on | Vector maths treats tiny numbers as zero, as the PS3 does. `0` = old. |
| `TM_MIX_THREADS` | `4` from 12 logical processors, `3` from 6, `2` from 4, else `1` | The sound mix's voices are shared out among that many threads (`src/sound_mix.c`): no gaps in the sound when the processor is busy. `1` = one thread, as the title has it. |
| `TM_MIX_WHEN` | `0` from 12 logical processors, else `8` | The helpers for the sound come only when a mix has taken longer than this many ms (it has 10.7), and stay 10 s. `0` = always. |
| `TM_MIX_CHECK=<n>` | off | A test: every n-th mix is also done in turn and compared. |
| `SPU_LLAR_SLEEP` | on | SPU threads that wait for a lock sleep until somebody writes to it, instead of asking again and again. On few cores the physics stood still for up to 0.1 s without it. `0` = off. |
| `AUDIO_WAV=<file>` | off | Write the final sound mix as raw 32-bit float, stereo, 48 kHz. |
| `SPU_FLOAT_RZ` | `1` | Native SPU float math, bit-identical to the exact emulation. `0` is the old exact path; it needs a build with `TM_SPU_FAST=OFF`. |
| `TM_NO_MLAA` | `0` | `1` turns antialiasing off (rougher edges). |
| `TM_GPU_MLAA` | on | The antialiasing runs on the graphics card and looks the same as the game's own. `0` = the game's own, on the processor (slower). |
| `TM_GPU_POSTFX` | on | The picture effects (occlusion, motion blur, bloom, colours) run on the graphics card. `0` = as the game does it, on the processor (much slower). |
| `LD_POSTFX_DIRECT` | on | Keeps the picture's layers on the card for those effects. `0` = through main memory (a little slower). |
| `LD_SMOOTH_BLUR` | on | Motion blur with up to four times the samples in fast turns, so edges no longer show as copies. `0` = the title's own 8 samples, as on the PS3. |
| `TM_PS3_BLUR` | 0 | `1` = motion blur as long as on the PS3 at every frame rate. The title smears along the way of one frame, so at 60 fps it is half as long. F1 (PICTURE) and the launcher (Graphics) have it. Only with `TM_GPU_POSTFX`. |
| `TM_DRAW_DISTANCE` | 2 | How much further away trees, poles, houses and the like stay visible (European version only). `1` = as on the PS3, where many appear suddenly in front of the car; up to `8`, which draws more. |
| `LD_DRAW_MEMO` | on | The drawing thread keeps what it worked out for a draw until something changes. `0` = work everything out again for every draw (slower). |
| `TM_OVERSCAN` | `0` | `1` brings back the black border the game leaves around the picture for old TVs. Without it there is none, whatever the save says; the option for it in the game's DISPLAY page is switched off, like the brightness. |
| `TM_FPS` | no limit | Unset or `0` = as many frames as this PC can draw (European version only). `30` = the game's own pacing, as on the PS3; `60` = its own pacing at 60; any other number = at most that many. The game runs at the same speed with all of them. The US build always runs at 30. |
| `TM_CATCHUP` | on | With `TM_FPS=60`: a frame that came late is made up for by the next one. `0` = off. |
| `TM_RATE_FIX` | on | At any rate but 30: weapons fire as often, jumps go as high, the shield lasts as long, the dash goes as far, and the menus, vehicle select and smoothed movements (the camera too) take as long as at 30 (`tools/rate_places_uk.txt`, and `tools/rate_places_calypso_uk.txt` after Simon SAR and Calypso). At every rate, 30 too: uneven frames are evened out for everything that moves (vehicles, shots, helicopter, effects, cameras), and the sum stays the real time. `0` = off. |
| `TM_RATE_CAL` | on | `0` = without the places of `tools/rate_places_calypso_uk.txt`, to compare; ours stay. Not in LAN mode. |
| `TM_PACE` | on | Releases each frame when its time is up instead of at the next late vblank. `0` = off. |
| `GCM_PRESENT_SNAPSHOT` | on | Shows every frame the game finishes. `0` = only when the renderer has caught up (drops frames in heavy fights). Needs `GCM_SEMA_ACQUIRE=1`. |
| `GCM_LATE_FLIP` | on | Also shows the frames whose "show me" command found no room in the command buffer. `0` = they are skipped. |
| `GCM_TITLE_RECYCLE` | `0` | `1` lets the runtime rewind the game's command buffer when it looks full (the picture could stop for 5 s). |
| `LD_SUBMIT_DRAWS` | `700`, on Linux `50` | Gives the graphics card its work every that many draws instead of once at the end of the frame. `0` = at the end. |
| `LD_FRAMES` | `2`, with less than 8 GB of memory `1` | `2` = one more frame may be under way: showing a frame waits for the one before it instead of for its own. Uses a second set of buffers (about 0.6 GB of memory). `1` = off. |
| `LD_DIRECT_DRAW` | on | Writes ordinary draws straight to the graphics card's memory, with helper threads reading the vertices. `0` = the old way through a copy. |
| `LD_FETCH_THREADS` | `2` | Number of those helper threads. `0` = none. |
| `LD_DIRECT_MORE` | on | Draws made of quads and draws without an index list go that way too. `0` = only the others. |
| `LD_POOL_SPIN` | `3000`, below 12 logical processors `100` | Turns a helper thread looks for new work before it sleeps. |
| `LD_GEOM_STORE=<MB>` | `128` | Converted geometry is kept instead of being made anew for every draw: that much memory for each frame under way (`LD_FRAMES`). `0` = off. |
| `LD_DIRECT_VERIFY`, `LD_GEOM_STATS` | off | For testing, slow: `1` compares every vertex written the direct way, and every one a draw gets from the store, with a fresh conversion / counts how much of the geometry stays the same from frame to frame, and what the store saves. |
| `PS3_BUSY_AFFINITY` | set by the game | The processors (hex mask) the game's main thread and the drawing thread may use: all but the core of the sound mix, from six cores up. |
| `PS3_USLEEP_WAIT_US` | `60` | The title's sleeps from that many microseconds up to 1 ms wait on a timer instead of keeping a processor busy. `0` = busy. |
| `LD_HANDOVER` | `1` | Passes the picture between drawing and post-processing on helper threads. `0` = on the drawing thread. |
| `LD_READ_AHEAD` | on | Copies finished pictures back from the card before they are asked for. `0` = off. |
| `LD_TEX_FULLHASH` | off | `1` checks every texture in full for changes each frame (slower); normally a sample is checked, and the whole every 8 frames. |
| `LD_TEX_CHECK` | on | That whole check every 8 frames is done by a thread of its own, the drawing thread only looks at its answer. `0` = on the drawing thread. |
| `LD_TEX_KEEP` | `60` | Seconds a texture that is no longer drawn stays in the card's memory (at most 120). `0` = for ever, as before 2026-12-27: the memory then grew with every match. |
| `PPU_LWCOND_WAKE` | on | A signal between the game's threads wakes the waiting one at once. `0` = it wakes on a timer (1-2 ms), which stalls the start of a match. |
| `LD_ASYNC_PS` | on | Prepares new shaders in the background; what uses them appears a few frames late, once. `0` = off. |
| `TM_PREPARE` | off | `1` = make every known shader now, without a window, and end (the launcher's Prepare button). `check` = only say whether that is needed. |
| `TM_SHADER_LIST` | (inside the exe) | Another list of shaders to prepare, see `tools/shader_list.py`. |
| `LD_SHADER_PRELOAD` | on | Reads the saved shaders into memory at the start instead of during play. `0` = off. |
| `LD_READY` | on | Makes the pipelines met in earlier sessions again in the background as soon as the title draws, so that a match finds them ready (`ready.rec` in the shader folder, for one build of the game). `0` = off. |
| `LD_SRGB` | on | Gamma conversion on texture reads and target writes, as the PS3 GPU does. `0` = wrong colours and no cast shadows. |
| `LD_POLY_OFFSET` | on | Depth offset the game asks for in its shadow maps. `0` = off. |
| `LD_LINES` | on | Draws lines and points (loading clock, sparks, tracers). `0` = left out. |
| `LD_WIDE_LINES` | on | Gives them the width the game asks for. `0` = one pixel. |
| `PAD_KEYBOARD_LAYOUT` | `twin` | Keyboard layout listed in the README. `old` = arrows as D-pad and left stick together, `Z` `X` `A` `S` buttons. |
| `TM_KEY_PROMPTS` | auto | Button prompts on screen: auto follows the device used last. `kb` = always keyboard keys, `pad` = always controller buttons, `off` = the game untouched, `flip` = swap every 5 s (for testing). |
| `TM_MENU_MOUSE` | on | The mouse in the menus and the pause menu while the keyboard is the device in use: point to select, left click confirms (or changes a value, on its arrows, or sets a slider), right click goes back, wheel steps up and down. On most option pages the button names along the bottom can be clicked too, and so can those of messages and of the story's result screens. `0` = off, `log` = print the menu layout. |
| (text fields) | always | Where the game says KEYBOARD (name of a room, chat) a panel opens: type, `Enter` = OK, `Esc` = cancel, `Ctrl+V` pastes; its keys can be clicked, or chosen with a controller. No switch. |
| `TM_RANK_MSG` | off | `1` = show the messages about the ranking server after a story match. The server no longer exists, so they only say that it failed. |
| `TM_PAD_STYLE` | `auto` | Names of the controller buttons on screen: `auto` = by the controller connected at the start, `ps` = cross, circle, L1, R2 ..., `xbox` = A, B, X, Y, LB, RT .... Only the picture changes, not what a button does. |
| `TM_HAVOK_TRACK_FIX` | on | Sends each physics collision pair to the processor that has code for it. Turning it off brings the freezes back. |
| `TM_HAVOK_PPU_AGENT_ALT` | `0` | Fallback physics agent for pairs with no PPU code (`0` = no collision for that pair). `6` crashes matches. |

## Debugging

| Setting | What it does |
|---|---|
| `TM_GAMELOG=1` | The game's own log |
| `PS3_VERBOSE=1` | Full runtime log. Slows the game a lot; `run_uk.bat` forces it to `0`, so edit the script |
| `SPU_DUMP_MISS=<dir>` | Dumps SPU jobs that are not lifted yet (the script uses `meta\spu_miss`) |
| `SPU_JOBPROF=<secs>` | Time spent per SPU job |
| `PS3_FTRACE=<start s>:<secs>:<path>` | Frame timeline, read with `tools/dev/ftrace_frames.py` |
| `LD_TEX_ALLOC=0` | A resource of its own for every texture instead of shared heaps (slower match start) |
| `LD_UPLOAD_ROOM=0`, `LD_UPLOAD_MB=<n>` | Texture uploads: the old behaviour when the buffer is full; a smaller buffer, to try that case |
| `LD_PSO_CANON=0` | Pipelines told apart also by state they do not use (many more of them; the old way) |
| `LD_PSO_STATS=1` | Logs every new pipeline and what made it new |
| `LD_SLOWLOG=<ms>` | Logs every frame longer than this, with where the renderer spent it |
| `LD_DRAW_VERIFY=1` | Works every draw out both ways (`LD_DRAW_MEMO`) and logs any difference; slow |
| `PPU_WWATCH=<hex>` / `SPU_WWIN=<hex>[,len]` | Logs who writes an address |
| `GCM_FIFO_SLOW=1` | Feeds the graphics commands word by word again (the old path) |
| `LD_DRAWSNAP=<prefix>` | Creating `<prefix>.go` writes every draw of a frame to a text file. With `LD_DRAWSNAP_IMG=1` also each pass's picture (raw), with `LD_DRAWSNAP_VTX=<file>` the vertices and indices as they were read |
| `TM_MENU_MEMORY=0` | Without the second block of memory for the title's menu library (torn maps in GAME ROOM > SETTINGS) |
| `PAD_VIRTUAL=<file>` | A pretend controller read from a file (buttons and sticks as numbers), to test two players without one |
| `PAD_SIM=<file>` | Pretend controllers inside SDL 3, a line for each that is plugged in: `ds5`, `ds4` or `switch`, then `buttons=<XInput's bits, hex> lt= rt= lx= ly= rx= ry= touch= nose=` (format: `pad_sdl3.h` in ps3recomp); `PAD_SIM_LOG=<file>` gets what the game tells them |
| `PPU_RWATCH_ONCE=1` | With `PPU_RWATCH=<address>,<length>`: each place in the game's code that reads there, once |
| `TM_CLOCK_LOG=1` | Every 5 s: the game's own time against real time |
| `LD_RECT_CLEAR=0` | Clears the whole target instead of the area the game asks for (breaks split screen; the old way) |
| `LD_VIEWS=0` | No copies between the two halves of split screen and the whole picture (the old way) |
| `SPU_TASK_KEEP_ID=0` | Gives the number of a finished physics task to a new one at once (the old way; can freeze a match) |
| `PS3RECOMP_SPU_TASK_POOL=0` | A new thread for every SPU task instead of reused ones |
| `PS3_ICALL_SLOW=1` | The old, longer path for computed calls in the game's code |
| `TM_EXE=<exe>` | Runs another build (A/B tests) |

More tools: [tools/dev/README.md](../tools/dev/README.md).
