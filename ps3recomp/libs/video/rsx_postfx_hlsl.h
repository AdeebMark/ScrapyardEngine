/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Shaders of the post-processing pass that runs on the graphics card instead of
 * SPU jobs (rsx_live_draw_postfx_*, rsx_live_draw.c). Written from the formulas in
 * Scrapyard Engine's docs/postfx.md; checked there against recorded passes.
 *
 * Colours in the RGBA8 textures are RGB x multiplier in A, as the SPU jobs keep
 * them: dec() gives 0..65025 (256 = 1.0), enc() packs with M = whole part of the
 * largest channel + 1, rounding down. One entry point per pass; b0 = 48 floats.
 *
 * RS = RSX_RENDER_SCALE: the picture has RS times the title's pixels each way. Distances
 * in pixels are the title's, so they are taken RS times; with RS 1 nothing changes.
 * c11 = width and height of the view, its first row in the layers, its number: split screen is
 * two views, one above the other in the layers, each run as a picture of its own. */
#ifndef RSX_POSTFX_HLSL_H
#define RSX_POSTFX_HLSL_H
static const char rsx_postfx_hlsl[] =
"cbuffer C : register(b0) { float4 c[12]; };\n"
"Texture2D<float4> t0 : register(t0);\n"
"Texture2D<float4> t1 : register(t1);\n"
"Texture2D<float4> t4 : register(t4);\n"
"ByteAddressBuffer r0 : register(t2);\n"
"ByteAddressBuffer r1 : register(t3);\n"
"RWTexture2D<unorm float4> u0 : register(u0);\n"
"RWTexture2D<unorm float4> u1 : register(u1);\n"
"RWTexture2D<float4> f0 : register(u2);\n"
"RWBuffer<uint> s0 : register(u2);\n"
"float3 dec(float4 t) { float4 v = round(t * 255); return v.rgb * v.a; }\n"
"float top(float3 v) { return max(v.r, max(v.g, v.b)); }\n"
"float4 enc(float3 v) { float M = min(floor(top(v) / 256) + 1, 255); return float4(min(floor(v / M), 255), M) / 255; }\n"
"uint2 size0() { uint w, h; t0.GetDimensions(w, h); return uint2(w, h); }\n"

/* r0 = the title's layers, as in its memory: light 1 and light 2 (A R G B), depth
 * and stencil, full size, 1280x704 or less; then the particles, half size, half floats, R G B and how
 * much of the picture they cover. c1.w = 1: RS times that size each way, and in the
 * card's own byte order (R G B A, little-endian halves). */
"static const uint AT_E = 3604480, AT_F = 7208960, AT_A = 10813440;\n"
"uint swap(uint v) { return (v << 24) | ((v & 0xFF00) << 8) | ((v >> 8) & 0xFF00) | (v >> 24); }\n"
"uint cell(uint at, uint2 p, uint part, uint bytes) { uint w = (uint)c[11].x / part; p.y += (uint)c[11].z / part * RS; if (c[1].w > 0) return at * RS * RS + (p.y * w * RS + p.x) * bytes; p /= RS; return at + (p.y * w + p.x) * bytes; }\n"
"float3 layer(uint at, uint2 p) { uint e = r0.Load(cell(at, p, 1, 4)); if (c[1].w > 0) e = (e << 8) | (e >> 24); return float3((e >> 8) & 255, (e >> 16) & 255, e >> 24) * (e & 255); }\n"
"uint depth24(uint2 p) { return swap(r0.Load(cell(AT_F, p, 1, 4))) >> 8; }\n"

/* Half size: distance (1 = far) and depth of the farthest of 2x2. c0.x, y = depth scale, offset. */
"[numthreads(8, 8, 1)]\n"
"void depth_half(uint3 id : SV_DispatchThreadID) {\n"
"    uint2 p = id.xy * 2; uint d = max(max(depth24(p), depth24(p + uint2(1, 0))), max(depth24(p + uint2(0, 1)), depth24(p + uint2(1, 1))));\n"
"    float f = d / 16777216.0; f0[id.xy] = float4(1 / (f * c[0].x + c[0].y), f, 0, 0); }\n"

