/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* What an upscaler of a maker looks like to rsx_upscale_run.cpp: DLSS, FSR and XeSS for Direct3D 12 (rsx_upscale_nvidia.cpp, _amd.cpp, _intel.cpp), and for
 * another API those that come with its layer (rsx_d3d_api.h). None of their files is needed to start the program. One call at a time. */
#ifndef RSX_UPSCALE_ENGINE_H
#define RSX_UPSCALE_ENGINE_H
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cstdint>
#include <cstdio>
#include <string>

struct up_sizes {
    uint32_t w = 0, h = 0, out_w = 0, out_h = 0;
    bool operator==(const up_sizes&) const = default;
    /* the steps the makers know, by how many points of the picture one of the scene stands for, across */
    enum Step { native, quality, half, third };
    Step step() const { return out_w <= w ? native : out_w * 5 <= w * 8 ? quality : out_w * 2 <= w * 5 ? half : third; }
};
struct up_frame {
    ID3D12GraphicsCommandList* list;
    ID3D12Resource *light, *depth, *motion, *exposure;      /* NON_PIXEL_SHADER_RESOURCE. motion: where it was less where it is, in points of the scene, right and down */
    ID3D12Resource* to;                                     /* UNORDERED_ACCESS */
    up_sizes size; float aside[2];                          /* how far the scene was moved: points, right and down */
    float ms, nearest, farthest, fov /* radians, up and down */, bright /* what is in exposure */;
    bool fresh;                                             /* nothing to do with the last one */
};
struct up_engine {
    virtual const char* name() const = 0;
    virtual const wchar_t* file() const = 0;                /* without this one it is not there */
    /* "" when it can run here, else why not, for the player. folder: of its files; keep: where it may write. */
    virtual std::string open(ID3D12Device*, IDXGIAdapter1*, const std::wstring& folder, const std::wstring& keep) = 0;
    /* For pictures of these sizes, without a past. What goes into the list has to be run. */
    virtual bool make(ID3D12GraphicsCommandList*, const up_sizes&, const std::string& card) = 0;
    virtual bool draw(const up_frame&) = 0;
    virtual void drop() = 0;                                /* what was made; the card is done with it */
    virtual uint64_t memory() { return 0; }
};
extern up_engine *const up_nvidia, *const up_amd, *const up_intel;      /* nullptr: built without the maker's headers */
extern bool g_up_talk;                                                  /* LD_UPSCALE_LOG=1: what the libraries say themselves */
bool up_untouched(const std::wstring& file);                            /* there, and as its maker signed it */
bool up_no_card(IDXGIAdapter1*);                                        /* Windows' own drawing without one */
/* A step went wrong: the first few times into the log. */
bool up_wrong(const char* who, const char* what, long long code);
#endif
