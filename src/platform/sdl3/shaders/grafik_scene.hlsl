/*
 * Open Thandor Jdnr - Mod "Grafik Ultra"
 * Scene shader (Vulkan SPIR-V via dxc -spirv AND DirectX 12 DXBC via D3DCompile):
 *   - 16x anisotropic mipmapped atlas filtering
 *   - Anti-tiling dual-layer ground & triplanar slopes
 *   - Texturen 2.0: procedural micro-detail grain & bump relief on soil/slopes +
 *     atlas-mip CAS sharpening & subtle metallic relief/specular on solid units & buildings
 *   - Wasser 2.0: animated wave normals, directional sun glints & subtle Fresnel sky tint
 *   - Smooth horizon sky fade at map edges
 */

#ifdef __spirv__
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] Texture2D<float4> g_Atlas;
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] SamplerState g_AtlasSampler;
#else
Texture2D<float4> g_Atlas : register(t0, space2);
SamplerState g_AtlasSampler : register(s0, space2);
#endif

cbuffer SceneParams : register(b0, space3)
{
    float4 g_Filter;  /* x: maxTaps (1..16, 0=nearest), y: mipBias, z: seconds, w: reliefOn (1/0) */
    float4 g_MapEdge; /* x: lastColumn, y: lastRow, z: edgeCells (0=off), w: waterEnhanced (1/0) */
    float4 g_Detail;  /* x: soilReliefStrength, y: modelSharpenStrength, z: specularStrength, w: unused */
};

struct SceneVertexInput {
    float4 position : TEXCOORD0;
    float2 texel : TEXCOORD1;
    float4 colorBgra : TEXCOORD2;
    uint4 atlas : TEXCOORD3;
    float4 bounds : TEXCOORD4;
    int4 world : TEXCOORD5;
    uint4 tile : TEXCOORD6;
};

struct SceneVertexOutput {
    float4 position : SV_Position;
    float2 texel : TEXCOORD0;
    float4 color : TEXCOORD1;
    nointerpolation uint4 atlas : TEXCOORD2;
    nointerpolation float4 bounds : TEXCOORD3;
    float3 world : TEXCOORD4;
    nointerpolation uint4 tile : TEXCOORD5;
    float2 slope : TEXCOORD6;
};

SceneVertexOutput GrafikSceneVertex(SceneVertexInput input)
{
    SceneVertexOutput output;
    output.position = input.position;
    output.texel = input.texel;
    output.color = input.colorBgra.zyxw;
    output.atlas = input.atlas;
    output.bounds = input.bounds;
    output.world = float3(input.world.xyz) / 128.0;
    output.tile = input.tile;
    output.slope = float2(float((input.world.w << 24) >> 24), float(input.world.w >> 8)) / 127.0;
    return output;
}

static const float kTexelsPerUnit = 227.46;
static const float4 kNoBounds = float4(-1.0e9, -1.0e9, 1.0e9, 1.0e9);
static const float3 kSkyColor = float3(27.0, 33.0, 46.0) / 255.0;
static const float3 kLumaWeights = float3(0.299, 0.587, 0.114);

float4 TexelAt(int2 position, int2 origin, int2 mask, int level, bool weighted)
{
    int2 p = origin + (position & mask);
#ifdef __spirv__
    float invSide = 1.0 / float(int(4096) >> level);
    float4 texel = g_Atlas.SampleLevel(g_AtlasSampler, (float2(p) + 0.5) * invSide, float(level));
#else
    float4 texel = g_Atlas.Load(int3(p, level));
#endif
    if (weighted) {
        texel.rgb *= texel.a;
    }
    return texel;
}

float4 Bilinear(float2 texel, float4 bounds, int2 atlasOrigin, int level, int2 fullMask, bool weighted)
{
    float size = float(int(1) << level);
    float2 middle = 0.5 * (bounds.xy + bounds.zw);
    float2 low = min(bounds.xy + 0.5 * size, middle);
    float2 high = max(bounds.zw - 0.5 * size, middle);
    float2 position = clamp(texel, low, high) / size - 0.5;
    float2 corner = floor(position);
    float2 weight = position - corner;
    int2 first = int2(corner);
    int2 origin = atlasOrigin >> level;
    int2 mask = fullMask >> level;
    float4 upper = lerp(TexelAt(first, origin, mask, level, weighted),
                        TexelAt(first + int2(1, 0), origin, mask, level, weighted), weight.x);
    float4 lower = lerp(TexelAt(first + int2(0, 1), origin, mask, level, weighted),
                        TexelAt(first + int2(1, 1), origin, mask, level, weighted), weight.x);
    return lerp(upper, lower, weight.y);
}

