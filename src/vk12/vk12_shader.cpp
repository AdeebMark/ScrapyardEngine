/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* HLSL to SPIR-V with glslang, and what the layer has to know about the result. */
#include "vk12_int.h"
#include <d3dcompiler.h>
#define ENABLE_HLSL 1
#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include <map>
#include <set>

namespace vk12 {
enum { OpImageTexelPointer = 60, OpExtension = 10, OpEntryPoint = 15, OpTypeInt = 21, OpTypeFloat = 22, OpTypeImage = 25, OpTypeSampler = 26, OpTypeStruct = 30, OpTypePointer = 32,
       OpVariable = 59, OpDecorate = 71, OpMemberDecorate = 72, OpDecorateId = 332, OpDecorateString = 5632, OpMemberDecorateString = 5633 };
enum { DecBufferBlock = 3, DecBuiltIn = 11, DecInvariant = 18, DecNonWritable = 24, DecLocation = 30, DecBinding = 33, DecCounter = 5634, DecSemantic = 5635 };

/* One place for each name, so that stages compiled one by one fit together. */
static int location_of(const char* sem)
{
    char name[32]; size_t n = 0; while (sem[n] && n < 31 && !(sem[n] >= '0' && sem[n] <= '9')) { name[n] = (char)toupper((unsigned char)sem[n]); n++; } name[n] = 0;
    const int i = atoi(sem + n);
    if (!strcmp(name, "ATTR")) return i;
    if (!strcmp(name, "COLOR")) return i;
    if (!strcmp(name, "FOG")) return 2 + i;
    if (!strcmp(name, "TEXCOORD")) return 4 + i;
    return -1;
}

static bool fit_together(std::vector<uint32_t>& w, bool fragment, std::string& log)
{
    std::map<uint32_t, std::string> sem;
    for (size_t i = 5; i < w.size(); i += w[i] >> 16) if ((w[i] & 0xFFFF) == OpDecorateString && w[i + 2] == DecSemantic) sem[w[i + 1]] = (const char*)&w[i + 3];
    /* Atomics on an image want its format written down; everywhere else it stays open. */
    std::map<uint32_t, uint32_t> points, var_type; std::set<uint32_t> atomic;
    for (size_t i = 5; i < w.size(); i += w[i] >> 16) switch (w[i] & 0xFFFF) {
        case OpTypePointer: points[w[i + 1]] = w[i + 3]; break;
        case OpVariable: var_type[w[i + 2]] = w[i + 1]; break;
        case OpImageTexelPointer: atomic.insert(points[var_type[w[i + 3]]]); break; }
    for (size_t i = 5; i < w.size(); i += w[i] >> 16) if ((w[i] & 0xFFFF) == OpTypeImage && atomic.count(w[i + 1])) w[i + 8] = 33;      /* R32ui */
    std::vector<uint32_t> o(w.begin(), w.begin() + 5); o.reserve(w.size());
    for (size_t i = 5; i < w.size(); i += w[i] >> 16) {
        const uint32_t op = w[i] & 0xFFFF, n = w[i] >> 16;
        if (op == OpDecorateString || op == OpMemberDecorateString || (op == OpDecorateId && w[i + 2] == DecCounter)) continue;
        if (op == OpExtension && (strstr((const char*)&w[i + 1], "SPV_GOOGLE_"))) continue;
        const size_t at = o.size(); o.insert(o.end(), w.begin() + i, w.begin() + i + n);
        /* Position is invariant: the same place in every pass over the same thing. */
        if (!fragment && op == OpDecorate && w[i + 2] == DecBuiltIn && w[i + 3] == 0) { o.push_back(3u << 16 | OpDecorate); o.push_back(w[i + 1]); o.push_back(DecInvariant); }
        if (!fragment && op == OpMemberDecorate && w[i + 3] == DecBuiltIn && w[i + 4] == 0) { o.push_back(4u << 16 | OpMemberDecorate); o.push_back(w[i + 1]); o.push_back(w[i + 2]); o.push_back(DecInvariant); }
        if (op == OpDecorate && w[i + 2] == DecLocation) {
            auto s = sem.find(w[i + 1]);
            if (s != sem.end() && _strnicmp(s->second.c_str(), "SV_", 3)) {
                const int l = location_of(s->second.c_str());
                if (l < 0) { log = "no location for the semantic " + s->second; return false; }
                o[at + 3] = (uint32_t)l;
            }
        }
    }
    w.swap(o); return true;
}

bool reflect(const uint32_t* w, size_t words, Shader& s)
{
    struct T { uint32_t op, a, b, c, d; }; std::map<uint32_t, T> ty; std::map<uint32_t, uint32_t> bind; std::map<uint32_t, bool> old_ssbo;
    if (words < 6 || w[0] != 0x07230203) return false;
    s.binds.clear();
    for (size_t i = 5; i < words; i += w[i] >> 16) {
        const uint32_t op = w[i] & 0xFFFF; if (!(w[i] >> 16)) return false;
        switch (op) {
        case OpEntryPoint: s.entry = (const char*)&w[i + 3]; break;
        case OpDecorate: if (w[i + 2] == DecBinding) bind[w[i + 1]] = w[i + 3]; else if (w[i + 2] == DecBufferBlock) old_ssbo[w[i + 1]] = true; break;
        case OpTypeInt: case OpTypeFloat: case OpTypeSampler: case OpTypeStruct: ty[w[i + 1]] = { op, 0, 0, 0, 0 }; break;
        case OpTypeImage: ty[w[i + 1]] = { op, w[i + 2], w[i + 3], w[i + 7], w[i + 5] }; break;      /* sampled type, dim, sampled 1 or storage 2, arrayed */
        case OpTypePointer: ty[w[i + 1]] = { op, w[i + 2], w[i + 3], 0, 0 }; break;
        case OpVariable: {
            auto b = bind.find(w[i + 2]); if (b == bind.end()) break;
            const T p = ty[w[i + 1]], t = ty[p.b]; Bind r{}; r.binding = b->second;
            if (t.op == OpTypeSampler) r.type = VK_DESCRIPTOR_TYPE_SAMPLER;
            else if (t.op == OpTypeImage) {
                r.type = t.c == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                if (t.b == 5) r.type = t.c == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
                r.dim = t.b == 2 ? VK_IMAGE_VIEW_TYPE_3D : t.b == 3 ? VK_IMAGE_VIEW_TYPE_CUBE : t.d ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
                r.integer = ty[t.a].op == OpTypeInt;
            } else if (p.a == 12 || old_ssbo.count(p.b)) r.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
            else r.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
            s.binds.push_back(r); break; }
        }
    }
    return !s.entry.empty();
}
} // namespace vk12
using namespace vk12;

