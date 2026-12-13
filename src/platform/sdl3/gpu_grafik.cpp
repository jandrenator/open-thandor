/*
 * Open Thandor Jdnr
 * Project code (not in the original game): the shaders of the Jdnr mod "grafik" (from Open Thandor Rust),
 * see gpu_grafik.h
 */

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3dcompiler.h>

#include "gpu_grafik.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_stdinc.h>

#include <cstring>

#include <thandor/platform/bootstrap/image.h>

namespace {

#include "shaders/compiled/gpu_shader_grafik_resolve_spirv.h"
#include "shaders/compiled/gpu_shader_grafik_scene_spirv.h"

/* The same pass as shaders/grafik_resolve.vert and .frag for Direct3D 12 (SDL_GPU: fragment textures and samplers in
   register space 2, uniform buffers in space 3). */
const char kGrafikResolveHlsl[] = R"HLSL(
Texture2D<float4> g_SceneColor : register(t0, space2);
Texture2D<float> g_SceneDepth : register(t1, space2);
SamplerState g_SceneColorSampler : register(s0, space2);
SamplerState g_SceneDepthSampler : register(s1, space2);

cbuffer GrafikResolve : register(b0, space3)
{
    int4 g_Params; /* x: factor, y: contour radius in texels, z: contours on (1) or off (0) */
    int4 g_Clip;   /* the scene's rectangle in texels, inclusive */
};

float4 GrafikResolveVertex(uint index : SV_VertexID) : SV_Position
{
    /* one triangle over the whole target: (-1,-1), (3,-1), (-1,3) */
    float x = (index == 1u) ? 3.0 : -1.0;
    float y = (index == 2u) ? 3.0 : -1.0;
    return float4(x, y, 0.0, 1.0);
}

float DepthAt(int2 texel, float center)
{
    float depth = g_SceneDepth.Load(int3(clamp(texel, g_Clip.xy, g_Clip.zw), 0));
    return (depth >= 1.0) ? center : depth;
}

float4 Outlined(int2 texel)
{
    float4 color = g_SceneColor.Load(int3(texel, 0));
    if (g_Params.z == 0) {
        return color;
    }
    float center = g_SceneDepth.Load(int3(texel, 0));
    if (center >= 1.0) {
        return color;
    }
    int radius = g_Params.y;
    float x = center / max(DepthAt(texel + int2(radius, 0), center), 1e-30) +
              center / max(DepthAt(texel - int2(radius, 0), center), 1e-30);
    float y = center / max(DepthAt(texel + int2(0, radius), center), 1e-30) +
              center / max(DepthAt(texel - int2(0, radius), center), 1e-30);
    float rise = max(2.0 - x, 2.0 - y);
    float edge = smoothstep(0.003, 0.012, rise);
    return float4(lerp(color.rgb, color.rgb * 0.25, edge * 0.85), color.a);
}

float4 GrafikResolveFragment(float4 position : SV_Position) : SV_Target0
{
    int2 pixel = int2(position.xy);
    int factor = g_Params.x;
    float4 sum = float4(0.0, 0.0, 0.0, 0.0);
    [loop] for (int row = 0; row < factor; row++) {
        [loop] for (int column = 0; column < factor; column++) {
            sum += Outlined(pixel * factor + int2(column, row));
        }
    }
    return sum / float(factor * factor);
}
)HLSL";

/* The same shaders as shaders/grafik_scene.vert and .frag for Direct3D 12 (texturfilter; see the comments there). */
const char kGrafikSceneHlsl[] = R"HLSL(
Texture2D<float4> g_Atlas : register(t0, space2);
SamplerState g_AtlasSampler : register(s0, space2);

