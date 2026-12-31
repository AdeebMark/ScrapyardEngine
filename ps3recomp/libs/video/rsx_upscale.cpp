/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* See rsx_upscale.h. All on the thread that draws, but what `prepare` does and ups_switch. */
#ifndef _WIN32
#include "rsx_upscale.h"
void ups_frame_number(uint32_t) {}
#else
#include "rsx_upscale_run.h"
#include "rsx_d3d_api.h"
#include "rsx_upscale.h"
#include "rsx_moves.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr; using moves::kNumbers;

int g_ups_on, g_ups_fine, g_ups_sun;
namespace {
/* ---- the card's part: how far each pixel has moved, and the numbers kept from the sun ---- */
const char kShader[] = R"(
cbuffer Now : register(b0) { float2 size, aside; float bright; uint kept; };
cbuffer All : register(b1) { row_major float4x4 more[128]; };       // for each number: screen point to how much further it was (rsx_moves.h)
Texture2D<float> depth : register(t0); Texture2D<uint2> stencil : register(t1); Texture2D<uint> numbers : register(t2);
RWTexture2D<float2> motion : register(u0); RWTexture2D<uint> keep : register(u1); RWTexture2D<float> exposure : register(u2);
[numthreads(8, 8, 1)] void keep_numbers(uint3 p : SV_DispatchThreadID) { keep[p.xy] = stencil[p.xy].g >> 1; }
[numthreads(8, 8, 1)] void move(uint3 p : SV_DispatchThreadID)
{
    if (!any(p.xy)) exposure[p.xy] = bright;
    const float2 at = (p.xy + 0.5 - aside) / size * float2(2, -2) + float2(-1, 1);      // the middle of the pixel shows what belongs beside it
    const float4 d = mul(float4(at, depth[p.xy], 1), more[kept ? numbers[p.xy] : stencil[p.xy].g >> 1]);
    motion[p.xy] = 1 + d.w > 1e-4 ? (d.xy - at * d.w) / (1 + d.w) * size * float2(0.5, -0.5) : 4 * size;      // it was behind the eye: from outside
}
)";
enum Pass { kKeep, kMove, kPasses }; enum Tex { tMotion, tNumbers, tExposure, kTextures }; constexpr int kViews = 6, kRing = 16, kFrames = 8, kMatrices = kNumbers * 64;
const auto kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kDepth = D3D12_RESOURCE_STATE_DEPTH_WRITE;

struct Card {
    ComPtr<ID3D12Device> dev; ComPtr<ID3D12RootSignature> root; ComPtr<ID3D12PipelineState> pass[kPasses]; ComPtr<ID3D12DescriptorHeap> heap; ComPtr<ID3D12Resource> matrices, tex[kTextures];
    uint8_t* into = nullptr; UINT step = 0, view = 0, frame = 0; uint32_t w = 0, h = 0;

