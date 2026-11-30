// Fused hardware-raster export + replace + present pass (4K/60 optimization):
// reads the HW resolve colour and flags textures directly and writes the final
// RGBA presentation texture, eliminating hw_export, outpix, and present_tex
// (~222 MB/frame VRAM traffic saved at 4K with bit-identical output).
// SDL3 D3D12 compute space0 order: readonly storage textures first, then readonly storage buffers.
Texture2D<float4> tcol : register(t0, space0);
Texture2D<float4> tf : register(t1, space0);
StructuredBuffer<uint> tagflags : register(t2, space0);
StructuredBuffer<uint> src : register(t3, space0);
StructuredBuffer<uint> tag : register(t4, space0);
StructuredBuffer<uint> dac : register(t5, space0);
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

uint byte_of(StructuredBuffer<uint> b, uint i) { return (b[i >> 2] >> ((i & 3u) * 8u)) & 255u; }

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint x = id.x, y = id.y;
    if (x >= tw || y >= h) return;
    if (x < xoff || x >= xoff + w) {
        const float4 c = tcol.Load(int3(id.xy, 0));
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
        const float4 c = tcol.Load(int3(id.xy, 0));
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