cbuffer SceneParams : register(b0, space3)
{
    float4 g_Filter; /* x: the most taps along the footprint (1..16; 0: the nearest texel), y: added to the mip
                        level, z: seconds (moving water) */
    float4 g_MapEdge; /* x, y: the last column and row of the map's grid, z: cells over which the ground fades into
                         the sky's colour towards the edge of the map (0: no sky) */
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

float4 TexelAt(int2 position, int2 origin, int2 mask, int level, bool weighted)
{
    float4 texel = g_Atlas.Load(int3(origin + (position & mask), level));
    if (weighted) {
        texel.rgb *= texel.a;
    }
    return texel;
}

float4 Bilinear(float2 texel, float4 bounds, int2 atlasOrigin, int level, int2 fullMask, bool weighted)
{
    float size = float(1 << level);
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
    /* the sizes are powers of two */
    int2 sizeLog2 = int2(floor(log2(float2(fullMask + 1)) + 0.5));
    return min(4, min(sizeLog2.x, sizeLog2.y));
}

float4 Filtered(float2 at, float2 stepX, float2 stepY, float4 bounds, int2 atlasOrigin, int2 fullMask,
                bool weighted, float mostTaps)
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

float3 Soil(float2 world, float2 worldX, float2 worldY, int2 origin, int2 mask)
{
    float2 texel = world * kTexelsPerUnit;
    float2 stepX = worldX * kTexelsPerUnit;
    float2 stepY = worldY * kTexelsPerUnit;
    float2 uv = texel / 256.0;
    int last = LastLevelOf(mask);
    float3 a = Filtered(texel, stepX, stepY, kNoBounds, origin, mask, false, 16.0).rgb;
    float2 turned = Turn(texel) + float2(0.37, 0.71) * 256.0;
    float3 b = Filtered(turned, Turn(stepX), Turn(stepY), kNoBounds, origin, mask, false, 4.0).rgb;
    float2 shift = float2(float(origin.x), float(origin.y)) * float2(0.0121, 0.0301);
    float t = smoothstep(0.25, 0.75, SoftNoise(Turn(uv) * 0.41 + shift));
    float3 mean = lerp(Bilinear(texel, kNoBounds, origin, last, mask, false).rgb,
                       Bilinear(turned, kNoBounds, origin, last, mask, false).rgb, t);
    float3 color = mean + (lerp(a, b, t) - mean) / max(sqrt(t * t + (1.0 - t) * (1.0 - t)), 0.7071);
    float2 large = Turn(Turn(uv));
    float tone = SoftNoise(large * 0.093 + float2(17.0, 5.0)) * 0.65 + SoftNoise(uv * 0.21 + float2(3.0, 11.0)) * 0.35;
    float tint = SoftNoise(large * 0.061 + float2(41.0, 23.0)) - 0.5;
    return max(color, float3(0.0, 0.0, 0.0)) * (0.93 + tone * 0.14) *
           (float3(1.0, 1.0, 1.0) + tint * float3(0.05, 0.0, -0.05));
}

float3 SoilOnSlope(float3 world, float3 worldX, float3 worldY, float2 slope, int2 origin, int2 mask)
{
    float3 normal = float3(slope, sqrt(max(1.0 - dot(slope, slope), 0.0)));
    float3 planes = normal * normal;
    planes = max(planes * planes - float3(0.02, 0.02, 0.02), float3(0.0, 0.0, 0.0));
    planes /= max(planes.x + planes.y + planes.z, 0.00001);
    if (planes.z >= 0.98) {
        return Soil(world.xy, worldX.xy, worldY.xy, origin, mask);
    }
    float3 color = float3(0.0, 0.0, 0.0);
    if (planes.x > 0.0) {
        color += Soil(world.yz, worldX.yz, worldY.yz, origin, mask) * planes.x;
    }
    if (planes.y > 0.0) {
        color += Soil(world.xz, worldX.xz, worldY.xz, origin, mask) * planes.y;
    }
    if (planes.z > 0.0) {
        color += Soil(world.xy, worldX.xy, worldY.xy, origin, mask) * planes.z;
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
    float3 a = Filtered(first, stepX, stepY, kNoBounds, origin, mask, false, 8.0).rgb;
    float3 b = Filtered(second, Turn(stepX) * 0.8545, Turn(stepY) * 0.8545, kNoBounds, origin, mask, false, 8.0).rgb;
    float3 mean = 0.5 * (Bilinear(first, kNoBounds, origin, last, mask, false).rgb +
                         Bilinear(second, kNoBounds, origin, last, mask, false).rgb);
    float3 mixed = mean + ((a + b) * 0.5 - mean) * 1.41421;
    float third = 0.333333;
    float glint = pow(max(dot(a, float3(third, third, third)) * dot(b, float3(third, third, third)) * 2.2 - 0.25, 0.0),
                      2.0);
    return max(mixed, float3(0.0, 0.0, 0.0)) + float3(glint, glint, glint) * 0.35;
}

float4 Shade(SceneVertexOutput input)
{
    float2 stepX = ddx(input.texel);
    float2 stepY = ddy(input.texel);
    float3 worldX = ddx(input.world);
    float3 worldY = ddy(input.world);
    float4 color = input.color;
    if (input.atlas.z != 0xFFFFu) {
        uint flags = input.atlas.w;
        int2 origin = int2(input.atlas.xy);
        int2 fullMask = int2(int(input.atlas.z), int(flags & 0x0FFFu));
        int2 tileOrigin = int2(input.tile.xy);
        int2 tileMask = int2(int(input.tile.z), int(input.tile.w & 0x0FFFu));
        float4 texel = float4(1.0, 1.0, 1.0, 1.0);
        if ((flags & 0x4000u) != 0u) {
            texel.rgb = Water(input.world.xy, worldX.xy, worldY.xy, tileOrigin, tileMask);
        }
        else {
            if ((flags & 0x8000u) == 0u) {
                if (g_Filter.x >= 1.0) {
                    texel = Filtered(input.texel, stepX, stepY, input.bounds, origin, fullMask,
                                     (flags & 0x1000u) != 0u, g_Filter.x);
                }
                else {
                    texel = g_Atlas.Load(int3(origin + (int2(floor(input.texel)) & fullMask), 0));
                }
            }
            if ((flags & 0x2000u) != 0u) {
                texel.rgb = SoilOnSlope(input.world, worldX, worldY, input.slope, tileOrigin, tileMask);
            }
        }
        color *= texel;
    }
    if (((input.tile.w & 0x8000u) != 0u) && (g_MapEdge.z > 0.0)) {
        float row = input.world.y / -0.48804;
        float column = (input.world.x - row * 0.28125) / 0.56274;
        float cells = min(min(column, g_MapEdge.x - column), min(row, g_MapEdge.y - row));
        float sky = 1.0 - smoothstep(0.0, g_MapEdge.z, cells);
        color.rgb = max(color.rgb, float3(27.0, 33.0, 46.0) / 255.0 * sky);
    }
    return color;
}

float4 GrafikSceneFragment(SceneVertexOutput input) : SV_Target0
{
    return Shade(input);
}

float4 GrafikSceneAlphaTestFragment(SceneVertexOutput input) : SV_Target0
{
    float4 color = Shade(input);
    if (color.a * 255.0 < 127.5) {
        discard;
    }
    return color;
}
)HLSL";

using D3DCompileProc = HRESULT(WINAPI *)(LPCVOID source, SIZE_T sourceSize, LPCSTR sourceName,
                                         const D3D_SHADER_MACRO *defines, ID3DInclude *include, LPCSTR entryPoint,
                                         LPCSTR target, UINT flags1, UINT flags2, ID3DBlob **code,
                                         ID3DBlob **errors);

/* D3DCompile of d3dcompiler_47.dll, nullptr when it is not there (logged once). The DLL stays loaded. */
D3DCompileProc FindD3DCompile() noexcept
{
  static bool s_searched = false;
  static D3DCompileProc s_compile = nullptr;
  if (!s_searched) {
    s_searched = true;
    HMODULE compiler = LoadLibraryW(L"d3dcompiler_47.dll");
    if (compiler != nullptr) {
      s_compile = reinterpret_cast<D3DCompileProc>(reinterpret_cast<void *>(GetProcAddress(compiler, "D3DCompile")));
    }
    if (s_compile == nullptr) {
      Thandor_Log("Jdnr Grafik: d3dcompiler_47.dll/D3DCompile nicht gefunden - Glaettung und Konturen bleiben unter "
                  "DirectX 12 aus");
    }
  }
  return s_compile;
}

/* fragmentSamplers: the sampled textures of a fragment shader (each has one uniform buffer). */
SDL_GPUShader *CreateShader(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShaderStage stage,
                            const void *code, size_t size, const char *entryPoint,
                            Uint32 fragmentSamplers = 2) noexcept
{
  SDL_GPUShaderCreateInfo info;
  SDL_zero(info);
  info.code = static_cast<const Uint8 *>(code);
  info.code_size = size;
  info.entrypoint = entryPoint;
  info.format = format;
  info.stage = stage;
  if (stage == SDL_GPU_SHADERSTAGE_FRAGMENT) {
    info.num_samplers = fragmentSamplers;
    info.num_uniform_buffers = 1;
  }
  SDL_GPUShader *shader = SDL_CreateGPUShader(device, &info);
  if (shader == nullptr) {
    Thandor_Log("Jdnr Grafik: Shader %s nicht angelegt (%s)", entryPoint, SDL_GetError());
  }
  return shader;
}

/* DXBC of one entry point of an HLSL text (sourceSize without its end 0), as a shader of the device. */
SDL_GPUShader *CompileDxbcShader(SDL_GPUDevice *device, SDL_GPUShaderStage stage, const char *entryPoint,
                                 const char *target, const char *source = kGrafikResolveHlsl,
                                 size_t sourceSize = sizeof kGrafikResolveHlsl - 1,
                                 const char *sourceName = "grafik_resolve.hlsl", Uint32 fragmentSamplers = 2) noexcept
{
  const D3DCompileProc compile = FindD3DCompile();
  if (compile == nullptr) {
    return nullptr;
  }
  ID3DBlob *code = nullptr;
  ID3DBlob *errors = nullptr;
  const HRESULT result = compile(source, sourceSize, sourceName, nullptr, nullptr, entryPoint, target,
                                 D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
  SDL_GPUShader *shader = nullptr;
  if (FAILED(result) || (code == nullptr)) {
    char message[512] = "";
    if (errors != nullptr) {
      const size_t length = SDL_min(sizeof message - 1, static_cast<size_t>(errors->GetBufferSize()));
      std::memcpy(message, errors->GetBufferPointer(), length);
      message[length] = 0;
    }
    Thandor_Log("Jdnr Grafik: D3DCompile %s (%s) fehlgeschlagen (0x%08lx) %s", entryPoint, target,
                static_cast<unsigned long>(result), message);
  }
  else {
    shader = CreateShader(device, SDL_GPU_SHADERFORMAT_DXBC, stage, code->GetBufferPointer(), code->GetBufferSize(),
                          entryPoint, fragmentSamplers);
  }
  if (code != nullptr) {
    code->Release();
  }
  if (errors != nullptr) {
    errors->Release();
  }
  return shader;
}

} // namespace

namespace thandor::sdl3 {

bool CreateGrafikResolveShaders(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShader **vertex,
                                SDL_GPUShader **fragment) noexcept
{
  *vertex = nullptr;
  *fragment = nullptr;
  if (format == SDL_GPU_SHADERFORMAT_SPIRV) {
    *vertex = CreateShader(device, format, SDL_GPU_SHADERSTAGE_VERTEX, g_GrafikResolveVertexSpirv,
                           sizeof g_GrafikResolveVertexSpirv, "main");
    *fragment = CreateShader(device, format, SDL_GPU_SHADERSTAGE_FRAGMENT, g_GrafikResolveFragmentSpirv,
                             sizeof g_GrafikResolveFragmentSpirv, "main");
  }
  else if (format == SDL_GPU_SHADERFORMAT_DXBC) {
    *vertex = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_VERTEX, "GrafikResolveVertex", "vs_5_1");
    *fragment = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_FRAGMENT, "GrafikResolveFragment", "ps_5_1");
  }
  if ((*vertex == nullptr) || (*fragment == nullptr)) {
    SDL_ReleaseGPUShader(device, *vertex);
    SDL_ReleaseGPUShader(device, *fragment);
    *vertex = nullptr;
    *fragment = nullptr;
    return false;
  }
  return true;
}

