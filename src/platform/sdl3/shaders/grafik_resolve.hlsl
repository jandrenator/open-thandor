/*
 * Open Thandor Jdnr - Mod "Grafik Ultra"
 * Scene resolve pass (Vulkan SPIR-V via dxc -spirv AND DirectX 12 DXBC via D3DCompile):
 *   - 2x / 3x Supersampling downsample
 *   - Konturen 2.0: crisp 8-direction depth contours + sun-aligned rim highlight
 *   - Kontaktschatten & Sonnen-Schatten:
 *       1) Exact-plane multi-scale Contact AO (12 IGN-rotated taps, zero slope artifacts)
 *       2) Sun-aligned Screen-Space Directional Cast Shadows (8 jittered raymarch taps along live sun vector)
 *   - Bloom composite: soft glow strictly for bright weapons, fire, explosions & resources
 *   - Atmosphaere & Kontrast: original-brightness-preserving S-curve contrast + subtle dusk horizon depth
 */

#ifdef __spirv__
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] Texture2D<float4> g_SceneColor;
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] SamplerState g_SceneColorSampler;
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] Texture2D<float> g_SceneDepth;
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] SamplerState g_SceneDepthSampler;
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]] Texture2D<float4> g_BloomColor;
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]] SamplerState g_BloomColorSampler;
#else
Texture2D<float4> g_SceneColor : register(t0, space2);
SamplerState g_SceneColorSampler : register(s0, space2);
Texture2D<float> g_SceneDepth : register(t1, space2);
SamplerState g_SceneDepthSampler : register(s1, space2);
Texture2D<float4> g_BloomColor : register(t2, space2);
SamplerState g_BloomColorSampler : register(s2, space2);
#endif

cbuffer GrafikResolve : register(b0, space3)
{
    int4 g_Params;    /* x: factor (1..3), y: contour radius (texels), z: flagsMask (1=outlines, 2=shadows, 4=bloom, 8=atmo), w: unused */
    int4 g_Clip;      /* scene clip rectangle in scene texels: minX, minY, maxX, maxY (inclusive) */
    float4 g_InvSize; /* xy: 1 / sceneSize, z: bloomStrength, w: shadowStrength */
    float4 g_Atmo;    /* x: fogStrength, y: vibrance, z: rimStrength, w: resScale (frameH / 1080) */
    float4 g_Sun;     /* xy: unit 2D screen direction TOWARD live terrain sun, zw: unused */
};

static const float3 kLumaWeights = float3(0.299, 0.587, 0.114);

float4 GrafikResolveVertex(uint index : SV_VertexID) : SV_Position
{
    float x = (index == 1u) ? 3.0 : -1.0;
    float y = (index == 2u) ? 3.0 : -1.0;
    return float4(x, y, 0.0, 1.0);
}

float4 FetchColor(int2 texel)
{
    int2 c = clamp(texel, g_Clip.xy, g_Clip.zw);
#ifdef __spirv__
    return g_SceneColor.SampleLevel(g_SceneColorSampler, (float2(c) + 0.5) * g_InvSize.xy, 0.0);
#else
    return g_SceneColor.Load(int3(c, 0));
#endif
}

float FetchDepthRaw(int2 texel)
{
    int2 c = clamp(texel, g_Clip.xy, g_Clip.zw);
#ifdef __spirv__
    return g_SceneDepth.SampleLevel(g_SceneDepthSampler, (float2(c) + 0.5) * g_InvSize.xy, 0.0);
#else
    return g_SceneDepth.Load(int3(c, 0));
#endif
}

float DepthAt(int2 texel, float center)
{
    float depth = FetchDepthRaw(texel);
    return (depth >= 0.9999) ? center : depth;
}

float InterleavedGradientNoise(float2 pixelCoord)
{
    return frac(52.9829189 * frac(dot(pixelCoord, float2(0.06711056, 0.00583715))));
}

/* Konturen 2.0: 8-direction depth Laplacian + subtle live-sun-aligned rim highlight (single-pass resolved:
   4x fewer depth fetches at 2x SSAA and 9x fewer at 3x SSAA while keeping full SSAA antialiased colour!) */
