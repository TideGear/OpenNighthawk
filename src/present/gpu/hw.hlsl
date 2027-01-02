// The hardware-rasterised composite (gpu_compose.c, F117_HW_RASTER; docs/gpu-compositor.md "hardware path"): the sea's logic fills as blend MIN/MAX on bit planes, then a resolve pass.
// Targets: 0 colour (bytes B,G,R,A of the CPU's 0xAARRGGBB), 1 bits 0..3 of the palette index, 2 bits 4..7, 3 flags (r valid, g touched by a logic fill, b 0.2 for each fill that can turn ground into water or 1.0 for a stroke, a drawn after the bands).
struct PackedIn { float2 p : TEXCOORD0; float d : TEXCOORD1; uint c : TEXCOORD2; uint own : TEXCOORD3; uint tag : TEXCOORD4; };      // hw_vtx in hw_vertex.h, which says how it is packed
struct VIn { float2 p; float d; float4 c; uint idx; uint own; uint tag; float2 away; };
struct VOut { float4 pos : SV_Position; float4 c : TEXCOORD0; nointerpolation uint idx : TEXCOORD1; nointerpolation uint own : TEXCOORD2; nointerpolation uint tag : TEXCOORD3; float2 away : TEXCOORD4; };      // away: a line's pixel, how far from the middle of its line, and where along it (line_middle)
VOut emit(VIn i) { VOut o; o.pos = float4(i.p.x, i.p.y, i.d, 1.0); o.c = i.c; o.idx = i.idx; o.own = i.own; o.tag = i.tag; o.away = i.away; return o; }
float3 rgb_of(uint c) { return float3((c >> 16) & 255u, (c >> 8) & 255u, c & 255u) / 255.0; }
uint index_of(uint c, uint own) { return (own & 0x100u) ? 0xFFFFu : c >> 24; }
float channel(uint u) { return asfloat(u ? u + (96u << 23) : 0u); }
static const float2 NO_AWAY = float2(5000.0, 0.0);      // what is no line, or a line when its middle is not asked for
// hw_line_away in hw_vertex.h: the high half the distance across in sixteenths of a pixel drawn, the low half the place along, -1 to 1 from end to end, in 1/4096
float2 line_away(uint t) { return float2(((float)(t >> 16) - 16384.0) / 16.0, ((float)(t & 0xFFFFu) - 32768.0) / 4096.0); }
VIn unpack_vtx(PackedIn v)
{
    VIn i;
    i.away = NO_AWAY;
    i.p = v.p;
    i.d = v.d;                      // below zero at a steep line's corner past the far plane
    if (v.d < 0.0 && v.tag >= 0xE0000000u) {                // a shaded band
        i.d = -v.d;
        i.c = float4(channel(v.c & 0xFFFFFFFu), channel((v.c >> 28) | ((v.own & 0xFFFFFFu) << 4)), channel((v.own >> 24) | ((v.tag & 0xFFFFFu) << 8)), 1.0);
        const uint idx = (v.tag >> 20) & 0x1FFu;
        i.idx = idx == 256u ? 0xFFFFu : idx;
        i.own = 16u | 32u;
        i.tag = 0u;
    } else if (v.own & 0x200u) {    // a line's slopes, for edge_ps
        const bool away = (v.own & 16u) != 0u;              // the line's middle is asked for: its place instead of the slopes, which edge_ps then reads off the depth itself
        i.c = away ? float4(0.0, 0.0, 0.0, 1.0) : float4(asfloat(v.c), asfloat(v.tag), 0.0, 1.0);
        i.idx = away ? 1u : 0u;
        i.own = v.own;
        i.tag = 0u;
        if (away) i.away = line_away(v.tag);
    } else {
        i.c = float4(rgb_of(v.c), 1.0);
        if ((v.own & 8u) != 0u && v.tag != 0u) i.away = line_away(v.tag);      // (a light's own shader reads its tag as its centre)
        i.idx = index_of(v.c, v.own);
        i.own = v.own;
        i.tag = v.tag;
    }
    return i;
}
// A stipple (own & 3 == 2) passes the depth test within the CPU logic fill's tie, iz >= 0.9999 d (remaster_raster.c): a true-blend cell (R113) is drawn over its own
// solid cell at the same place, and the two reach here by different conversions, so an exact compare dropped the faded cell wherever both pictures had a pixel (18 Dec).
VOut vs(PackedIn v) { VIn i = unpack_vtx(v); if ((i.own & 3u) == 2u) i.d /= 0.9999; return emit(i); }
struct PointIn {
    float2 lo : TEXCOORD0;
    float d : TEXCOORD1;
    float2 hi : TEXCOORD2;
    uint c : TEXCOORD3;
    uint own : TEXCOORD4;
    uint tag : TEXCOORD5;
};
VOut point_vs(PointIn instance, uint vertex : SV_VertexID)
{
    // The same two triangles as the CPU's square hull.
    VIn i;
    i.away = NO_AWAY;
    i.p = float2(vertex == 1 || vertex == 2 || vertex == 4 ? instance.hi.x : instance.lo.x,
                 vertex == 2 || vertex == 4 || vertex == 5 ? instance.hi.y : instance.lo.y);
    i.d = instance.d;
    i.c = float4(rgb_of(instance.c), 1.0);
    i.idx = index_of(instance.c, instance.own);
    i.own = instance.own;
    i.tag = instance.tag;
    return emit(i);
}
cbuffer FarProj : register(b0, space1) {
    float4 fp_proj;    // cx, cy, sx, sy
    float4 fp_screen;  // 2/fw, 2/fh, DS, near_z
    uint4 fp_palette[64];
    float4 fp_m0;      // camera matrix row 0 (xyz)
    float4 fp_m1;      // camera matrix row 1 (xyz)
    float4 fp_m2;      // camera matrix row 2 (xyz)
};
struct FarVtxIn {
    float3 lpos : TEXCOORD0;
    uint mesh_item : TEXCOORD1;
    uint idx_bias : TEXCOORD2; // low 16: colour word, high 16: face tie index
};
struct FarInstIn {
    float3 origin : TEXCOORD3;
    float scale : TEXCOORD4;
    uint own : TEXCOORD5;
    uint tag : TEXCOORD6;
};
VOut far_inst_vs(FarVtxIn v, FarInstIn inst)
{
    float3 p = v.lpos * inst.scale;
    float3 cam = float3(dot(fp_m0.xyz, p), dot(fp_m1.xyz, p), dot(fp_m2.xyz, p)) + inst.origin;
    float z = max(cam.z, fp_screen.w);
    float px = fp_proj.x + fp_proj.z * cam.x / z;
    float py = fp_proj.y + fp_proj.w * cam.y / z;
    VIn i;
    i.away = NO_AWAY;
    i.p = float2(px * fp_screen.x - 1.0, 1.0 - py * fp_screen.y);
    i.d = (1.0 / z) * fp_screen.z * pow(1.0 / 0.9999, float(v.idx_bias >> 16));
    // Same palette ramp as word_style. Colour pairs use the high byte.
    uint hi = (v.idx_bias >> 8) & 255u, idx = hi == 255u ? v.idx_bias & 255u : hi;
    if (hi == 255u && idx >= 160u) idx = max(idx & 240u, idx - (inst.tag & 15u));
    uint rgb = fp_palette[idx >> 2][idx & 3u];
    i.c = float4(rgb_of(rgb), 1.0);
    i.idx = idx;
    i.own = (v.idx_bias >> 16) << 12;           // the face's place in its object's run (ps)
    i.tag = inst.own;
    return emit(i);
}
VOut ground_vs(PackedIn v) { VIn i = unpack_vtx(v); i.d /= 0.97; return emit(i); }
VOut ground_obj_vs(PackedIn v) { VIn i = unpack_vtx(v); i.d /= 1.03; return emit(i); }   /* ground over another object: only where clearly in front (the exact compositor's k = 1.03) */
VOut under_vs(PackedIn v) { VIn i = unpack_vtx(v); i.d = 0.0; return emit(i); }   /* the ground under a polygon is pushed to the far plane first (the exact compositor's k = 0 over ground) */
struct POut { float4 col : SV_Target0; float4 a : SV_Target1; float4 b : SV_Target2; float4 f : SV_Target3; };
cbuffer OwnSurface : register(b0, space3) { float own_room; float own_near; float2 own_up; };      // R189: remaster_own for a grid of 1 m, over the picture's depth scale (0: off); the pixel step that leads up
struct POut5 { POut p; uint2 s : SV_Target4; };      // s: a polygon's owner and depth, for the lights (point_ps)
static const uint bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
POut paint(VOut i)
{
    POut o;
    float3 v = i.c.xyz * 255.0;
    const uint kind = i.own & 3u;                 // 0 polygon or line, 1 logic fill (AND/OR), 2 stipple
    if (i.own & 32u) {                          // a shaded band
        const uint2 q = uint2(i.pos.xy);
        const float noise = ((float)bayer[(q.y & 3) * 4 + (q.x & 3)] + 0.5) / 16.0 - 0.5;
        v = clamp(floor(v + noise + 0.5), 0.0, 255.0);
    }
    o.col = float4(v.z / 255.0, v.y / 255.0, v.x / 255.0, kind == 2 ? (((i.own >> 16) & 255u) != 0u ? (float)((i.own >> 16) & 255u) / 255.0 : 0.5) : (i.own & 128u) ? 0.75 : 1.0);
    const uint x = i.idx & 255u;
    o.a = float4((float)(x & 1u), (float)((x >> 1) & 1u), (float)((x >> 2) & 1u), (float)((x >> 3) & 1u));
    o.b = float4((float)((x >> 4) & 1u), (float)((x >> 5) & 1u), (float)((x >> 6) & 1u), (float)((x >> 7) & 1u));
    if (kind == 0) o.f = float4(i.idx == 0xFFFFu ? 0.0 : 1.0, 0.0, (i.own & 8u) ? 1.0 : 0.0, (i.own & 16u) ? 0.0 : 1.0);   // own bit 3: a stroke, bit 4: a band or the clear
    else if (kind == 1) o.f = float4(0.0, 1.0, (i.own & 4u) ? 0.2 : 0.0, 0.0);
    else o.f = float4(0.0, 0.0, 0.0, 0.0);
    return o;
}

