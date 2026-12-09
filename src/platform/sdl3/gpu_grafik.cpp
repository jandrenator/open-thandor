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
    const float2 corners[3] = {float2(-1.0, -1.0), float2(3.0, -1.0), float2(-1.0, 3.0)};
    return float4(corners[index], 0.0, 1.0);
}

float DepthAt(int2 texel)
{
    return g_SceneDepth.Load(int3(clamp(texel, g_Clip.xy, g_Clip.zw), 0));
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
    float x = center / max(DepthAt(texel + int2(radius, 0)), 1e-30) +
              center / max(DepthAt(texel - int2(radius, 0)), 1e-30);
    float y = center / max(DepthAt(texel + int2(0, radius)), 1e-30) +
              center / max(DepthAt(texel - int2(0, radius)), 1e-30);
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

SDL_GPUShader *CreateShader(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShaderStage stage,
                            const void *code, size_t size, const char *entryPoint) noexcept
{
  SDL_GPUShaderCreateInfo info;
  SDL_zero(info);
  info.code = static_cast<const Uint8 *>(code);
  info.code_size = size;
  info.entrypoint = entryPoint;
  info.format = format;
  info.stage = stage;
  if (stage == SDL_GPU_SHADERSTAGE_FRAGMENT) {
    info.num_samplers = 2;
    info.num_uniform_buffers = 1;
  }
  SDL_GPUShader *shader = SDL_CreateGPUShader(device, &info);
  if (shader == nullptr) {
    Thandor_Log("Jdnr Grafik: Shader %s nicht angelegt (%s)", entryPoint, SDL_GetError());
  }
  return shader;
}

/* DXBC of one entry point of kGrafikResolveHlsl, as a shader of the device. */
SDL_GPUShader *CompileDxbcShader(SDL_GPUDevice *device, SDL_GPUShaderStage stage, const char *entryPoint,
                                 const char *target) noexcept
{
  const D3DCompileProc compile = FindD3DCompile();
  if (compile == nullptr) {
    return nullptr;
  }
  ID3DBlob *code = nullptr;
  ID3DBlob *errors = nullptr;
  const HRESULT result = compile(kGrafikResolveHlsl, sizeof kGrafikResolveHlsl - 1, "grafik_resolve.hlsl", nullptr,
                                 nullptr, entryPoint, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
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
                          entryPoint);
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

} // namespace thandor::sdl3