/* Ambient occlusion: 16 pairs of opposite points around the pixel, one of four
 * sets by row, a point set per column of four. r1 = x, y, depth step, weight, 1024
 * bytes each. t0 = depth_half. c0.z = radius, c0.w = its part that darkens, c1.x = amount. */
"float ao_one(float z, float s, float dz, float k) { return dz + z - s < 0 ? 2 : saturate((z - s) * k - 1); }\n"
"[numthreads(8, 8, 1)]\n"
"void ao(uint3 id : SV_DispatchThreadID) {\n"
"    int2 p = id.xy, m = int2(size0()) - 1; float z = t0[p].x, o = 1;\n"
"    if (z < 1) {\n"
"        float R = c[0].z * z, k = 1 / (c[0].w * R), s = 0;\n"
"        uint at = ((id.y / RS + 2) & 3) * 256 + (id.x / RS & 3) * 4;\n"
"        for (uint i = 0; i < 16; i++, at += 16) {\n"
"            int2 d = int2(r1.Load(at), r1.Load(at + 1024)) * RS;\n"
"            float dz = asfloat(r1.Load(at + 2048)) * R, w = asfloat(r1.Load(at + 3072)) * k;\n"
"            s += ao_one(z, t0[clamp(p + d, 0, m)].x, dz, w) + ao_one(z, t0[clamp(p - d, 0, m)].x, -dz, w);\n"
"        }\n"
"        o = s * c[1].x / 32 + 1 - c[1].x;\n"
"    }\n"
"    f0[p] = o; }\n"

/* Its blur, 5 pixels (1 2 2 2 1), over pixels at nearly the same distance or on one
 * slope with the middle one. t0 = occlusion, t1 = depth_half. c1.y = size of a pixel
 * at distance 1, c1.z = cosine. */
"float slope(float a, float b, float q) { float s = a * b + q; return s * s > (a * a + q) * (b * b + q) * c[1].z * c[1].z ? 1 : 0; }\n"
"float near(float a, float b) { return min(a, b) > max(a, b) * 0.99 ? 1 : 0; }\n"
"float ao_blur(int2 p, int2 d) {\n"
"    int2 m = int2(size0()) - 1, q[5]; float z[5], v[5];\n"
"    for (int i = 0; i < 5; i++) {\n"
"        int2 n = p + d * (i - 2) * RS; if (d.x) n.x += n.x < 0 ? 4 * RS : n.x > m.x ? -4 * RS : 0; else n.y = clamp(n.y, 0, m.y);\n"
"        z[i] = t1[n].x; v[i] = t0[n].x; }\n"
"    float a = c[1].y * z[2]; a *= a;\n"
"    float d0 = z[1] - z[0], d1 = z[2] - z[1], d2 = z[3] - z[2], d3 = z[4] - z[3];\n"
"    float s01 = slope(d0, d1, a), s12 = slope(d1, d2, a), s23 = slope(d2, d3, a);\n"
"    float w0 = max(near(z[0], z[2]), s01), w1 = 2 * max(near(z[1], z[2]), max(s01, s12));\n"
"    float w3 = 2 * max(near(z[3], z[2]), max(s12, s23)), w4 = max(near(z[4], z[2]), s23);\n"
"    return (2 * v[2] + w0 * v[0] + w1 * v[1] + w3 * v[3] + w4 * v[4]) / (2 + w0 + w1 + w3 + w4); }\n"
"[numthreads(8, 8, 1)]\n"
"void ao_blur_x(uint3 id : SV_DispatchThreadID) { f0[id.xy] = ao_blur(id.xy, int2(1, 0)); }\n"
"[numthreads(8, 8, 1)]\n"
"void ao_blur_y(uint3 id : SV_DispatchThreadID) { f0[id.xy] = ao_blur(id.xy, int2(0, 1)); }\n"