float3 ApplyOutlineAndRim(float3 baseRgb, int2 texel, float center)
{
    if ((g_Params.z & 1) == 0 || center >= 0.9999) {
        return baseRgb;
    }
    int r = g_Params.y;
    int d = max(1, (r * 7) / 10);

    float dPosX = DepthAt(texel + int2(r, 0), center);
    float dNegX = DepthAt(texel - int2(r, 0), center);
    float dPosY = DepthAt(texel + int2(0, r), center);
    float dNegY = DepthAt(texel - int2(0, r), center);
    float dPP   = DepthAt(texel + int2(d, d), center);
    float dNN   = DepthAt(texel - int2(d, d), center);
    float dPN   = DepthAt(texel + int2(d, -d), center);
    float dNP   = DepthAt(texel + int2(-d, d), center);

    float x = center / max(dPosX, 1e-30) + center / max(dNegX, 1e-30);
    float y = center / max(dPosY, 1e-30) + center / max(dNegY, 1e-30);
    float diag1 = center / max(dPP, 1e-30) + center / max(dNN, 1e-30);
    float diag2 = center / max(dPN, 1e-30) + center / max(dNP, 1e-30);

    float rise = max(max(2.0 - x, 2.0 - y), max(2.0 - diag1, 2.0 - diag2) * 0.92);
    float edge = smoothstep(0.0028, 0.0115, rise);

    /* Subtle rim strictly on silhouettes facing the live terrain sun */
    int2 sunOff = int2(round(g_Sun.xy * float(r)));
    float dSun = DepthAt(texel + sunOff, center);
    float rimStep = 1.0 - center / max(dSun, 1e-30);
    float rim = smoothstep(0.0045, 0.014, rimStep) * (1.0 - edge * 0.78);
    float luma = dot(baseRgb, kLumaWeights);
    float visMask = smoothstep(0.04, 0.16, luma);

    float3 rgb = lerp(baseRgb, baseRgb * 0.22, edge * 0.84);
    rgb += (baseRgb * 0.30 + float3(0.14, 0.13, 0.11)) * (rim * g_Atmo.z * visMask);
    return rgb;
}

/* Recovers the exact local surface plane gradient of (centerDepth / depth(p) - 1) per scene texel.
   Because 1/depth is strictly affine on every flat or tilted plane in Thandor's linear depth buffer,
   picking the smaller-magnitude one-sided derivative per axis recovers the exact ground slope right
   up to 1 pixel from any vertical building wall or tank hull! */
float2 ComputeLocalPlaneGrad(int2 centerTexel, float c, int factor)
{
    int step = max(1, factor);
    float invStep = 1.0 / float(step);
    float dXp = DepthAt(centerTexel + int2(step, 0), c);
    float dXm = DepthAt(centerTexel - int2(step, 0), c);
    float dYp = DepthAt(centerTexel + int2(0, step), c);
    float dYm = DepthAt(centerTexel - int2(0, step), c);

    float gxP = (c / max(dXp, 1e-30) - 1.0) * invStep;
    float gxM = (1.0 - c / max(dXm, 1e-30)) * invStep;
    float gyP = (c / max(dYp, 1e-30) - 1.0) * invStep;
    float gyM = (1.0 - c / max(dYm, 1e-30)) * invStep;

    float2 grad = float2(
        (abs(gxP) < abs(gxM)) ? gxP : gxM,
        (abs(gyP) < abs(gyM)) ? gyP : gyM
    );
    float maxSlope = 0.0025 / float(factor);
    return clamp(grad, -maxSlope, maxSlope);
}