int LastLevelOf(int2 fullMask)
{
    int2 sizeLog2 = int2(floor(log2(float2(fullMask + 1)) + 0.5));
    return min(4, min(sizeLog2.x, sizeLog2.y));
}

float4 Filtered(float2 at, float2 stepX, float2 stepY, float4 bounds, int2 atlasOrigin, int2 fullMask,
                bool weighted, float mostTaps, out float outLevel)
{
    float lastLevel = float(LastLevelOf(fullMask));
    float lengthX = length(stepX);
    float lengthY = length(stepY);
    float longer = max(lengthX, lengthY);
    float shorter = min(lengthX, lengthY);
    float2 axis = (lengthX >= lengthY) ? stepX : stepY;
    float taps = 1.0;
    if (longer > 1.0) {
        taps = clamp(ceil(longer / max(shorter, 1.0)), 1.0, max(mostTaps, 1.0));
    }
    float level = clamp(log2(max(longer / taps, 1.0e-6)) + g_Filter.y, 0.0, lastLevel);
    outLevel = level;
    int nearLevel = int(level);
    float farShare = level - float(nearLevel);
    float4 sum = float4(0.0, 0.0, 0.0, 0.0);
    [loop] for (float tap = 0.0; tap < taps; tap += 1.0) {
        float2 texel = at + axis * ((tap + 0.5) / taps - 0.5);
        float4 color = Bilinear(texel, bounds, atlasOrigin, nearLevel, fullMask, weighted);
        if (farShare > 0.01) {
            color = lerp(color, Bilinear(texel, bounds, atlasOrigin, nearLevel + 1, fullMask, weighted), farShare);
        }
        sum += color;
    }
    sum /= taps;
    if (weighted) {
        sum.rgb = (sum.a > 0.0) ? sum.rgb / sum.a : float3(0.0, 0.0, 0.0);
    }
    return sum;
}

float LatticeValue(float2 p)
{
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}

float SoftNoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(LatticeValue(i), LatticeValue(i + float2(1.0, 0.0)), u.x),
                lerp(LatticeValue(i + float2(0.0, 1.0)), LatticeValue(i + float2(1.0, 1.0)), u.x), u.y);
}

float2 Turn(float2 v)
{
    return float2(0.8 * v.x - 0.6 * v.y, 0.6 * v.x + 0.8 * v.y);
}