/* Light 1 x occlusion + light 2 = the picture (u0); occlusion and particles are
 * enlarged by nearness and depth. u1 = particles full size, f0 = how much of the
 * picture they cover, 0..255. t0 = occlusion, t1 = depth_half. */
"float hf(uint h) { return asfloat((h << 13) + (h ? 0x38000000 : 0)); }\n"
"float4 particle(int2 p) { uint at = cell(AT_A, p, 2, 8), a = r0.Load(at), b = r0.Load(at + 4);\n"
"    if (c[1].w > 0) { a = (a << 16) | (a >> 16); b = (b << 16) | (b >> 16); } else { a = swap(a); b = swap(b); }\n"
"    return float4(float3(hf(a >> 16), hf(a & 0xFFFF), hf(b >> 16)) * 32 * 256, hf(b & 0xFFFF)); }\n"
"[numthreads(8, 8, 1)]\n"
"void join(uint3 id : SV_DispatchThreadID) {\n"
"    int2 p = id.xy, m = int2(size0()) - 1, h = p / 2, o = (p & 1) * 2 - 1; float d = depth24(p) / 16777216.0;\n"
"    float s = 0, a = 0; float4 v = 0;\n"
"    for (int k = 0; k < 4; k++) {\n"
"        int2 q = clamp(h + o * int2(k & 1, k >> 1), 0, m); float w = (k == 0 ? 9 : k == 3 ? 1 : 3) / (abs(d - t1[q].y) + 0.00001);\n"
"        s += w; a += w * t0[q].x; v += w * particle(q); }\n"
"    a /= s; v /= s; a = a > 1 ? (a - 1) * (a - 1) + 1 : a * a;\n"
"    u0[p] = enc(layer(0, p) * a + layer(AT_E, p)); u1[p] = enc(v.rgb); f0[p] = min(floor(v.a * 256), 255); }\n"

/* Motion and focus of every pixel: x, y (signed, quarter pixels), length (eighths),
 * blur by distance (256 = full). r0 = the layers (stencil / 2 = object),
 * r1 = the objects' 4x4 matrices, to the picture before. c0..c2 = first ray, its
 * steps down and across, c3 = camera, c4 = depth scale, offset, shutter, motion an
 * object may have, c5 = longest motion, near focus slope and offset, c6 = far. */
"[numthreads(8, 8, 1)]\n"
"void motion(uint3 id : SV_DispatchThreadID) {\n"
"    uint e = r0.Load(cell(AT_F, id.xy, 1, 4)), ob = e >> 25; const bool world = ob == 0 || (c[6].z > 0 && asfloat(r1.Load(ob * 64 + 8)) == 1);\n"
"    uint dz = ((e & 255) << 16) | (e & 0xFF00) | ((e >> 16) & 255);\n"
"    float2 xy = (id.xy + 0.5) / RS; float z = 1 / (dz / 16777216.0 * c[4].x + c[4].y);\n"
"    float3 w = (c[0].xyz + c[1].xyz * xy.y + c[2].xyz * xy.x) * z + c[3].xyz;\n"
"    float4 q = mul(float4(w, 1), float4x4(asfloat(r1.Load4(ob * 64)), asfloat(r1.Load4(ob * 64 + 16)),\n"
"                                          asfloat(r1.Load4(ob * 64 + 32)), asfloat(r1.Load4(ob * 64 + 48))));\n"
"    float2 v = ((q.xy / q.w * float2(0.5, -0.5) + 0.5) * c[11].xy - xy) * c[4].z;\n"
"    float l = length(v), il = l > 0 ? 1 / l : 0, cut = min(l, world ? 0 : c[4].w), left = l - cut;\n"
"    float s = left > c[5].x ? il * c[5].x : 1;\n"
"    int2 m = int2((v - v * cut * il) * s * 67108864) >> 24;\n"
"    float f = saturate(max(z * c[5].y + c[5].z, z * c[6].x + c[6].y));\n"
"    u0[id.xy] = float4(m.x & 255, m.y & 255, min(floor(left * s * 8), 255), min(floor(f * 256), 255)) / 255; }\n"