// The k-th face of a run of one object's faces is drawn nearer by 1 / 0.9999^k (hw_poly_tie), metres at a few km. What lies on it is measured in metres (R189), so the depth kept
// for the lights and lines is the face's own; k is in own from bit 12.
POut5 ps(VOut i)
{
    POut5 o; o.p = paint(i);
    const uint k = (i.own & 3u) == 0u ? i.own >> 12 : 0u;
    o.s = uint2(i.tag, asuint(own_room > 0.0 && k != 0u ? i.pos.z * pow(0.9999, (float)k) : i.pos.z));
    return o;
}

// ---- resolve: a full-screen triangle
Texture2D<float4> tcol : register(t0, space2);
SamplerState scol : register(s0, space2);
Texture2D<float4> ta : register(t1, space2);
SamplerState sa : register(s1, space2);
Texture2D<float4> tb : register(t2, space2);
SamplerState sb : register(s2, space2);
Texture2D<float4> tf : register(t3, space2);
SamplerState sf : register(s3, space2);
Texture2D<float4> tpal : register(t4, space2);
SamplerState sp : register(s4, space2);
struct RV { float4 pos : SV_Position; };
RV rvs(uint id : SV_VertexID) { RV o; float2 uv = float2((id << 1) & 2, id & 2); o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }

// ---- lines: hidden by another object in front of them (decal_hidden in remaster_raster.c, R186). The polygon pass's owner and depth at the pixel; a line's depth came
// divided by 0.97, the allowance on its own object, which the depth test keeps. Own bit 10: the rule is on; bit 6: a line of the ground, which shows over what stands on
// the ground only where it is 3% in front. The ground itself hides no line.
Texture2D<uint2> lsurf : register(t0, space2);
SamplerState slsurf : register(s0, space2);
// R189: the part of its own surface's inverse depth a light or line has to reach to show (remaster_own_part in remaster_raster.h)
float own_part(float surface, float room_, float near_iz)
{
    if (!(room_ > 0.0) || !(surface > 0.0)) return 0.99;
    precise float far_off = near_iz / surface - 1.0;
    const float t = far_off < 0.0 ? 0.0 : far_off > 1.0 ? 1.0 : far_off;
    precise float room = room_ * surface;
    precise float wider = (0.01 - room) * t;
    precise float gone = room + wider;
    precise float part = 1.0 - gone;
    return gone < 0.01 ? part : 0.99;
}
// own bits 2 and 11: the step of the object's grid (remaster_own_class)
float room_of(uint own) { const uint c = ((own >> 2) & 1u) | ((own >> 10) & 2u); return c ? own_room * (float)(1u << (c - 1u)) : 0.0; }
uint2 lsurf_at(int2 q)
{
    uint w, h; lsurf.GetDimensions(w, h);
    return q.x < 0 || q.y < 0 || q.x >= (int)w || q.y >= (int)h ? uint2(0u, 0u) : lsurf.Load(int3(q, 0));
}
// The line's depth z is that of its middle (mid), the surface's (s) that of pixel q: the face is followed to the middle, as sample_depth in strokes_x.hlsl does. Where the
// middle is on another face nothing can be followed, and the line has to be five times as far behind to be hidden; on a face one pixel wide, whose slope is not known, 1%.
bool line_behind_own(int2 q, uint2 s, float2 mid, bool known, float z, float room)
{
    float surface = asfloat(s.y);
    const int2 m = int2(floor(mid));
    if (!known || (any(m != q) && lsurf_at(m).x != s.x)) return z < surface * (1.0 - 5.0 * (1.0 - own_part(surface, room, own_near)));
    const float2 off = mid - float2(q) - 0.5;
    for (int axis = 0; axis < 2; axis++) {
        float slope = 0.0; int n = 0;
        for (int sign = -1; sign <= 1; sign += 2) {
            const uint2 t = lsurf_at(q + (axis == 0 ? int2(sign, 0) : int2(0, sign)));
            if (t.x == s.x) { slope += (asfloat(t.y) - asfloat(s.y)) * sign; n++; }
        }
        if (n == 0) return z < asfloat(s.y) * 0.99;
        surface += slope / n * (axis == 0 ? off.x : off.y);
    }
    return z < surface * own_part(surface, room, own_near);
}
// The place on the line's middle nearest to this pixel, never beyond its ends; false when the line does not say
bool line_middle(VOut i, out float2 mid)
{
    const float2 g = float2(ddx(i.away.x), ddy(i.away.x)), e = float2(ddx(i.away.y), ddy(i.away.y));
    const float gg = dot(g, g), ee = dot(e, e);
    mid = i.pos.xy;
    if (i.away.x > 4000.0 || gg < 0.25) return false;
    mid -= i.away.x * g / gg;
    if (abs(i.away.y) > 1.0 && ee > 0.0) mid -= (i.away.y - sign(i.away.y)) * e / ee;
    return true;
}
bool line_hidden(VOut i)
{
    float2 mid;
    const float2 slope = float2(ddx(i.pos.z), ddy(i.pos.z));
    const bool known = line_middle(i, mid);
    const int2 q = int2(i.pos.xy);
    const uint2 s = lsurf.Load(int3(q, 0));
    const float room = room_of(i.own), z = (known ? i.pos.z + dot(slope, mid - i.pos.xy) : i.pos.z) * 0.97;      // z: of the middle; past an end that is the end's
    if ((s.x >> 12) == (i.own >> 12) && s.x != 0u) return (s.x & 0x800u) == 0u && room > 0.0 && line_behind_own(q, s, mid, known, z, room);
    // Beside its own object a line shows only where its middle does: a door's light behind a hangar, one old pixel thick, stood out from under the wall (decal_stroke_hidden in
    // remaster_raster.c; that one also looks round the middle, which costs too much here)
    if (known && room > 0.0) {
        const int2 m = int2(floor(mid));
        const uint2 t = lsurf_at(m);
        if (t.x != 0u && (t.x >> 12) == (i.own >> 12) && (t.x & 0x800u) == 0u && line_behind_own(m, t, mid, true, z, room)) return true;
    }
    if (s.x == 0 || (s.x & 0x800u)) return false;
    if (!(i.own & 0x400u)) return false;
    return i.pos.z * 0.97 < asfloat(s.y) * ((i.own & 64u) ? 1.03 : 0.9999);
}
POut line_ps(VOut i) { if (line_hidden(i)) discard; return paint(i); }