static HRESULT text_blob(const char* t, ID3DBlob** out)
{
    if (!out) return S_OK;
    const size_t n = strlen(t) + 1; ID3DBlob* b = nullptr; if (FAILED(D3DCreateBlob(n, &b))) return E_OUTOFMEMORY;
    memcpy(b->GetBufferPointer(), t, n); *out = b; return S_OK;
}

/* `Texture2D rsx_tex[16] : register(t0);`, used with numbers only, becomes single ones (rsx_tex_3 : register(t3)) of which
 * glslang keeps those in use: a table of sixteen would have to be filled for every draw. */
static std::string without_arrays(std::string t)
{
    for (size_t at; (at = t.find("RWBuffer<uint>")) != std::string::npos;) t.replace(at, 8, "RWStructuredBuffer");      /* the same memory without a view of its own */
    for (size_t at = 0; (at = t.find(" : register(", at)) != std::string::npos; at++) {
        if (at < 4 || t[at - 1] != ']') continue;
        const size_t line = t.rfind('\n', at) + 1, open = t.rfind('[', at), end = t.find(");", at); if (open == std::string::npos || open < line || end == std::string::npos) continue;
        const char kind = t[at + 12]; if (kind != 't' && kind != 's') continue;
        size_t a = open; while (a > line && (isalnum((unsigned char)t[a - 1]) || t[a - 1] == '_')) a--;
        const std::string type = t.substr(line, a - line), name = t.substr(a, open - a), with = name + "["; const int count = atoi(&t[open + 1]), base = atoi(&t[at + 13]);
        bool plain = true; for (size_t i = end; plain && (i = t.find(with, i)) != std::string::npos; i++) { size_t k = i + with.size(); if (!isdigit((unsigned char)t[k])) plain = false; while (isdigit((unsigned char)t[k])) k++; if (t[k] != ']') plain = false; }
        if (!plain || count < 1 || count > 64) continue;
        std::string decl; for (int i = 0; i < count; i++) decl += type + name + "_" + std::to_string(i) + " : register(" + kind + std::to_string(base + i) + "); ";
        std::string rest = t.substr(end + 2), out; size_t from = 0;
        for (size_t i; (i = rest.find(with, from)) != std::string::npos;) { const size_t k = i + with.size(), z = rest.find(']', k); out.append(rest, from, i - from); out += name + "_" + rest.substr(k, z - k); from = z + 1; }
        out.append(rest, from, std::string::npos); t = t.substr(0, line) + decl + out; at = line + decl.size() - 1;
    }
    return t;
}

