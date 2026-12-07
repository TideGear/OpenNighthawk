// Fused hardware-raster resolve + export + replace + present pass:
// reads pt[0..3] and tpal directly, resolving only wide margin and replaced
// game pixels into the final RGBA presentation texture (eliminating hw_resolve's
// full-screen tout write/readback and non-replaced pixel work).
// SDL3 D3D12 compute space0 order: readonly storage textures first, then readonly storage buffers.
Texture2D<float4> tcol : register(t0, space0);
Texture2D<float4> ta : register(t1, space0);
Texture2D<float4> tb : register(t2, space0);
Texture2D<float4> tf : register(t3, space0);
Texture2D<float4> tpal : register(t4, space0);
StructuredBuffer<uint> tagflags : register(t5, space0);
StructuredBuffer<uint> src : register(t6, space0);
StructuredBuffer<uint> tag : register(t7, space0);
StructuredBuffer<uint> dac : register(t8, space0);
RWTexture2D<float4> target : register(u0, space1);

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
    uint pad0;
    uint pad1;
    uint pad2;
};

#define F117_BAND_HLSL 1
#include "../band_palette.h"

uint pack(float4 c) { return (uint)(c.z * 255.0 + 0.5) | ((uint)(c.y * 255.0 + 0.5) << 8) | ((uint)(c.x * 255.0 + 0.5) << 16) | 0xFF000000u; }
float4 unpack(uint u) { return float4(((u >> 0) & 255u), ((u >> 8) & 255u), ((u >> 16) & 255u), 255.0) / 255.0; }
uint pal(uint i) { const float4 t = tpal.Load(int3(i, 0, 0)); return pack(float4(t.z, t.y, t.x, 1.0)); }

float4 resolve_px(int2 q)
{
    float4 c = tcol.Load(int3(q, 0));
    if (c.a > 0.7 && c.a < 0.8) c = tpal.Load(int3(0x0D, 0, 0));
    const float4 f = tf.Load(int3(q, 0));
    if (f.g < 0.5) return c;
    const float4 a = ta.Load(int3(q, 0)), b = tb.Load(int3(q, 0));
    const uint ni = (uint)(a.x + 0.5) | ((uint)(a.y + 0.5) << 1) | ((uint)(a.z + 0.5) << 2) | ((uint)(a.w + 0.5) << 3)
                  | ((uint)(b.x + 0.5) << 4) | ((uint)(b.y + 0.5) << 5) | ((uint)(b.z + 0.5) << 6) | ((uint)(b.w + 0.5) << 7);
    if (f.r < 0.5) return c;
    if (f.b > 0.1 && f.b < 0.3 && ni >= 0xF0u) {
        const uint old = ni - 0x80u;
        const uint prev = old > 0x70u ? old - 1u : old, next = old < 0x7Fu ? old + 1u : old;
        const uint colour = pack(float4(c.z, c.y, c.x, 1.0));
        const uint r = band_palette_sea(colour, old, pal(prev), pal(old), pal(next), pal(prev | 0x80u), pal(ni), pal(next | 0x80u));
        return unpack(r);
    }
    return tpal.Load(int3(ni, 0, 0));
}

uint byte_of(StructuredBuffer<uint> b, uint i) { return (b[i >> 2] >> ((i & 3u) * 8u)) & 255u; }

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint x = id.x, y = id.y;
    if (x >= tw || y >= h) return;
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
        (float)((cr << 2) | (cr >> 4)),
        (float)((cg << 2) | (cg >> 4)),
        (float)((cb << 2) | (cb >> 4)),
        255.0) / 255.0;
}
