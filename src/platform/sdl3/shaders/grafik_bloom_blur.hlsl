/*
 * Open Thandor Jdnr - Mod "Grafik Ultra"
 * Separable 9-tap Gaussian bloom blur (5 hardware-bilinear taps, Vulkan SPIR-V + DirectX 12 DXBC).
 */

#ifdef __spirv__
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] Texture2D<float4> g_BloomInput;
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] SamplerState g_BloomInputSampler;
#else
Texture2D<float4> g_BloomInput : register(t0, space2);
SamplerState g_BloomInputSampler : register(s0, space2);
#endif

cbuffer BloomBlurParams : register(b0, space3)
{
    float4 g_StepAndInv; /* xy: blur step in UV (dx, dy), zw: 1 / bloomTargetSize */
    float4 g_ClipUv;     /* xy: clipUvMin, zw: clipUvMax */
};

float4 GrafikBloomBlurVertex(uint index : SV_VertexID) : SV_Position
{
    float x = (index == 1u) ? 3.0 : -1.0;
    float y = (index == 2u) ? 3.0 : -1.0;
    return float4(x, y, 0.0, 1.0);
}

float4 GrafikBloomBlurFragment(float4 position : SV_Position) : SV_Target0
{
    float2 uv = position.xy * g_StepAndInv.zw;
    float2 stepUv = g_StepAndInv.xy;
    float3 sum = g_BloomInput.SampleLevel(g_BloomInputSampler, clamp(uv, g_ClipUv.xy, g_ClipUv.zw), 0.0).rgb * 0.22702703;
    float2 o1 = stepUv * 1.38461538;
    float2 o2 = stepUv * 3.23076923;
    sum += g_BloomInput.SampleLevel(g_BloomInputSampler, clamp(uv + o1, g_ClipUv.xy, g_ClipUv.zw), 0.0).rgb * 0.31621622;
    sum += g_BloomInput.SampleLevel(g_BloomInputSampler, clamp(uv - o1, g_ClipUv.xy, g_ClipUv.zw), 0.0).rgb * 0.31621622;
    sum += g_BloomInput.SampleLevel(g_BloomInputSampler, clamp(uv + o2, g_ClipUv.xy, g_ClipUv.zw), 0.0).rgb * 0.07027027;
    sum += g_BloomInput.SampleLevel(g_BloomInputSampler, clamp(uv - o2, g_ClipUv.xy, g_ClipUv.zw), 0.0).rgb * 0.07027027;
    return float4(sum, 1.0);
}
