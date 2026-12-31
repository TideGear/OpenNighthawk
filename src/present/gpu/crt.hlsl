// GPU CRT post-process pixel shader for SDL_CreateGPURenderState (DXIL ps_6_0).
// Runs in a single pass with zero CPU readback across Original, Enhanced, and Remastered modes.

#include "vulkan.hlsli"
SAMPLED_PAIR(0) Texture2D u_texture : register(t0, space2);
SAMPLED_PAIR(0) SamplerState u_sampler : register(s0, space2);

cbuffer CrtParams : register(b0, space3)
{
    float4 geom;       // (dst_x, dst_y, dst_w, dst_h) in render output pixels
    float4 uv_info;    // (uv_scale_x, uv_scale_y, texel_x, texel_y)
    float4 scan_info;  // (crt_enabled, virt_lines, scanline_strength, beam_mode)
    float4 look_info;  // (mask_type, brightness, glow_enabled, curve_amount)
};

// SDL3's tri_texture.vert.dxil is compiled via SDL_shadercross (SPIRV-Cross),
// which maps COLOR0 -> TEXCOORD0 and TEXCOORD0 -> TEXCOORD1.
struct PSInput
{
    float4 v_color : TEXCOORD0;
    float2 v_uv    : TEXCOORD1;
    float4 v_pos   : SV_Position;
};

struct PSOutput
{
    float4 o_color : SV_Target;
};

float3 to_linear(float3 c)
{
    return pow(max(c, 0.0), 2.2);
}

float3 to_srgb(float3 c)
{
    return pow(saturate(c), 1.0 / 2.2);
}

PSOutput main(PSInput input)
{
    PSOutput output;

    float2 p_uv = (geom.z > 0.0 && geom.w > 0.0)
        ? (input.v_pos.xy - geom.xy) / geom.zw
        : input.v_uv / max(uv_info.xy, float2(1e-5, 1e-5));

    float inside = 1.0;
    if (look_info.w > 0.0)
    {
        float2 cc = p_uv - 0.5;
        float r2 = dot(cc, cc);
        float fit = 1.0 - look_info.w * 0.14;
        p_uv = 0.5 + cc * fit * (1.0 + look_info.w * r2);
        float2 edge = smoothstep(0.0, 0.0025, p_uv) * (1.0 - smoothstep(0.9975, 1.0, p_uv));
        inside = edge.x * edge.y;
        if (inside <= 0.001)
        {
            output.o_color = float4(0.0, 0.0, 0.0, 1.0);
            return output;
        }
    }

    float2 uv_max = max(uv_info.xy - uv_info.zw * 0.5, float2(0.0, 0.0));
    float2 tex_uv = clamp(p_uv * uv_info.xy, float2(0.0, 0.0), uv_max);
    float4 texel = u_texture.Sample(u_sampler, tex_uv);
    float3 lin = to_linear(texel.rgb);

    if (look_info.z > 0.5)
    {
        float2 step_uv = uv_info.zw * 1.5;
        float3 bloom = max(0.0, lin - 0.45) * 0.12;
        float2 ofs[8] = {
            float2( step_uv.x,  0.0), float2(-step_uv.x,  0.0),
            float2( 0.0,  step_uv.y), float2( 0.0, -step_uv.y),
            float2( step_uv.x,  step_uv.y), float2(-step_uv.x,  step_uv.y),
            float2( step_uv.x, -step_uv.y), float2(-step_uv.x, -step_uv.y)
        };
        [unroll]
        for (int k = 0; k < 8; k++)
        {
            float2 tuv = clamp(tex_uv + ofs[k], float2(0.0, 0.0), uv_max);
            float3 sl = to_linear(u_texture.Sample(u_sampler, tuv).rgb);
            float w = (k < 4) ? 0.14 : 0.08;
            bloom += max(0.0, sl - 0.45) * w;
        }
        lin += bloom * 0.42;
    }

    if (scan_info.x > 0.5 && scan_info.z > 0.0)
    {
        float virt_lines = max(scan_info.y, 1.0);
        float phase = frac(clamp(p_uv.y, 0.0, 1.0) * virt_lines) - 0.5;
        float d = abs(phase);
        float luma = saturate(dot(lin, float3(0.299, 0.587, 0.114)));
        int bmode = (int)(scan_info.w + 0.5);
        float k_beam = 16.0;
        if (bmode == 0)
            k_beam = 22.0;
        else if (bmode == 1)
            k_beam = lerp(16.0, 7.5, sqrt(luma));
        else
            k_beam = lerp(11.0, 4.2, sqrt(luma));
        float w_scan = exp(-d * d * k_beam);
        lin *= lerp(1.0, w_scan, saturate(scan_info.z));
    }

    int mtype = (int)(look_info.x + 0.5);
    if (mtype > 0)
    {
        int2 px = int2(floor(input.v_pos.xy));
        float3 mask = float3(1.0, 1.0, 1.0);
        if (mtype == 1)
        {
            int triad = px.x % 3;
            mask = (triad == 0) ? float3(1.18, 0.72, 0.72)
                 : (triad == 1) ? float3(0.72, 1.18, 0.72)
                                : float3(0.72, 0.72, 1.18);
        }
        else if (mtype == 2)
        {
            int triad = px.x % 3;
            int slot_y = (px.y + (((px.x / 3) & 1) * 2)) & 3;
            float bar = (slot_y == 0) ? 0.58 : 1.06;
            mask = (triad == 0) ? float3(1.16, 0.74, 0.74) * bar
                 : (triad == 1) ? float3(0.74, 1.16, 0.74) * bar
                                : float3(0.74, 0.74, 1.16) * bar;
        }
        else
        {
            int triad = (px.x + (px.y & 1) * 2) % 3;
            float row_k = (px.y & 1) ? 0.80 : 1.04;
            mask = (triad == 0) ? float3(1.16, 0.74, 0.74) * row_k
                 : (triad == 1) ? float3(0.74, 1.16, 0.74) * row_k
                                : float3(0.74, 0.74, 1.16) * row_k;
        }
        lin *= mask;
    }

    lin *= max(look_info.y, 0.1) * inside;
    output.o_color = float4(to_srgb(lin), 1.0) * input.v_color;
    return output;
}