    bool prepare(ID3D12Device* d);
    bool sized(uint32_t w, uint32_t h, void (*retire)(ID3D12Resource*));
    void run(ID3D12GraphicsCommandList* l, Pass p, ID3D12Resource* depth, const float (&aside)[2], float bright, bool kept);
} card;
void turn(ID3D12GraphicsCommandList* l, std::initializer_list<ID3D12Resource*> all, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    D3D12_RESOURCE_BARRIER b[4] = {}; UINT n = 0; for (ID3D12Resource* r : all) if (r) b[n++].Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to }; if (n) l->ResourceBarrier(n, b);
}
ComPtr<ID3D12Resource> make(ID3D12Device* dev, D3D12_HEAP_TYPE where, DXGI_FORMAT f, uint64_t w, UINT h, D3D12_RESOURCE_STATES st)
{
    D3D12_HEAP_PROPERTIES hp{ where }; D3D12_RESOURCE_DESC d{}; d.Dimension = f ? D3D12_RESOURCE_DIMENSION_TEXTURE2D : D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = w; d.Height = h; d.DepthOrArraySize = d.MipLevels = 1; d.Format = f; d.SampleDesc.Count = 1;
    d.Layout = f ? D3D12_TEXTURE_LAYOUT_UNKNOWN : D3D12_TEXTURE_LAYOUT_ROW_MAJOR; d.Flags = f ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
    ComPtr<ID3D12Resource> r; return SUCCEEDED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, st, nullptr, IID_PPV_ARGS(&r))) ? r : nullptr;
}
bool Card::prepare(ID3D12Device* d)
{
    dev = d; ComPtr<ID3DBlob> code, said;
    const D3D12_DESCRIPTOR_RANGE range[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0, 0, 0 }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 3, 0, 0, 3 } };
    D3D12_ROOT_PARAMETER p[3] = {}; p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants.Num32BitValues = 6; p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p[1].Descriptor.ShaderRegister = 1;
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[2].DescriptorTable = { 2, range }; const D3D12_ROOT_SIGNATURE_DESC rd{ 3, p };
    if (FAILED(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &code, &said)) || FAILED(d->CreateRootSignature(0, code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(&root)))) return up_wrong("ours", "root", 0);
    for (int i = 0; i < kPasses; i++) {
        const HRESULT hr = D3DCompile(kShader, sizeof kShader - 1, "motion", nullptr, nullptr, i == kKeep ? "keep_numbers" : "move", "cs_5_0", 0, 0, &code, &said); if (FAILED(hr)) { if (said) fprintf(stderr, "%s\n", (const char*)said->GetBufferPointer()); return up_wrong("ours", "shader", hr); }
        D3D12_COMPUTE_PIPELINE_STATE_DESC c{}; c.pRootSignature = root.Get(); c.CS = { code->GetBufferPointer(), code->GetBufferSize() }; if (const HRESULT r = d->CreateComputePipelineState(&c, IID_PPV_ARGS(&pass[i])); FAILED(r)) return up_wrong("ours", "pipeline", r);
    }
    const D3D12_DESCRIPTOR_HEAP_DESC h{ D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kRing * kViews, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE }; const D3D12_RANGE none{};
    if (FAILED(d->CreateDescriptorHeap(&h, IID_PPV_ARGS(&heap))) || !(matrices = make(d, D3D12_HEAP_TYPE_UPLOAD, DXGI_FORMAT_UNKNOWN, kFrames * kMatrices, 1, D3D12_RESOURCE_STATE_GENERIC_READ)) || FAILED(matrices->Map(0, &none, (void**)&into))) return up_wrong("ours", "memory", 0);
    step = d->GetDescriptorHandleIncrementSize(h.Type); return true;
}
bool Card::sized(uint32_t nw, uint32_t nh, void (*retire)(ID3D12Resource*))
{
    static const DXGI_FORMAT f[kTextures] = { DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R8_UINT, DXGI_FORMAT_R32_FLOAT }; if (nw == w && nh == h) return tex[kTextures - 1];
    w = nw; h = nh; for (int i = 0; i < kTextures; i++) { if (tex[i]) retire(tex[i].Detach()); tex[i] = make(dev.Get(), D3D12_HEAP_TYPE_DEFAULT, f[i], i == tExposure ? 1 : w, i == tExposure ? 1 : h, kRead); if (!tex[i]) return up_wrong("ours", "memory", i); }
    return true;
}
/* depth: readable by a compute shader; what the pass writes is readable again behind it. */
void Card::run(ID3D12GraphicsCommandList* l, Pass p, ID3D12Resource* depth, const float (&aside)[2], float bright, bool kept)
{
    auto cpu = heap->GetCPUDescriptorHandleForHeapStart(); auto gpu = heap->GetGPUDescriptorHandleForHeapStart(); view = (view + 1) % kRing; cpu.ptr += (SIZE_T)view * kViews * step; gpu.ptr += (UINT64)view * kViews * step;
    D3D12_SHADER_RESOURCE_VIEW_DESC s{}; s.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; s.Texture2D.MipLevels = 1;
    s.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; dev->CreateShaderResourceView(depth, &s, cpu); cpu.ptr += step; s.Format = DXGI_FORMAT_X32_TYPELESS_G8X24_UINT; s.Texture2D.PlaneSlice = 1; dev->CreateShaderResourceView(depth, &s, cpu); cpu.ptr += step;
    s.Format = DXGI_FORMAT_R8_UINT; s.Texture2D.PlaneSlice = 0; dev->CreateShaderResourceView(p == kMove ? tex[tNumbers].Get() : nullptr, &s, cpu); cpu.ptr += step;
    for (const int t : { tMotion, tNumbers, tExposure }) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC u{}; u.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D; u.Format = t == tMotion ? DXGI_FORMAT_R16G16_FLOAT : t == tNumbers ? DXGI_FORMAT_R8_UINT : DXGI_FORMAT_R32_FLOAT;
        dev->CreateUnorderedAccessView((t == tNumbers) == (p == kKeep) ? tex[t].Get() : nullptr, nullptr, &u, cpu); cpu.ptr += step;
    }
    ID3D12DescriptorHeap* const one = heap.Get(); struct { float size[2], aside[2], bright; uint32_t kept; } c{ { (float)w, (float)h }, { aside[0], aside[1] }, bright, kept };
    ID3D12Resource *const a = p == kKeep ? tex[tNumbers].Get() : tex[tMotion].Get(), *const b = p == kKeep ? nullptr : tex[tExposure].Get(); turn(l, { a, b }, kRead, kWrite);
    l->SetDescriptorHeaps(1, &one); l->SetPipelineState(pass[p].Get()); l->SetComputeRootSignature(root.Get()); l->SetComputeRoot32BitConstants(0, sizeof c / 4, &c, 0);
    l->SetComputeRootConstantBufferView(1, matrices->GetGPUVirtualAddress() + frame * kMatrices); l->SetComputeRootDescriptorTable(2, gpu); l->Dispatch((w + 7) / 8, (h + 7) / 8, 1); turn(l, { a, b }, kWrite, kRead);
}

