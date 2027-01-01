// Fused hardware-raster resolve + export + replace + present pass:
// reads pt[0..3] and tpal directly, resolving only wide margin and replaced
// game pixels into the final RGBA presentation texture (eliminating hw_resolve's
// full-screen tout write/readback and non-replaced pixel work).
// SDL3 D3D12 compute space0 order: readonly storage textures first, then readonly storage buffers.
#include "vulkan.hlsli"
Texture2D<float4> tcol : register(t0, space0);
Texture2D<float4> ta : register(t1, space0);
Texture2D<float4> tb : register(t2, space0);
Texture2D<float4> tf : register(t3, space0);
Texture2D<float4> tpal : register(t4, space0);
StructuredBuffer<uint> tagflags : register(t5, space0);
StructuredBuffer<uint> src : register(t6, space0);
StructuredBuffer<uint> tag : register(t7, space0);
StructuredBuffer<uint> dac : register(t8, space0);       // 768 eight-bit palette bytes (the host expands the six-bit DAC, with the dusk fade)
WRITTEN_PICTURE RWTexture2D<float4> target : register(u0, space1);

cbuffer params : register(b0, space2)
{
    uint w;
    uint h;
    uint tw;
    uint xoff;
    int x0;
    int x1;
    int y0;
    int y1;
    uint complete;
    uint rh;            // the pixels drawn (the targets' size): tw x h, or the display's own (gpu_compose_in.rw, rh)
    uint rw;
    uint pad2;
};

#define F117_BAND_HLSL 1
#include "../band_palette.h"

uint pack(float4 c) { return (uint)(c.z * 255.0 + 0.5) | ((uint)(c.y * 255.0 + 0.5) << 8) | ((uint)(c.x * 255.0 + 0.5) << 16) | 0xFF000000u; }
float4 unpack(uint u) { return float4(((u >> 0) & 255u), ((u >> 8) & 255u), ((u >> 16) & 255u), 255.0) / 255.0; }
uint pal(uint i) { const float4 t = tpal.Load(int3(int2(i, 0), 0)); return pack(float4(t.z, t.y, t.x, 1.0)); }

float4 resolve_px(int2 q)
{
    float4 c = tcol.Load(int3(q, 0));
    if (c.a > 0.7 && c.a < 0.8) c = tpal.Load(int3(int2(0x0D, 0), 0));
    const float4 f = tf.Load(int3(q, 0));
    if (f.g < 0.5) return c;
    const float4 a = ta.Load(int3(q, 0)), b = tb.Load(int3(q, 0));
    uint ni = (uint)(a.x + 0.5) | ((uint)(a.y + 0.5) << 1) | ((uint)(a.z + 0.5) << 2) | ((uint)(a.w + 0.5) << 3)
                  | ((uint)(b.x + 0.5) << 4) | ((uint)(b.y + 0.5) << 5) | ((uint)(b.z + 0.5) << 6) | ((uint)(b.w + 0.5) << 7);
    if (f.r < 0.5) return c;
    if (f.b > 0.1 && (ni & 0xF0u) == 0xE0u) ni &= 0x7Fu;         // sea over shallow water stays shallow water (band_palette_or, D226)
    if (f.b > 0.1 && (ni & 0x60u) == 0x60u) {                   // water (band_palette_moves): the pixel was a stripe of the ground, 0x70..0x7F, before the fills
        const uint old = 0x70u | (ni & 15u);
        const uint down = (ni & 15u) != 0u ? 1u : 0u, up = (ni & 15u) != 15u ? 1u : 0u;
        const uint colour = pack(float4(c.z, c.y, c.x, 1.0));
        const uint r = band_palette_move(colour, old, pal(old - down), pal(old), pal(old + up), pal(ni - down), pal(ni), pal(ni + up));
        return unpack(r);
    }
    return tpal.Load(int3(int2(ni, 0), 0));
}

uint byte_of(StructuredBuffer<uint> b, uint i) { return (b[i >> 2] >> ((i & 3u) * 8u)) & 255u; }

