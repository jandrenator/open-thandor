/*
 * Open Thandor Jdnr
 * Project code (not in the original game): the shaders of the Jdnr mod "grafik" (Grafik Ultra),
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
#include "shaders/compiled/gpu_shader_grafik_bloom_spirv.h"
#include "shaders/compiled/gpu_shader_grafik_hlsl.h"

using D3DCompileProc = HRESULT(WINAPI *)(LPCVOID source, SIZE_T sourceSize, LPCSTR sourceName,
                                         const D3D_SHADER_MACRO *defines, ID3DInclude *include, LPCSTR entryPoint,
                                         LPCSTR target, UINT flags1, UINT flags2, ID3DBlob **code,
                                         ID3DBlob **errors);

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
      Thandor_Log("Jdnr Grafik: d3dcompiler_47.dll/D3DCompile nicht gefunden - Grafik-Shader bleiben unter "
                  "DirectX 12 aus");
    }
  }
  return s_compile;
}

SDL_GPUShader *CreateShader(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShaderStage stage,
                            const void *code, size_t size, const char *entryPoint,
                            Uint32 fragmentSamplers = 3) noexcept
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

SDL_GPUShader *CompileDxbcShader(SDL_GPUDevice *device, SDL_GPUShaderStage stage, const char *entryPoint,
                                 const char *target, const char *source, size_t sourceSize,
                                 const char *sourceName, Uint32 fragmentSamplers) noexcept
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
                           sizeof g_GrafikResolveVertexSpirv, "GrafikResolveVertex", 0);
    *fragment = CreateShader(device, format, SDL_GPU_SHADERSTAGE_FRAGMENT, g_GrafikResolveFragmentSpirv,
                             sizeof g_GrafikResolveFragmentSpirv, "GrafikResolveFragment", 3);
  }
  else if (format == SDL_GPU_SHADERFORMAT_DXBC) {
    const size_t size = sizeof kGrafikResolveHlsl - 1;
    *vertex = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_VERTEX, "GrafikResolveVertex", "vs_5_1",
                                kGrafikResolveHlsl, size, "grafik_resolve.hlsl", 0);
    *fragment = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_FRAGMENT, "GrafikResolveFragment", "ps_5_1",
                                  kGrafikResolveHlsl, size, "grafik_resolve.hlsl", 3);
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

bool CreateGrafikBloomShaders(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShader **vertex,
                              SDL_GPUShader **extractFragment, SDL_GPUShader **blurFragment) noexcept
{
  *vertex = nullptr;
  *extractFragment = nullptr;
  *blurFragment = nullptr;
  if (format == SDL_GPU_SHADERFORMAT_SPIRV) {
    *vertex = CreateShader(device, format, SDL_GPU_SHADERSTAGE_VERTEX, g_GrafikBloomVertexSpirv,
                           sizeof g_GrafikBloomVertexSpirv, "GrafikBloomVertex", 0);
    *extractFragment = CreateShader(device, format, SDL_GPU_SHADERSTAGE_FRAGMENT, g_GrafikBloomExtractSpirv,
                                    sizeof g_GrafikBloomExtractSpirv, "GrafikBloomExtractFragment", 2);
    *blurFragment = CreateShader(device, format, SDL_GPU_SHADERSTAGE_FRAGMENT, g_GrafikBloomBlurSpirv,
                                 sizeof g_GrafikBloomBlurSpirv, "GrafikBloomBlurFragment", 1);
  }
  else if (format == SDL_GPU_SHADERFORMAT_DXBC) {
    const size_t extSize = sizeof kGrafikBloomExtractHlsl - 1;
    const size_t blurSize = sizeof kGrafikBloomBlurHlsl - 1;
    *vertex = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_VERTEX, "GrafikBloomVertex", "vs_5_1",
                                kGrafikBloomExtractHlsl, extSize, "grafik_bloom_extract.hlsl", 0);
    *extractFragment = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_FRAGMENT, "GrafikBloomExtractFragment", "ps_5_1",
                                         kGrafikBloomExtractHlsl, extSize, "grafik_bloom_extract.hlsl", 2);
    *blurFragment = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_FRAGMENT, "GrafikBloomBlurFragment", "ps_5_1",
                                      kGrafikBloomBlurHlsl, blurSize, "grafik_bloom_blur.hlsl", 1);
  }
  if ((*vertex == nullptr) || (*extractFragment == nullptr) || (*blurFragment == nullptr)) {
    SDL_ReleaseGPUShader(device, *vertex);
    SDL_ReleaseGPUShader(device, *extractFragment);
    SDL_ReleaseGPUShader(device, *blurFragment);
    *vertex = nullptr;
    *extractFragment = nullptr;
    *blurFragment = nullptr;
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
                           sizeof g_GrafikSceneVertexSpirv, "GrafikSceneVertex", 0);
    *fragment = CreateShader(device, format, SDL_GPU_SHADERSTAGE_FRAGMENT, g_GrafikSceneFragmentSpirv,
                             sizeof g_GrafikSceneFragmentSpirv, "GrafikSceneFragment", 1);
    *alphaTest = CreateShader(device, format, SDL_GPU_SHADERSTAGE_FRAGMENT, g_GrafikSceneAlphaTestSpirv,
                              sizeof g_GrafikSceneAlphaTestSpirv, "GrafikSceneAlphaTestFragment", 1);
  }
  else if (format == SDL_GPU_SHADERFORMAT_DXBC) {
    const size_t size = sizeof kGrafikSceneHlsl - 1;
    *vertex = CompileDxbcShader(device, SDL_GPU_SHADERSTAGE_VERTEX, "GrafikSceneVertex", "vs_5_1", kGrafikSceneHlsl,
                                size, "grafik_scene.hlsl", 0);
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