/* ---- the picture at hand ----
 * The title draws a picture in this order: shadow maps and the like, the scene (from the first draw that tests against its depth), then effects and the HUD over the finished one. */
constexpr uint32_t kSceneDepth = 0x1870000, kShadowDepth = 0x22D0000; constexpr float kTitleW = 1280, kTitleH = 704;
enum Phase { before, scene, behind };
struct {
    ups_host host; up_sizes size; std::atomic<bool> off{ false }, pressed{ false };
    Phase phase = before; bool aside = false, kept = false, shown = false;      /* aside: this scene is drawn aside, and will be put right by the library */
    float shift[2] = {}, part = 0;                 /* of this scene, in the title's pixels; how much of it the draw at hand takes: a target of half the size takes half */
    uint32_t turn = 0, number = 0; bool numbered = false;
    moves::Moves things; moves::Table table; moves::Scene now, last; bool have_last = false, fresh = true; moves::Result way;
    LARGE_INTEGER hz{}, scene_at{}, library_at{}; float took[3] = {};
    struct { uint32_t scenes, made, without, fresh, alone, unnumbered, given; double us; } sum{};
} me;
double since(const LARGE_INTEGER& a, const LARGE_INTEGER& b) { return (double)(b.QuadPart - a.QuadPart) / (double)me.hz.QuadPart; }

/* Halton's numbers for 2 and 3, less a half: however many are taken, they lie evenly in the pixel. */
constexpr float halton(uint32_t i, uint32_t base) { float r = 0, f = 1; for (; i; i /= base) r += (f /= (float)base) * (float)(i % base); return r - 0.5f; }
constexpr auto kPlaces = [] { std::array<std::array<float, 2>, 32> a{}; for (uint32_t i = 0; i < 32; i++) a[i] = { halton(i + 1, 2), halton(i + 1, 3) }; return a; }();
uint32_t places() { const float k = (float)me.size.out_w / (float)me.size.w; return (uint32_t)std::clamp(std::ceil(8 * k * k), 8.0f, 32.0f); }      /* every pixel of the finished picture is hit eight times */

void scene_begins()
{
    me.phase = scene; me.kept = false; me.sum.scenes++; me.aside = me.have_last && card.sized(me.size.w, me.size.h, me.host.retire); me.shift[0] = me.shift[1] = 0; if (!me.aside) return;
    const auto& p = kPlaces[me.turn++ % places()]; me.shift[0] = p[0] * kTitleW / (float)me.size.w; me.shift[1] = p[1] * kTitleH / (float)me.size.h; me.things.begin();
}
float reg_float(const rsx_dispatch* r, uint32_t m) { return std::bit_cast<float>(rsx_dsp_reg(r, m)); }
/* Another place, or the title says so itself. */
bool jumped(const moves::Scene& a, const moves::Scene& b, float seconds)
{
    float way = 0, ahead = 0, side = 0; for (int i = 0; i < 3; i++) { const float d = a.eye[i] - b.eye[i]; way += d * d; ahead += a.look[2][i] * b.look[2][i]; side += a.look[0][i] * b.look[0][i]; }
    return a.cut || ahead < 0.5f || side < 0.5f || std::sqrt(way) > 40 + 600 * seconds;
}
}

float ups_finer(void) { return me.size.w ? std::log2((float)me.size.w / (float)me.size.out_w) - 1 : 0; }
void ups_frame_number(uint32_t waited_for) { me.number = waited_for + 1; me.numbered = true; }
void ups_switch(void) { if (up::chosen()) me.pressed = true; }
int ups_shown(void) { return me.shown; }
void ups_offset(float* x, float* y) { *x = me.shift[0]; *y = me.shift[1]; }

