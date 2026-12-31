# Dev helpers

Small scripts used while bringing up the UK build. Run them from the repo root.
They read only local, gitignored files (`input/EBOOT.elf`, `meta/`) and contain
no game data.

| Script | What it does |
|---|---|
| `build_game.bat [UK\|US]` | Configure and build `build\twistedmetal.exe` (clang-cl + Ninja, VS Build Tools env). |
| `build_launcher.bat` | Build `build\ScrapyardEngine.exe`, the launcher (`launcher\`). `SCRAPYARD_LAUNCHER_DEV=<repo>\launcher\ui` makes it read its pages from there (reload with Ctrl+R) and allows the developer tools. |
| `build_runtime.bat` | Build the ps3recomp runtime in `..\ps3recomp`. Rebuild the game afterwards. `TM_JOBS=<n>` limits the compilers at a time here and in `build_game.bat`. |
| `..\setup_game.py` | From your own copy to a playable build in one go (`docs/building.md`). `--build-only` after an update. |
| `..\shader_list.py` | `show <list>`, or `add <list> <met.rec>`: put shaders met in play into the list prepared ahead (`data\shaders.spl`). |
| `xref.py` | Per-function string references and call targets for the UK ELF -> `meta/uk_xref.json`. Run once after lifting (needs `meta/functions.json`). |
| `ukdis.py <hex> [n]` | Disassemble `n` instructions at an address, or the whole function if `n` is omitted (capstone). |
| `callers.py <hex>...` | Direct `bl`/`b` callers of the given addresses, with the containing function and its strings. |
| `ea.py <hex>...` | Code that builds the given absolute addresses (`lis` + `addi`/`addic`, then load/store). |
| `delta.py`, `align.py` | The US->UK address-shift search used to build `tools/region_uk.json`. |
| `run_uk.bat` | Run the UK build with the working settings (3D background, workers, SPU_DUMP_MISS); log in `meta\run.log`. |
| `lift_spu_jobs.py` | Lift every job in `meta\spu_miss` not yet in `src\spu_gen` (then rebuild). |
| `lift_sound.py` | Lift the sound engine's SPU code in merged form (the mix must fit one SPU lane). After the ordinary lifts, then rebuild. |
| `ftrace_frames.py <trace> [frame]` | A `PS3_FTRACE` recording frame by frame, with a timeline of one frame. |
| `ftrace_seconds.py <trace>` | The same recording in 5 s steps: fps, late frames, work and waits a frame. |
| `ftrace_dips.py <trace> [s] [s]` | Frames grouped by length, with where the time went. |
| `ftrace_jobs.py <trace> [s] [s]` | Time per JobQueue job: the number to compare between two builds. |
| `ftrace_tasks.py <trace> [ms]` | The physics' tasks: how long they were on, how much of it on a processor, and each long one. |
| `ftrace_ab.py <trace>` | On/off comparison inside one recording: a switch on `=ab` (`s_ab_table` in boot_main.cpp) changes every 3 s; prints frame time, drawing thread, waits and jobs for each half. Different matches or pauses do not compare. |
| `ftrace_hitches.py <trace> [s] [s] [ms]` | Every single long frame and what the RSX thread did in it. |
| `ftrace_brb.py <trace> [s] [s]` | The sound mix in a `PS3_FTRACE` recording: mixes a second (~100 is right), gaps, run times. |
| `ftrace_audio.py <trace>` | Gaps in the sound against long frames in the same recording. |
| `sample_prof.py` | Sampling profiler for a running `twistedmetal.exe`, no PDB: hottest functions (link map), time outside the exe by system function (waits vs work), per thread; `--addr FUNC` gives an offset histogram inside one function. |
| `stack_prof.py --thread FUNC\|TID` | Call stacks of one thread of the running game: the share of time under each function, and the call tree (`--under FUNC` starts lower). For "who calls this", where `sample_prof.py` only says what runs. |
| `arena_map_test.py`, `arena_points_test.py`, `arena_same_test.py` | Tests of the map editor without the game (`docs/my-arena.md`): the files read back, nothing else changes, C++ (`arena_map_cli.cpp`) and Python do the same. |
| `wheel_check.py PID [SECONDS]` | Do the wheels of the player's vehicle go with the ground? Speed, turning of each wheel, height while somebody drives, and a judgement: rolling and standing. |
| `guest_mem.py` | Reads the memory of a running game from outside: `Guest(pid).floats(address, n)`. |
| `replay_way.py` | The ways of the vehicles out of a `.syreplay` file. |
| `car_model.py info\|obj\|make\|sharp\|all` | The vehicles' models: scenes and sizes, the body as OBJ, a vehicle folder of our own from a base vehicle and our OBJ, the paint at 4096, and `all build/vehicles` = every vehicle of `data/cars` (setup_game.py does it). The way to a new one: skill `add-vehicle`. |
| `make_logo.py` | Draw the logo and write it to every place it is in: launcher, its icon, Discord pictures, `art_logo.webp` for `make_art.py` (run that after it). Needs Pillow and Edge. |
| `make_art.py` | Draw the pictures of the README (`docs/images/readme`) from the launcher's own files, with Edge; edit `STOPS` to move the project along the road. Needs `pip install pillow`. |
| `spu_localize.py` | SPU registers as C locals. `lift_sound.py` uses it (`--groups`) for the sound engine; **no gain** on the JobQueue jobs (`--restore` undoes). |
| `spu_fastloop.py [job]` | Faster hot loops in the lifted JobQueue jobs and the antialiasing image. After the lifts, then rebuild; `--restore` undoes. |
| `spu_fastloop_test.py` | Checks them against the original form, bit for bit, on random data; `--time` compares speed; `--replay` uses blocks recorded in play (cmake `-DTM_SPF_RECORD=ON`, then create `meta/spf_state/go` in a match). |
| `spu_edge_test.py <raw geometry job> [--rounds N] [--avx2]` | Our triangle test (`src/compat/spu_edge.h`) against the title's lifted one, bit for bit, on made-up models, and the speed of both. After every change to it. |
| `filter_spu_jobs.py` | Drop jobs that are not lifted yet from `src/gen/spu_jobs.c`, so a first build links. Don't commit the result. |
| `drive_match.py <tag> [--map N] [--capture]` | Start the game, go through the menus into a Challenge match (each menu checked), pictures and fps, then close it. `--capture` records one post-FX pass, `--hold 0x8000` drives forward, `--paused N` takes N pictures of the paused game, `--prof S` samples the drawing thread for S seconds while paused. |
| `linux/setup.sh`, `run.sh`, `match.sh` | The Windows build under Proton's Wine in WSL. Once: `wsl -d Ubuntu-24.04 -u root -- bash tools/dev/linux/setup.sh <folder with the downloads>`. Then `wsl -d Ubuntu-24.04 -u player -- bash tools/dev/linux/run.sh <seconds> <tag> [NAME=value ...]`; `match.sh <tag> <seconds>` goes into a match. Log and pictures: `meta/linux`. WSL draws with the processor: no speed. |
| `linux/lift.py`, `libs.sh`, `build.sh`, `play.sh`, `bench.sh`, `pgo.sh`, `drive.sh`, `launcher.sh` | The Windows build made and run on a real Linux PC: translate the code, libraries once, build, play, the benchmark's three matches with numbers, profile-guided build, a match through the menus with a pretend controller and pictures, the launcher. Steps: `docs/building.md`, part 9. Logs: `meta/linux`. |
| `linux/recomp_launcher.sh get`, `prepare <image>`, `play` | The released Windows zip on Linux exactly as Recomp Launcher sets it up and starts it (GE-Proton, its folders and variables), without its window. `DRY=1` shows the command. |
| `linux/steps.sh <tag> STEP ...` | On a real Linux PC: one or more copies of the game driven step by step through menus and matches (saves, split screen with a pretend second controller, `COPIES=2 LAN=quick,quick` for a network match with a room server of this PC). Steps: in the file. |
| `pfx_wine_test.py` | The post-FX shaders in every form as Wine's compiler makes them, against Microsoft's (90 s, needs the Ubuntu above). After every change to `rsx_postfx_hlsl.h`. |
| `drive_steps.py <tag> STEP STEP ...` | The same for any page: story, LAN and back, results. Buttons, keys, mouse, pictures, waiting for a page or a log line, health of the player's vehicle, card memory. Steps at its top. Needs a copy of the save in `PS3_GAMEDATA_ROOT`. |
| `rate_scan.py` | Looks through the game program for values changed once a frame without the frame's length, and for timers -> `meta/rate_scan.txt`. Candidates, not faults. |
| `rate_probe.py on` | The measuring build's code in `build/rate_recomp`: counts those places and records the cars (`src/rate_probe.cpp`, CMake `TM_RATE_PROBE=ON`, a build folder of its own). |
| `rate_const.py`, `rate_vector.py` | Two kinds `rate_scan.py` cannot see: a frame's length written as a constant, and shares of the way taken with vector instructions. |
| `rate_drive.py <tag> <fps, 0 = no limit> [map]` | One measured drive with it, same buttons at the same moments (`RATE_TESTS="turbo leap brake weapon"`; `RATE_AHEAD` = distance of the target). |
| `rate_compare.py <tag> <tag>` | Speed, way, heading, height and hits of two drives side by side (needs numpy). |
| `rate_camera.py <tag> <tag>` | The same for the chase camera. |
| `who_calls.py <hex>`, `lift_lines.py` | Callers of a function; the line of the lifted code that belongs to an address. |
| `pfx_capture.py meta/pfx` | What every stage of the recorded post-FX pass reads and writes (docs/postfx.md). |
| `pfx_check.py` | The bloom steps as plain formulas, compared with the recorded result: the reference for the shaders. |
| `pfx_shader_test.py` | The post-FX shaders on a recorded pass, compared with the SPU result (uses `pfx_shader_run.cpp`). |
| `replay_file_test.cpp` | The 3D replay files without the game: write, read back, damaged and hostile files, the limit on their number (build line at its top). |
| `lan_test.py start [n]` | n copies of the game on this PC on the players' network, with the server here (`LAN_FPS=30,0` = a rate for each); clicks, buttons and pictures for each copy. The server is `server/rooms`, built with `cargo +1.98.1 build --release` there; `ROOM_SERVER=<exe>` takes another. |
| `net_test.bat` | the players' network (`src/net/ways.cpp`) without the game: pretend lines, routers of all kinds, loss, pauses, a server that starts anew. Under a minute. |
| `room_server_test.py [2000] [port]` | the room server with that many pretend players: rooms, names, meetings, the relay. |
| `lan_compare.py <file> <file>` | How far apart the two copies see the same vehicle (files of `TM_NET_POS`). |
| `spu_expr.py` | A stretch of lifted SPU code as formulas. |
| `spu_job_functions.py` | Coarser function boundaries for a lifted SPU job. |

## Profile-guided build (optional, ~4-5% less work for the game's main thread)

1. `set TM_PGO=GEN`, run `build_game.bat`: an exe that records which code runs (slow).
2. `set LLVM_PROFILE_FILE=<repo>\build\pgo\1.profraw`, play a match, then create the
   file `build\pgo\1.profraw.go`: the recording is written and the `.go` file goes away.
   Repeat with another name for the story, menus and so on.
3. `llvm-profdata merge -o build\pgo\ppu.profdata build\pgo\1.profraw ...`
4. `set TM_PGO=AUTO`, run `build_game.bat`. AUTO is the default: it uses the profile when
   it is there. Record again after a re-lift.

The recording describes the game's code: it stays in `build\`, never commit it.

`make_launcher_fonts.py` makes the launcher's small font files for Turkish and Arabic (`launcher/ui/*.woff2`) again.
A language of the launcher is one file, `launcher/ui/lang_<code>.js`; `node launcher/tests/test_language.js` finds missing or left-over words.

Python is `%LOCALAPPDATA%\Programs\Python\Python312\python.exe`; `ukdis.py`
needs `pip install capstone`.
