/*
 * Open Thandor Jdnr
 * Project code (not in the original game): the shaders of the Jdnr mod "grafik" (Grafik Ultra)
 */

#ifndef THANDOR_PLATFORM_SDL3_GPU_GRAFIK_H
#define THANDOR_PLATFORM_SDL3_GPU_GRAFIK_H

#include <SDL3/SDL_gpu.h>

namespace thandor::sdl3 {

/* Resolve pass (glaettung 2x/3x, konturen 2.0 + rim, kontaktschatten SSAO, bloom composite, atmosphaere):
   Fragment samplers: 0 = sceneColor, 1 = sceneDepth, 2 = bloomColor; uniform buffer 0 = GrafikResolveUniforms. */
bool CreateGrafikResolveShaders(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShader **vertex,
                                SDL_GPUShader **fragment) noexcept;

/* Bloom passes (quarter/half-res bright extract + separable Gaussian blur):
   extract fragment samplers: 0 = sceneColor, 1 = sceneDepth; blur fragment sampler: 0 = bloomInput. */
bool CreateGrafikBloomShaders(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShader **vertex,
                              SDL_GPUShader **extractFragment, SDL_GPUShader **blurFragment) noexcept;

/* Flag bits in GrafikResolveUniforms::flagsMask */
inline constexpr Sint32 kGrafikResolveFlagOutlines = 1;
inline constexpr Sint32 kGrafikResolveFlagContactAo = 2;
inline constexpr Sint32 kGrafikResolveFlagBloom = 4;
inline constexpr Sint32 kGrafikResolveFlagAtmosphere = 8;

/* The fragment uniforms of the resolve pass (std140 / cbuffer: 5 x 16 bytes = 80 bytes). */
struct GrafikResolveUniforms {
  Sint32 factor;        /* texels per pixel and axis, 1..3 */
  Sint32 radius;        /* contour radius in texels */
  Sint32 flagsMask;     /* bitmask of kGrafikResolveFlag* */
  Sint32 unused;
  Sint32 clipMinX;      /* scene rectangle in scene texels, inclusive */
  Sint32 clipMinY;
  Sint32 clipMaxX;
  Sint32 clipMaxY;
  float invSceneWidth;  /* 1.0 / sceneColorWidth */
  float invSceneHeight; /* 1.0 / sceneColorHeight */
  float bloomStrength;  /* 0..1 */
  float ssaoStrength;   /* 0..1 */
  float fogStrength;    /* 0..0.3 */
  float vibrance;       /* 0..0.4 */
  float rimStrength;    /* 0..0.5 */
  float resScale;       /* frameTargetHeight / 1080.0f for resolution-independent shadow radii */
  float sunDirX;        /* unit 2D screen direction TOWARD the sun */
  float sunDirY;
  float unused1;
  float unused2;
};

/* Uniforms for Bloom Extract (32 bytes). */
struct GrafikBloomExtractUniforms {
  float invBloomWidth;
  float invBloomHeight;
  float invSceneWidth;
  float invSceneHeight;
  float clipUvMinX;
  float clipUvMinY;
  float clipUvMaxX;
  float clipUvMaxY;
};

/* Uniforms for Bloom Blur (32 bytes). */
struct GrafikBloomBlurUniforms {
  float stepUvX;
  float stepUvY;
  float invBloomWidth;
  float invBloomHeight;
  float clipUvMinX;
  float clipUvMinY;
  float clipUvMaxX;
  float clipUvMaxY;
};

/* Filtered 3D scene shaders (texturfilter, textur_relief, boden, haenge, wasser 2.0, himmel). */
bool CreateGrafikSceneShaders(SDL_GPUDevice *device, SDL_GPUShaderFormat format, SDL_GPUShader **vertex,
                              SDL_GPUShader **fragment, SDL_GPUShader **alphaTest) noexcept;

/* The fragment uniforms of the scene pipelines of Jdnr Grafik (std140 / cbuffer: 3 x float4 = 48 bytes). */
struct GrafikSceneUniforms {
  float maxTaps;              /* 1..16; 0: nearest texel */
  float levelBias;            /* added to the mip level */
  float seconds;              /* moving water time */
  float reliefOn;             /* 1.0: Texturen 2.0 relief + CAS + specular, 0.0: off */
  float lastColumn;           /* himmel: last column of map grid */
  float lastRow;              /* himmel: last row of map grid */
  float edgeCells;            /* cells over which ground fades into sky (0: off) */
  float waterEnhanced;        /* 1.0: Wasser 2.0 wave normals + Fresnel, 0.0: original drift */
  float soilReliefStrength;   /* strength of procedural ground/slope micro-relief */
  float modelSharpenStrength; /* strength of atlas-mip CAS sharpening on solid units/buildings */
  float specularStrength;     /* strength of bevel relief & metallic sheen on solid units/buildings */
  float unused;
};

} // namespace thandor::sdl3

#endif