void ups_between(const ups_host* host, const ups_sizes* s, int drawn)
{
    if (!up::chosen()) return;
    if (!me.hz.QuadPart) QueryPerformanceFrequency(&me.hz);
    me.host = *host;
    if (me.pressed.exchange(false)) { me.off = !up::again() && !me.off; char t[32]; snprintf(t, sizeof t, "%s %s", up::name(), me.off ? "OFF" : "ON"); host->say(t, 2500); }
    const up_sizes want{ s->w, s->h, s->out_w, s->out_h }; bool on = s->w && !me.off && up::ready(host->dev, host->queue, want, [d = host->dev] { return card.prepare(d); }, host->say) && drawn;
    if (on && !g_ups_on) { me.size = want; me.fresh = true; me.have_last = false; me.phase = behind; me.things.forget(); }      /* from the next picture on */
    g_ups_on = on;
    if (me.sum.scenes >= 1200) {
        const auto& q = me.sum; const double n = std::max(1u, q.made); fprintf(stderr, "[upscale] %u scenes, %u made, %u without the title's cameras, %u without a past; of each: %.1f things went their own way (%.2f had no number), %.1f numbers, %.0f us\n", q.scenes, q.made, q.without, q.fresh, q.alone / n, q.unnumbered / n, q.given / n, q.us / n); me.sum = {};
    }
}
void ups_frame_over(void) { if (me.phase == scene) ups_scene_over(); me.phase = before; me.shown = false; g_ups_fine = g_ups_sun = 0; }
void ups_scene_over(void)      /* without a picture of ours: the next one has nothing to go by */
{
    if (me.phase == scene) me.have_last = false;
    me.phase = behind; me.aside = false; g_ups_fine = g_ups_sun = 0;
}

void ups_draw_begins(const rsx_dispatch* r)
{
    g_ups_fine = g_ups_sun = 0; me.part = 0; if (me.phase == behind) return;
    const uint32_t z = rsx_dsp_reg(r, 0x0214); const bool tests = rsx_dsp_reg(r, 0x0A74) & 1;
    if (me.phase == before) { if (!tests || z != kSceneDepth) return; scene_begins(); }
    if (!me.aside || z == kShadowDepth) return;
    /* Where it draws to: the whole view, or a target of half the size that is laid over it later (particles, half depth, rays of the sun). */
    const float hw = std::fabs(reg_float(r, 0x0A30)), hh = std::fabs(reg_float(r, 0x0A34)), left = reg_float(r, 0x0A20) - hw, top = reg_float(r, 0x0A24) - hh;
    for (const float p : { 1.0f, 0.5f }) if (std::fabs(2 * hw - me.last.w * p) < 2 && std::fabs(2 * hh - me.last.h * p) < 2 && std::fabs(left - me.last.x * p) < 2 && std::fabs(top - me.last.y * p) < 2) { me.part = p; break; }
    if (me.part == 0) return;
    g_ups_fine = 1;
    /* The disc of the sun counts its pixels in the stencil, over all that is in it: no colour, no depth written, every bit, whatever stands there. */
    g_ups_sun = !me.kept && tests && z == kSceneDepth && !(rsx_dsp_reg(r, 0x0324) & 0x01010101) && !(rsx_dsp_reg(r, 0x0A70) & 1) && (rsx_dsp_reg(r, 0x0328) & 1) && (rsx_dsp_reg(r, 0x032C) & 0xFF) == 0xFF && rsx_dsp_reg(r, 0x0330) == 0x0207;
}
void ups_shift(float t[8], float w, float h) { t[4] += 2 * me.shift[0] * me.part / w; t[5] -= 2 * me.shift[1] * me.part / h; }

