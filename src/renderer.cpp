/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#include "renderer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include "vk12/vk12.h"
#include <d3dcompiler.h>
#include <string>
#define RSX_D3D_API_PLAIN
#include "rsx_d3d_api.h"

static bool s_vulkan; static char s_why[300];
/* The compiled shaders of the two are different things: each has its folder. Count up when vk12_shader.cpp makes other code of the same text. */
#define VK12_SHADERS "_vk1"

void tm_renderer_choose()
{
    const char* e = getenv("TM_RENDERER"); const HMODULE nt = GetModuleHandleA("ntdll.dll");
    if (!(e && *e) ? !(nt && GetProcAddress(nt, "wine_get_version")) : _stricmp(e, "vulkan")) return;      /* nothing chosen: Vulkan on Linux (Wine), DirectX on Windows */
#ifdef TM_HAVE_VULKAN
    if (!vk12_possible(s_why, sizeof s_why)) { fprintf(stderr, "[renderer] Vulkan is not possible: %s DirectX is used.\n", s_why); return; }
    const char* dir = getenv("RSX_SHADER_CACHE_DIR"); if (!(dir && *dir)) CreateDirectoryA("scratch", nullptr);
    const std::string to = std::string(dir && *dir ? dir : "scratch\\rsx_shader_cache") + VK12_SHADERS;
    CreateDirectoryA(to.c_str(), nullptr); _putenv_s("RSX_SHADER_CACHE_DIR", to.c_str());
    static const rsx_low_latency_t latency = { vk12_latency_can, vk12_latency_set, vk12_latency_sleep, vk12_latency_mark, vk12_latency_report };
    g_rsx_d3d = { vk12_create_device, vk12_serialize_root, vk12_compile, vk12_create_swapchain, 1, vk12_engines, &latency };
    s_vulkan = true; fprintf(stderr, "[renderer] Vulkan\n");
#else
    snprintf(s_why, sizeof s_why, "This build is without it."); fprintf(stderr, "[renderer] built without Vulkan: DirectX is used\n");
#endif
}
bool tm_renderer_vulkan() { return s_vulkan; }
void tm_renderer_save()
{
#ifdef TM_HAVE_VULKAN
    if (s_vulkan) vk12_save();
#endif
}
const char* tm_renderer_why_not() { return s_why; }
#else
void tm_renderer_choose() {}
bool tm_renderer_vulkan() { return false; }
void tm_renderer_save() {}
const char* tm_renderer_why_not() { return ""; }
#endif