/* Combined grounded Contact AO + Sun-Aligned Screen-Space Directional Cast Shadows */
float ComputeShadows(int2 centerTexel, float c, float2 pixelCoord)
{
    if (c >= 0.9999) {
        return 0.0;
    }
    int factor = g_Params.x;
    float resScale = g_Atmo.w;
    float fScale = float(factor) * resScale;
    float2 planeGrad = ComputeLocalPlaneGrad(centerTexel, c, factor);

    float ign = InterleavedGradientNoise(pixelCoord);
    float ign2 = InterleavedGradientNoise(pixelCoord + float2(17.3, 31.7));

    /* --- 1. Multi-Scale Plane-Exact Contact AO (12 IGN-rotated spiral taps, 3..26 logical px) --- */
    float angle = ign * 6.2831853;
    float s, co;
    sincos(angle, s, co);
    float2x2 rot = float2x2(co, -s, s, co);

    static const float2 kAoOffsets[12] = {
        float2( 1.000,  0.000) * 3.0,
        float2(-0.737,  0.675) * 4.2,
        float2( 0.087, -0.996) * 5.6,
        float2( 0.609,  0.793) * 7.2,
        float2(-0.985, -0.174) * 9.0,
        float2( 0.843, -0.537) * 11.0,
        float2(-0.259,  0.966) * 13.2,
        float2(-0.462, -0.887) * 15.6,
        float2( 0.940,  0.342) * 18.2,
        float2(-0.924,  0.383) * 20.8,
        float2( 0.423, -0.906) * 23.4,
        float2( 0.301,  0.954) * 26.0
    };

    float aoOcc = 0.0;
    float aoWeightSum = 0.0;

    [unroll] for (int i = 0; i < 12; i++) {
        float2 logicalOff = mul(rot, kAoOffsets[i]);
        float2 texOff = logicalOff * fScale;
        int2 ioff = int2(round(texOff));
        float d = FetchDepthRaw(centerTexel + ioff);
        if (d >= 0.9999) {
            continue;
        }
        float expected = 1.0 + dot(planeGrad, float2(ioff));
        float lift = (c / max(d, 1e-30)) - expected;

        float distLogical = length(kAoOffsets[i]);
        float bias = 0.0026 + 0.00010 * distLogical;
        float h = smoothstep(bias, bias + 0.020, lift);
        /* Keeps tanks (0.015..0.09), buildings (0.05..0.24) & towers (0.08..0.26) at full strength */
        float rangeFade = 1.0 - smoothstep(0.24, 0.45, lift);
        float w = (i < 6) ? 1.35 : 0.80;
        aoOcc += h * rangeFade * w;
        aoWeightSum += w;
    }
    float ao = saturate((aoWeightSum > 0.0) ? (aoOcc / aoWeightSum) * 2.25 : 0.0);

    /* --- 2. Sun-Aligned Screen-Space Directional Cast Shadow (8 jittered raymarch taps) --- */
    float2 sunDir = g_Sun.xy;
    float2 sunPerp = float2(-sunDir.y, sunDir.x);
    float maxHit = 0.0;
    float hitSum = 0.0;

    [unroll] for (int k = 0; k < 8; k++) {
        float fracStep = (float(k) + 0.35 + ign * 0.65) / 8.0;
        /* Quadratic spacing: denser near caster for crisp contact, wider farther out for tall towers/buildings */
        float distLogical = 3.5 + (fracStep * 0.65 + fracStep * fracStep * 0.35) * 42.0;
        /* Soft penumbra widens gently with distance from caster */
        float penumbra = (ign2 - 0.5) * (1.2 + fracStep * 3.8);
        float2 texOff = (sunDir * distLogical + sunPerp * penumbra) * fScale;
        int2 ioff = int2(round(texOff));
        float d = FetchDepthRaw(centerTexel + ioff);
        if (d >= 0.9999) {
            continue;
        }
        float expected = 1.0 + dot(planeGrad, float2(ioff));
        float lift = (c / max(d, 1e-30)) - expected;

        /* Sun ray rises with distance -> low tanks cast compact shadows, tall buildings/towers cast long shadows */
        float rayHeight = 0.0024 + 0.00046 * distLogical;
        float hit = smoothstep(rayHeight, rayHeight + 0.011, lift);
        float rangeFade = 1.0 - smoothstep(0.25, 0.46, lift);
        float distAtten = lerp(1.0, 0.46, fracStep);
        float sVal = hit * rangeFade * distAtten;
        maxHit = max(maxHit, sVal);
        hitSum += sVal;
    }
    float sunShadow = saturate(lerp(hitSum * 0.24, maxHit, 0.62));

    /* Combine directional cast shadow + tight contact occlusion cleanly */
    return saturate(max(ao * 0.78, sunShadow * 0.72) + min(ao, sunShadow) * 0.30);
}