/* Distance blur: half size, colours weighted by their blur; 7 pixels each way;
 * then over the picture by the pixel's own blur. t0 = picture, t1 = motion, t4 = blurred. */
"float3 val(float4 t) { return dec(t) / 256; }\n"
"float4 enc_low(float3 v) { return enc(max(v * 256 - 0.002, 0)); }\n"
"[numthreads(8, 8, 1)]\n"
"void focus_half(uint3 id : SV_DispatchThreadID) {\n"
"    float4 s = 0;\n"
"    for (uint k = 0; k < 4; k++) { uint2 p = id.xy * 2 + uint2(k & 1, k >> 1); float w = round(t1[p].a * 255) / 256; s += float4(val(t0[p]) * w, w); }\n"
"    f0[id.xy] = s; }\n"
"static const float K[4] = { 20 / 64.0, 15 / 64.0, 6 / 64.0, 1 / 64.0 };\n"
"float4 focus7(int2 p, int2 d) { float4 s = t0[p] * K[0]; for (int i = 1; i < 4 * RS; i++) { float w = lerp(K[i / RS], i / RS < 3 ? K[min(i / RS + 1, 3)] : 0, float(i % RS) / RS); s += w * (t0.Load(int3(p + d * i, 0)) + t0.Load(int3(p - d * i, 0))); } return s / RS; }\n"
"[numthreads(8, 8, 1)]\n"
"void focus_x(uint3 id : SV_DispatchThreadID) { f0[id.xy] = focus7(id.xy, int2(1, 0)); }\n"
"[numthreads(8, 8, 1)]\n"
"void focus_y(uint3 id : SV_DispatchThreadID) { float4 s = focus7(id.xy, int2(0, 1)); f0[id.xy] = s.w > 0 ? s / s.w : 0; }\n"
"[numthreads(8, 8, 1)]\n"
"void focus_mix(uint3 id : SV_DispatchThreadID) {\n"
"    float w = round(t1[id.xy].a * 255) / 256; float4 o = t0[id.xy];\n"
"    if (w > 0) {\n"
"        int2 p = id.xy, a = (p + 1) / 2 - 1; float2 f = (p & 1) ? 0.25 : 0.75;\n"
"        float3 b = lerp(lerp(t4.Load(int3(a, 0)).rgb, t4.Load(int3(a + int2(1, 0), 0)).rgb, f.x),\n"
"                        lerp(t4.Load(int3(a + int2(0, 1), 0)).rgb, t4.Load(int3(a + 1, 0)).rgb, f.x), f.y);\n"
"        float3 v = val(o); o = enc_low(v + (b - v) * w);\n"
"    }\n"
"    u0[id.xy] = o; }\n"

/* Motion blur: samples each way (0, 1, 2, 4, 6, 8) by the longest motion of the
 * 64x88 tile, weighted by their own motion. t0 = picture, t1 = motion, t4 = tiles.
 * SMOOTH_BLUR (LD_SMOOTH_BLUR, not the title's): 8 samples over a long motion are up to
 * 4 pixels apart and showed as copies of every edge; up to 4 times as many, same length. */