float3 Soil(float2 world, float2 worldX, float2 worldY, int2 origin, int2 mask, float slopeExtra)
{
    float2 texel = world * kTexelsPerUnit;
    float2 stepX = worldX * kTexelsPerUnit;
    float2 stepY = worldY * kTexelsPerUnit;
    float2 uv = texel / 256.0;
    int last = LastLevelOf(mask);
    float lvlA = 0.0, lvlB = 0.0;
    float3 a = Filtered(texel, stepX, stepY, kNoBounds, origin, mask, false, 16.0, lvlA).rgb;
    float2 turned = Turn(texel) + float2(0.37, 0.71) * 256.0;
    float3 b = Filtered(turned, Turn(stepX), Turn(stepY), kNoBounds, origin, mask, false, 4.0, lvlB).rgb;
    float2 shift = float2(float(origin.x), float(origin.y)) * float2(0.0121, 0.0301);
    float t = smoothstep(0.25, 0.75, SoftNoise(Turn(uv) * 0.41 + shift));
    float3 mean = lerp(Bilinear(texel, kNoBounds, origin, last, mask, false).rgb,
                       Bilinear(turned, kNoBounds, origin, last, mask, false).rgb, t);
    float3 color = mean + (lerp(a, b, t) - mean) / max(sqrt(t * t + (1.0 - t) * (1.0 - t)), 0.7071);
    float2 large = Turn(Turn(uv));
    float tone = SoftNoise(large * 0.093 + float2(17.0, 5.0)) * 0.65 + SoftNoise(uv * 0.21 + float2(3.0, 11.0)) * 0.35;
    float tint = SoftNoise(large * 0.061 + float2(41.0, 23.0)) - 0.5;
    color = max(color, float3(0.0, 0.0, 0.0)) * (0.93 + tone * 0.14) *
            (float3(1.0, 1.0, 1.0) + tint * float3(0.05, 0.0, -0.05));

    /* Texturen 2.0: distance-faded procedural micro-grain & subtle directional bump relief */
    if (g_Filter.w > 0.5) {
        float distFade = saturate(1.0 - lvlA * 0.32);
        if (distFade > 0.02) {
            float g1 = SoftNoise(uv * 4.2 + float2(5.7, 13.3)) - 0.5;
            float g2 = SoftNoise(Turn(uv) * 10.5 + float2(29.1, 7.4)) - 0.5;
            float micro = (g1 * 0.58 + g2 * 0.42) * (1.0 + slopeExtra * 0.65);
            /* directional relief shift by sampling offset micro-height along sun vector */
            float gSun = SoftNoise((uv + float2(-0.045, -0.038)) * 4.2 + float2(5.7, 13.3)) - 0.5;
            float relief = clamp((g1 - gSun) * 2.4, -0.35, 0.35) * (1.0 + slopeExtra * 0.75);
            float strength = g_Detail.x * distFade;
            color *= (1.0 + (micro * 0.16 + relief * 0.22) * strength);
        }
    }
    return max(color, float3(0.0, 0.0, 0.0));
}

float3 SoilOnSlope(float3 world, float3 worldX, float3 worldY, float2 slope, int2 origin, int2 mask)
{
    float3 normal = float3(slope, sqrt(max(1.0 - dot(slope, slope), 0.0)));
    float3 planes = normal * normal;
    planes = max(planes * planes - float3(0.02, 0.02, 0.02), float3(0.0, 0.0, 0.0));
    planes /= max(planes.x + planes.y + planes.z, 0.00001);
    float steep = saturate(1.0 - normal.z);
    if (planes.z >= 0.98) {
        return Soil(world.xy, worldX.xy, worldY.xy, origin, mask, 0.0);
    }
    float3 color = float3(0.0, 0.0, 0.0);
    if (planes.x > 0.0) {
        color += Soil(world.yz, worldX.yz, worldY.yz, origin, mask, steep) * planes.x;
    }
    if (planes.y > 0.0) {
        color += Soil(world.xz, worldX.xz, worldY.xz, origin, mask, steep) * planes.y;
    }
    if (planes.z > 0.0) {
        color += Soil(world.xy, worldX.xy, worldY.xy, origin, mask, steep * 0.4) * planes.z;
    }
    float3 mean = Bilinear(world.xy * kTexelsPerUnit, kNoBounds, origin, LastLevelOf(mask), mask, false).rgb;
    return max(mean + (color - mean) / max(sqrt(dot(planes, planes)), 0.6), float3(0.0, 0.0, 0.0));
}