/* The first constant of the one matrix a depth program has, -1: more than one (grass, leaves, copies in one draw), or not known. The title keeps it in 256 to 259, the programs inside its executable in 0 to 3. */
static int matrix_at(const uint64_t* reads)
{
    const uint64_t low = reads[0], high = reads[4];
    if ((high & 0xF) == 0xF) return high & 0xFF0 ? -1 : 256;
    return !high && (low & 0xF) == 0xF && low < 32 ? 0 : -1;
}
uint32_t ups_number(const rsx_dispatch* r, uint32_t stencil, uint64_t program, const uint64_t* reads)
{
    if (!me.aside || me.part == 0) return stencil;
    const uint32_t mask = rsx_dsp_reg(r, 0x032C) & 0xFF; if (!(rsx_dsp_reg(r, 0x0328) & 1) || !(mask & 0xFE) || rsx_dsp_reg(r, 0x0344) != 0x1E01) return stencil;      /* does not put one there */
    me.things.title_draws(stencil >> 1);
    if (mask != 0xFF || me.part != 1 || !reads || !program || (~rsx_dsp_reg(r, 0x0A74) | ~rsx_dsp_reg(r, 0x0A70)) & 1 || r->current_primitive < 5) return stencil;      /* solid things only: depth tested and written, triangles */
    const uint32_t points = rsx_dsp_reg(r, 0x1680); if (points >> 31 && (points & 0x7FFFFFFF) >= 0x0F000000) return stencil;      /* people: their points are worked out anew for every picture */
    const int at = matrix_at(reads); if (at < 0) return stencil;
    return me.things.thing(program * 31 + (((uint64_t)points << 32) | rsx_dsp_reg(r, 0x1738)), stencil >> 1, r->constants[at]) << 1 | (stencil & 1);
}
void ups_numbers(ID3D12GraphicsCommandList* l, ID3D12Resource* depth)
{
    g_ups_sun = 0; if (!depth || !me.aside || me.kept) return;
    turn(l, { depth }, kDepth, kRead); card.run(l, kKeep, depth, me.shift, 0, false); turn(l, { depth }, kRead, kDepth); me.kept = true;
}
void ups_blur_matrices(uint8_t* table)
{
    /* The third column is not used by the blur itself: 1 there says that it is a part of the world and blurs in full. */
    if (!me.aside) return;
    for (int n = 0; n < kNumbers; n++) { const int of = me.things.stands_for((uint32_t)n); if (of >= 0) memmove(table + n * 64, table + of * 64, 64); const float world = of == 0; memcpy(table + n * 64 + 8, &world, 4); }
}

int ups_run(ID3D12GraphicsCommandList* l, ID3D12Resource* light, ID3D12Resource* depth, ID3D12Resource* to, float exposure)
{
    LARGE_INTEGER a, b; QueryPerformanceCounter(&a); const bool aside = me.aside; me.phase = behind; me.aside = false; g_ups_fine = g_ups_sun = 0;
    const double step = me.scene_at.QuadPart ? since(me.scene_at, a) : 0; me.scene_at = a; me.took[2] = me.took[1]; me.took[1] = me.took[0]; me.took[0] = step < 0.5 ? (float)step : 0; const float seconds = std::max({ me.took[0], me.took[1], me.took[2] });
    const auto answer = me.numbered && depth ? me.table.read(me.host.memory, me.number, me.things, me.now) : moves::Table::none; me.numbered = false; const bool here = answer == moves::Table::here && me.now.views == 1;
    int done = 0;
    if (aside && depth) {
        const auto &n = me.now, &o = me.last; const bool follows = here && n.x == o.x && n.y == o.y && n.w == o.w && n.h == o.h; card.frame = (card.frame + 1) % kFrames; uint8_t* const into = card.into + card.frame * kMatrices;
        if (follows) { me.things.end(n, o.shown, n.stands_like(o), seconds, (float)me.size.w, (float)me.size.h, me.way); memcpy(into, me.way.px, kMatrices); }
        else { memset(into, 0, kMatrices); me.things.forget(); me.sum.without++; }      /* it was drawn aside, so it still has to go through the library, by itself */
        const float px[2] = { me.shift[0] * (float)me.size.w / kTitleW, me.shift[1] * (float)me.size.h / kTitleH }; card.run(l, kMove, depth, px, exposure, me.kept);
        up_frame f{}; f.list = l; f.light = light; f.depth = depth; f.motion = card.tex[tMotion].Get(); f.exposure = card.tex[tExposure].Get(); f.to = to; f.size = me.size; f.aside[0] = px[0]; f.aside[1] = px[1];
        f.ms = me.library_at.QuadPart ? (float)std::clamp(since(me.library_at, a) * 1e3, 1.0, 200.0) : 16.7f; me.library_at = a; const auto& cam = here ? n : o; f.nearest = cam.nearest; f.farthest = cam.farthest; f.fov = cam.fov * 0.0174532925f; f.bright = exposure;
        f.fresh = me.fresh || !follows || jumped(n, o, seconds); done = up::draw(f); me.fresh = !done; me.shown = done;
        me.sum.made += done; me.sum.fresh += f.fresh; if (follows) { me.sum.alone += me.way.alone; me.sum.unnumbered += me.way.unnumbered; me.sum.given += me.way.given; }
    } else { me.fresh = true; me.things.forget(); }
    if (here) std::swap(me.now, me.last);
    me.have_last = here; QueryPerformanceCounter(&b); me.sum.us += since(a, b) * 1e6; return done;
}
#endif
