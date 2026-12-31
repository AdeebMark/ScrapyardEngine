# Building from your own disc

> Windows, UK release `BCES01400`. Run every command from the root of this repo.

Everything game-derived (the EBOOT, the lifted C/C++, the SPU jobs) is produced
on your machine from your own copy and stays out of git (`.gitignore`).

## All of it in one go

```
python tools\setup_game.py --source "D:\your copy.iso"
```

does every step below, prepares the shaders, and can be stopped and started again (a finished step is
skipped). `--source` is the disc image or an extracted folder; only when the
game program in it is still encrypted, add `--rpcs3` (fetches RPCS3 from its makers, lets it decrypt the program and deletes it again) or
`--eboot "D:\EBOOT.elf"`, the decrypted one (RPCS3: Utilities > Decrypt PS3 Binaries). `--check` lists the programs it needs and how to get them. The
launcher's **Game files** page runs the same script: build it first (section 7), it needs no game files.
The rest of this page is the same thing by hand.

## With a download: nothing else

A download has a folder `kit`: the engine ready built (nothing of the game in it), clang with its linker, and Python. The
launcher, or `kit\python\python.exe tools\setup_game.py --source ...`, translates the game code, compiles it to
`build\game_code.dll` and puts the engine beside it. No Visual Studio, no CMake, no administrator. How the two fit together:
`src/code_link.h`. Another launcher can do it without a window: `ScrapyardEngine.exe --prepare --game=<image or folder> [--rpcs3] [--eboot=<EBOOT.elf>]`,
then `--play` (`recomplauncher.json`).

