# The post-processing pass on the graphics card

**Done 2026-12-24: all 27 steps (0-26) run as compute shaders**, 41 passes on the card, on by default
(`TM_GPU_POSTFX`). The title still runs its thread and builds its parameters; its SPU jobs for the
pass are not started. They remain the fallback: split screen, other picture sizes, the title's own
antialiasing (`TM_GPU_MLAA=0`), a capture, or a renderer that is not ready.

- Second PC, Stadium, 60 fps mode: SPU job time **166.6 -> 22.6 ms a frame** (what is left is mostly
  Edge geometry). That match ran at 49-57 fps against 42-44 before; a heavier one at 41-54. Fights
  differ, so only the job time is a fair comparison.
- Same paused picture, card against SPU: 0.01% of the pixels differ by more than 8 of 255 (Stadium,
  and Sunsprings while driving).
- Not tested: story mode, split screen (should fall back), maps other than these two.

## How it works

- `src/hle_extra.cpp` `tm_gpu_postfx()`: sees each job list the title pushes, takes the parameters
  out of its jobs and drops the list.
- With `RSX_RENDER_SCALE` = k the passes work on k times as many pixels each way; distances
  given in pixels below are the title's and are taken k times. The bloom stays at the title's size.
- ps3recomp `libs/video/rsx_postfx_hlsl.h`: the shaders. `libs/video/rsx_live_postfx.h`: the passes.
  They run when the title uploads the finished picture, in place of that upload.
- The layers D, E, F and the particles stay on the card: the title's copies of them to main memory are
  made on the card instead (`pf_layer_copy`). `LD_POSTFX_DIRECT=0` = through main memory; the picture is
  the same, 0.04-0.4 ms a frame slower in Sunsprings and ~1 ms in one Stadium fight (A/B inside a match).
- One frame's layers go one way or the other, never mixed. **The next frame's layers can arrive
  while a pass runs**: going through main memory they must be copied at step 4's push, not later.
- `TM_GPU_POSTFX=ab` and `LD_POSTFX_DIRECT=ab` switch every 3 s for comparing.

## Who runs it

PPU thread `SpuPostFX`, loop `func_006588D4` (UK). It calls one function per stage; each stage waits
for the one before, then pushes a job list on the queue 0x40022380 (`tm_jq_push_job_list`,
src/hle_extra.cpp). Per-frame parameters are at `[0x00F4A450]` (4 frames of 0x2D70 bytes from
0x01912290): width at +0xC, height at +0x10. The function argument (r4) means
"parameters changed, build the job descriptors again"; it does not switch stages off.
Jobs are 128 or 512 bytes: binary at +4, input list from +0x30 as { size, address } pairs, then
plain words (addresses, strip numbers, floats).

## Buffers (main memory, seen in the captures of 2026-12-24; take them from the jobs, not from here)

All 8-bit A R G B or one float a pixel, 1280x704 (pitch 5120) or half size 640x352 (pitch 2560).

| Name | Address | Before the pass |
|---|---|---|
| D | 0x40472A80 | full size: light layer 1 (RGB x multiplier in A) |
| E | 0x407E2A80 | full size: light layer 2 (sun, shadows); from step 4 on the particles' colours |
| F | 0x40B52A80 | full size: packed depth, stencil in the last byte |
| A | 0x40026A80 | the particles, 640x352, RGBA half floats, pitch 5120; half-size bloom source after step 8 |
| C | 0x40396A80 | scratch; half-size depth, then the particles' weight (one byte a full-size pixel), written by step 4 |
| B | 0x401DEA80 | scratch, half size |

D, E, F and the particle layers come from the card (NV3089 copies); the finished picture is D again
and goes back the same way. So the card already has every input.

## Stages

All read from the SPU code (formulas below).
Times, main PC, before the move: ms of job time a frame / ms from start to end.

| # | Job binary | PPU function | Lift (src/spu_gen/job_*) | Reads -> writes | What it does | Time |
|---|---|---|---|---|---|---|
| 0 | E30480 | 0065795C | 8FF98187242ED366 | F -> C half | linear depth, half size (float) | 2.2 / 0.3 |
| 1 | E50080 | 00655E28 | DD7A5170458A11F0 | C -> B half | ambient occlusion; direction table at 0x00F4A5A0 | 12.3 / 1.6 |
| 2, 3 | E4DE00 (twice) | 00655E28 | EF3F9BEC909E0B04 | B, C -> 0x402BAA80 -> B | its blur, depth aware | 7.0 / 1.2 |
| 4 | E1A080 | 00655868 | 187D530AA16992E0 | D, E, F, B, A -> D, E, C | puts the light layers and the occlusion together; enlarges the particles | 18.9 / 2.7 |
| 5 | E32480 | 006550D0 | 348E399E68B8FB27 | D, F -> A, F | motion per pixel into F from the camera matrices (0x019208B0), picture into A | 13.8 / 1.9 |
| 6 | E23E00 | 00654B48 | 80DD1F2B53F5F4B4 | A, F -> A | distance blur (220 column jobs) | 8.4 / 1.0 |
| 7 | E34F00 | 006545B8 | 4D8CB70AB606514E | A, F -> D | motion blur (160 tiles) | 17.8 / 1.7 |
| 8 | E17100 | 00653FD8 | 390BC09A105EF0D8 | D, E, C -> D, A half | adds the particles; bright parts for the bloom into A half; exposure (0x019207B0); one result word a job at 0x00F4A470 | 9.7 / 1.0 |
| 9-25 | E0E400, E26C00, E56200, E2BB00 | 00653764 | C25758CDAD3769EE, C5BA43A2539E766B, 4E201B37AA699C4E, 960A5B920385FBCC | A half -> E half | bloom: blur, half size, again down to 80x44, then back up; E2BB00 (one job, 0x0190FBF0) is the lens flare | 13.3 / 2.4 |
| 26 | E52C80 | 00652EE8 | 2FB208EBA32116F3 | D, E half -> D | final picture: bloom, exposure, colours, darker corners; 4 KB table at 0x01911200 | 10.5 / 1.1 |