/* Strictly original-brightness-preserving S-curve contrast + luminance-preserving selective vibrance */
float3 ApplyBalancedContrast(float3 col, float vibrance)
{
    float3 x = saturate(col);
    /* Midtones (0.50 -> 0.50) stay 100% identical to original Thandor; darks stay deep & rich, highlights pop */
    float3 sCurve = x * x * (3.0 - 2.0 * x);
    col = lerp(x, sCurve, 0.16);

    /* Pure luminance-preserving selective vibrance: richer earth/steel/faction colours, 0% brightness shift */
    float luma = dot(col, kLumaWeights);
    float maxC = max(col.r, max(col.g, col.b));
    float minC = min(col.r, min(col.g, col.b));
    float sat = maxC - minC;
    float boost = vibrance * (1.0 - sat);
    return saturate(lerp(float3(luma, luma, luma), col, 1.0 + boost));
}

float4 GrafikResolveFragment(float4 position : SV_Position) : SV_Target0
{
    int2 pixel = int2(position.xy);
    int factor = g_Params.x;
    int flags = g_Params.z;

    float4 sum = float4(0.0, 0.0, 0.0, 0.0);
    [loop] for (int row = 0; row < factor; row++) {
        [loop] for (int column = 0; column < factor; column++) {
            sum += FetchColor(pixel * factor + int2(column, row));
        }
    }
    float4 result = sum / float(factor * factor);
    int2 centerTexel = pixel * factor + int2(factor / 2, factor / 2);
    float centerDepth = FetchDepthRaw(centerTexel);
    result.rgb = ApplyOutlineAndRim(result.rgb, centerTexel, centerDepth);

    /* 1. Kontaktschatten & Sonnen-Schatten (Contact AO + Sun-Aligned Screen-Space Cast Shadows) */
    if ((flags & 2) != 0) {
        float shadow = ComputeShadows(centerTexel, centerDepth, position.xy) * g_InvSize.w;
        /* Cool deep slate shadow tint: unmistakable, grounded, never crushes terrain detail to pure black */
        float3 shadowTint = lerp(float3(1.0, 1.0, 1.0), float3(0.42, 0.45, 0.54), saturate(shadow));
        result.rgb *= shadowTint;
    }

    /* 2. Bloom composite (strictly glowing weapons, fire, explosions & resources; zero screen lift) */
    if ((flags & 4) != 0 && (g_InvSize.z > 0.0)) {
        float2 clipMinUv = (float2(g_Clip.xy) + 1.0) * g_InvSize.xy;
        float2 clipMaxUv = (float2(g_Clip.zw) - 1.0) * g_InvSize.xy;
        float2 uv = clamp((float2(pixel * factor) + 0.5 * float(factor)) * g_InvSize.xy, clipMinUv, clipMaxUv);
        float3 bloom = g_BloomColor.SampleLevel(g_BloomColorSampler, uv, 0.0).rgb;
        result.rgb += bloom * g_InvSize.z * (1.0 - result.rgb * 0.40);
    }

    /* 3. Atmosphaere & Original-Brightness-Preserving Contrast */
    if ((flags & 8) != 0) {
        float maxRgb = max(result.rgb.r, max(result.rgb.g, result.rgb.b));
        float visMask = smoothstep(0.015, 0.065, maxRgb); /* preserves pure black fog-of-war 100% */
        if ((centerDepth < 0.9999) && (visMask > 0.0)) {
            float clipH = max(float(g_Clip.w - g_Clip.y), 1.0);
            float vNorm = saturate(float(centerTexel.y - g_Clip.y) / clipH); /* 0 = far top, 1 = close bottom */
            /* Subtle dark dusk horizon depth strictly in top ~25% without brightening terrain */
            float haze = pow(saturate(1.0 - vNorm * 2.2), 2.2) * g_Atmo.x * visMask;
            float3 hazeColor = float3(0.06, 0.09, 0.15);
            result.rgb = lerp(result.rgb, hazeColor, haze);
        }
        result.rgb = lerp(result.rgb, ApplyBalancedContrast(result.rgb, g_Atmo.y), visMask);
    }

    result.rgb = saturate(result.rgb);
    return result;
}