"groupshared uint g_max;\n"
"[numthreads(8, 11, 1)]\n"
"void motion_max(uint3 id : SV_DispatchThreadID, uint3 grp : SV_GroupID, uint gi : SV_GroupIndex) {\n"
"    if (gi == 0) g_max = 0;\n"
"    GroupMemoryBarrierWithGroupSync();\n"
"    float m = 0; for (uint k = 0; k < 64 * RS * RS; k++) m = max(m, t0[id.xy * 8 * RS + uint2(k % (8 * RS), k / (8 * RS))].b);\n"
"    InterlockedMax(g_max, (uint)round(m * 255));\n"
"    GroupMemoryBarrierWithGroupSync();\n"
"    if (gi == 0) { uint n = g_max >> 3; u0[grp.xy] = (n > 6 ? 8 : n > 4 ? 6 : n > 2 ? 4 : n) / 255.0; }\n"
"}\n"
"float4 moved(int2 p) { float w = round(t1.Load(int3(p, 0)).b * 255); return float4(val(t0.Load(int3(p, 0))) * w, w); }\n"
"[numthreads(8, 8, 1)]\n"
"void motion_blur(uint3 id : SV_DispatchThreadID) {\n"
"    int2 p = id.xy; float4 m = round(t1[p] * 255), o = t0[p]; int n = (int)round(t4[id.xy / (uint2(64, 88) * RS)].r * 255);\n"
"    if (n > 0 && m.b > 0) {\n"
"        int2 v = int2(m.xy); v = (v > 127 ? v - 256 : v) * 256;\n"
"        int2 q = n == 1 ? v : n == 2 ? v >> 1 : n == 4 ? v >> 2 : n == 6 ? (v >> 3) + (v >> 5) : v >> 3;\n"
"        float4 s = moved(p);\n"
"        int f = 1;\n"
"#ifdef SMOOTH_BLUR\n"
"        if (n == 8) f = clamp((int(m.b) + 63) / 64, 1, 4);\n"
"        f *= RS;\n"
"#endif\n"
"        for (int k = 1; k <= n * f; k++) { int2 d = (k * q * RS / f + 511) >> 10; s += moved(p + d) + moved(p - d - int2(d.y < 0 ? 1 : 0, 0)); }\n"
"        o = enc_low(s.rgb / s.w);\n"
"    }\n"
"    u0[p] = o; }\n"

/* Particles over the picture, exposure, bright part for the bloom, brightness
 * of 4 x 16 tiles. One thread = 2x2 pixels, one group = 16x22. t1 = particle
 * colours, t4 = how much of the picture they cover (0..255).
 * c0 = exposure, start and most of the bright part. */
"groupshared uint g_log;\n"
"[numthreads(8, 11, 1)]\n"
"void MIX(uint3 id : SV_DispatchThreadID, uint3 grp : SV_GroupID, uint gi : SV_GroupIndex) {\n"
"    if (gi == 0) g_log = 0;\n"
"    GroupMemoryBarrierWithGroupSync();\n"
"    uint2 wh = size0(); float3 glow = 0; float lg = 0;\n"
"    for (uint k = 0; k < 4; k++) {\n"
"        uint2 p = id.xy * 2 + uint2(k & 1, k >> 1);\n"
"#ifdef LIT\n"
"        float3 v = min(max(t0[p].rgb, 0), 254);\n"
"#else\n"
"        float3 v = (dec(t0[p]) * (1 - t4[p].x / 255) + dec(t1[p])) / 256;\n"
"#endif\n"
"        lg += log2(1 + dot(v, float3(0.2126, 0.7152, 0.0722)));\n"
"        v *= c[0].x;\n"
"        float M = floor(top(v)) + 1, ex = clamp(M - c[0].y, 0, c[0].z);\n"
"        float3 q = v / M;\n"
"        u0[p] = float4(min(floor(q * 256), 255), min(floor(M - ex), 255)) / 255;\n"
"        glow += q * ex;\n"
"    }\n"
"    u1[id.xy] = enc(glow * 16);\n"
"    InterlockedAdd(g_log, (uint)(lg * 16384 / (RS * RS) + 0.5));\n"
"    GroupMemoryBarrierWithGroupSync();\n"
"    if (gi == 0) { uint old; InterlockedAdd(s0[((uint)c[11].w * 8 + grp.y / (2 * RS)) * 4 + grp.x / ((uint)c[11].x / 64 * RS)], g_log, old); }\n"
"}\n"

/* With DLSS (rsx_upscale.h) mix comes in two: light = the picture with its particles as plain
 * numbers, 1 = 1.0; then DLSS; then mix_lit = mix without the particles. enlarge: without DLSS,
 * when the scene is smaller than the picture (LIT_RS = how many times, both ways). */