// ---- lights against lines (HK_EDGE_LAST, HK_EDGE_NEAR, HK_POINT): the exact compositor's rule (strokes_x.hlsl, "stroke competition")
// a line at a pixel: depth, its slope a pixel across and down, its object
float4 edge_ps(VOut i) : SV_Target0
{
    const float2 slope = float2(ddx(i.pos.z), ddy(i.pos.z));
    if (line_hidden(i)) discard;
    return float4(i.pos.z, i.idx != 0u ? slope : i.c.xy, (float)(i.own >> 12));
}
// The polygon pass's owner and depth at a pixel. A light's own object: hidden as a whole when its centre is behind that surface (point_behind_own_surface), else never;
// a ground object never hides another object's light; any other polygon by depth. Light depths are already divided by 0.97 (the allowance on its own object).
Texture2D<uint2> tsurf : register(t2, space2);
SamplerState ssurf : register(s2, space2);
uint surface_at(int2 q, float2 c, out float surface, out bool sloped)       // the face at pixel q, 0 for none, and its depth followed to c; sloped: its slope is known both ways
{
    surface = 0.0; sloped = true;
    uint w, h; tsurf.GetDimensions(w, h);
    if (q.x < 0 || q.y < 0 || q.x >= (int)w || q.y >= (int)h) return 0u;
    const uint2 s = tsurf.Load(int3(q, 0));
    if (s.x == 0u || s.x == 0xFFFFF7FEu) return 0u;
    surface = asfloat(s.y);
    const float2 off = c - float2(q) - 0.5;
    for (int axis = 0; axis < 2; axis++) {
        float slope = 0.0; int n = 0;
        for (int sign = -1; sign <= 1; sign += 2) {
            const int2 p = q + (axis == 0 ? int2(sign, 0) : int2(0, sign));
            if (p.x < 0 || p.y < 0 || p.x >= (int)w || p.y >= (int)h) continue;
            const uint2 t = tsurf.Load(int3(p, 0));
            if (t.x == s.x) { slope += (asfloat(t.y) - asfloat(s.y)) * sign; n++; }
        }
        if (n) surface += slope / n * (axis == 0 ? off.x : off.y);
        else sloped = false;
    }
    return s.x;
}
// Where the light's own pixel shows the ground before it, or nothing, the pixel above it decides (point_behind_own_surface in remaster_raster.c, R189)
bool behind_own(float2 c, float z, uint object, float room, bool others)
{
    float surface; bool sloped;
    uint face = surface_at(int2(c), c, surface, sloped);
    if (face == 0u || (face & 0x800u) != 0u) {
        if (!(room > 0.0)) return false;
        face = surface_at(int2(c) + int2(own_up), c, surface, sloped);
        if (face == 0u || (face & 0x800u) != 0u) return false;
        if ((face >> 12) != object) return others && z * 0.97 < surface * 0.9999;
    }
    if ((face >> 12) != object) return false;
    return z * 0.97 < surface * (sloped ? own_part(surface, room, own_near) : 0.99);
}
// Lines against lights. Objects are numbered in drawing order. A light has to be in front of the lines drawn after it, so of the nearest one; if that was drawn before it,
// only the last line counts. A line hides a light that is farther at the light's centre; a light on the line's own object also wins a tie of a hundredth (on the ground: always).
POut point_ps(VOut i)
{
    const int3 at = int3(int2(i.pos.xy), 0);
    const uint object = i.own >> 12;
    const float point_z = i.pos.z;
    const bool inside = i.tag != 0xFFFFFFFFu;
    const float2 centre = inside ? float2(i.tag >> 16, i.tag & 0xFFFFu) / 8.0 : i.pos.xy;
    const uint2 s = tsurf.Load(at);
    if (s.x == 0xFFFFF7FEu) discard;                                        // a far dot stays over the strokes
    if (inside && behind_own(centre, point_z, object, room_of(i.own), (i.own & 0x400u) != 0u)) discard;             // also where it spills past its own building (decal_stroke_hidden)
    if ((s.x >> 12) != object) {
        const float other_z = (i.own & 0x400u) ? point_z * (0.97 / 0.9999) : point_z;      // whatever is in front hides it, without the allowance (R186)
        if (!(s.x & 0x800u) && other_z < asfloat(s.y)) discard;
        const uint2 m = inside ? tsurf.Load(int3(int2(centre), 0)) : s;     // and its centre must not be behind another object
        if ((m.x >> 12) != object && !(m.x & 0x800u) && other_z < asfloat(m.y)) discard;
    }
    float4 e = ta.Load(at);
    if (e.w <= (float)object) e = tcol.Load(at);
    if (e.w > 0.0 && object != 0) {
        const float edge_z = e.x + dot(e.yz, centre - i.pos.xy);
        const bool tie = (uint)e.w == object && ((i.own & 64u) || (point_z >= edge_z * own_part(edge_z * 0.97, room_of(i.own), own_near) && edge_z >= point_z * own_part(point_z * 0.97, room_of(i.own), own_near)));
        if (!tie && ((uint)e.w > object ? edge_z >= point_z * 0.9999 : point_z < edge_z * 0.9999)) discard;      // at the same depth the later one shows
    }
    return paint(i);
}

