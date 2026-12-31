<!-- Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md -->
# The renderer on Vulkan

`TM_RENDERER=vulkan` (F1, Display, "Graphics system"; launcher, Graphics) draws the picture with Vulkan 1.3
instead of Direct3D 12. DirectX stays the standard.

## How it is built

- **One renderer.** `rsx_live_draw.c` in ps3recomp, with all our features in it, is the same for both. It calls
  Direct3D by name in four places only; `rsx_d3d_api.h` makes a table of them. `src/renderer.cpp` puts ours in.
- **`src/vk12`** is the part of Direct3D 12 that renderer uses, made on Vulkan: the objects have Direct3D's
  interfaces and Vulkan inside. It is not a general translation: what the renderer does not use is missing and says so in the log (`[vk12]`).

| File | Holds |
|---|---|
| `vk12_device.cpp` | start, choice of the card, memory, views, samplers, root signatures, pipelines, queries |
| `vk12_list.cpp` | command lists, barriers and layouts, passes, descriptor sets, queue, fences |
| `vk12_shader.cpp` | HLSL to SPIR-V with glslang, and what the layer must know about a shader |
| `vk12_swap.cpp` | the window: own back buffers, copied to Vulkan's at Present; Reflex |
| `vk12_upscale.cpp` | DLSS, FSR 3 and XeSS |

- **Shaders:** the same HLSL. `RSX_FRAGCOORD_W_IS_RCP` and `RSX_VULKAN` are defined. Outputs and inputs get fixed places
  by their semantic (`ATTRn`, `COLORn`, `FOG`, `TEXCOORDn`; a new name needs a line in `location_of`). A table of textures used with
  numbers only becomes single ones. `RWBuffer<uint>` becomes a structured one.
- **Places of a stage in the one descriptor set:** 48 each (vertex and compute from 0, pixel 48, geometry 96); `b` at 0, `u` at 4, `t` at 8, `s` at 32.
- **Shader cache:** its own folder, the one of DirectX with `_vk1` behind it, with the driver's `pipelines.bin`. When
  `vk12_shader.cpp` makes other code of the same text, count `VK12_SHADERS` in `src/renderer.cpp` up.
- A target that is read while it is drawn into is put in the general layout (`List::fed`).

## DLSS, FSR 3, XeSS and Reflex

- `vk12_upscale.cpp` holds one engine for each upscaler, with the interface of the runtime (`rsx_upscale_engine.h`); `g_rsx_d3d.engines` hands them over.
  They call the makers' Vulkan side. How the scene is drawn for them (jitter, motion, HDR) is the same code as with DirectX.
- An engine records into Vulkan's own command buffer: `native_begin` closes what the list has open, `native_picture` puts a picture into the
  layout the maker asks for, `native_end` makes the list bind everything again.
- `tools/get_dlss.py` fetches the headers and AMD's `amd_fidelityfx_upscaler_vk.dll` with the rest. NVIDIA and Intel have one DLL for both.
- Reflex is `VK_NV_low_latency2` with `VK_KHR_present_id`, in `vk12_swap.cpp`. The chain must not be used by two threads at once: `s_lat.m`.
- The extensions and features they need are switched on in `vk12_device.cpp` where the card has them. Where one is missing the game runs and
  F1 and the log (`[upscale]`) say why, as with DirectX.
- `VK12_CHECK=1` with FSR warns about the format of AMD's own pictures (R32f for R16F). That is inside AMD's DLL.

## Building

`tools/get_vulkan.py` (called by `build_game.bat`) fetches Vulkan's headers, glslang and SPIRV-Tools into `sdk\vulkan`. Without them
the game is built with DirectX only.

## Testing

- `TM_RENDERER=vulkan TM_PREPARE=1 VK12_CHECK=1`: every shader and pipeline of the game in half a minute, without a window. First test after a change.
- `VK12_CHECK=1` with `tools/dev/drive_match.py`: no line `[vk12-check] error` may come.
- Pictures: `PrintWindow` (drive_match's own pictures) sees only black with Vulkan. Use `LD_FRAME_DUMP=<folder>` or the screen itself.