"[numthreads(8, 8, 1)]\n"
"void light(uint3 id : SV_DispatchThreadID) { uint2 p = id.xy; f0[p] = float4((dec(t0[p]) * (1 - t4[p].x / 255) + dec(t1[p])) / 256, 1); }\n"
"[numthreads(8, 8, 1)]\n"
"void enlarge(uint3 id : SV_DispatchThreadID) {\n"
"    int2 m = int2(size0()) - 1; float2 q = (id.xy + 0.5) / LIT_RS - 0.5, f = q - floor(q); int2 a = clamp(int2(floor(q)), 0, m), b = clamp(int2(floor(q)) + 1, 0, m);\n"
"    f0[id.xy] = lerp(lerp(t0[a], t0[int2(b.x, a.y)], f.x), lerp(t0[int2(a.x, b.y)], t0[b], f.x), f.y); }\n"

/* 9 pixels across, then 9 down (f0 between the two). */
"static const float B[5] = { 70 / 256.0, 56 / 256.0, 28 / 256.0, 8 / 256.0, 1 / 256.0 };\n"
"[numthreads(8, 8, 1)]\n"
"void blur_x(uint3 id : SV_DispatchThreadID) {\n"
"    int2 p = id.xy, m = int2(size0()) - 1; float3 s = B[0] * dec(t0[p]);\n"
"    for (int i = 1; i < 5; i++) s += B[i] * (dec(t0[int2(max(p.x - i, 0), p.y)]) + dec(t0[int2(min(p.x + i, m.x), p.y)]));\n"
"    f0[p] = float4(s, 1); }\n"
"[numthreads(8, 8, 1)]\n"
"void blur_y(uint3 id : SV_DispatchThreadID) {\n"
"    int2 p = id.xy, m = int2(size0()) - 1; float3 s = B[0] * t0[p].rgb;\n"
"    for (int i = 1; i < 5; i++) s += B[i] * (t0[int2(p.x, max(p.y - i, 0))].rgb + t0[int2(p.x, min(p.y + i, m.y))].rgb);\n"
"    u0[p] = enc(s + 0.01); }\n"
"[numthreads(8, 8, 1)]\n"
"void halve(uint3 id : SV_DispatchThreadID) {\n"
"    uint2 p = id.xy * 2;\n"
"    u0[id.xy] = enc((dec(t0[p]) + dec(t0[p + uint2(1, 0)]) + dec(t0[p + uint2(0, 1)]) + dec(t0[p + uint2(1, 1)])) / 4); }\n"

/* RS x RS pixels to one: the bright part, before the bloom. */
"[numthreads(8, 8, 1)]\n"
"void shrink(uint3 id : SV_DispatchThreadID) {\n"
"    float3 s = 0; for (uint k = 0; k < RS * RS; k++) s += dec(t0[id.xy * RS + uint2(k % RS, k / RS)]);\n"
"    u0[id.xy] = enc(s / (RS * RS)); }\n"

/* The picture t1, z times smaller, at pixel p, bilinear. */
"float3 up(int2 p, int z) {\n"
"    uint w, h; t1.GetDimensions(w, h); int2 m = int2(w, h) - 1;\n"
"    float2 q = (p + 0.5) / z - 0.5, f = q - floor(q); int2 a = int2(floor(q)), b = min(a + 1, m); a = max(a, 0);\n"
"    return lerp(lerp(dec(t1[a]), dec(t1[int2(b.x, a.y)]), f.x), lerp(dec(t1[int2(a.x, b.y)]), dec(t1[b]), f.x), f.y); }\n"
"[numthreads(8, 8, 1)]\n"
"void add_up(uint3 id : SV_DispatchThreadID) { u0[id.xy] = enc(dec(t0[id.xy]) + up(int2(id.xy), 2)); }\n"

/* Lens flare: eight scaled, tinted copies (nearest pixel) of the picture faded
 * out from the centre. c0..c7 = tint and scale, c8.x = strength. */