// The game's own picture at (gx, gy): its colour, or 1 in `scene` where the scene drawn here takes its place.
float3 game_px(uint gx, uint gy, float4 f, out float scene)
{
    const uint i = gy * w + gx;
    scene = 0.0;
    if ((int)gy >= y0 && (int)gy < y1 && (int)gx >= x0 && (int)gx < x1) {
        const uint fl = tagflags[byte_of(tag, i)];
        if ((fl & 3u) != 0u && (complete != 0u || (fl & 6u) != 0u || f.a > 0.5 || (f.b > 0.9 && f.g < 0.5))) { scene = 1.0; return 0.0; }
    }
    const uint oc = byte_of(src, i);
    const uint cr = byte_of(dac, oc * 3u), cg = byte_of(dac, oc * 3u + 1u), cb = byte_of(dac, oc * 3u + 2u);
    return float3((float)cr, (float)cg, (float)cb);   /* eight-bit bytes: the host expands the DAC (with the dusk fade) */
}

// Drawn at another size than the game's picture (the display's own): the scene at its own pixel, the game's picture stretched linearly over it as the display stretched the whole picture.
float3 own_size_px(uint x, uint y)
{
    const float2 at = float2(((float)x + 0.5) * (float)tw / (float)rw - 0.5, ((float)y + 0.5) * (float)h / (float)rh - 0.5);
    const float2 s = clamp(at, 0.0, float2((float)(tw - 1u), (float)(h - 1u)));
    const uint2 p0 = (uint2)s, p1 = min(p0 + 1u, uint2(tw - 1u, h - 1u));
    const float2 t = s - (float2)p0;
    const float4 f = complete != 0u ? 0.0 : tf.Load(int3(int2(x, y), 0));
    float3 c = 0.0;
    float ws = 0.0;
    [unroll] for (uint k = 0u; k < 4u; k++) {
        const float wt = ((k & 1u) ? t.x : 1.0 - t.x) * ((k & 2u) ? t.y : 1.0 - t.y);
        if (wt <= 0.0) continue;
        const uint cx = (k & 1u) ? p1.x : p0.x, cy = (k & 2u) ? p1.y : p0.y;
        float scene = 1.0;
        if (cx >= xoff && cx < xoff + w) { const float3 g = game_px(cx - xoff, cy, f, scene); c += wt * g; }
        ws += wt * scene;
    }
    if (ws > 0.0) c += ws * floor(resolve_px(int2(x, y)).zyx * 255.0 + 0.5);
    return floor(c + 0.5);
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint x = id.x, y = id.y;
    if (x >= rw || y >= rh) return;
    if (rh != h || rw != tw) { target[int2(x, y)] = float4(own_size_px(x, y), 255.0) / 255.0; return; }
    if (x < xoff || x >= xoff + w) {
        const float4 c = resolve_px(int2(id.xy));
        target[int2(x, y)] = float4(
            (float)(uint)(c.z * 255.0 + 0.5),
            (float)(uint)(c.y * 255.0 + 0.5),
            (float)(uint)(c.x * 255.0 + 0.5),
            255.0) / 255.0;
        return;
    }
    const uint gx = x - xoff;
    const uint i = y * w + gx;
    bool replace = false;
    if ((int)y >= max(y0, 0) && (int)y < min(y1, (int)h) && (int)gx >= max(x0, 0) && (int)gx < min(x1, (int)w)) {
        const uint fl = tagflags[byte_of(tag, i)];
        const bool scene = (fl & 1u) != 0u, outline = (fl & 2u) != 0u, span = (fl & 4u) != 0u;
        if (scene || outline) {
            if (complete != 0u || outline || span) {
                replace = true;
            } else {
                const float4 f = tf.Load(int3(id.xy, 0));
                replace = (f.a > 0.5) || (f.b > 0.9 && f.g < 0.5);
            }
        }
    }
    if (replace) {
        const float4 c = resolve_px(int2(id.xy));
        target[int2(x, y)] = float4(
            (float)(uint)(c.z * 255.0 + 0.5),
            (float)(uint)(c.y * 255.0 + 0.5),
            (float)(uint)(c.x * 255.0 + 0.5),
            255.0) / 255.0;
        return;
    }
    const uint oc = byte_of(src, i);
    const uint cr = byte_of(dac, oc * 3u), cg = byte_of(dac, oc * 3u + 1u), cb = byte_of(dac, oc * 3u + 2u);
    target[int2(x, y)] = float4(
        (float)cr,
        (float)cg,
        (float)cb,
        255.0) / 255.0;
}