bool CreateGrafikSceneShaders(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShader **vertex,
                              SDL_GPUShader **fragment, SDL_GPUShader **alphaTest) noexcept
{
  *vertex = nullptr;
  *fragment = nullptr;
  *alphaTest = nullptr;
  if (format == SDL_GPU_SHADERFORMAT_SPIRV) {
    *vertex = CreateShader(device, format, SDL_GPU_SHADERSTAGE_VERTEX, g_GrafikSceneVertexSpirv,
                           sizeof g_GrafikSceneVertexSpirv, "main");
    *fragment = CreateShader(device, format, SDL_GPU_SHADERSTAGE_FRAGMENT, g_GrafikSceneFragmentSpirv,
                             sizeof g_GrafikSceneFragmentSpirv, "main", 1);
    *alphaTest = CreateShader(device, format, SDL_GPU_SHADERSTAGE_FRAGMENT, g_GrafikSceneAlphaTestSpirv,
                              sizeof g_GrafikSceneAlphaTestSpirv, "main", 1);
  }
  else if (format == SDL_GPU_SHADERFORMAT_DXBC) {
    const size_t size = sizeof kGrafikSceneHlsl - 1;
    *vertex = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_VERTEX, "GrafikSceneVertex", "vs_5_1", kGrafikSceneHlsl,
                                size, "grafik_scene.hlsl", 1);
    *fragment = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_FRAGMENT, "GrafikSceneFragment", "ps_5_1",
                                  kGrafikSceneHlsl, size, "grafik_scene.hlsl", 1);
    *alphaTest = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_FRAGMENT, "GrafikSceneAlphaTestFragment", "ps_5_1",
                                   kGrafikSceneHlsl, size, "grafik_scene.hlsl", 1);
  }
  if ((*vertex == nullptr) || (*fragment == nullptr) || (*alphaTest == nullptr)) {
    SDL_ReleaseGPUShader(device, *vertex);
    SDL_ReleaseGPUShader(device, *fragment);
    SDL_ReleaseGPUShader(device, *alphaTest);
    *vertex = nullptr;
    *fragment = nullptr;
    *alphaTest = nullptr;
    return false;
  }
  return true;
}

} // namespace thandor::sdl3