"[numthreads(8, 8, 1)]\n"
"void flare(uint3 id : SV_DispatchThreadID) {\n"
"    int2 wh = size0(), hw = wh / 2; float2 n = 2 * float2(id.xy) / wh - 1; float3 s = 0;\n"
"    for (int k = 0; k < 8; k++) {\n"
"        float2 at = trunc(-n * hw / c[k].w); int2 q = int2(at);\n"
"        if (any(q < -hw) || any(q >= hw)) continue;\n"
"        q += hw; float2 r = 2 * (at + hw) / wh - 1; float d = dot(r, r);\n"
"        s += dec(round(255 * enc(dec(t0[q]) * max(0, 1 - d * d))) / 255) * c[k].rgb;\n"
"    }\n"
"    u0[id.xy] = enc(s * c[8].x); }\n"

/* Final picture: bloom t1, filmic curve, saturation, tint, darker corners, table r1.
 * c0 = gain, white, A, B; c1 = C, D, E, F; c2 = tint, saturation; c3 = corner
 * colour; c4 = x0, y0, x1, y1 of the corner distance; c5.x = 1 / curve(white). */
"float3 curve(float3 x) { float A = c[0].z, Bb = c[0].w, Cc = c[1].x, D = c[1].y, E = c[1].z, F = c[1].w;\n"
"    return (x * (A * x + Cc * Bb) + D * E) / (x * (A * x + Bb) + D * F) - E / F; }\n"
"float table(float v) { uint i = (uint)clamp(v * 4096, 0, 4095); return (r1.Load(i & ~3u) >> ((i & 3) * 8)) & 255; }\n"
/* HDR: from where the curve reaches 0.6 on, the light goes on straight with the slope it has there; what that is more than
 * the picture can hold goes beside it, in linear light, 1 = the picture's white (rsx_hdr.h). Mostly in the colour the picture
 * has there: the curve bleaches a flame towards yellow, and the light by itself would make it orange again. */
"#ifdef HDR\n"
"RWTexture2D<float3> hx : register(u1);\n"
"float3 straight(float3 x, float3 v) {\n"
"    float A = c[0].z, B0 = c[0].w, CB = c[1].x * B0, DE = c[1].y * c[1].z, DF = c[1].y * c[1].w, W = c[5].x, u = 0.6 / W + c[1].z / c[1].w;\n"
"    float p = A * (1 - u), q = CB - u * B0, r = DE - u * DF, d = q * q - 4 * p * r; if (p <= 0 || d < 0) return v;\n"
"    float a = (sqrt(d) - q) / (2 * p), n = (A * a + CB) * a + DE, m = (A * a + B0) * a + DF, k = ((2 * A * a + CB) * m - n * (2 * A * a + B0)) / (m * m) * W;\n"
"    return x > a ? 0.6 + k * (x - a) : v; }\n"
"#endif\n"
"[numthreads(8, 8, 1)]\n"
"void final(uint3 id : SV_DispatchThreadID) {\n"
"    float3 x = (dec(t0[id.xy]) + c[0].x * up(int2(id.xy), 2 * RS)) / 4096, v = curve(x) * c[5].x;\n"
"    float2 at = int2(id.xy); at += 0.0; float2 e = c[4].xy + (c[4].zw - c[4].xy) * at / size0();\n"
"    float3 q = lerp(dot(v, float3(0.2126, 0.7152, 0.0722)).xxx, v, c[2].w) * c[2].rgb;\n"
"    q += (c[3].rgb - q) * min(1, dot(e, e));\n"
"#ifdef HDR\n"
"    float3 y = straight(x, v); y = lerp(dot(y, float3(0.2126, 0.7152, 0.0722)).xxx, y, c[2].w) * c[2].rgb; y += (c[3].rgb - y) * min(1, dot(e, e));\n"
"    float3 s = saturate(q); float a = max(s.r, max(s.g, s.b)), b = max(y.r, max(y.g, y.b));\n"
"    hx[id.xy] = min(0.8 * s * max(b / max(a, 0.01) - 1, 0) + 0.2 * max(y - s, 0), 60);\n"
"#endif\n"
"    u0[id.xy] = float4(table(q.r), table(q.g), table(q.b), 0) / 255; }\n";
#endif