E28D00 (func_00657CF8) replaces stage 0 when the byte at 0x0190F678 is set: not seen in play yet.
Stage 8's result words (0x00F4A470, 64 of them) probably feed func_00659AE8 (not checked), the next frame's
exposure: the card must give them back.

## Formulas of steps 0-7

w(n) = word n of the job. Exact forms: the shaders. Compared on the Stadium capture with
`pfx_shader_test.py`.

| Step | Formula | Result |
|---|---|---|
| 0 | largest raw depth of 2x2 -> 1 / (d x scale + offset); parameters w(13) + 12, + 16 | exact |
| 1 | occlusion from 16 pairs of opposite points; 4 KB table at w(15), chosen by (y + 2) & 3 and x & 3 | largest error 0.06, 99.9% below 1e-6 |
| 2, 3 | 1 2 2 2 1 across, then down, twice; a neighbour counts if its depth is within 1% or on the same slope; parameters w(117) | largest error 0.02 |
| 4 | D x f(ao) + E, f = ao^2, or (ao - 1)^2 + 1 above 1; particles enlarged with 9 3 3 1 / depth difference | picture and colours 100% within 1 |
| 5 | motion from the camera and 128 matrices at w(17), picked by stencil >> 1: x and y in quarter pixels, length in eighths, focus blur x 256 | all within 1 |
| 6 | distance blur: half size, 1 6 15 20 15 6 1 both ways weighted by the focus, mixed back by the pixel's own focus | 99.9% (focus) |
| 7 | motion blur: up to 8 samples each way by the longest motion of the 64x88 tile, weighted by their own length | 99.3% within 1, 99.7% within 2 (with `LD_SMOOTH_BLUR=0`; the default takes up to 4 times the samples over the same length) |

The final picture of the whole chain: 99.7% within 1 of 255, 99.9% within 2.

## Formulas of steps 8-26 (all read from the SPU code)

`python tools/dev/pfx_check.py [folder]` runs them on a capture and compares (~8 s); the exact form is
in that file. Colours are RGB x the multiplier in A (M = whole part of the largest channel, plus 1).

| Step | Formula | Pixels within 1 of 255: Stadium | Sunsprings |
|---|---|---|---|
| 8 E17100 picture | D x (1 - weight) + particles, x exposure; A loses the bright part | 99.5% | 99.9% |
| 8 E17100 bloom source | bright part = M over 32, at most 48 (parameters 2 and 3, x 16); sum of 2x2 / 16 | 99.2% | 100% |
| 8 E17100 brightness | mean of log2(1 + luminance) of each 320x44 tile, before exposure | largest error 0.014 | 0.0003 |
| 9-22 E0E400 blur | 9 pixels across, 9 down: 70, 56, 28, 8, 1 of 256 | 99.7-100% | 100% |
| E26C00 half size | mean of 2x2 | 100% | 100% |
| E56200 add up | picture + half-size picture enlarged bilinearly | 98.3-99.8% | 99.2-100% |
| 18 E2BB00 lens flare | fade 1 - r^4 from the centre, then 8 scaled and tinted copies, nearest pixel | 91% | 98.7% |
| 26 E52C80 final | + 0.5 x bloom, filmic curve (Hable), saturation 0.906, tint, darker corners by r^2, 4096-entry table | 100% | 100% |

- Particles: the colours are E, full size; the weights are C, one byte a pixel, in blocks of 4x2 pixels (8 bytes).
- Where E56200 and the flare differ: not looked into. The flare's difference is probably the
  rounding of the nearest pixel; step 8's few pixels lie in the particles.

## Tools

- `python tools/dev/drive_match.py <tag> --capture`: plays into a Stadium match by itself and records
  one pass into `meta/pfx` (~1 minute). By hand: `TM_PFX_CAPTURE=<folder>`, then create `<folder>/go`.
- `python tools/dev/pfx_capture.py meta/pfx`: jobs, inputs and changed memory of every stage. Its
  classes `Mem` and `stages` give the memory before and after each stage to a comparison script.
- While a capture runs, other threads write too; only look at the stage's own buffers.
- Captures hold game pictures and memory: never commit them.

- `python tools/dev/pfx_shader_test.py`: runs the shaders on a capture (through `pfx_shader_run.cpp`)
  and compares with the SPU result. `spu_expr.py` turns a stretch of lifted SPU code into formulas.

## Measuring

The two PCs differ (main: Ryzen 7 9700X, RTX 5060; second: Ryzen 7 7800X3D, RTX 4060 Ti). Where no PC is
named, the number is from the main PC. Measure before and after on the same PC, and never compare one PC's numbers with the
other's: record a new "before" (fps, CPU use, `ftrace_jobs.py`) on the PC where the work goes on.
