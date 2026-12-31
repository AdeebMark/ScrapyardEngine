/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Runs compute shaders on files, for pfx_shader_test.py: pfx_shader_run <shaders.hlsl> <script>
 * Script lines:
 *   tex <name> <w> <h> <rgba8|rgba32f|rg32f|r32f> [file]     texture, zero or from a file
 *   buf <name> <bytes> [file]                          raw buffer
 *   counts <name> <bytes>                              buffer of whole numbers (RWBuffer<uint>)
 *   run <entry> <groups x> <groups y> <constants file|-> <register>=<name> ...   (t0.. u0..)
 *   save <name> <file> */
#include <d3d11.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>
struct Res { ID3D11Resource* r = nullptr; ID3D11ShaderResourceView* s = nullptr; ID3D11UnorderedAccessView* u = nullptr; UINT w = 0, h = 0, texel = 0; };
static ID3D11Device* dev; static ID3D11DeviceContext* ctx;
static std::map<std::string, Res> res; static std::map<std::string, ID3D11ComputeShader*> cs;
static void die(const std::string& t) { fprintf(stderr, "%s\n", t.c_str()); exit(1); }
static void ok(HRESULT hr, const std::string& t) { if (FAILED(hr)) { char b[32]; snprintf(b, 32, " hr=%08lX", hr); die(t + b); } }
static std::string load(const std::string& p) { std::ifstream f(p, std::ios::binary); if (!f) die("cannot read " + p); return { std::istreambuf_iterator<char>(f), {} }; }
int main(int argc, char** argv)
{
    if (argc < 3) die("usage: pfx_shader_run <hlsl> <script>");
    ok(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "device");
    const std::string src = load(argv[1]); std::istringstream in(load(argv[2])); std::string line;
    while (std::getline(in, line)) {
        std::istringstream l(line); std::string op, name; l >> op;
        if (op.empty() || op[0] == '#') continue;
        l >> name;
        if (op == "tex" || op == "buf" || op == "counts") {
            Res r; std::string fmt, file; UINT bytes = 0;
            if (op == "tex") { l >> r.w >> r.h >> fmt; r.texel = fmt == "rgba32f" ? 16 : fmt == "rg32f" ? 8 : 4; bytes = r.w * r.h * r.texel; } else { l >> bytes; bytes = (bytes + 3) & ~3u; r.w = bytes; }
            std::string d; if (l >> file) d = load(file); d.resize(bytes);
            D3D11_SUBRESOURCE_DATA sd = { d.data(), r.w * r.texel, 0 };
            if (op == "tex") {
                D3D11_TEXTURE2D_DESC t = {}; t.Width = r.w; t.Height = r.h; t.MipLevels = t.ArraySize = 1; t.SampleDesc.Count = 1;
                t.Format = fmt == "rgba8" ? DXGI_FORMAT_R8G8B8A8_UNORM : fmt == "rg32f" ? DXGI_FORMAT_R32G32_FLOAT : fmt == "r32f" ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT;
                t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
                ID3D11Texture2D* p; ok(dev->CreateTexture2D(&t, &sd, &p), "tex " + name); r.r = p;
                ok(dev->CreateShaderResourceView(p, nullptr, &r.s), "srv"); ok(dev->CreateUnorderedAccessView(p, nullptr, &r.u), "uav");
            } else {
                D3D11_BUFFER_DESC b = {}; b.ByteWidth = bytes; b.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS; const bool raw = op == "buf"; b.MiscFlags = raw ? D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS : 0;
                ID3D11Buffer* p; ok(dev->CreateBuffer(&b, &sd, &p), "buf " + name); r.r = p;
                D3D11_SHADER_RESOURCE_VIEW_DESC s = {}; s.Format = DXGI_FORMAT_R32_TYPELESS; s.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX; s.BufferEx.NumElements = bytes / 4; s.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
                D3D11_UNORDERED_ACCESS_VIEW_DESC u = {}; u.Format = DXGI_FORMAT_R32_TYPELESS; u.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; u.Buffer.NumElements = bytes / 4; u.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
                if (!raw) { s.Format = u.Format = DXGI_FORMAT_R32_UINT; s.BufferEx.Flags = 0; u.Buffer.Flags = 0; }
                ok(dev->CreateShaderResourceView(p, &s, &r.s), "srv"); ok(dev->CreateUnorderedAccessView(p, &u, &r.u), "uav");
            }
            res[name] = r;
        } else if (op == "run") {
            UINT gx, gy; std::string cf, bind; l >> gx >> gy >> cf;
            if (!cs[name]) {
                ID3DBlob *b = nullptr, *e = nullptr;
                const char* made = getenv("PFX_CSO");            /* a folder of <name>.cso from another compiler (Wine's) */
                if (made) { const std::string d = load(std::string(made) + "/" + name + ".cso"); ok(D3DCreateBlob(d.size(), &b), "blob"); memcpy(b->GetBufferPointer(), d.data(), d.size()); }
                else if (FAILED(D3DCompile(src.data(), src.size(), "postfx", nullptr, nullptr, name.c_str(), "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &e))) die(name + ": " + (e ? (char*)e->GetBufferPointer() : "?"));
                ok(dev->CreateComputeShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &cs[name]), name);
            }
            ID3D11ShaderResourceView* s[8] = {}; ID3D11UnorderedAccessView* u[8] = {}; ID3D11Buffer* cb = nullptr;
            while (l >> bind) { const size_t q = bind.find('='); auto it = res.find(bind.substr(q + 1)); if (it == res.end()) die("no resource " + bind);
                const int i = bind[1] - '0'; if (bind[0] == 't') s[i] = it->second.s; else u[i] = it->second.u; }
            if (cf != "-") { std::string d = load(cf); d.resize(192); D3D11_SUBRESOURCE_DATA sd = { d.data(), 0, 0 }; D3D11_BUFFER_DESC b = {}; b.ByteWidth = 192; b.BindFlags = D3D11_BIND_CONSTANT_BUFFER; ok(dev->CreateBuffer(&b, &sd, &cb), "constants"); }
            ctx->CSSetShader(cs[name], nullptr, 0); ctx->CSSetShaderResources(0, 8, s); ctx->CSSetUnorderedAccessViews(0, 8, u, nullptr); ctx->CSSetConstantBuffers(0, 1, &cb);
            ctx->Dispatch(gx, gy, 1);
            ID3D11ShaderResourceView* s0[8] = {}; ID3D11UnorderedAccessView* u0[8] = {}; ctx->CSSetShaderResources(0, 8, s0); ctx->CSSetUnorderedAccessViews(0, 8, u0, nullptr);
            if (cb) cb->Release();
        } else if (op == "save") {
            std::string file; l >> file; Res& r = res.at(name); ID3D11Resource* st; D3D11_MAPPED_SUBRESOURCE m;
            if (r.texel) { D3D11_TEXTURE2D_DESC t; ((ID3D11Texture2D*)r.r)->GetDesc(&t); t.Usage = D3D11_USAGE_STAGING; t.BindFlags = 0; t.CPUAccessFlags = D3D11_CPU_ACCESS_READ; ID3D11Texture2D* p; ok(dev->CreateTexture2D(&t, nullptr, &p), "staging"); st = p; }
            else { D3D11_BUFFER_DESC b; ((ID3D11Buffer*)r.r)->GetDesc(&b); b.Usage = D3D11_USAGE_STAGING; b.BindFlags = 0; b.MiscFlags = 0; b.CPUAccessFlags = D3D11_CPU_ACCESS_READ; ID3D11Buffer* p; ok(dev->CreateBuffer(&b, nullptr, &p), "staging"); st = p; }
            ctx->CopyResource(st, r.r); ok(ctx->Map(st, 0, D3D11_MAP_READ, 0, &m), "map"); std::ofstream f(file, std::ios::binary);
            for (UINT y = 0; y < (r.texel ? r.h : 1); y++) f.write((char*)m.pData + (size_t)y * m.RowPitch, r.texel ? r.w * r.texel : r.w);
            ctx->Unmap(st, 0); st->Release();
        } else die("unknown line: " + line);
    }
}