float3 Water(float2 world, float2 worldX, float2 worldY, int2 origin, int2 mask)
{
    float seconds = g_Filter.z;
    float2 texel = world * kTexelsPerUnit;
    float2 stepX = worldX * kTexelsPerUnit;
    float2 stepY = worldY * kTexelsPerUnit;
    int last = LastLevelOf(mask);
    float2 first = texel + seconds * float2(8.69, 5.38);
    float2 second = Turn(texel) * 0.8545 - seconds * float2(4.96, 7.86);
    float lvlA = 0.0, lvlB = 0.0;
    float3 a = Filtered(first, stepX, stepY, kNoBounds, origin, mask, false, 8.0, lvlA).rgb;
    float3 b = Filtered(second, Turn(stepX) * 0.8545, Turn(stepY) * 0.8545, kNoBounds, origin, mask, false, 8.0, lvlB).rgb;
    float3 mean = 0.5 * (Bilinear(first, kNoBounds, origin, last, mask, false).rgb +
                         Bilinear(second, kNoBounds, origin, last, mask, false).rgb);
    float3 mixed = mean + ((a + b) * 0.5 - mean) * 1.41421;
    float lA = dot(a, kLumaWeights);
    float lB = dot(b, kLumaWeights);

    if (g_MapEdge.w > 0.5) {
        /* Wasser 2.0: animated capillary wave normals + sharp directional sun glints + Fresnel sky tint */
        float2 uv = texel / 256.0;
        float r0 = SoftNoise(uv * 5.2 + seconds * float2(0.42, 0.27));
        float rX = SoftNoise((uv + float2(0.035, 0.0)) * 5.2 + seconds * float2(0.42, 0.27));
        float rY = SoftNoise((uv + float2(0.0, 0.035)) * 5.2 + seconds * float2(0.42, 0.27));
        float wDiff = (lA - lB);
        float3 waveN = normalize(float3((r0 - rX) * 2.2 + wDiff * 0.55,
                                        (r0 - rY) * 2.2 - wDiff * 0.45,
                                        1.0));
        float3 sunDir = normalize(float3(-0.48, -0.42, 0.77));
        float3 viewDir = normalize(float3(0.0, 0.52, 0.85));
        float3 halfV = normalize(sunDir + viewDir);
        float spec = pow(saturate(dot(waveN, halfV)), 44.0);
        float glint = pow(max(lA * lB * 2.25 - 0.22, 0.0), 2.1);
        float fresnel = pow(1.0 - saturate(dot(waveN, viewDir)), 3.0);
        /* Richer wave troughs and deep evening sky reflection on crests */
        float crest = saturate((lA + lB) * 0.5);
        float3 deepWater = max(mixed, float3(0.0, 0.0, 0.0)) * lerp(0.82, 1.04, crest);
        float3 skyTint = float3(0.14, 0.25, 0.40);
        float3 col = lerp(deepWater, skyTint, fresnel * 0.20);
        col += float3(1.0, 0.96, 0.88) * (spec * 0.44 + glint * 0.28);
        return col;
    }

    float glint = pow(max(lA * lB * 2.2 - 0.25, 0.0), 2.0);
    return max(mixed, float3(0.0, 0.0, 0.0)) + float3(glint, glint, glint) * 0.35;
}

