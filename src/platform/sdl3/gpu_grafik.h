/*
 * Open Thandor Jdnr
 * Project code (not in the original game): the shaders of the Jdnr mod "grafik" (from Open Thandor Rust)
 */

#ifndef THANDOR_PLATFORM_SDL3_GPU_GRAFIK_H
#define THANDOR_PLATFORM_SDL3_GPU_GRAFIK_H

#include <SDL3/SDL_gpu.h>

namespace thandor::sdl3 {

/* The scene resolve pass of the mod "grafik" (glaettung, konturen; gpu_renderer.cpp, RecordGrafikScene): a vertex
   shader that covers the target with one triangle and a fragment shader that writes the scene - drawn at factor x the
   size into its own colour and depth texture - into the frame target, each pixel the average of its factor x factor
   texels, darkened at depth steps when the contours are on. Fragment resources: sampler 0 = scene colour, sampler 1 =
   scene depth, uniform buffer 0 = GrafikResolveUniforms.
   Vulkan: the SPIR-V of shaders/grafik_resolve.vert and .frag (compiled/gpu_shader_grafik_resolve_spirv.h).
   Direct3D 12: DXBC (shader model 5.1) compiled from the HLSL text in gpu_grafik.cpp with D3DCompile of
   d3dcompiler_47.dll, which every Windows 10 and 11 has. False when a shader cannot be made (logged); nothing to
   release then. */
bool CreateGrafikResolveShaders(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShader **vertex,
                                SDL_GPUShader **fragment) noexcept;

/* The fragment uniforms of the resolve pass (std140 / cbuffer: two int4). */
struct GrafikResolveUniforms {
  Sint32 factor;      /* texels per pixel and axis, 1..3 */
  Sint32 radius;      /* contour radius in texels */
  Sint32 outlines;    /* 1: contours, 0: none */
  Sint32 unused;
  Sint32 clipMinX;    /* the scene's rectangle in texels, inclusive (neighbours outside are clamped to it) */
  Sint32 clipMinY;
  Sint32 clipMaxX;
  Sint32 clipMaxY;
};

/* The shaders of the filtered scene pipelines (texturfilter; gpu_renderer.cpp, "texture filter"): the pass-through
   vertex shader with the packet's texel bounds as a fifth attribute, the fragment shader that filters the atlas
   (bilinear, mip levels, anisotropic taps) and its alpha-test variant for the depth pass. Fragment resources: sampler
   0 = the atlas, uniform buffer 0 = GrafikSceneUniforms. Vulkan: the SPIR-V of shaders/grafik_scene.vert and .frag
   (compiled/gpu_shader_grafik_scene_spirv.h); Direct3D 12: compiled from the HLSL text in gpu_grafik.cpp. False when
   a shader cannot be made (logged); nothing to release then. */
bool CreateGrafikSceneShaders(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShader **vertex,
                              SDL_GPUShader **fragment, SDL_GPUShader **alphaTest) noexcept;

/* The fragment uniforms of the scene pipelines of Jdnr Grafik (std140 / cbuffer: two float4). */
struct GrafikSceneUniforms {
  float maxTaps;   /* the most taps along a pixel's footprint, 1..16; 0: the nearest texel (no texture filter) */
  float levelBias; /* added to the mip level */
  float seconds;   /* the time for the moving water */
  float unused;
  float lastColumn; /* "himmel": the last column and row of the map's grid ... */
  float lastRow;
  float edgeCells; /* ... and the cells over which the ground fades into the sky's colour (0: no sky) */
  float unused2;
};

} // namespace thandor::sdl3

#endif
