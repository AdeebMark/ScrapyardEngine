/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* The part of Direct3D 12 our renderer uses, on Vulkan 1.3 (docs/vulkan.md). The renderer stays one: ps3recomp's
 * rsx_live_draw.c calls Direct3D through the few entry points below (rsx_d3d_api.h) and through the objects they make.
 * TM_RENDERER=vulkan chooses this layer, anything else Microsoft's. */
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Is there a card with everything we need? why: a sentence when not. */
int     vk12_possible(char* why, size_t cap);
HRESULT WINAPI vk12_create_device(IUnknown* adapter, D3D_FEATURE_LEVEL level, REFIID iid, void** out);
HRESULT WINAPI vk12_serialize_root(const D3D12_ROOT_SIGNATURE_DESC* d, D3D_ROOT_SIGNATURE_VERSION v, ID3DBlob** out, ID3DBlob** err);
HRESULT WINAPI vk12_compile(LPCVOID text, SIZE_T len, LPCSTR name, const D3D_SHADER_MACRO* macros, ID3DInclude* inc, LPCSTR entry,
                            LPCSTR model, UINT flags1, UINT flags2, ID3DBlob** out, ID3DBlob** err);
HRESULT vk12_create_swapchain(IUnknown* queue, HWND window, const DXGI_SWAP_CHAIN_DESC1* d, IDXGISwapChain1** out);
/* DLSS, FSR and XeSS on this layer, in the order of the runtime's UPS_ numbers (vk12_upscale.cpp); null: not in this build. The files each needs. */
struct up_engine;
extern struct up_engine* const vk12_engines[4];
/* NVIDIA Reflex (VK_NV_low_latency2, vk12_swap.cpp): rsx_low_latency_t of rsx_d3d_api.h. */
int      vk12_latency_can(void);
int      vk12_latency_set(int on, int boost, unsigned min_interval_us);
void     vk12_latency_sleep(void);
void     vk12_latency_mark(unsigned long long frame, int type);
unsigned vk12_latency_report(double* ms);
/* What the driver made of the pipelines goes to its file (RSX_SHADER_CACHE_DIR). While playing it is kept every minute by itself. */
void    vk12_save(void);
#ifdef __cplusplus
}
#endif