#define F117_BAND_HLSL 1
#include "../band_palette.h"

uint pack(float4 c) { return (uint)(c.z * 255.0 + 0.5) | ((uint)(c.y * 255.0 + 0.5) << 8) | ((uint)(c.x * 255.0 + 0.5) << 16) | 0xFF000000u; }
float4 unpack(uint u) { return float4(((u >> 0) & 255u), ((u >> 8) & 255u), ((u >> 16) & 255u), 255.0) / 255.0; }
uint pal(uint i) { const float4 t = tpal.Load(int3(i, 0, 0)); return pack(float4(t.z, t.y, t.x, 1.0)); }
float4 rps(RV i) : SV_Target0
{
    const int2 q = int2(i.pos.xy);
    float4 c = tcol.Load(int3(q, 0));
    // The deferred flash colour carries a distinct alpha through raster and depth testing.
    if (c.a > 0.7 && c.a < 0.8) c = tpal.Load(int3(0x0D, 0, 0));
    const float4 f = tf.Load(int3(q, 0));
    if (f.g < 0.5) return c;                      // not touched by a logic fill: the colour as drawn
    const float4 a = ta.Load(int3(q, 0)), b = tb.Load(int3(q, 0));
    uint ni = (uint)(a.x + 0.5) | ((uint)(a.y + 0.5) << 1) | ((uint)(a.z + 0.5) << 2) | ((uint)(a.w + 0.5) << 3)
                  | ((uint)(b.x + 0.5) << 4) | ((uint)(b.y + 0.5) << 5) | ((uint)(b.z + 0.5) << 6) | ((uint)(b.w + 0.5) << 7);
    if (f.r < 0.5) return c;                      // no index there: nothing to look up
    if (f.b > 0.1 && (ni & 0xF0u) == 0xE0u) ni &= 0x7Fu;         // sea over shallow water stays shallow water (band_palette_or, D226)
    if (f.b > 0.1 && (ni & 0x60u) == 0x60u) {                   // water (band_palette_moves): the pixel was a stripe of the ground, 0x70..0x7F, before the fills
        const uint old = 0x70u | (ni & 15u);
        const uint down = (ni & 15u) != 0u ? 1u : 0u, up = (ni & 15u) != 15u ? 1u : 0u;
        const uint colour = pack(float4(c.z, c.y, c.x, 1.0));
        const uint r = band_palette_move(colour, old, pal(old - down), pal(old), pal(old + up), pal(ni - down), pal(ni), pal(ni + up));
        return unpack(r);
    }
    return tpal.Load(int3(ni, 0, 0));
}