float4 Shade(SceneVertexOutput input)
{
    float2 stepX = ddx(input.texel);
    float2 stepY = ddy(input.texel);
    float3 worldX = ddx(input.world);
    float3 worldY = ddy(input.world);
    float4 color = input.color;
    bool isSolidModel = false;
    float baseTexLuma = 0.0;
    float modelMipLevel = 0.0;

    if (input.atlas.z != 0xFFFFu) {
        uint flags = input.atlas.w;
        int2 origin = int2(input.atlas.xy);
        int2 fullMask = int2(int(input.atlas.z), int(flags & 0x0FFFu));
        int2 tileOrigin = int2(input.tile.xy);
        int2 tileMask = int2(int(input.tile.z), int(input.tile.w & 0x0FFFu));
        bool weighted = (flags & 0x1000u) != 0u;
        bool isGround = (flags & 0x2000u) != 0u;
        bool isWater = (flags & 0x4000u) != 0u;
        bool opaqueTile = (flags & 0x8000u) != 0u;
        float4 texel = float4(1.0, 1.0, 1.0, 1.0);

        if (isWater) {
            texel.rgb = Water(input.world.xy, worldX.xy, worldY.xy, tileOrigin, tileMask);
        }
        else {
            if (!opaqueTile) {
                if (g_Filter.x >= 1.0) {
                    texel = Filtered(input.texel, stepX, stepY, input.bounds, origin, fullMask,
                                     weighted, g_Filter.x, modelMipLevel);
                }
                else {
                    texel = TexelAt(int2(floor(input.texel)), origin, fullMask, 0, false);
                }
            }
            if (isGround) {
                texel.rgb = SoilOnSlope(input.world, worldX, worldY, input.slope, tileOrigin, tileMask);
            }
            else if (!weighted && !opaqueTile && (g_Filter.w > 0.5) && (texel.a > 0.85)) {
                /* Texturen 2.0 for solid units & buildings: atlas-mip CAS sharpening + crisp panel contrast */
                isSolidModel = true;
                int lastLvl = LastLevelOf(fullMask);
                int blurLvl = min(lastLvl, int(modelMipLevel) + 1);
                if (blurLvl > int(modelMipLevel)) {
                    float3 localAvg = Bilinear(input.texel, input.bounds, origin, blurLvl, fullMask, false).rgb;
                    float3 highFreq = clamp(texel.rgb - localAvg, -0.18, 0.18);
                    float distWeight = saturate(1.0 - modelMipLevel * 0.28);
                    texel.rgb = saturate(texel.rgb + highFreq * (g_Detail.y * distWeight));
                }
                baseTexLuma = dot(texel.rgb, kLumaWeights);
            }
        }
        color *= texel;
    }

    /* Screen-space texture relief & subtle metallic sheen on lit solid units & buildings */
    float dLumaX = ddx(baseTexLuma);
    float dLumaY = ddy(baseTexLuma);
    if (isSolidModel && (g_Filter.w > 0.5)) {
        float distWeight = saturate(1.0 - modelMipLevel * 0.30);
        /* Directional bevel relief along upper-left sun light (zero-mean, keeps original brightness) */
        float bevel = clamp((-dLumaX * 0.72 - dLumaY * 0.69) * 2.4, -0.22, 0.22);
        color.rgb *= (1.0 + bevel * g_Detail.z * 0.58 * distWeight);
        /* Subtle metallic sheen strictly on sharpest sunlit hull peaks (preserves darks & faction colour) */
        float lit = dot(input.color.rgb, kLumaWeights);
        float sheen = pow(saturate(lit * 1.02), 4.0) * pow(saturate(baseTexLuma * 1.05), 2.4);
        color.rgb += (color.rgb * 0.30 + float3(0.10, 0.11, 0.13)) * (sheen * g_Detail.z * 0.24 * distWeight);
    }

    if (((input.tile.w & 0x8000u) != 0u) && (g_MapEdge.z > 0.0)) {
        float row = input.world.y / -0.48804;
        float column = (input.world.x - row * 0.28125) / 0.56274;
        float cells = min(min(column, g_MapEdge.x - column), min(row, g_MapEdge.y - row));
        float sky = 1.0 - smoothstep(0.0, g_MapEdge.z, cells);
        color.rgb = max(color.rgb, kSkyColor * sky);
    }
    return color;
}

float4 GrafikSceneFragment(SceneVertexOutput input) : SV_Target0
{
    return Shade(input);
}

float4 GrafikSceneAlphaTestFragment(SceneVertexOutput input) : SV_Target0
{
    /* Depth-only pass (color_write_mask = 0): only final alpha matters! Skip Water(), SoilOnSlope(),
       CAS sharpening, bevel relief, metallic sheen, and sky fade completely -> exact same depth mask
       at a fraction of the GPU cost at 5120x2880. */
    float alpha = input.color.a;
    if (input.atlas.z != 0xFFFFu) {
        uint flags = input.atlas.w;
        bool isWater = (flags & 0x4000u) != 0u;
        bool opaqueTile = (flags & 0x8000u) != 0u;
        if (!isWater && !opaqueTile) {
            int2 origin = int2(input.atlas.xy);
            int2 fullMask = int2(int(input.atlas.z), int(flags & 0x0FFFu));
            bool weighted = (flags & 0x1000u) != 0u;
            if (g_Filter.x >= 1.0) {
                float2 stepX = ddx(input.texel);
                float2 stepY = ddy(input.texel);
                float dummyMip = 0.0;
                alpha *= Filtered(input.texel, stepX, stepY, input.bounds, origin, fullMask,
                                  weighted, g_Filter.x, dummyMip).a;
            }
            else {
                alpha *= TexelAt(int2(floor(input.texel)), origin, fullMask, 0, false).a;
            }
        }
    }
    if (alpha * 255.0 < 127.5) {
        discard;
    }
    return float4(0.0, 0.0, 0.0, alpha);
}