extern "C" HRESULT WINAPI vk12_compile(LPCVOID text, SIZE_T len, LPCSTR name, const D3D_SHADER_MACRO* macros, ID3DInclude*, LPCSTR entry,
                                       LPCSTR model, UINT, UINT, ID3DBlob** out, ID3DBlob** err)
{
    static const bool ready = glslang::InitializeProcess();
    if (err) *err = nullptr;
    *out = nullptr;
    const EShLanguage lang = model[0] == 'v' ? EShLangVertex : model[0] == 'p' ? EShLangFragment : model[0] == 'g' ? EShLangGeometry : EShLangCompute;
    if (!ready) { text_blob("glslang did not start", err); return E_FAIL; }
    std::string pre = "#define RSX_FRAGCOORD_W_IS_RCP 1\n#define RSX_VULKAN 1\n";
    for (; macros && macros->Name; macros++) pre += std::string("#define ") + macros->Name + " " + (macros->Definition ? macros->Definition : "") + "\n";
    const EShMessages msgs = (EShMessages)(EShMsgSpvRules | EShMsgVulkanRules | EShMsgReadHlsl | EShMsgHlslOffsets | EShMsgHlslLegalization);
    const std::string single = without_arrays(std::string((const char*)text, strnlen((const char*)text, len)));
    glslang::TShader sh(lang); const char* str = single.c_str(); const int n = (int)single.size(); const char* nm = name ? name : "shader";
    sh.setStringsWithLengthsAndNames(&str, &n, &nm, 1);
    sh.setEnvInput(glslang::EShSourceHlsl, lang, glslang::EShClientVulkan, 100);
    sh.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_3);
    sh.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_6);
    sh.setEnvTargetHlslFunctionality1();                                  /* the semantics' names, for fit_together */
    sh.setPreamble(pre.c_str()); sh.setEntryPoint(entry); sh.setSourceEntryPoint(entry);
    sh.setAutoMapBindings(true); sh.setAutoMapLocations(true); sh.setNoStorageFormat(true); sh.setNanMinMaxClamp(true); sh.setHlslIoMapping(true);      /* a buffer only read counts as t, not as u */
    const unsigned base = stage_base(lang == EShLangFragment ? VK_SHADER_STAGE_FRAGMENT_BIT : lang == EShLangGeometry ? VK_SHADER_STAGE_GEOMETRY_BIT : VK_SHADER_STAGE_VERTEX_BIT);
    sh.setShiftBinding(glslang::EResUbo, base + AT_B); sh.setShiftBinding(glslang::EResUav, base + AT_U);
    sh.setShiftBinding(glslang::EResTexture, base + AT_T); sh.setShiftBinding(glslang::EResSampler, base + AT_S); sh.setShiftBinding(glslang::EResSsbo, base + AT_U);
    std::string log;
    glslang::TProgram pr; std::vector<uint32_t> spv;
    if (!sh.parse(GetDefaultResources(), 100, false, msgs)) log = std::string(sh.getInfoLog()) + sh.getInfoDebugLog();
    else { pr.addShader(&sh);
        if (!pr.link(msgs) || !pr.mapIO()) log = std::string("link: ") + pr.getInfoLog();
        else { spv::SpvBuildLogger lg; glslang::SpvOptions o; o.disableOptimizer = false;
            glslang::GlslangToSpv(*pr.getIntermediate(lang), spv, &lg, &o);
            if (spv.empty()) log = "no SPIR-V: " + lg.getAllMessages(); else fit_together(spv, lang == EShLangFragment || lang == EShLangCompute, log); } }
    static const char* const dump = getenv("VK12_DUMP");      /* a folder: every shader's text and result */
    if (dump && *dump) { static std::atomic<unsigned> k; char p[MAX_PATH]; const unsigned i = k++;
        snprintf(p, sizeof p, "%s\\%05u_%s.hlsl", dump, i, model); if (FILE* f = fopen(p, "wb")) { fwrite(pre.data(), 1, pre.size(), f); fwrite(text, 1, len, f); fclose(f); }
        snprintf(p, sizeof p, "%s\\%05u_%s.spv", dump, i, model); if (FILE* f = fopen(p, "wb")) { fwrite(spv.data(), 4, spv.size(), f); fclose(f); } }
    if (!log.empty() || spv.empty()) { text_blob(log.c_str(), err); return E_FAIL; }
    ID3DBlob* b = nullptr; if (FAILED(D3DCreateBlob(spv.size() * 4, &b))) return E_OUTOFMEMORY;
    memcpy(b->GetBufferPointer(), spv.data(), spv.size() * 4); *out = b; return S_OK;
}
