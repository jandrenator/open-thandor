/*
 * Open Thandor Jdnr - Mod "Grafik Ultra"
 * Bloom bright-pass extraction (Vulkan SPIR-V + DirectX 12 DXBC).
 * Extracts bright weapons, lasers, explosions, fire and glowing resources while keeping snow/sand clean.
 */

#ifdef __spirv__
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] Texture2D<float4> g_SceneColor;
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] SamplerState g_SceneColorSampler;
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] Texture2D<float> g_SceneDepth;
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] SamplerState g_SceneDepthSampler;
#else
Texture2D<float4> g_SceneColor : register(t0, space2);
SamplerState g_SceneColorSampler : register(s0, space2);
Texture2D<float> g_SceneDepth : register(t1, space2);
SamplerState g_SceneDepthSampler : register(s1, space2);
#endif

cbuffer BloomExtractParams : register(b0, space3)
{
    float4 g_InvSize; /* xy: 1 / bloomTargetSize, zw: 1 / sceneSize */
    float4 g_ClipUv;  /* xy: clipUvMin, zw: clipUvMax (clamps sampling strictly inside battlefield) */
};

float4 GrafikBloomVertex(uint index : SV_VertexID) : SV_Position
{
    float x = (index == 1u) ? 3.0 : -1.0;
    float y = (index == 2u) ? 3.0 : -1.0;
    return float4(x, y, 0.0, 1.0);
}

float3 ExtractBright(float2 uv)
{
    uv = clamp(uv, g_ClipUv.xy, g_ClipUv.zw);
    float d = g_SceneDepth.SampleLevel(g_SceneDepthSampler, uv, 0.0);
    if (d >= 0.9999) {
        return float3(0.0, 0.0, 0.0);
    }
    float3 c = g_SceneColor.SampleLevel(g_SceneColorSampler, uv, 0.0).rgb;
    float maxC = max(c.r, max(c.g, c.b));
    float minC = min(c.r, min(c.g, c.b));
    float sat = (maxC > 1e-4) ? ((maxC - minC) / maxC) : 0.0;
    /* Pure white snow/concrete has low saturation -> stays un-bloomed below 0.90.
       Lasers, ion beams, fire, explosions, gold Xenit & neon-blue Tritium have high colour energy -> glow cleanly! */
    float hotBright = max(maxC - 0.90, 0.0) * 3.8;
    float colorGlow = max(maxC - 0.66, 0.0) * pow(sat, 1.80) * 2.4;
    float weight = saturate(hotBright + colorGlow);
    return c * weight;
}

float4 GrafikBloomExtractFragment(float4 position : SV_Position) : SV_Target0
{
    float2 uv = position.xy * g_InvSize.xy;
    float2 o = g_InvSize.xy * 0.35;
    /* 4-tap box downsample prevents flickering on thin 1px lasers */
    float3 sum = ExtractBright(uv + float2(-o.x, -o.y)) +
                 ExtractBright(uv + float2( o.x, -o.y)) +
                 ExtractBright(uv + float2(-o.x,  o.y)) +
                 ExtractBright(uv + float2( o.x,  o.y));
    return float4(min(sum * 0.25, float3(1.0, 1.0, 1.0)), 1.0);
}