Making the kit (for a release, on a PC with the tools below): `tools\dev\build_runtime.bat` and `tools\dev\build_engine.bat` with
`TM_PGO=OFF` (a recording describes the game's code and must not go out), then `python tools\make_kit.py`, `tools\dev\build_launcher.bat`
and `python tools\make_release.py <version>`.

## What you need to build everything yourself

Python 3.12 with `pycryptodome` and `capstone`,
CMake, Ninja, LLVM clang-cl, the VS 2022 Build Tools (MSVC + Windows SDK),
7-Zip, and [ps3recomp](https://github.com/sp00nznet/ps3recomp) checked out next
to this repo at `..\ps3recomp` (the public repository has it inside, with our changes: then skip section 1).

## 1. ps3recomp

Start from `master` at commit `e85647a3` and apply our patch, which holds all our
runtime changes (pclapida's `feat/live-draw-present-and-packed-zeta` included),
then build the runtime. Git must not change line endings there, or the patch fails
(`.gitattributes` keeps the patch file itself as it is; if it was checked out before that, run
`git checkout -- docs/ps3recomp-uk-menu.patch` after deleting it):

```
git -C ..\ps3recomp config core.autocrlf false
git -C ..\ps3recomp checkout e85647a3
git -C ..\ps3recomp apply ..\scrapyard-engine\docs\ps3recomp-uk-menu.patch
tools\dev\build_runtime.bat
```

It fetches SDL 3, which reads all controllers but Xbox ones, into `sdk\sdl3` the first time (`tools/get_sdl3.py`), and puts `SDL3.dll` into `build\`.

## 2. Game files

Extract the disc image so `input\PS3_GAME\...` exists, and
get `input\EBOOT.elf` from `PS3_GAME\USRDIR\EBOOT.BIN` (a decrypted dump reads
`SCE\0` and only needs SELF -> ELF: `python tools/decrypt_self.py`; a raw
encrypted image needs `tools/decrypt_iso.py` first).

## 3. Analyse and lift the PPU code

Set the tools path first: `set P=..\ps3recomp\tools`, then:

```
python %P%\elf_parser.py       input\EBOOT.elf --imports > meta\imports.json
python %P%\find_functions.py   input\EBOOT.elf --output meta\functions.json
python tools\seed_gaps.py      --region uk
python %P%\ppu_loader.py       input\EBOOT.elf -o meta\
python %P%\ppu_lifter.py input\EBOOT.elf --functions meta\functions.seeded.json ^
       --hle-stubs meta\EBOOT.imports.json --toc 0xF21968 --code-end 0xC7BD3C ^
       --chunk-lines 300000 --output src\recomp -j 16
python tools\post_lift.py --region uk
```

`post_lift.py --region uk` renames the UK functions to the US names the hooks
use (`tools/region_uk.json`, 152 functions, each with how it was found).

## 4. SPU programs

All 40 of them (images, graphics jobs, the sound module) are inside the EBOOT; `tools\spu_programs_uk.json`
says where. `setup_game.py` cuts them out and lifts them, so nothing has to be collected by playing. By hand,
the images are:

```
python %P%\extract_spu_images.py input\EBOOT.elf --output meta\spu
python tools\recarve_spu.py
```

then lift each `meta\spu\*.elf` with `%P%\spu_lifter.py` into `src\spu_gen\` and
then register them:

```
python %P%\build_spu_workloads.py --images meta\spu --lifted src\spu_gen ^
       --out src\spu_gen\spu_workloads.c --title twistedmetal --constructor
```

Without `--constructor` nothing registers: the post-FX never runs and every
frame waits 5 s.

## 5. Build

`tools\dev\build_game.bat` (UK by default) -> `build\twistedmetal.exe`.
Each lifted chunk needs a few GB of RAM; limit parallel jobs if memory is short.

## 6. The SPURS jobs, the old way

Only needed when the jobs were not lifted with `setup_game.py`.

The JobQueue jobs and the audio policy
module are loaded from the game data, so they are dumped at run time:
`tools\dev\run_uk.bat` sets `SPU_DUMP_MISS=meta\spu_miss`. Play through the
menus, car select and into a match once, then:

```
python tools\dev\lift_spu_jobs.py
python tools\dev\lift_sound.py
python tools\dev\spu_fastloop.py
tools\dev\build_game.bat
```

`spu_fastloop.py` rewrites the hot loops of the graphics jobs in a form that is about
twice as fast with the same results (`spu_fastloop_test.py` checks that). Run it again
after lifting a job again.

`lift_sound.py` lifts the sound engine again in a faster form; without it the sound
breaks up in big fights.

28 jobs + 1 policy module were enough for the menus and all eight Challenge maps.

## 7. The launcher

`tools\dev\build_launcher.bat` -> `build\ScrapyardEngine.exe` (needs no game files). The first time it
fetches Microsoft's WebView2 SDK into `build\webview2` and checks its hash. Start the game from it, or
with `tools\dev\run_uk.bat` as before.

## 8. Shaders ahead of time

`data\shaders.spl` lists the known combinations of the game's shader programs and drawing states: numbers and
hashes only, no game code. With `TM_PREPARE=1` the game reads the programs out of your own files, makes every
shader of that list, and ends (about 20 s on 16 threads); the launcher has a button for it (Performance). What
turns up in play and is not in the list is noted in `met.rec` in the shader folder and prepared the next time.
To add it to the list for everyone: `python tools\shader_list.py add data\shaders.spl <folder>\met.rec`.

## 9. On Linux

The same Windows program, compiled on Linux and run by Proton's Wine, drawing with our Vulkan renderer.
Done on Ubuntu 26.04 with a Radeon RX 6800M; about 25 GB of space, 14 GB of memory.

1. Programs: `sudo apt install clang lld llvm cmake ninja-build python3-capstone python3-pycryptodome python3-pil
   python3-numpy 7zip glslang-tools spirv-tools imagemagick xdotool
   gstreamer1.0-libav gstreamer1.0-plugins-good gstreamer1.0-plugins-bad` (the last three: Wine decodes the films with them).
2. Into `~/scrapyard-tools` (or `TM_LINUX_TOOLS`), each unpacked into a folder of that name: `wine`
   (Kron4ek Wine-Builds, `wine-proton-11.0-3-amd64-wow64`), `vkd3d` (vkd3d-proton 3.2), `dxvk` (DXVK 3.2.1),
   `xwin` (Jake-Shadle/xwin). Microsoft's headers and libraries: `xwin/xwin --accept-license --arch x86_64 splat
   --output ~/scrapyard-tools/winsdk` (accepts Microsoft's licence).
3. ps3recomp with our patch beside this folder (step 1), the game in `input` (step 2; `input/EBOOT.elf` decrypted).
4. Once: `tools/dev/linux/libs.sh`, then `python3 tools/dev/linux/lift.py ppu` and `... lift.py spu`.
5. `tools/dev/linux/build.sh` makes the runtime and `build/twistedmetal.exe`. `JOBS_BIG=<n>`: pieces of translated
   code at once, 1.2 GB of memory each.
6. `tools/dev/linux/play.sh` starts it, `tools/dev/linux/bench.sh <tag>` measures.
   The launcher, for tests: `tools/dev/linux/launcher.sh`; it needs Microsoft's WebView2 runtime inside the Wine folder.
7. Faster code from a recording of play (about +10%): `TM_PGO=GEN tools/dev/linux/build.sh`, `tools/dev/linux/pgo.sh`,
   `tools/dev/linux/build.sh`. The recording is made from the game: never share it.

### A download on Linux (experimental)

The same zip as for Windows. `Start on Linux.sh` in it runs `tools/linux/start.sh`: it says what the system misses (and the command
that installs it), gets Wine, DXVK, vkd3d-proton and Microsoft's WebView2 from their makers into the folder `linux` beside `engine`,
and opens the launcher; the page Game files does the rest, as on Windows. Nothing goes into the system, no root. Without the window:
`--prepare --game=<image> [--rpcs3]`, then `--play`. `--check` says what is missing, `--remove` takes Wine away again.
It needs a processor with AVX2, a card with Vulkan 1.3, 20 GB for the game and 5 GB for Wine while it is set up (2.7 GB in the end).

To try the kit of the present code without a Windows PC: `cmake ... -DTM_ENGINE_ONLY=ON -DTM_PGO=OFF` with `tools/dev/linux/windows.cmake`
makes the engine; the rest of the kit is taken from the last release (progress log, 2026-12-30).

## 10. The room server (online play, not needed to play)

Rust 1.98.1. In `server\rooms`: `cargo +1.98.1 build --release` for this PC; for the Linux server
`rustup target add x86_64-unknown-linux-musl --toolchain 1.98.1` once, then
`cargo +1.98.1 build --release --target x86_64-unknown-linux-musl`. The file `scrapyard-rooms` goes beside `server/install.sh`, see [online.md](online.md).

Next: [settings.md](settings.md) lists the run-time switches.
