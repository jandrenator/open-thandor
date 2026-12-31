/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/platform/sdl3/gpu_renderer.cpp
 * Project code (not in the original game)
 */

/* SDL3 backend, stage 2: rasterizes the primitive queues on the GPU through SDL_GPU and presents the finished frames
   through the same device (CMake option THANDOR_RENDERER_SDL_GPU). video.cpp decides which renderer runs (the
   display settings' choice Vulkan / DirectX 12 / Software, or OPEN_THANDOR_GPU) and starts the device here with
   StartGpuDevice: Vulkan with the SPIR-V shaders, Direct3D 12 with the DXBC shaders (primitives.hlsl). The device
   claims the main window and presents the GPU frame (PresentGpuFrame, see "The GPU frame" below; in compare mode
   the GPU frame is drawn but not shown, and PresentWithGpu uploads the software framebuffer with the cursor into a
   texture and blits it letterboxed into the swapchain), so no SDL_Renderer (and no second graphics API) runs beside
   it.

   Only g_GraphicsDrawPrimitiveQueue is replaced: lighting, fog, projection, clipping, culling and the radix sort
   stay on the CPU, so the simulation and the state hash are untouched. One scene (g_GraphicsSetViewportAndClearDepth
   up to g_GraphicsEndScene, i.e. the four passes of FrontendModelPointerContext_RenderWorldViewQueuesClipped) is
   collected and drawn at its end:

   - g_GraphicsSetViewportAndClearDepth: the software clear (black rectangle, new depth epoch) and a new scene.
   - g_GraphicsDrawPrimitiveQueue: copies the sorted queue at once (the packet pool is reused by the next pass) into
     64-byte vertices and runs of equal pipeline and clip rectangle. How a packet becomes GPU triangles is the
     rasterization ([graphics] gpu_rasterization, OPEN_THANDOR_GPU_RASTER; see ChooseRasterization):
       smooth (default): the packet's own triangle as the original's Direct3D renderer drew it - corners at their
         Q12 sub-pixel screen position, w = the view depth, so textures and colours are interpolated
         perspective-correctly (AppendSmoothTriangle). Textures stay put on the geometry while the camera moves.
       exact (compare mode): the triangle the software rasterizer would draw, rebuilt from its fixed-point setup
         (corners snapped to whole pixels; edges, depth, U/V and colour planes, see SoftwareTriangleSetup), so the
         GPU fills the same pixels with the same affine attributes - and swims and jitters like it.
     Each texture used by a packet is looked up in
     an RGBA atlas (4096 x 4096, B8G8R8A8); its texels and palette are hashed once per scene and converted again when
     they changed (the generated shadow textures change every frame).
   - g_GraphicsEndScene: the scene waits for the frame (step 9, see "The GPU frame" below).

   The GPU frame (step 9, docs/plans/step9_gpu_ui.md): the 2D draw list (graphics/core/draw2d.h)
   records every UI draw instead of writing the software framebuffer, and each sprite's image is looked up in the UI
   texture cache (gpu_ui_textures.cpp) while it is recorded. At every present (SdlVideo_Present, which all present
   sites call) PresentGpuFrame records one command buffer: the cache's copy pass, then the draw list in call order
   into the persistent frame target - quads batched by atlas page and blend mode (gpu_ui2d.cpp), and at each
   EXTERNAL_3D item the 2D pass ends, the waiting scene uploads its vertices and draws its runs into the frame target
   (colour loaded, own depth target cleared), and the 2D pass starts again. The frame target is then blitted
   letterboxed into the swapchain (with the cursor on a copy of it); a minimized window has no swapchain texture,
   but the frame target is still drawn, so captures (ReadGpuFrame) keep working.

   Pipelines per software mode (index (renderFlags & 0x3F000) >> 12, see docs/software_raster.md):
     0/8/16/24                       opaque, depth write
     1/9/17/25 and 32..63 (except 2) source-alpha blend, no depth write
     2/10/18/26 and 34/42/50/58      additive, no depth write
     4/6/12/14, 20/22/28/30          source-alpha blend, then a depth-only draw of the same run that writes depth
                                     where the modulated alpha is >= 128 (runs split where packets overlap)
     3/5/7/... (empty table entries) not drawn
   The depth test is <= on depth / 2^32 (interpolated linearly in screen space in both rasterizations). Not
   reproduced exactly (exact rasterization): the blend tables (and their over-reads), the
   16-bit quantization after each blend, the 16-bit lane wrap and per-pixel rounding of the MMX interpolation,
   GPU sub-pixel snapping of the rebuilt edges (1/256 pixel).

   OPEN_THANDOR_GPU=compare (developer tools, step 9 work package 7): the whole frame is drawn twice - the 2D draw
   list's COMPARE backend draws every 2D slot in software into the CPU framebuffer and records it, the software
   rasterizer draws the 3D scenes there too, and the GPU frame is drawn from the recorded list into the frame target
   as without compare (CompareGpuFrame, called by the present before the cursor goes on the framebuffer). The
   software picture is shown. Every OPEN_THANDOR_GPU_COMPARE_MS milliseconds (default 5000) the frame target is
   downloaded and both pictures are written as shots\gpucmp_NNNN_sw.bmp, _gpu.bmp and _diff.bmp (per pixel the
   largest channel difference x4, grey; red inside the frame's 3D scene rectangles), and thandor.log gets the
   statistics (mean channel difference, largest, pixels > 8) for the whole frame and for the UI alone (outside the
   3D scene rectangles) with PASS (UI mean < 0.5 and UI pixels > 8 under 0.1 %) or FAIL. */

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

#include <thandor/thandor.h>
#include <thandor/core/thread_pool.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/platform/sdl3/platform.h>
#include <thandor/platform/sdl3/sdl_objects.h>
#include <thandor/platform/system/win32.h>
#include <thandor/graphics/core/draw2d.h>
#include <thandor/graphics/render/projection.h>
#include <thandor/world/terrain/field_lighting.h>
#include <thandor/ui/text/hd_font.h>

#include "gpu_diagnostics.h"
#include "gpu_grafik.h"
#include "gpu_ui2d.h"
#include "gpu_ui_textures.h"

#include <thandor/gameplay/ai/improved.h>

/* The compiled shaders (CMake: <build>/gpu_shaders): DXBC from fxc, SPIR-V from dxc when it was found. */
namespace thandor::sdl3::gpu_shaders {
using BYTE = unsigned char;
#include "gpu_shader_vertex.h"
#include "gpu_shader_fragment.h"
#include "gpu_shader_fragment_alpha_test.h"
#ifdef THANDOR_GPU_SHADERS_SPIRV
#include "gpu_shader_vertex_spirv.h"
#include "gpu_shader_fragment_spirv.h"
#include "gpu_shader_fragment_alpha_test_spirv.h"
#endif
} // namespace thandor::sdl3::gpu_shaders

namespace {

constexpr Uint32 kAtlasSize = 4096;
constexpr uint16_t kUntexturedMask = 0xFFFF;
/* Jdnr Grafik, texture filter (see "texture filter" below): the atlas has kAtlasLevels mip levels; a texture's place
   is aligned so that each of its levels starts on a whole texel. Bit 12 of a vertex's height mask (a height mask
   itself has at most 12 bits): the filtered shader weighs the texels by their alpha. */
constexpr Uint32 kAtlasLevels = 5;
constexpr uint32_t kAtlasAlignment = 1u << (kAtlasLevels - 1);
constexpr uint16_t kFilterFlagWeighted = 0x1000;
/* Jdnr Grafik, terrain tiles (see "terrain tiles" below), more flags of a vertex's height mask for the scene shader:
   ground (the colour comes from the soil tile at the world position), water (two drifting layers of the water tile),
   and ground whose own texture need not be read (the opaque soil packets: their alpha is 1). */
constexpr uint16_t kSceneFlagGround = 0x2000;
constexpr uint16_t kSceneFlagWater = 0x4000;
constexpr uint16_t kSceneFlagOpaqueTile = 0x8000;
/* the sky behind the map edge ("himmel"): the dim evening blue of Open Thandor Rust (0.105, 0.13, 0.18) */
constexpr uint32_t kSkyColorArgb = 0xFF1B212E;
/* "himmel", in the vertices' tile height mask: terrain; towards the edge of the map it fades into the sky's colour
   over kSkyEdgeCells cells of the field grid (grafik_scene.frag) */
constexpr uint16_t kTileFlagSkyEdge = 0x8000;
constexpr float kSkyEdgeCells = 4.0f;
constexpr double kDepthScale = 1.0 / 4294967296.0;
/* D3D12 copies between buffers and textures need 512-byte aligned offsets and 256-byte aligned row pitches;
   otherwise SDL_GPU copies every upload/download through a temporary buffer. */
constexpr size_t kUploadPlacementPixels = 512 / 4;
constexpr uint32_t kUploadPitchPixels = 256 / 4;

/* One packet corner as the vertex shader reads it (primitives.hlsl; the filtered pipelines' grafik_scene.vert reads
   the bounds too). */
struct GpuVertex {
  float x; /* clip space: normalized device coordinates times w */
  float y;
  float z;
  float w; /* 1 (software-exact: affine) or the view depth (smooth: perspective-correct) */
  float u;
  float v;
  uint32_t colorArgb;
  uint16_t atlasX;
  uint16_t atlasY;
  uint16_t widthMask;
  uint16_t heightMask;
  /* Jdnr Grafik, texture filter: the smallest and largest U/V of the packet's corners (read by the filtered
     pipelines only, attribute 4) */
  float boundsMinU;
  float boundsMinV;
  float boundsMaxU;
  float boundsMaxV;
  /* Jdnr Grafik, terrain tiles (attributes 5 and 6 of the scene pipelines): the corner's world position in 1/128
     world units, the slope of the ground there ("haenge": the X and Y of its unit normal x 127 in the low and the
     high byte, 0 = level) and the terrain tile's place in the atlas with its wrap masks; 0 for every other packet */
  int16_t worldX;
  int16_t worldY;
  int16_t worldZ;
  int16_t slope;
  uint16_t tileX;
  uint16_t tileY;
  uint16_t tileWidthMask;
  uint16_t tileHeightMask;
};
static_assert(sizeof(GpuVertex) == 68);

/* Jdnr Grafik, "haenge": the ground at a point of the map - its height in world units and the X and Y of its unit
   normal (GroundAt). */
struct GroundPoint {
  float z;
  float normalX;
  float normalY;
};

/* The terrain tile of a ground or water packet (AppendPacket): its atlas place and wrap masks, and the flags that
   go into the height mask. flags 0: no tile, the packet is drawn from its own texture. */
struct PacketTile {
  uint16_t x = 0;
  uint16_t y = 0;
  uint16_t widthMask = 0;
  uint16_t heightMask = 0;
  uint16_t flags = 0;
  bool slopes = false; /* "haenge": the corners get the ground's height and slope */
};

enum GpuPipelineIndex : int {
  GPU_PIPELINE_OPAQUE,
  GPU_PIPELINE_ALPHA,
  GPU_PIPELINE_ADDITIVE,
  GPU_PIPELINE_ALPHA_DEPTH, /* depth-only pass of an alpha-tested run */
  GPU_PIPELINE_COUNT
};

/* How a run is drawn: one of the first three pipelines, or the alpha pipeline followed by the depth pass. */
enum GpuRunKind : int { GPU_RUN_OPAQUE, GPU_RUN_ALPHA, GPU_RUN_ADDITIVE, GPU_RUN_ALPHA_WRITES_DEPTH, GPU_RUN_NONE };

/* Screen bounds (normalized device coordinates) of one packet. */
struct RunBounds {
  float minX;
  float minY;
  float maxX;
  float maxY;
};

struct GpuRun {
  GpuRunKind kind;
  SDL_Rect scissor;
  Uint32 firstVertex;
  Uint32 vertexCount;
};

enum AtlasVariant : uint8_t { ATLAS_PLAIN, ATLAS_WEIGHTED, ATLAS_SOIL_TILE, ATLAS_WATER_TILE };

/* A texture in the atlas, keyed by its texels, palette and size. */
struct AtlasKey {
  const uint8_t *texels;
  const uint8_t *palette;
  uint32_t widthLog2;
  uint32_t heightLog2;
  /* ATLAS_PLAIN: the texture as it is. ATLAS_WEIGHTED (texture filter): its smaller levels weigh the texels by
     their alpha (blended packets). ATLAS_SOIL_TILE / ATLAS_WATER_TILE (terrain tiles): not the texture itself but
     the seamless tile made from it. */
  uint8_t variant;
  bool operator==(const AtlasKey &other) const noexcept
  {
    return (texels == other.texels) && (palette == other.palette) && (widthLog2 == other.widthLog2) &&
           (heightLog2 == other.heightLog2) && (variant == other.variant);
  }
};
struct AtlasKeyHash {
  size_t operator()(const AtlasKey &key) const noexcept
  {
    size_t hash = reinterpret_cast<uintptr_t>(key.texels) * 0x9E3779B1u;
    hash ^= reinterpret_cast<uintptr_t>(key.palette) + 0x7F4A7C15u + (hash << 6) + (hash >> 2);
    return hash ^ (key.widthLog2 << 8) ^ key.heightLog2 ^ (static_cast<size_t>(key.variant) << 16);
  }
};
struct AtlasSlot {
  uint16_t x;
  uint16_t y;
  uint32_t contentHash;
  uint32_t validatedScene; /* scene serial of the last hash check */
  uint32_t wholeHash;      /* of the whole image (contentHash samples large ones) */
};

/* A shelf of the atlas: textures of one height side by side. */
struct AtlasShelf {
  uint32_t y;
  uint32_t height;
  uint32_t nextX;
};

/* A converted texture waiting for the next upload. */
struct PendingUpload {
  uint32_t x;
  uint32_t y;
  uint32_t width;
  uint32_t height;
  size_t stagingOffset; /* in pixels, a multiple of kUploadPlacementPixels */
  uint32_t rowPixels;   /* staging row pitch, a multiple of kUploadPitchPixels */
  uint32_t level;       /* the atlas mip level (x, y, width and height are texels of that level) */
};

/* A scene collected in GPU_MODE_ON, drawn into the frame target where the draw list's EXTERNAL_3D item stands. */
struct PendingScene {
  SDL_Rect clip;
  std::vector<GpuVertex> vertices;
  std::vector<GpuRun> runs;
  std::vector<uint32_t> staging;
  std::vector<PendingUpload> uploads;
  /* Jdnr Grafik: collected for the scene pipelines of the mod (flags in the height masks), and whether their
     shader filters the textures (texture filter) or takes the nearest texel (only ground or water wanted) */
  bool filtered = false;
  bool textureFilter = false;
  /* Jdnr Grafik: the scene is the battlefield (it has terrain); only that gets contours, as in Open Thandor Rust.
     The menu room draws mirrored models below its floor, whose contours would stand on the floor. */
  bool battlefield = false;
  /* "himmel": the last column and row of the map's grid and the cells of the fade (all 0: none), see
     GrafikSceneUniforms */
  float mapEdge[3] = {0.0f, 0.0f, 0.0f};
  /* Jdnr Grafik Ultra: unit 2D screen direction TOWARD live terrain sun (projected via g_ViewProjectionMatrixFixed) */
  float sunDir[2] = {-0.68f, -0.73f};
};

/* A run of 2D draw-list quads with one page and blend mode, or (scene) the place of a 3D scene. */
struct UiBatch {
  SDL_GPUTexture *page;
  uint8_t blend; /* GpuUiBlend */
  bool scene;
  uint32_t firstVertex;
  uint32_t vertexCount;
  SDL_Rect clip; /* scene: its clip rectangle */
};

/* Per-frame statistics of the GPU frame (GPU_MODE_ON), logged every 10 s. */
struct FrameTimes {
  uint64_t flush = 0; /* CPU time of PresentGpuFrame (quads, uploads, recording, submit) */
  uint32_t frames = 0;
  uint32_t minimizedFrames = 0; /* frames without a swapchain texture */
  uint64_t items = 0;
  uint64_t quads = 0;
  uint64_t batches = 0;
  uint64_t drawCalls = 0;
  uint64_t imageRegions = 0;
  uint64_t start = 0;
};

struct GpuTimes {
  uint64_t collect = 0;
  uint64_t submit = 0;
  uint64_t software = 0;
  uint32_t scenes = 0;
  uint32_t vertices = 0;
  uint32_t runs = 0;
  uint32_t uploadedTexels = 0;
};

enum GpuMode : int { GPU_MODE_OFF, GPU_MODE_ON, GPU_MODE_COMPARE };

/* How a packet becomes GPU triangles (see AppendPacket). */
enum GpuRasterization : int {
  GPU_RASTERIZATION_SMOOTH, /* the packet's own triangle: sub-pixel corners, perspective-correct (default) */
  GPU_RASTERIZATION_EXACT   /* the software rasterizer's triangle (pixel-snapped, affine); compare mode */
};

struct GpuState {
  GpuMode mode = GPU_MODE_OFF;
  GpuRasterization rasterization = GPU_RASTERIZATION_SMOOTH;
  SDL_GPUDevice *device = nullptr;
  SDL_GPUShaderFormat shaderFormat = SDL_GPU_SHADERFORMAT_INVALID;
  SDL_Window *window = nullptr; /* the claimed window */
  SDL_GPUGraphicsPipeline *pipelines[GPU_PIPELINE_COUNT] = {};
  /* Jdnr Grafik, texture filter: the same four pipelines with the filtering shaders, made when first wanted
     (EnsureFilterPipelines; tried once per device). sceneFiltered: the scene being collected uses them.
     atlasFiltered: the atlas entries have their smaller levels. */
  SDL_GPUGraphicsPipeline *filterPipelines[GPU_PIPELINE_COUNT] = {};
  bool filterTried = false;
  bool filterReady = false;
  bool sceneFiltered = false;
  bool atlasFiltered = false;
  int loggedFilter = -1;
  /* Jdnr Grafik, terrain tiles: what the scene being collected wants ("boden", "wasser", "himmel"), whether it has
     terrain packets (only the battlefield gets the sky), and the last state logged */
  bool sceneGround = false;
  bool sceneWater = false;
  bool sceneSky = false;
  bool sceneSkyEdge = false; /* the scene pipelines are there: the terrain fades into the sky's colour */
  bool sceneSlopes = false;  /* "haenge" with "boden": the ground packets carry height and slope */
  /* "haenge": height and slope of the field grid's vertices, worked out once per scene (stamp = sceneSerial) */
  std::vector<GroundPoint> groundPoints;
  std::vector<uint32_t> groundStamps;
  int groundWidth = 0;
  int groundHeight = 0;
  bool sceneHasTerrain = false;
  int loggedTerrain = -1;
  SDL_GPUSampler *sampler = nullptr;
  SDL_GPUTexture *atlas = nullptr;
  SDL_GPUTexture *depthTarget = nullptr; /* the scenes draw colour straight into the frame target */
  Uint32 targetWidth = 0; /* target pixels: the framebuffer size x targetScale */
  Uint32 targetHeight = 0;
  int targetScale = 1; /* the UI scale the 3D targets were made for (step 9 WP8) */
  SDL_GPUBuffer *vertexBuffer = nullptr;
  Uint32 vertexBufferBytes = 0;
  SDL_GPUTransferBuffer *uploadBuffer = nullptr;
  Uint32 uploadBufferBytes = 0;
  thandor::sdl3::TransferBufferUse uploadBufferUse; /* trimmed after the frame (TrimTransferBuffer) */

  std::unordered_map<AtlasKey, AtlasSlot, AtlasKeyHash> atlasSlots;
  std::vector<AtlasShelf> shelves;
  uint32_t shelvesBottom = 0;
  std::vector<uint32_t> staging;
  std::vector<PendingUpload> uploads;
  uint32_t paletteLut[256] = {};

  bool sceneOpen = false;
  uint32_t sceneSerial = 0;
  SDL_Rect sceneClip = {};
  std::vector<GpuVertex> vertices;
  std::vector<GpuRun> runs;
  std::vector<RunBounds> runBounds; /* triangles of the last run, when it is GPU_RUN_ALPHA_WRITES_DEPTH */
  bool lastRunWater = false; /* coplanar water-grid triangles never overlap each other -> avoid 150+ split runs */
  bool atlasResetLogged = false;
  bool renderFailureLogged = false;

  GpuTimes times;
  uint64_t statsStart = 0;

  /* presentation: the framebuffer as a texture, uploaded through its own transfer buffer */
  SDL_GPUTexture *frameTexture = nullptr;
  SDL_GPUTextureFormat frameFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
  Uint32 frameWidth = 0;
  Uint32 frameHeight = 0;
  SDL_GPUTransferBuffer *frameUpload = nullptr;
  Uint32 frameUploadBytes = 0;
  bool presentFailureLogged = false;

  /* the window's swapchain. SDL 3.2 Vulkan "claims" a window whose surface has a zero extent (minimized) without
     registering it: SDL_ClaimWindowForGPUDevice returns true, but every acquire then fails as an unclaimed window.
     windowClaimed is therefore checked through the swapchain format; an unclaimed window is claimed again once it
     is not minimized (claimRetry: a window event, else every kClaimRetryFrames frames). framesWithoutSwapchain
     counts the frames since the last swapchain texture, for the log line when one is acquired again. */
  bool windowClaimed = false;
  bool claimRetry = false;
  uint32_t claimWaitFrames = 0;
  uint32_t framesWithoutSwapchain = 0;
  Uint32 swapchainWidth = 0; /* the size of the last swapchain texture, logged when it changes */
  Uint32 swapchainHeight = 0;
  /* a swapchain that keeps another size than the window (Direct3D 12 claimed while minimized: 8x8, and no size
     event follows the restore) is recreated once per window size; see CheckSwapchainSize */
  uint32_t sizeMismatchFrames = 0;
  int recreatedForWidth = 0;
  int recreatedForHeight = 0;

  /* step 9, GPU_MODE_ON: the whole frame on the GPU. The 2D draw list (draw2d.h) records the UI, the scenes wait in
     pendingScenes; PresentGpuFrame draws both in call order into the persistent frame target (framebuffer size,
     loaded every frame, so screens that draw only part of the frame keep the rest) and presents it. */
  SDL_GPUTexture *frameTarget = nullptr;
  SDL_GPUTexture *presentTarget = nullptr; /* frame target + cursor, blitted into the swapchain */
  Uint32 frameTargetWidth = 0; /* target pixels: the framebuffer size x frameScale */
  Uint32 frameTargetHeight = 0;
  int frameScale = 1; /* the UI scale N the frame target was made for (step 9 WP8) */
  bool frameTargetFresh = false; /* cleared to black by its first render pass */
  std::vector<PendingScene> pendingScenes;
  std::vector<PendingScene> scenePool; /* drawn scenes, kept for their vectors' capacity */
  std::vector<GpuUiTexRegion> spriteRegions; /* per draw-list item index: the SPRITE's atlas region */
  std::vector<GpuUiVertex> uiVertices;
  std::vector<UiBatch> uiBatches;
  SDL_GPUTransferBuffer *captureDownload = nullptr;
  Uint32 captureDownloadBytes = 0;
  FrameTimes frameTimes;
  bool frameFailureLogged = false;
  /* Direct3D 12: the frame is split into several command buffers by its descriptor writes (kDescriptorWriteBudget) */
  bool splitCommandBuffers = false;
  uint32_t descriptorWrites = 0; /* counted for the current command buffer */
  bool splitLogged = false;
  /* the fences of the last kFramesInFlight frames (SubmitFrame), a ring; nullptr where none is held */
  SDL_GPUFence *frameFences[3] = {};
  uint32_t nextFrameFence = 0;
  /* frames in a row whose command buffer could not be had or submitted (GpuDeviceFailed); partFailed: a split part
     of the current frame failed */
  uint32_t failedFrames = 0;
  bool partFailed = false;

  /* compare mode */
  std::vector<uint32_t> compareGpu;      /* the downloaded frame target */
  std::vector<SDL_Rect> compareScenes;   /* the 3D scene rectangles of the compared frame */
  uint32_t compareIntervalMs = 5000;
  uint32_t lastCompareTick = 0;
  uint32_t compareNumber = 0;
};
GpuState s_gpu;

/* Jdnr mod "grafik" (from Open Thandor Rust; AiImproved_GrafikSmoothingActive, AiImproved_GrafikOutlinesActive): with
   "glaettung" or "konturen" a scene is not drawn straight into the frame target but into a colour and a depth texture
   of factor x the frame target's size (factor 2 with "glaettung", else 1); a resolve pass then writes it into the
   frame target (RecordGrafikScene). Made when first needed, released with the device. */
struct GrafikState {
  SDL_GPUGraphicsPipeline *resolve = nullptr;
  SDL_GPUGraphicsPipeline *bloomExtract = nullptr;
  SDL_GPUGraphicsPipeline *bloomBlur = nullptr;
  SDL_GPUSampler *linearSampler = nullptr;
  bool pipelineTried = false; /* the resolve pipeline was tried (once per device; logged when it failed) */
  bool depthSampling = false; /* the device can sample a D32_FLOAT depth target */
  SDL_GPUTexture *color = nullptr;
  SDL_GPUTexture *depth = nullptr;
  SDL_GPUTexture *bloomA = nullptr;
  SDL_GPUTexture *bloomB = nullptr;
  Uint32 width = 0; /* texels: the frame target's size x factor */
  Uint32 height = 0;
  Uint32 bloomWidth = 0;
  Uint32 bloomHeight = 0;
  int factor = 0;
  Uint32 failedWidth = 0; /* the size whose targets could not be had (not tried again) */
  Uint32 failedHeight = 0;
  int loggedFactor = -1; /* the state last logged ("Jdnr Grafik: ...") */
  int loggedFlags = -1;
};

GrafikState s_grafik;

/* Step 9 WP8: the UI scale N (SetGpuUiScale; outside s_gpu, which a device restart resets). The GPU targets are N x
   the framebuffer (logical) size; everything recorded stays in logical pixels and is scaled when it becomes
   vertices and scissors: the 2D quads' corners x N (AppendUiQuad, AppendRotatedQuad), the 3D vertices' clip-space
   positions from the logical size (so the GPU rasterizes the world at N x), the 3D scissors x N (ScaledScissor). */
int s_uiScale = 1;

/* VSync (SetGpuVsync; outside s_gpu, which a device restart resets): true = the swapchain presents in vsync mode and
   the swapchain texture is acquired waiting (the frame loop runs at the display's refresh rate); false = mailbox
   (else immediate) and a non-waiting acquire. */
bool s_vsync = true;
/* A frame limit is set (SetGpuFrameLimited): the swapchain texture is acquired waiting also with VSync off, so a
   limited frame rate is not thinned out further by dropped frames (immediate mode, all images in flight). */
bool s_frameLimited = false;

/* A logical-pixel rectangle as target pixels of a target made for scale. */
SDL_Rect ScaledScissor(const SDL_Rect &logical, int scale) noexcept
{
  return SDL_Rect{logical.x * scale, logical.y * scale, logical.w * scale, logical.h * scale};
}

/* --- hashing and texture conversion ------------------------------------------------------------------------ */

inline uint32_t RotateLeft(uint32_t value, int count) noexcept
{
  return (value << count) | (value >> (32 - count));
}

/* xxHash32-style hash of byteCount bytes (byteCount a multiple of 4). */
uint32_t HashBytes(const uint8_t *bytes, size_t byteCount, uint32_t seed) noexcept
{
  constexpr uint32_t kPrime1 = 0x9E3779B1u;
  constexpr uint32_t kPrime2 = 0x85EBCA77u;
  constexpr uint32_t kPrime3 = 0xC2B2AE3Du;
  uint32_t lane0 = seed + kPrime1 + kPrime2;
  uint32_t lane1 = seed + kPrime2;
  uint32_t lane2 = seed;
  uint32_t lane3 = seed - kPrime1;
  size_t offset = 0;
  for (; offset + 16 <= byteCount; offset += 16) {
    lane0 = RotateLeft(lane0 + Thandor_LoadU32(bytes + offset) * kPrime2, 13) * kPrime1;
    lane1 = RotateLeft(lane1 + Thandor_LoadU32(bytes + offset + 4) * kPrime2, 13) * kPrime1;
    lane2 = RotateLeft(lane2 + Thandor_LoadU32(bytes + offset + 8) * kPrime2, 13) * kPrime1;
    lane3 = RotateLeft(lane3 + Thandor_LoadU32(bytes + offset + 12) * kPrime2, 13) * kPrime1;
  }
  uint32_t hash = RotateLeft(lane0, 1) + RotateLeft(lane1, 7) + RotateLeft(lane2, 12) + RotateLeft(lane3, 18);
  for (; offset + 4 <= byteCount; offset += 4) {
    hash = RotateLeft(hash + Thandor_LoadU32(bytes + offset) * kPrime3, 17) * 0x27D4EB2Fu;
  }
  hash ^= static_cast<uint32_t>(byteCount);
  hash ^= hash >> 15;
  hash *= kPrime2;
  hash ^= hash >> 13;
  hash *= kPrime3;
  hash ^= hash >> 16;
  return hash;
}

/* Forgets every atlas entry (the atlas is full); textures are converted again on their next use. */
void ResetAtlas() noexcept
{
  s_gpu.atlasSlots.clear();
  s_gpu.shelves.clear();
  s_gpu.shelvesBottom = 0;
  s_gpu.uploads.clear();
  s_gpu.staging.clear();
  if (!s_gpu.atlasResetLogged) {
    Thandor_Log("SDL_GPU renderer: texture atlas (nearly) full, starting over");
    s_gpu.atlasResetLogged = true;
  }
}

/* Texels staged for the atlas did not reach it (a frame dropped before its scenes were recorded, a failed scene
   upload): the slots would keep their hashes over stale texels, so every texture is converted again on its next
   use. */
void ForgetAtlasContent() noexcept
{
  s_gpu.atlasSlots.clear();
  s_gpu.shelves.clear();
  s_gpu.shelvesBottom = 0;
}

/* A free width x height rectangle (powers of two) of the atlas, false when there is none. Its corner is a multiple
   of its size or of kAtlasAlignment, whichever is smaller, so each of its mip levels starts on a whole texel and
   no level of it shares a texel with a neighbour (texture filter). */
bool AllocateAtlasRectangle(uint32_t width, uint32_t height, uint32_t &outX, uint32_t &outY) noexcept
{
  const uint32_t alignX = std::min(width, kAtlasAlignment);
  const uint32_t alignY = std::min(height, kAtlasAlignment);
  for (AtlasShelf &shelf : s_gpu.shelves) {
    const uint32_t x = (shelf.nextX + alignX - 1) / alignX * alignX;
    if ((shelf.height == height) && (x + width <= kAtlasSize)) {
      outX = x;
      outY = shelf.y;
      shelf.nextX = x + width;
      return true;
    }
  }
  const uint32_t y = (s_gpu.shelvesBottom + alignY - 1) / alignY * alignY;
  if ((y + height > kAtlasSize) || (width > kAtlasSize)) {
    return false;
  }
  s_gpu.shelves.push_back(AtlasShelf{y, height, width});
  outX = 0;
  outY = y;
  s_gpu.shelvesBottom = y + height;
  return true;
}

/* Jdnr Grafik, texture filter: the smaller levels of a texture just converted (its level 0 in the staging pixels at
   stagingOffset), down to the level where its shorter side is one texel, at most kAtlasLevels - 1 of them. Each
   texel is the average of the 2 x 2 texels below it; textures wrap by their size, so no level reads a neighbour.
   ATLAS_WEIGHTED (blended packets): the four colours count by their alpha, so the colour of an invisible texel - the
   original never showed it - does not seep into the visible ones; when all four are invisible the plain average
   stays. Opaque and additive packets ignore the alpha and get the plain average of every channel. */
void QueueTextureLevels(const AtlasKey &key, uint32_t x, uint32_t y, size_t sourceOffset,
                        uint32_t sourceRowPixels, bool constantRgb = false, uint32_t constantRgbValue = 0) noexcept
{
  const uint32_t lastLevel = std::min({kAtlasLevels - 1, key.widthLog2, key.heightLog2});
  uint32_t sourceWidth = 1u << key.widthLog2;
  uint32_t sourceHeight = 1u << key.heightLog2;
  for (uint32_t level = 1; level <= lastLevel; level++) {
    const uint32_t width = sourceWidth / 2;
    const uint32_t height = sourceHeight / 2;
    const uint32_t rowPixels = std::max(width, kUploadPitchPixels);
    const size_t stagingOffset =
        (s_gpu.staging.size() + kUploadPlacementPixels - 1) / kUploadPlacementPixels * kUploadPlacementPixels;
    s_gpu.staging.resize(stagingOffset + static_cast<size_t>(rowPixels) * height);
    const uint32_t *const sourceBase = s_gpu.staging.data() + sourceOffset;
    uint32_t *const destBase = s_gpu.staging.data() + stagingOffset;
    const bool weighted = (key.variant == ATLAS_WEIGHTED);

    auto processRows = [sourceBase, destBase, sourceRowPixels, rowPixels, width, weighted, constantRgb,
                        constantRgbValue](uint32_t rBegin, uint32_t rEnd) {
      if (constantRgb) {
        /* Shadow textures have constant white RGB across all 256 palette entries: zero integer divisions! */
        for (uint32_t row = rBegin; row < rEnd; row++) {
          const uint32_t *src = sourceBase + static_cast<size_t>(row) * sourceRowPixels * 2u;
          uint32_t *dst = destBase + static_cast<size_t>(row) * rowPixels;
          for (uint32_t col = 0; col < width; col++) {
            const uint32_t aSum = (src[col * 2] >> 24) + (src[col * 2 + 1] >> 24) +
                                  (src[sourceRowPixels + col * 2] >> 24) +
                                  (src[sourceRowPixels + col * 2 + 1] >> 24);
            dst[col] = (((aSum + 2u) >> 2) << 24) | constantRgbValue;
          }
        }
        return;
      }
      for (uint32_t row = rBegin; row < rEnd; row++) {
        const uint32_t *src = sourceBase + static_cast<size_t>(row) * sourceRowPixels * 2u;
        uint32_t *dst = destBase + static_cast<size_t>(row) * rowPixels;
        for (uint32_t column = 0; column < width; column++) {
          const uint32_t t0 = src[column * 2];
          const uint32_t t1 = src[column * 2 + 1];
          const uint32_t t2 = src[sourceRowPixels + column * 2];
          const uint32_t t3 = src[sourceRowPixels + column * 2 + 1];
          const uint32_t a0 = t0 >> 24, a1 = t1 >> 24, a2 = t2 >> 24, a3 = t3 >> 24;
          const uint32_t alphaSum = a0 + a1 + a2 + a3;
          uint32_t result = ((alphaSum + 2u) >> 2) << 24;
          if (weighted && (alphaSum != 0)) {
            const uint32_t half = alphaSum >> 1;
            const uint32_t b = ((t0 & 0xFFu) * a0 + (t1 & 0xFFu) * a1 + (t2 & 0xFFu) * a2 + (t3 & 0xFFu) * a3 + half) / alphaSum;
            const uint32_t g = (((t0 >> 8) & 0xFFu) * a0 + ((t1 >> 8) & 0xFFu) * a1 + ((t2 >> 8) & 0xFFu) * a2 + ((t3 >> 8) & 0xFFu) * a3 + half) / alphaSum;
            const uint32_t r = (((t0 >> 16) & 0xFFu) * a0 + ((t1 >> 16) & 0xFFu) * a1 + ((t2 >> 16) & 0xFFu) * a2 + ((t3 >> 16) & 0xFFu) * a3 + half) / alphaSum;
            result |= b | (g << 8) | (r << 16);
          }
          else {
            const uint32_t b = ((t0 & 0xFFu) + (t1 & 0xFFu) + (t2 & 0xFFu) + (t3 & 0xFFu) + 2u) >> 2;
            const uint32_t g = (((t0 >> 8) & 0xFFu) + ((t1 >> 8) & 0xFFu) + ((t2 >> 8) & 0xFFu) + ((t3 >> 8) & 0xFFu) + 2u) >> 2;
            const uint32_t r = (((t0 >> 16) & 0xFFu) + ((t1 >> 16) & 0xFFu) + ((t2 >> 16) & 0xFFu) + ((t3 >> 16) & 0xFFu) + 2u) >> 2;
            result |= b | (g << 8) | (r << 16);
          }
          dst[column] = result;
        }
      }
    };

    if (!constantRgb && width >= 128u && height >= 128u) {
      thandor::ParallelFor(height, 32u, processRows);
    }
    else {
      processRows(0u, height);
    }
    s_gpu.uploads.push_back(PendingUpload{x >> level, y >> level, width, height, stagingOffset, rowPixels, level});
    s_gpu.times.uploadedTexels += width * height;
    sourceOffset = stagingOffset;
    sourceRowPixels = rowPixels;
    sourceWidth = width;
    sourceHeight = height;
  }
}

/* Converts the texture to ARGB into the staging pixels and queues its upload to (x, y). */
void QueueTextureConversion(const AtlasKey &key, uint32_t x, uint32_t y) noexcept
{
  const uint32_t width = 1u << key.widthLog2;
  const uint32_t height = 1u << key.heightLog2;
  const size_t texelCount = static_cast<size_t>(width) * height;
  const uint32_t rowPixels = std::max(width, kUploadPitchPixels);
  const size_t stagingOffset =
      (s_gpu.staging.size() + kUploadPlacementPixels - 1) / kUploadPlacementPixels * kUploadPlacementPixels;
  s_gpu.staging.resize(stagingOffset + static_cast<size_t>(rowPixels) * height);
  uint32_t *const destinationBase = s_gpu.staging.data() + stagingOffset;
  bool constantRgb = false;
  uint32_t constantRgbValue = 0;
  if (key.palette != nullptr) {
    /* a palette entry is 8 bytes, the ARGB colour at +0 */
    constantRgb = true;
    for (int index = 0; index < 256; index++) {
      const uint32_t entry = Thandor_LoadU32(key.palette + index * 8);
      s_gpu.paletteLut[index] = entry;
      if (index == 0) {
        constantRgbValue = entry & 0x00FFFFFFu;
      }
      else if ((entry & 0x00FFFFFFu) != constantRgbValue) {
        constantRgb = false;
      }
    }
    const uint8_t *const sourceBase = key.texels;
    const uint32_t *const lut = s_gpu.paletteLut;
    auto convertRows = [sourceBase, destinationBase, lut, width, rowPixels](uint32_t rBegin, uint32_t rEnd) {
      for (uint32_t row = rBegin; row < rEnd; row++) {
        const uint8_t *src = sourceBase + static_cast<size_t>(row) * width;
        uint32_t *dst = destinationBase + static_cast<size_t>(row) * rowPixels;
        for (uint32_t column = 0; column < width; column++) {
          dst[column] = lut[src[column]];
        }
      }
    };
    if (!constantRgb && width >= 256u && height >= 256u) {
      thandor::ParallelFor(height, 64u, convertRows);
    }
    else {
      convertRows(0u, height);
    }
  }
  else {
    const uint8_t *source = key.texels;
    uint32_t *destination = destinationBase;
    for (uint32_t row = 0; row < height; row++, source += width * 4, destination += rowPixels) {
      std::memcpy(destination, source, width * sizeof(uint32_t));
    }
  }
  s_gpu.uploads.push_back(PendingUpload{x, y, width, height, stagingOffset, rowPixels, 0});
  s_gpu.times.uploadedTexels += static_cast<uint32_t>(texelCount);
  if (s_gpu.sceneFiltered) {
    QueueTextureLevels(key, x, y, stagingOffset, rowPixels, constantRgb, constantRgbValue);
  }
}

/* --- terrain tiles (Jdnr Grafik: "boden", "wasser") --------------------------------------------------------- */

/* The original lays the soil picture of a material on every triangle of the map by the texture coordinates of the
   soil packet table: turned and mirrored from triangle to triangle, because the picture does not repeat seamlessly.
   The same stars and hexagons show everywhere. With "boden" the scene shader takes the ground's colour from a
   terrain tile at the world position instead (grafik_scene.frag, Soil): a second atlas entry made here from the
   same texture - its soil rows (a ground texture holds the ragged, half transparent blend edge in its upper rows
   and soil alone below), large differences of brightness taken out by three quarters (Open Thandor Rust does the
   same to its ground pictures, tools/grafik-mod/hochskalieren.py "nahtlos"), and made to repeat seamlessly in both
   directions. "wasser" takes the whole water picture made seamless the same way. The tiles always have their
   smaller levels. */

/* Whether the tile (3 floats per texel) already repeats along one axis: the step across the wrap is no larger than
   the steps between neighbours inside. */
bool TileAxisWraps(const std::vector<float> &pixels, uint32_t width, uint32_t height, bool alongX) noexcept
{
  const uint32_t length = alongX ? width : height;
  const uint32_t lines = alongX ? height : width;
  auto at = [&](uint32_t along, uint32_t line) {
    return alongX ? (static_cast<size_t>(line) * width + along) * 3 : (static_cast<size_t>(along) * width + line) * 3;
  };
  double wrap = 0.0;
  double inner = 0.0;
  for (uint32_t line = 0; line < lines; line++) {
    for (int channel = 0; channel < 3; channel++) {
      wrap += std::fabs(pixels[at(length - 1, line) + channel] - pixels[at(0, line) + channel]);
      for (uint32_t quarter = 1; quarter <= 3; quarter++) {
        const uint32_t along = length * quarter / 4;
        inner += std::fabs(pixels[at(along, line) + channel] - pixels[at(along - 1, line) + channel]) / 3.0;
      }
    }
  }
  return wrap <= inner * 1.25 + static_cast<double>(lines) * 3.0;
}

/* Makes the tile repeat along one axis: within an eighth of its length from both ends it fades into itself shifted
   by half its length (whose own seam lies in the middle, far from there), so the two ends meet as neighbours of the
   picture's middle; the mix keeps the contrast of one picture. */
void MakeTileSeamless(std::vector<float> &pixels, uint32_t width, uint32_t height, bool alongX,
                      const float *mean) noexcept
{
  const uint32_t length = alongX ? width : height;
  const uint32_t lines = alongX ? height : width;
  const uint32_t margin = std::max<uint32_t>(length / 8, 1);
  static std::vector<float> s_line;
  s_line.resize(static_cast<size_t>(length) * 3);
  for (uint32_t line = 0; line < lines; line++) {
    auto at = [&](uint32_t along) {
      return alongX ? (static_cast<size_t>(line) * width + along) * 3
                    : (static_cast<size_t>(along) * width + line) * 3;
    };
    for (uint32_t along = 0; along < length; along++) {
      for (int channel = 0; channel < 3; channel++) {
        s_line[static_cast<size_t>(along) * 3 + channel] = pixels[at(along) + channel];
      }
    }
    for (uint32_t along = 0; along < length; along++) {
      const uint32_t fromEnd = std::min(along, length - 1 - along);
      if (fromEnd >= margin) {
        continue;
      }
      const double shifted = 0.5 + 0.5 * std::cos(3.141592653589793 * (fromEnd + 0.5) / margin);
      const double own = 1.0 - shifted;
      const double norm = std::sqrt(own * own + shifted * shifted);
      const uint32_t other = (along + length / 2) % length;
      for (int channel = 0; channel < 3; channel++) {
        const double mixed = own * s_line[static_cast<size_t>(along) * 3 + channel] +
                             shifted * s_line[static_cast<size_t>(other) * 3 + channel];
        pixels[at(along) + channel] = static_cast<float>(mean[channel] + (mixed - mean[channel]) / norm);
      }
    }
  }
}

/* Takes three quarters of the tile's large differences of brightness out: every texel is scaled towards the mean
   by the brightness of its surroundings (a box of a quarter of the tile's width, wrapped). */
void FlattenTile(std::vector<float> &pixels, uint32_t width, uint32_t height) noexcept
{
  static std::vector<float> s_light;
  static std::vector<float> s_blurred;
  const size_t count = static_cast<size_t>(width) * height;
  s_light.resize(count);
  s_blurred.resize(count);
  double mean = 0.0;
  for (size_t index = 0; index < count; index++) {
    s_light[index] = (pixels[index * 3] + pixels[index * 3 + 1] + pixels[index * 3 + 2]) / 3.0f;
    mean += s_light[index];
  }
  mean /= static_cast<double>(count);
  const int radiusX = static_cast<int>(std::max<uint32_t>(width / 8, 1));
  const int radiusY = static_cast<int>(std::max<uint32_t>(std::min(width / 8, height / 4), 1));
  for (uint32_t row = 0; row < height; row++) {
    for (uint32_t column = 0; column < width; column++) {
      float sum = 0.0f;
      for (int offset = -radiusX; offset <= radiusX; offset++) {
        sum += s_light[static_cast<size_t>(row) * width + ((column + width + offset) % width)];
      }
      s_blurred[static_cast<size_t>(row) * width + column] = sum / static_cast<float>(2 * radiusX + 1);
    }
  }
  for (uint32_t row = 0; row < height; row++) {
    for (uint32_t column = 0; column < width; column++) {
      float sum = 0.0f;
      for (int offset = -radiusY; offset <= radiusY; offset++) {
        sum += s_blurred[static_cast<size_t>((row + height + offset) % height) * width + column];
      }
      const float surroundings = std::max(sum / static_cast<float>(2 * radiusY + 1), 1.0f);
      const float factor = 1.0f + 0.75f * (static_cast<float>(mean) / surroundings - 1.0f);
      const size_t index = (static_cast<size_t>(row) * width + column) * 3;
      pixels[index] *= factor;
      pixels[index + 1] *= factor;
      pixels[index + 2] *= factor;
    }
  }
}

/* Makes the terrain tile of the texture (see above) in the staging pixels and queues its upload to (x, y) with its
   smaller levels. The tile has the texture's size. Soil: the soil rows are fewer than the tile is high (160 of 256
   in the original's pictures), so the tile holds them twice - the second time shifted by three eighths of the
   width, like bricks - and each copy fades into the other over the rows they share. */
void QueueTileConversion(const AtlasKey &key, uint32_t x, uint32_t y) noexcept
{
  const uint32_t width = 1u << key.widthLog2;
  const uint32_t height = 1u << key.heightLog2;
  static std::vector<uint32_t> s_source;
  static std::vector<float> s_pixels;
  static std::vector<float> s_band;
  s_source.resize(static_cast<size_t>(width) * height);
  if (key.palette != nullptr) {
    /* a palette entry is 8 bytes, the ARGB colour at +0 */
    for (size_t index = 0; index < s_source.size(); index++) {
      s_source[index] = Thandor_LoadU32(key.palette + key.texels[index] * 8);
    }
  }
  else {
    std::memcpy(s_source.data(), key.texels, s_source.size() * sizeof(uint32_t));
  }
  /* the rows the tile is made of: all of the water picture; of a ground picture the soil rows - below the last row
     with a texel that is not opaque (the blend edge), at least the lower five eighths */
  uint32_t firstRow = 0;
  if (key.variant == ATLAS_SOIL_TILE) {
    firstRow = height * 3 / 8;
    for (uint32_t row = height; row-- > firstRow;) {
      bool opaque = true;
      for (uint32_t column = 0; column < width; column++) {
        if ((s_source[static_cast<size_t>(row) * width + column] >> 24) != 0xFF) {
          opaque = false;
          break;
        }
      }
      if (!opaque) {
        firstRow = std::min(row + 1, height / 2);
        break;
      }
    }
  }
  const uint32_t bandRows = height - firstRow;
  const size_t bandCount = static_cast<size_t>(width) * bandRows;
  s_band.resize(bandCount * 3);
  for (uint32_t row = 0; row < bandRows; row++) {
    const uint32_t *source = s_source.data() + static_cast<size_t>(firstRow + row) * width;
    float *destination = s_band.data() + static_cast<size_t>(row) * width * 3;
    for (uint32_t column = 0; column < width; column++) {
      destination[column * 3] = static_cast<float>(source[column] & 0xFF);
      destination[column * 3 + 1] = static_cast<float>((source[column] >> 8) & 0xFF);
      destination[column * 3 + 2] = static_cast<float>((source[column] >> 16) & 0xFF);
    }
  }
  if (key.variant == ATLAS_SOIL_TILE) {
    FlattenTile(s_band, width, bandRows);
  }
  double sums[3] = {0.0, 0.0, 0.0};
  for (size_t index = 0; index < bandCount; index++) {
    sums[0] += s_band[index * 3];
    sums[1] += s_band[index * 3 + 1];
    sums[2] += s_band[index * 3 + 2];
  }
  const float mean[3] = {static_cast<float>(sums[0] / static_cast<double>(bandCount)),
                         static_cast<float>(sums[1] / static_cast<double>(bandCount)),
                         static_cast<float>(sums[2] / static_cast<double>(bandCount))};
  if (!TileAxisWraps(s_band, width, bandRows, true)) {
    MakeTileSeamless(s_band, width, bandRows, true, mean);
  }
  const size_t count = static_cast<size_t>(width) * height;
  s_pixels.resize(count * 3);
  const uint32_t shared = (bandRows >= height) ? 0 : (2 * bandRows - height) / 2; /* rows two copies share */
  if (bandRows >= height) {
    s_pixels = s_band;
    if (!TileAxisWraps(s_pixels, width, height, false)) {
      MakeTileSeamless(s_pixels, width, height, false, mean);
    }
  }
  else if (shared < 8) {
    /* hardly more soil rows than half the tile: the lower half of them, made to repeat, twice */
    const uint32_t half = height / 2;
    s_pixels.resize(static_cast<size_t>(width) * half * 3);
    std::memcpy(s_pixels.data(), s_band.data() + static_cast<size_t>(bandRows - half) * width * 3,
                static_cast<size_t>(width) * half * 3 * sizeof(float));
    if (!TileAxisWraps(s_pixels, width, half, false)) {
      MakeTileSeamless(s_pixels, width, half, false, mean);
    }
    s_pixels.resize(count * 3);
    for (uint32_t row = 0; row < half; row++) {
      for (uint32_t column = 0; column < width; column++) {
        const float *source = s_pixels.data() + (static_cast<size_t>(row) * width + column) * 3;
        float *destination =
            s_pixels.data() + (static_cast<size_t>(row + half) * width + ((column + width * 3 / 8) % width)) * 3;
        destination[0] = source[0];
        destination[1] = source[1];
        destination[2] = source[2];
      }
    }
  }
  else {
    /* copy A lies on the tile rows 0 .. bandRows - 1, copy B (shifted by 3/8 of the width) on the rows
       bandRows - shared .. height + shared - 1, i.e. its last rows wrap to the tile's first */
    const uint32_t startB = bandRows - shared;
    for (uint32_t row = 0; row < height; row++) {
      /* the band row of each copy on this tile row, -1: the copy is not there */
      const int rowA = (row < bandRows) ? static_cast<int>(row) : -1;
      int rowB = -1;
      if (row >= startB) {
        rowB = static_cast<int>(row - startB);
      }
      else if (row < shared) {
        rowB = static_cast<int>(row + height - startB);
      }
      double weightA = (rowA >= 0) ? 1.0 : 0.0;
      double weightB = (rowB >= 0) ? 1.0 : 0.0;
      if ((rowA >= 0) && (rowB >= 0)) {
        /* A fades in over the tile's first shared rows and out over its last shared rows */
        weightA = (row < shared) ? (row + 0.5) / shared : 1.0 - (row - startB + 0.5) / shared;
        weightB = 1.0 - weightA;
      }
      const double norm = std::sqrt(weightA * weightA + weightB * weightB);
      for (uint32_t column = 0; column < width; column++) {
        float *destination = s_pixels.data() + (static_cast<size_t>(row) * width + column) * 3;
        const float *a =
            (rowA >= 0) ? s_band.data() + (static_cast<size_t>(rowA) * width + column) * 3 : nullptr;
        const float *b = (rowB >= 0) ? s_band.data() +
                                           (static_cast<size_t>(rowB) * width + ((column + width * 3 / 8) % width)) * 3
                                     : nullptr;
        for (int channel = 0; channel < 3; channel++) {
          const double mixed = ((a != nullptr) ? weightA * a[channel] : 0.0) +
                               ((b != nullptr) ? weightB * b[channel] : 0.0);
          destination[channel] = static_cast<float>(mean[channel] + (mixed - mean[channel]) / norm);
        }
      }
    }
  }
  const uint32_t rowPixels = std::max(width, kUploadPitchPixels);
  const size_t stagingOffset =
      (s_gpu.staging.size() + kUploadPlacementPixels - 1) / kUploadPlacementPixels * kUploadPlacementPixels;
  s_gpu.staging.resize(stagingOffset + static_cast<size_t>(rowPixels) * height);
  for (uint32_t row = 0; row < height; row++) {
    const float *source = s_pixels.data() + static_cast<size_t>(row) * width * 3;
    uint32_t *destination = s_gpu.staging.data() + stagingOffset + static_cast<size_t>(row) * rowPixels;
    for (uint32_t column = 0; column < width; column++) {
      uint32_t texel = 0xFF000000u;
      for (int channel = 0; channel < 3; channel++) {
        const int value = std::clamp(static_cast<int>(source[column * 3 + channel] + 0.5f), 0, 255);
        texel |= static_cast<uint32_t>(value) << (8 * channel);
      }
      destination[column] = texel;
    }
  }
  s_gpu.uploads.push_back(PendingUpload{x, y, width, height, stagingOffset, rowPixels, 0});
  s_gpu.times.uploadedTexels += static_cast<uint32_t>(count);
  AtlasKey levelsKey = key;
  levelsKey.variant = ATLAS_PLAIN;
  QueueTextureLevels(levelsKey, x, y, stagingOffset, rowPixels);
#ifdef THANDOR_DEV_TOOLS
  /* OPEN_THANDOR_TILEDUMP: the tiles as tile_NN_WxH.raw (B, G, R, A) next to the game, to look at them */
  static const bool dump = (SDL_getenv("OPEN_THANDOR_TILEDUMP") != nullptr);
  static int dumped = 0;
  if (dump && (dumped < 32)) {
    char path[64];
    SDL_snprintf(path, sizeof(path), "tile_%02d_%ux%u.raw", dumped++, width, height);
    if (FILE *file = std::fopen(path, "wb")) {
      for (uint32_t row = 0; row < height; row++) {
        std::fwrite(s_gpu.staging.data() + stagingOffset + static_cast<size_t>(row) * rowPixels, 4, width, file);
      }
      std::fclose(file);
    }
  }
#endif
}

/* The atlas slot of a packet's texture, converted (again) when its texels or palette changed since the last
   scene. False when the texture does not fit. variant: see AtlasKey (a texture drawn several ways has several
   slots). */
bool AtlasSlotOfTexture(const GraphicsTextureSetEntry *entry, AtlasVariant variant, AtlasSlot &outSlot) noexcept
{
  const GraphicsTextureSourceEntry *source = entry->sourceEntry;
  const uint8_t *asset = reinterpret_cast<const uint8_t *>(entry->sourceAsset.get());
  if ((source == nullptr) || (asset == nullptr) || (entry->widthLog2 > 12) || (entry->heightLog2 > 12)) {
    return false;
  }
  const int paletteIndex = static_cast<int>(source->paletteIndex);
  AtlasKey key;
  key.texels = asset + source->dataOffset;
  key.palette = (paletteIndex < 0)
                    ? nullptr
                    : asset + GFX_ASSET_HEADER_SIZE + static_cast<uint32_t>(paletteIndex) * GFX_PALETTE_BANK_SIZE;
  key.widthLog2 = entry->widthLog2;
  key.heightLog2 = entry->heightLog2;
  key.variant = variant;
  const bool tile = (variant == ATLAS_SOIL_TILE) || (variant == ATLAS_WATER_TILE);
  if (tile && ((key.widthLog2 < 5) || (key.heightLog2 < 6))) {
    return false; /* too small to hold soil rows worth a tile */
  }
  auto convert = [&](uint32_t x, uint32_t y) {
    if (tile) {
      QueueTileConversion(key, x, y);
    }
    else {
      QueueTextureConversion(key, x, y);
    }
  };

  auto found = s_gpu.atlasSlots.find(key);
  if ((found != s_gpu.atlasSlots.end()) && (found->second.validatedScene == s_gpu.sceneSerial)) {
    outSlot = found->second;
    return true;
  }
  const size_t texelCount = static_cast<size_t>(1u << key.widthLog2) << key.heightLog2;
  const size_t texelBytes = (key.palette != nullptr) ? texelCount : texelCount * 4;
  const bool isDynamicShadow = (g_GraphicsShadingGeneratedAsset != nullptr) &&
                               (asset == reinterpret_cast<const uint8_t *>(g_GraphicsShadingGeneratedAsset));
  auto wholeHash = [&]() {
    uint32_t whole = HashBytes(key.texels, texelBytes, 0);
    return (key.palette != nullptr) ? HashBytes(key.palette, GFX_PALETTE_BANK_SIZE, whole) : whole;
  };
  /* 3D textures rarely change in place: head, middle, tail and the whole palette every scene, the whole image only
     every 16th scene (spread over the scenes by the slot's place), so a change the samples miss still shows up. */
  const bool sampled = !isDynamicShadow && texelBytes > 512u;
  uint32_t hash = 0;
  if (!sampled) {
    hash = wholeHash();
  }
  else {
    hash = HashBytes(key.texels, 64u, static_cast<uint32_t>(texelBytes));
    hash = HashBytes(key.texels + (texelBytes >> 1), 64u, hash);
    hash = HashBytes(key.texels + texelBytes - 64u, 64u, hash);
    if (key.palette != nullptr) {
      hash = HashBytes(key.palette, GFX_PALETTE_BANK_SIZE, hash);
    }
  }
  if (found != s_gpu.atlasSlots.end()) {
    found->second.validatedScene = s_gpu.sceneSerial;
    bool changed = found->second.contentHash != hash;
    if (sampled && (changed || ((s_gpu.sceneSerial + found->second.x / 32u + found->second.y / 32u) & 15u) == 0u)) {
      const uint32_t whole = wholeHash();
      changed = changed || found->second.wholeHash != whole;
      found->second.wholeHash = whole;
    }
    if (changed) {
      found->second.contentHash = hash;
      convert(found->second.x, found->second.y);
    }
    outSlot = found->second;
    return true;
  }
  uint32_t x = 0;
  uint32_t y = 0;
  if (!AllocateAtlasRectangle(1u << key.widthLog2, 1u << key.heightLog2, x, y)) {
    ResetAtlas();
    if (!AllocateAtlasRectangle(1u << key.widthLog2, 1u << key.heightLog2, x, y)) {
      return false;
    }
  }
  AtlasSlot slot{static_cast<uint16_t>(x), static_cast<uint16_t>(y), hash, s_gpu.sceneSerial, sampled ? wholeHash() : hash};
  s_gpu.atlasSlots.emplace(key, slot);
  convert(x, y);
  outSlot = slot;
  return true;
}

/* --- packets ----------------------------------------------------------------------------------------------- */

/* The run kind of a software raster handler index (see the table at the top). */
GpuRunKind RunKindOfHandler(uint32_t handlerIndex) noexcept
{
  const uint32_t operation = handlerIndex & 7;
  if (handlerIndex >= 32) {
    if (operation == 2) {
      return GPU_RUN_ADDITIVE;
    }
    return ((operation == 0) || (operation == 1) || (operation == 4) || (operation == 6)) ? GPU_RUN_ALPHA
                                                                                         : GPU_RUN_NONE;
  }
  switch (operation) {
  case 0:
    return GPU_RUN_OPAQUE;
  case 1:
    return GPU_RUN_ALPHA;
  case 2:
    return GPU_RUN_ADDITIVE;
  case 4:
  case 6:
    return GPU_RUN_ALPHA_WRITES_DEPTH;
  default:
    return GPU_RUN_NONE;
  }
}

/* The triangle as the software rasterizer draws it (Raster_SetupTriangle / Raster_WalkTriangle /
   Raster_DrawScanline), rebuilt as at most three GPU triangles in its own sample space: after
   SoftwareRenderer_PrepareTrianglePacket (sorted by Y, snapped to whole pixels), row r of [y0, y2) covers the
   columns between the long edge x0 + k * longXStep and the short edge (x0 + k * upperStep above v1, x1 + k *
   lowerStep below), and the attributes of pixel px are those of the point (px + 1, r) on the long edge's affine
   function a0 + k * longStep + (X - longX(k)) * stepX. All steps are the software rasterizer's fixed-point values
   (1 / height in Q12, the 32-bit plane products), so tall or thin triangles keep the edges, depths and texture
   coordinates the software rasterizer gives them (on large triangles its edges miss the far vertices by many
   pixels) instead of the exact ones. */
struct SoftwareTriangleSetup {
  int x0;
  int row0;
  int longXStep;
  double depth0;
  int longDepthStep;
  int depthStepX;
  int u0;
  int longUStep;
  int uStepX;
  int v0;
  int longVStep;
  int vStepX;
  int color0[4]; /* Q6 */
  int longColorStep[4];
  int colorStepX[4];
};

/* A point of the rebuilt polygon: X in Q12 pixels of the software sample space, Y in rows. */
struct SoftwarePoint {
  double x;
  int row;
};

GpuVertex SoftwareVertexAt(const SoftwareTriangleSetup &setup, const SoftwarePoint &point, const AtlasSlot &slot,
                           uint16_t widthMask, uint16_t heightMask) noexcept
{
  const double k = static_cast<double>(point.row - setup.row0);
  const double fromLongEdge = (point.x - (static_cast<double>(setup.x0) + k * setup.longXStep)) / 4096.0;
  GpuVertex vertex;
  /* GPU pixel centre (px + 0.5, py + 0.5) = software sample point (px + 1, py); moved left by one GPU sub-pixel
     step, so a sample exactly on an edge falls on the side the software rasterizer gives it (left edge out, right
     edge in) */
  const double pixelX = point.x / 4096.0 - 0.5 + 1.0 / 256.0;
  const double pixelY = static_cast<double>(point.row) + 0.5;
  /* clip space from the logical size: a target of N x that size rasterizes the same triangle at N x */
  const double logicalWidth = static_cast<double>(s_gpu.targetWidth) / s_gpu.targetScale;
  const double logicalHeight = static_cast<double>(s_gpu.targetHeight) / s_gpu.targetScale;
  vertex.x = static_cast<float>(pixelX * 2.0 / logicalWidth - 1.0);
  vertex.y = static_cast<float>(1.0 - pixelY * 2.0 / logicalHeight);
  vertex.z = static_cast<float>((setup.depth0 + k * setup.longDepthStep + fromLongEdge * setup.depthStepX) *
                                kDepthScale);
  vertex.w = 1.0f;
  vertex.u = static_cast<float>((setup.u0 + k * setup.longUStep + fromLongEdge * setup.uStepX) / 4096.0);
  vertex.v = static_cast<float>((setup.v0 + k * setup.longVStep + fromLongEdge * setup.vStepX) / 4096.0);
  uint32_t color = 0;
  for (int lane = 0; lane < 4; lane++) {
    const double q6 = setup.color0[lane] + k * setup.longColorStep[lane] + fromLongEdge * setup.colorStepX[lane];
    const int channel = std::clamp(static_cast<int>(q6 / 64.0 + 0.5), 0, 255);
    color |= static_cast<uint32_t>(channel) << (8 * lane);
  }
  vertex.colorArgb = color;
  vertex.atlasX = slot.x;
  vertex.atlasY = slot.y;
  vertex.widthMask = widthMask;
  vertex.heightMask = heightMask;
  vertex.boundsMinU = 0.0f; /* never filtered (the texture filter draws smooth triangles only) */
  vertex.boundsMinV = 0.0f;
  vertex.boundsMaxU = 0.0f;
  vertex.boundsMaxV = 0.0f;
  vertex.worldX = 0;
  vertex.worldY = 0;
  vertex.worldZ = 0;
  vertex.slope = 0;
  vertex.tileX = 0;
  vertex.tileY = 0;
  vertex.tileWidthMask = 0;
  vertex.tileHeightMask = 0;
  return vertex;
}

/* Appends the packet's triangle as the software rasterizer would draw it (see SoftwareTriangleSetup); returns
   the number of vertices appended (0 when the software rasterizer draws nothing: no height or no area). */
Uint32 AppendSoftwareTriangle(const GraphicsPrimitivePacket *packet, const AtlasSlot &slot, uint16_t widthMask,
                              uint16_t heightMask) noexcept
{
  GraphicsPrimitivePacket sorted = *packet;
  const uint32_t epoch = static_cast<uint32_t>(g_SoftwareDepthEpoch);
  SoftwareRenderer_PrepareTrianglePacket(&sorted); /* sort, snap, depth + epoch, U/V to the texture size */
  const GraphicsPrimitiveVertexRaw &v0 = sorted.vertices[0];
  const GraphicsPrimitiveVertexRaw &v1 = sorted.vertices[1];
  const GraphicsPrimitiveVertexRaw &v2 = sorted.vertices[2];
  const int height = v2.screenY - v0.screenY;
  if (height <= 0) {
    return 0;
  }
  auto mulShift = [](int a, int b, int shift) { return static_cast<int>((static_cast<long long>(a) * b) >> shift); };
  auto diff = [](int a, int b) { return static_cast<int>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); };
  const long long cross = static_cast<long long>(v2.screenX - v0.screenX) * (v1.screenY - v0.screenY) -
                          static_cast<long long>(v1.screenX - v0.screenX) * (v2.screenY - v0.screenY);
  const int doubleArea = static_cast<int>(cross >> 12);
  if (doubleArea == 0) {
    return 0;
  }
  const int invHeight = 0x1000000 / height;
  const int invArea = static_cast<int>(0x1000000000LL / doubleArea);
  const int dy10 = v1.screenY - v0.screenY;
  const int dy20 = v2.screenY - v0.screenY;
  auto gradientX = [&](int a0, int a1, int a2, int shift) {
    const long long plane = static_cast<long long>(diff(a2, a0)) * dy10 - static_cast<long long>(diff(a1, a0)) * dy20;
    return mulShift(static_cast<int>(plane >> 12), invArea, shift);
  };
  SoftwareTriangleSetup setup;
  setup.x0 = v0.screenX;
  setup.row0 = v0.screenY >> 12;
  setup.longXStep = mulShift(v2.screenX - v0.screenX, invHeight, 12);
  setup.depth0 = static_cast<double>(static_cast<uint32_t>(v0.depth) - epoch);
  setup.longDepthStep = mulShift(diff(v2.depth, v0.depth), invHeight, 12);
  setup.depthStepX = gradientX(v0.depth, v1.depth, v2.depth, 24);
  setup.u0 = v0.textureU;
  setup.longUStep = mulShift(diff(v2.textureU, v0.textureU), invHeight, 12);
  setup.uStepX = gradientX(v0.textureU, v1.textureU, v2.textureU, 24);
  setup.v0 = v0.textureV;
  setup.longVStep = mulShift(diff(v2.textureV, v0.textureV), invHeight, 12);
  setup.vStepX = gradientX(v0.textureV, v1.textureV, v2.textureV, 24);
  for (int lane = 0; lane < 4; lane++) {
    const int c0 = static_cast<int>((v0.diffuseColor >> (8 * lane)) & 0xFF);
    const int c1 = static_cast<int>((v1.diffuseColor >> (8 * lane)) & 0xFF);
    const int c2 = static_cast<int>((v2.diffuseColor >> (8 * lane)) & 0xFF);
    setup.color0[lane] = c0 << 6;
    setup.longColorStep[lane] = mulShift(c2 - c0, invHeight, 6);
    setup.colorStepX[lane] = gradientX(c0 << 12, c1 << 12, c2 << 12, 30);
  }

  const int upperRows = (v1.screenY - v0.screenY) >> 12;
  const int lowerRows = (v2.screenY - v1.screenY) >> 12;
  const int row1 = setup.row0 + upperRows;
  const int row2 = row1 + lowerRows;
  const double x0 = static_cast<double>(v0.screenX);
  const double x1 = static_cast<double>(v1.screenX);
  const SoftwarePoint longAtRow1{x0 + static_cast<double>(upperRows) * setup.longXStep, row1};
  const SoftwarePoint longAtRow2{x0 + static_cast<double>(upperRows + lowerRows) * setup.longXStep, row2};
  SoftwarePoint polygon[9];
  int pointCount = 0;
  if (upperRows > 0) {
    const int upperStep = mulShift(0x1000000 / (v1.screenY - v0.screenY), v1.screenX - v0.screenX, 12);
    polygon[pointCount++] = SoftwarePoint{x0, setup.row0};
    polygon[pointCount++] = longAtRow1;
    polygon[pointCount++] = SoftwarePoint{x0 + static_cast<double>(upperRows) * upperStep, row1};
  }
  if (lowerRows > 0) {
    const int lowerStep = mulShift(0x1000000 / (v2.screenY - v1.screenY), v2.screenX - v1.screenX, 12);
    const SoftwarePoint shortAtRow1{x1, row1};
    const SoftwarePoint shortAtRow2{x1 + static_cast<double>(lowerRows) * lowerStep, row2};
    polygon[pointCount++] = longAtRow1;
    polygon[pointCount++] = shortAtRow1;
    polygon[pointCount++] = shortAtRow2;
    polygon[pointCount++] = longAtRow1;
    polygon[pointCount++] = shortAtRow2;
    polygon[pointCount++] = longAtRow2;
  }
  for (int index = 0; index < pointCount; index++) {
    s_gpu.vertices.push_back(SoftwareVertexAt(setup, polygon[index], slot, widthMask, heightMask));
  }
  return static_cast<Uint32>(pointCount);
}

/* Texel coordinate of a packet U/V (Q12 of a 256-texel range) for a texture of 2^sizeLog2 texels: the
   software rasterizer's scaling (SoftwareRenderer_PrepareTrianglePacket shifts right by 8 - sizeLog2) without
   dropping the fraction bits. */
double PacketTexel(int coordinate, uint32_t sizeLog2) noexcept
{
  if (sizeLog2 <= 8) {
    return static_cast<double>(coordinate) / (4096.0 * static_cast<double>(1u << (8 - sizeLog2)));
  }
  /* wider than 256 texels: the software rasterizer's masked shift count, as it samples them */
  return static_cast<double>(coordinate >> ((8 - sizeLog2) & 31)) / 4096.0;
}

/* Smooth rasterization: the packet's triangle as the original Direct3D renderer handed it to the device
   (D3DTLVERTEX sx/sy = screen X/Y / 4096, sz = depth, rhw = 1 / depth, tu/tv = U/V, Gouraud colour): corners
   with their full Q12 sub-pixel position (the software rasterizer snaps them to whole pixels), the depth
   interpolated linearly in screen space like the software and Direct3D depth buffers, and w = the view depth
   (the packet depth is the view-space Z of the corner, see GraphicsPrimitiveQueue_AppendTriangle and the terrain
   packet builders), so the GPU interpolates U/V and colour perspective-correctly instead of affinely. The pixel
   grid is the software rasterizer's (sample point (px + 1, py) = GPU pixel centre (px + 0.5, py + 0.5)), so the
   picture lines up with the overlays the CPU draws afterwards. Always appends three vertices. */
/* --- Jdnr Grafik, "haenge" (from Open Thandor Rust) ---------------------------------------------------------
   Steep ground takes the ground picture from the side as well (grafik_scene.frag SoilOnSlope), which needs the
   height and the smooth normal of the ground at every corner of a ground packet. The packets have no room for them;
   they are read from the field grid the terrain pass is drawing (g_JdnrTerrainGrid, set by
   TerrainProjectedGrid_TransformShadeAndQueue in the same pass, under the same render lock as the packets'
   textures). The grid is a lattice of equilateral triangles: cell (column, row) lies at world
   X = column * 0x901 + row * 0x480, Y = row * -1999 (Q12). */

constexpr double kGridColumnStepX = 2305.0 / 4096.0;
constexpr double kGridRowStepX = 1152.0 / 4096.0;
constexpr double kGridRowStepY = -1999.0 / 4096.0;

/* Height and normal of the grid vertex (column, row), clamped into the grid: the gradient is the least-squares fit
   through the six neighbours of the lattice (along the columns, the rows and the cells' diagonals). */
GroundPoint GroundAtVertex(const FieldGridAsset *grid, int column, int row) noexcept
{
  const int width = s_gpu.groundWidth;
  const int height = s_gpu.groundHeight;
  column = std::clamp(column, 0, width - 1);
  row = std::clamp(row, 0, height - 1);
  const size_t index = static_cast<size_t>(row) * width + column;
  if (s_gpu.groundStamps[index] == s_gpu.sceneSerial) {
    return s_gpu.groundPoints[index];
  }
  auto heightAt = [&](int c, int r) {
    c = std::clamp(c, 0, width - 1);
    r = std::clamp(r, 0, height - 1);
    return static_cast<double>(grid->cells[static_cast<size_t>(r) * width + c].terrainHeight) / 4096.0;
  };
  const double alongColumns = heightAt(column + 1, row) - heightAt(column - 1, row);
  const double alongRows = heightAt(column, row + 1) - heightAt(column, row - 1);
  const double alongDiagonal = heightAt(column + 1, row - 1) - heightAt(column - 1, row + 1);
  const double scale = 1.0 / (3.0 * kGridColumnStepX * kGridColumnStepX);
  const double gradientX = (alongColumns * kGridColumnStepX + alongRows * kGridRowStepX +
                            alongDiagonal * (kGridColumnStepX - kGridRowStepX)) * scale;
  const double gradientY = (alongRows - alongDiagonal) * kGridRowStepY * scale;
  const double length = std::sqrt(gradientX * gradientX + gradientY * gradientY + 1.0);
  const GroundPoint point{static_cast<float>(heightAt(column, row)), static_cast<float>(-gradientX / length),
                          static_cast<float>(-gradientY / length)};
  s_gpu.groundPoints[index] = point;
  s_gpu.groundStamps[index] = s_gpu.sceneSerial;
  return point;
}

/* The ground at a packet corner (world X and Y in 1/128 world units, as the packets carry them). Nearly every corner
   is a grid vertex; a corner made by clipping lies inside a grid triangle and is interpolated between its three
   vertices. False without a grid (nothing is written then). */
bool GroundAt(int worldX, int worldY, GroundPoint *point) noexcept
{
  const FieldGridAsset *grid = g_JdnrTerrainGrid;
  if (grid == nullptr) {
    return false;
  }
  const int width = static_cast<int>(grid->gridWidth);
  const int height = static_cast<int>(grid->gridHeight);
  if ((width < 2) || (height < 2)) {
    return false;
  }
  if ((width != s_gpu.groundWidth) || (height != s_gpu.groundHeight)) {
    s_gpu.groundWidth = width;
    s_gpu.groundHeight = height;
    s_gpu.groundPoints.assign(static_cast<size_t>(width) * height, GroundPoint{0.0f, 0.0f, 0.0f});
    s_gpu.groundStamps.assign(static_cast<size_t>(width) * height, ~s_gpu.sceneSerial);
  }
  /* the packets' coordinates dropped five bits of the Q12 position: the middle of what they can stand for */
  const double row = (worldY * 32.0 + 16.0) / -1999.0;
  const double column = (worldX * 32.0 + 16.0 - row * 1152.0) / 2305.0;
  const double nearestRow = std::floor(row + 0.5);
  const double nearestColumn = std::floor(column + 0.5);
  if ((std::fabs(row - nearestRow) < 0.02) && (std::fabs(column - nearestColumn) < 0.02)) {
    *point = GroundAtVertex(grid, static_cast<int>(nearestColumn), static_cast<int>(nearestRow));
    return true;
  }
  const double firstRow = std::floor(row);
  const double firstColumn = std::floor(column);
  const double u = column - firstColumn;
  const double v = row - firstRow;
  const int c = static_cast<int>(firstColumn);
  const int r = static_cast<int>(firstRow);
  /* a cell's two triangles share the short diagonal from (c + 1, r) to (c, r + 1) */
  const GroundPoint right = GroundAtVertex(grid, c + 1, r);
  const GroundPoint below = GroundAtVertex(grid, c, r + 1);
  GroundPoint third;
  double weightRight;
  double weightBelow;
  double weightThird;
  if (u + v <= 1.0) {
    third = GroundAtVertex(grid, c, r);
    weightRight = u;
    weightBelow = v;
    weightThird = 1.0 - u - v;
  }
  else {
    third = GroundAtVertex(grid, c + 1, r + 1);
    weightRight = 1.0 - v;
    weightBelow = 1.0 - u;
    weightThird = u + v - 1.0;
  }
  point->z = static_cast<float>(right.z * weightRight + below.z * weightBelow + third.z * weightThird);
  point->normalX =
      static_cast<float>(right.normalX * weightRight + below.normalX * weightBelow + third.normalX * weightThird);
  point->normalY =
      static_cast<float>(right.normalY * weightRight + below.normalY * weightBelow + third.normalY * weightThird);
  return true;
}

Uint32 AppendSmoothTriangle(const GraphicsPrimitivePacket *packet, const AtlasSlot &slot, uint16_t widthMask,
                            uint16_t heightMask, const PacketTile &tile) noexcept
{
  uint32_t widthLog2 = 0;
  uint32_t heightLog2 = 0;
  const bool textured = (widthMask != kUntexturedMask);
  const double logicalWidth = static_cast<double>(s_gpu.targetWidth) / s_gpu.targetScale;
  const double logicalHeight = static_cast<double>(s_gpu.targetHeight) / s_gpu.targetScale;
  float texelU[3] = {};
  float texelV[3] = {};
  if (textured) {
    widthLog2 = packet->textureEntry->widthLog2;
    heightLog2 = packet->textureEntry->heightLog2;
    for (int corner = 0; corner < 3; corner++) {
      texelU[corner] = static_cast<float>(PacketTexel(packet->vertices[corner].textureU, widthLog2));
      texelV[corner] = static_cast<float>(PacketTexel(packet->vertices[corner].textureV, heightLog2));
    }
  }
  const float boundsMinU = std::min({texelU[0], texelU[1], texelU[2]});
  const float boundsMinV = std::min({texelV[0], texelV[1], texelV[2]});
  const float boundsMaxU = std::max({texelU[0], texelU[1], texelU[2]});
  const float boundsMaxV = std::max({texelV[0], texelV[1], texelV[2]});
  for (int corner = 0; corner < 3; corner++) {
    const GraphicsPrimitiveVertexRaw &source = packet->vertices[corner];
    const double pixelX = static_cast<double>(source.screenX) / 4096.0 - 0.5;
    const double pixelY = static_cast<double>(source.screenY) / 4096.0 + 0.5;
    const double depth = static_cast<double>(static_cast<uint32_t>(source.depth));
    /* the near plane keeps the view depth positive; the shadow patches' depth bias could bring it to 0 */
    const double w = std::max(depth, 1.0);
    GpuVertex vertex;
    vertex.x = static_cast<float>((pixelX * 2.0 / logicalWidth - 1.0) * w);
    vertex.y = static_cast<float>((1.0 - pixelY * 2.0 / logicalHeight) * w);
    vertex.z = static_cast<float>(depth * kDepthScale * w);
    vertex.w = static_cast<float>(w);
    vertex.u = texelU[corner];
    vertex.v = texelV[corner];
    vertex.colorArgb = source.diffuseColor;
    vertex.atlasX = slot.x;
    vertex.atlasY = slot.y;
    vertex.widthMask = widthMask;
    vertex.heightMask = heightMask;
    vertex.boundsMinU = boundsMinU;
    vertex.boundsMinV = boundsMinV;
    vertex.boundsMaxU = boundsMaxU;
    vertex.boundsMaxV = boundsMaxV;
    /* terrain tiles and sky: the world position is only there (and only read) for ground and water packets with a
       tile or the sky's flag */
    const bool world = (tile.flags != 0) || ((tile.heightMask & kTileFlagSkyEdge) != 0);
    vertex.worldX = world ? packet->jdnrWorld[corner * 2] : int16_t{0};
    vertex.worldY = world ? packet->jdnrWorld[corner * 2 + 1] : int16_t{0};
    vertex.worldZ = 0;
    vertex.slope = 0;
    GroundPoint ground;
    if (tile.slopes && GroundAt(vertex.worldX, vertex.worldY, &ground)) {
      vertex.worldZ = static_cast<int16_t>(std::clamp(std::lround(ground.z * 128.0f), -32767L, 32767L));
      const int normalX = std::clamp(static_cast<int>(std::lround(ground.normalX * 127.0f)), -127, 127);
      const int normalY = std::clamp(static_cast<int>(std::lround(ground.normalY * 127.0f)), -127, 127);
      vertex.slope = static_cast<int16_t>(static_cast<uint16_t>((normalX & 0xFF) | ((normalY & 0xFF) << 8)));
    }
    vertex.tileX = tile.x;
    vertex.tileY = tile.y;
    vertex.tileWidthMask = tile.widthMask;
    vertex.tileHeightMask = tile.heightMask;
    s_gpu.vertices.push_back(vertex);
  }
  return 3;
}

/* Appends one packet: its texture's atlas slot and its triangle as the software rasterizer draws it. Depths
   beyond 0..2^32 are clamped by the GPU (depth clip off). */
void AppendPacket(const GraphicsPrimitivePacket *packet, const SDL_Rect &scissor) noexcept
{
  const uint32_t handlerIndex = ToBits(packet->renderFlags & GRAPHICS_PRIMITIVE_RASTER_HANDLER_MASK) >> 12;
  const GpuRunKind kind = RunKindOfHandler(handlerIndex);
  if (kind == GPU_RUN_NONE) {
    return;
  }
  AtlasSlot slot{0, 0, 0, 0};
  uint16_t widthMask = kUntexturedMask;
  uint16_t heightMask = kUntexturedMask;
  PacketTile tile;
  if (packet->jdnrSurface != GRAPHICS_PACKET_SURFACE_MODEL) {
    s_gpu.sceneHasTerrain = true;
  }
  if (Any(packet->renderFlags & GRAPHICS_PRIMITIVE_FLAG_TEXTURED)) {
    const GraphicsTextureSetEntry *entry = packet->textureEntry;
    /* texture filter: the blended kinds show the texels' alpha, so their filter weighs the colours by it */
    const bool weighted = s_gpu.sceneFiltered && ((kind == GPU_RUN_ALPHA) || (kind == GPU_RUN_ALPHA_WRITES_DEPTH));
    if ((entry == nullptr) || !AtlasSlotOfTexture(entry, weighted ? ATLAS_WEIGHTED : ATLAS_PLAIN, slot)) {
      return;
    }
    widthMask = static_cast<uint16_t>((1u << entry->widthLog2) - 1);
    heightMask = static_cast<uint16_t>((1u << entry->heightLog2) - 1);
    if (weighted) {
      heightMask |= kFilterFlagWeighted;
    }
    /* terrain tiles: the soil packets (opaque: the triangle's own material; blended: the edge of a neighbour's)
       and the water take their colour from the texture's tile at the world position. Without a tile (the atlas is
       full, the texture too small) the packet is drawn from its own texture as before. */
    const bool soil = s_gpu.sceneGround && (packet->jdnrSurface == GRAPHICS_PACKET_SURFACE_GROUND) &&
                      ((kind == GPU_RUN_OPAQUE) || (kind == GPU_RUN_ALPHA));
    const bool water = s_gpu.sceneWater && (packet->jdnrSurface == GRAPHICS_PACKET_SURFACE_WATER);
    if (soil || water) {
      AtlasSlot tileSlot{0, 0, 0, 0};
      if (AtlasSlotOfTexture(entry, soil ? ATLAS_SOIL_TILE : ATLAS_WATER_TILE, tileSlot)) {
        tile.x = tileSlot.x;
        tile.y = tileSlot.y;
        tile.widthMask = widthMask;
        tile.heightMask = static_cast<uint16_t>((1u << entry->heightLog2) - 1);
        tile.flags = water ? kSceneFlagWater
                           : static_cast<uint16_t>(kSceneFlagGround |
                                                   ((kind == GPU_RUN_OPAQUE) ? kSceneFlagOpaqueTile : 0));
        tile.slopes = soil && s_gpu.sceneSlopes;
        heightMask |= tile.flags;
      }
    }
  }
  if (s_gpu.sceneSkyEdge && (packet->jdnrSurface != GRAPHICS_PACKET_SURFACE_MODEL)) {
    tile.heightMask |= kTileFlagSkyEdge;
  }
  const Uint32 firstVertex = static_cast<Uint32>(s_gpu.vertices.size());
  const Uint32 vertexCount = (s_gpu.rasterization == GPU_RASTERIZATION_SMOOTH)
                                 ? AppendSmoothTriangle(packet, slot, widthMask, heightMask, tile)
                                 : AppendSoftwareTriangle(packet, slot, widthMask, heightMask);
  if (vertexCount == 0) {
    return;
  }
  const bool isWaterPacket = (packet->jdnrSurface == GRAPHICS_PACKET_SURFACE_WATER);
  /* The alpha-tested modes write depth per pixel while they draw, so a later packet of such a run must not
     overlap an earlier one: their colour and depth draws would both happen before it. Coplanar water-grid
     triangles share only edges and never overlap each other, so joining consecutive water packets collapses
     150-300 redundant draw calls & O(N^2) AABB checks into a single batch! */
  RunBounds bounds{2.0f, 2.0f, -2.0f, -2.0f};
  if ((kind == GPU_RUN_ALPHA_WRITES_DEPTH) && !isWaterPacket) {
    for (Uint32 index = firstVertex; index < firstVertex + vertexCount; index++) {
      const GpuVertex &vertex = s_gpu.vertices[index];
      const float x = vertex.x / vertex.w;
      const float y = vertex.y / vertex.w;
      bounds.minX = std::min(bounds.minX, x);
      bounds.minY = std::min(bounds.minY, y);
      bounds.maxX = std::max(bounds.maxX, x);
      bounds.maxY = std::max(bounds.maxY, y);
    }
  }
  if (!s_gpu.runs.empty()) {
    GpuRun &last = s_gpu.runs.back();
    bool joins = (last.kind == kind) && (last.scissor.x == scissor.x) && (last.scissor.y == scissor.y) &&
                 (last.scissor.w == scissor.w) && (last.scissor.h == scissor.h) &&
                 (last.firstVertex + last.vertexCount == firstVertex);
    if (joins && (kind == GPU_RUN_ALPHA_WRITES_DEPTH)) {
      if (isWaterPacket && s_gpu.lastRunWater) {
        /* non-overlapping coplanar water grid -> always joins */
      }
      else if (isWaterPacket != s_gpu.lastRunWater) {
        joins = false;
      }
      else {
        for (const RunBounds &earlier : s_gpu.runBounds) {
          if ((bounds.minX < earlier.maxX) && (earlier.minX < bounds.maxX) && (bounds.minY < earlier.maxY) &&
              (earlier.minY < bounds.maxY)) {
            joins = false;
            break;
          }
        }
      }
    }
    if (joins) {
      last.vertexCount += vertexCount;
      if ((kind == GPU_RUN_ALPHA_WRITES_DEPTH) && !isWaterPacket) {
        s_gpu.runBounds.push_back(bounds);
      }
      return;
    }
  }
  s_gpu.runs.push_back(GpuRun{kind, scissor, firstVertex, vertexCount});
  s_gpu.runBounds.clear();
  s_gpu.lastRunWater = isWaterPacket;
  if ((kind == GPU_RUN_ALPHA_WRITES_DEPTH) && !isWaterPacket) {
    s_gpu.runBounds.push_back(bounds);
  }
}

/* --- device objects ---------------------------------------------------------------------------------------- */

/* The shader blobs of one entry point: DXBC and SPIR-V (empty without dxc). */
struct ShaderBlobs {
  const unsigned char *dxbc;
  size_t dxbcSize;
  const unsigned char *spirv;
  size_t spirvSize;
};

SDL_GPUShader *CreateShader(const ShaderBlobs &blobs, const char *entryPoint, SDL_GPUShaderStage stage,
                            Uint32 samplerCount) noexcept
{
  SDL_GPUShaderCreateInfo info;
  SDL_zero(info);
  if (s_gpu.shaderFormat == SDL_GPU_SHADERFORMAT_SPIRV) {
    info.code = blobs.spirv;
    info.code_size = blobs.spirvSize;
    info.entrypoint = entryPoint;
  }
  else {
    info.code = blobs.dxbc;
    info.code_size = blobs.dxbcSize;
    info.entrypoint = entryPoint;
  }
  if (info.code_size == 0) {
    SDL_SetError("no %s shader for %s", (s_gpu.shaderFormat == SDL_GPU_SHADERFORMAT_SPIRV) ? "SPIR-V" : "DXBC",
                 entryPoint);
    return nullptr;
  }
  info.format = s_gpu.shaderFormat;
  info.stage = stage;
  info.num_samplers = samplerCount;
  return thandor::sdl3::CreateGpuShaderLogged(s_gpu.device, &info, entryPoint);
}

bool CreateScenePipelines(SDL_GPUShader *vertexShader, SDL_GPUShader *fragmentShader, SDL_GPUShader *alphaTestShader,
                          bool withBounds, SDL_GPUGraphicsPipeline **pipelines) noexcept;

bool CreatePipelines() noexcept
{
  namespace shaders = thandor::sdl3::gpu_shaders;
#ifdef THANDOR_GPU_SHADERS_SPIRV
#define THANDOR_SHADER_BLOBS(entry)   ShaderBlobs{shaders::g_##entry, sizeof shaders::g_##entry, shaders::g_##entry##Spirv, sizeof shaders::g_##entry##Spirv}
#else
#define THANDOR_SHADER_BLOBS(entry) ShaderBlobs{shaders::g_##entry, sizeof shaders::g_##entry, nullptr, 0}
#endif
  SDL_GPUShader *vertexShader =
      CreateShader(THANDOR_SHADER_BLOBS(VertexMain), "VertexMain", SDL_GPU_SHADERSTAGE_VERTEX, 0);
  SDL_GPUShader *fragmentShader =
      CreateShader(THANDOR_SHADER_BLOBS(FragmentMain), "FragmentMain", SDL_GPU_SHADERSTAGE_FRAGMENT, 1);
  SDL_GPUShader *alphaTestShader = CreateShader(THANDOR_SHADER_BLOBS(FragmentAlphaTestMain), "FragmentAlphaTestMain",
                                                SDL_GPU_SHADERSTAGE_FRAGMENT, 1);
#undef THANDOR_SHADER_BLOBS
  if ((vertexShader == nullptr) || (fragmentShader == nullptr) || (alphaTestShader == nullptr)) {
    Thandor_Log("SDL_GPU renderer: shader creation failed: %s", SDL_GetError());
    SDL_ReleaseGPUShader(s_gpu.device, vertexShader);
    SDL_ReleaseGPUShader(s_gpu.device, fragmentShader);
    SDL_ReleaseGPUShader(s_gpu.device, alphaTestShader);
    return false;
  }
  const bool created = CreateScenePipelines(vertexShader, fragmentShader, alphaTestShader, false, s_gpu.pipelines);
  SDL_ReleaseGPUShader(s_gpu.device, vertexShader);
  SDL_ReleaseGPUShader(s_gpu.device, fragmentShader);
  SDL_ReleaseGPUShader(s_gpu.device, alphaTestShader);
  return created;
}

/* Jdnr Grafik, texture filter: the filtered pipelines, tried once per device (gpu_grafik.cpp makes their shaders;
   Direct3D 12 compiles them here, so only when the filter is wanted). False when they cannot be had: the scenes are
   then drawn as without the filter. */
bool EnsureFilterPipelines() noexcept
{
  if (s_gpu.filterTried) {
    return s_gpu.filterReady;
  }
  s_gpu.filterTried = true;
  SDL_GPUShader *vertexShader = nullptr;
  SDL_GPUShader *fragmentShader = nullptr;
  SDL_GPUShader *alphaTestShader = nullptr;
  if (!thandor::sdl3::CreateGrafikSceneShaders(s_gpu.device, s_gpu.shaderFormat, &vertexShader, &fragmentShader,
                                               &alphaTestShader)) {
    Thandor_Log("Jdnr Grafik: keine Shader fuer glatte Texturen - sie bleiben aus");
    return false;
  }
  s_gpu.filterReady =
      CreateScenePipelines(vertexShader, fragmentShader, alphaTestShader, true, s_gpu.filterPipelines);
  SDL_ReleaseGPUShader(s_gpu.device, vertexShader);
  SDL_ReleaseGPUShader(s_gpu.device, fragmentShader);
  SDL_ReleaseGPUShader(s_gpu.device, alphaTestShader);
  if (!s_gpu.filterReady) {
    for (SDL_GPUGraphicsPipeline *&pipeline : s_gpu.filterPipelines) {
      SDL_ReleaseGPUGraphicsPipeline(s_gpu.device, pipeline);
      pipeline = nullptr;
    }
    Thandor_Log("Jdnr Grafik: Pipelines fuer glatte Texturen nicht angelegt (%s) - sie bleiben aus", SDL_GetError());
  }
  return s_gpu.filterReady;
}

/* Jdnr Grafik: whether the scene that starts now is collected for the filtered pipelines - "texturfilter" on, the
   GPU frame (not compare mode, whose pictures compare the original's), smooth triangles, and the pipelines there. */
bool TextureFilterWanted() noexcept
{
  const bool wanted = (AiImproved_GrafikTextureFilterActive() || AiImproved_GrafikTextureReliefActive()) &&
                      (s_gpu.mode == GPU_MODE_ON) &&
                      (s_gpu.rasterization == GPU_RASTERIZATION_SMOOTH);
  const bool filtered = wanted && EnsureFilterPipelines();
  const int state = (filtered ? 2 : (wanted ? 1 : 0)) | (AiImproved_GrafikTextureReliefActive() ? 4 : 0);
  if (state != s_gpu.loggedFilter) {
    s_gpu.loggedFilter = state;
    Thandor_Log("Jdnr Grafik: glatte Texturen %s, Textur-Relief %s",
                AiImproved_GrafikTextureFilterActive()
                    ? (filtered ? "an (bilinear, 5 Stufen, bis 16-fach anisotrop)" : "gewuenscht, nicht moeglich")
                    : "aus",
                (filtered && AiImproved_GrafikTextureReliefActive()) ? "an" : "aus");
  }
  return filtered;
}

/* Jdnr Grafik, terrain tiles: what the scene that starts now wants of "boden", "wasser" and "himmel" - as the
   texture filter only in the GPU frame with smooth triangles; ground and water need the scene pipelines. */
void DecideTerrainEffects() noexcept
{
  const bool possible = (s_gpu.mode == GPU_MODE_ON) && (s_gpu.rasterization == GPU_RASTERIZATION_SMOOTH);
  const bool groundWanted = possible && AiImproved_GrafikGroundActive();
  const bool waterWanted = possible && AiImproved_GrafikWaterActive();
  const bool skyWanted = possible && AiImproved_GrafikSkyActive();
  const bool pipelines = (groundWanted || waterWanted || skyWanted) && EnsureFilterPipelines();
  s_gpu.sceneGround = groundWanted && pipelines;
  s_gpu.sceneWater = waterWanted && pipelines;
  s_gpu.sceneSky = skyWanted; /* without the scene pipelines the sky is still drawn, the ground ends black */
  s_gpu.sceneSkyEdge = skyWanted && pipelines;
  s_gpu.sceneSlopes = s_gpu.sceneGround && AiImproved_GrafikSlopesActive(); /* the slopes use the ground's tile */
  const int state = (s_gpu.sceneGround ? 1 : 0) | (s_gpu.sceneWater ? 2 : 0) | (s_gpu.sceneSky ? 4 : 0) |
                    (((groundWanted || waterWanted) && !pipelines) ? 8 : 0) | (s_gpu.sceneSlopes ? 16 : 0);
  if (state != s_gpu.loggedTerrain) {
    s_gpu.loggedTerrain = state;
    Thandor_Log("Jdnr Grafik: Boden ohne Spiegelmuster %s, Haenge %s, bewegtes Wasser %s, Himmel %s%s",
                s_gpu.sceneGround ? "an" : "aus", s_gpu.sceneSlopes ? "an" : "aus", s_gpu.sceneWater ? "an" : "aus",
                s_gpu.sceneSky ? "an" : "aus",
                ((state & 8) != 0) ? " (Boden/Wasser gewuenscht, aber nicht moeglich)" : "");
  }
}

/* The four scene pipelines (GpuPipelineIndex) from their shaders into pipelines; withBounds: the vertex shader reads
   the packet's texel bounds, world position and terrain tile as well (the pipelines of Jdnr Grafik). */
bool CreateScenePipelines(SDL_GPUShader *vertexShader, SDL_GPUShader *fragmentShader, SDL_GPUShader *alphaTestShader,
                          bool withBounds, SDL_GPUGraphicsPipeline **pipelines) noexcept
{
  SDL_GPUVertexBufferDescription bufferDescription;
  SDL_zero(bufferDescription);
  bufferDescription.slot = 0;
  bufferDescription.pitch = sizeof(GpuVertex);
  bufferDescription.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
  const SDL_GPUVertexAttribute attributes[] = {
      {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(GpuVertex, x)},
      {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(GpuVertex, u)},
      {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(GpuVertex, colorArgb)},
      {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_USHORT4, offsetof(GpuVertex, atlasX)},
      {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(GpuVertex, boundsMinU)},
      {5, 0, SDL_GPU_VERTEXELEMENTFORMAT_SHORT4, offsetof(GpuVertex, worldX)},
      {6, 0, SDL_GPU_VERTEXELEMENTFORMAT_USHORT4, offsetof(GpuVertex, tileX)},
  };

  bool created = true;
  for (int pipelineIndex = 0; pipelineIndex < GPU_PIPELINE_COUNT; pipelineIndex++) {
    SDL_GPUColorTargetDescription colorTarget;
    SDL_zero(colorTarget);
    colorTarget.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    SDL_GPUColorTargetBlendState &blend = colorTarget.blend_state;
    blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
    blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    switch (pipelineIndex) {
    case GPU_PIPELINE_ALPHA:
      blend.enable_blend = true;
      blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
      blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
      blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
      blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
      break;
    case GPU_PIPELINE_ADDITIVE:
      blend.enable_blend = true;
      blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
      blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
      blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
      blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
      break;
    case GPU_PIPELINE_ALPHA_DEPTH:
      blend.enable_color_write_mask = true;
      blend.color_write_mask = 0;
      break;
    default:
      break;
    }

    SDL_GPUGraphicsPipelineCreateInfo info;
    SDL_zero(info);
    info.vertex_shader = vertexShader;
    info.fragment_shader = (pipelineIndex == GPU_PIPELINE_ALPHA_DEPTH) ? alphaTestShader : fragmentShader;
    info.vertex_input_state.vertex_buffer_descriptions = &bufferDescription;
    info.vertex_input_state.num_vertex_buffers = 1;
    info.vertex_input_state.vertex_attributes = attributes;
    info.vertex_input_state.num_vertex_attributes = withBounds ? 7 : 4;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    info.rasterizer_state.enable_depth_clip = false;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write =
        (pipelineIndex == GPU_PIPELINE_OPAQUE) || (pipelineIndex == GPU_PIPELINE_ALPHA_DEPTH);
    info.target_info.color_target_descriptions = &colorTarget;
    info.target_info.num_color_targets = 1;
    info.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    info.target_info.has_depth_stencil_target = true;
    pipelines[pipelineIndex] = thandor::sdl3::CreateGpuPipelineLogged(s_gpu.device, &info, "3D scene");
    if (pipelines[pipelineIndex] == nullptr) {
      Thandor_Log("SDL_GPU renderer: pipeline %d%s failed: %s", pipelineIndex, withBounds ? " (filtered)" : "",
                  SDL_GetError());
      created = false;
    }
  }
  return created;
}

SDL_GPUTexture *CreateTexture(SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage, Uint32 width,
                              Uint32 height, const char *what, Uint32 levels = 1) noexcept
{
  SDL_GPUTextureCreateInfo info;
  SDL_zero(info);
  info.type = SDL_GPU_TEXTURETYPE_2D;
  info.format = format;
  info.usage = usage;
  info.width = width;
  info.height = height;
  info.layer_count_or_depth = 1;
  info.num_levels = levels;
  info.sample_count = SDL_GPU_SAMPLECOUNT_1;
  return thandor::sdl3::CreateGpuTextureLogged(s_gpu.device, &info, what);
}

/* The scenes' depth target in framebuffer size x the UI scale. */
bool EnsureTargets() noexcept
{
  const int scale = s_uiScale;
  const Uint32 width = g_FramebufferWidth * static_cast<Uint32>(scale);
  const Uint32 height = g_FramebufferHeight * static_cast<Uint32>(scale);
  if ((s_gpu.depthTarget != nullptr) && (s_gpu.targetWidth == width) && (s_gpu.targetHeight == height) &&
      (s_gpu.targetScale == scale)) {
    return true;
  }
  SDL_ReleaseGPUTexture(s_gpu.device, s_gpu.depthTarget);
  s_gpu.depthTarget = nullptr;
  s_gpu.targetWidth = 0;
  s_gpu.targetHeight = 0;
  if ((width == 0) || (height == 0)) {
    return false;
  }
  s_gpu.depthTarget =
      CreateTexture(SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, width, height,
                    "3D depth target");
  if (s_gpu.depthTarget == nullptr) {
    Thandor_Log("SDL_GPU renderer: depth target %ux%u failed: %s", width, height, SDL_GetError());
    return false;
  }
  s_gpu.targetWidth = width;
  s_gpu.targetHeight = height;
  s_gpu.targetScale = scale;
  return true;
}

/* Grows a buffer to at least byteCount (doubling), true when it is usable. */
bool EnsureVertexBuffer(Uint32 byteCount) noexcept
{
  if ((s_gpu.vertexBuffer != nullptr) && (s_gpu.vertexBufferBytes >= byteCount)) {
    return true;
  }
  SDL_ReleaseGPUBuffer(s_gpu.device, s_gpu.vertexBuffer);
  Uint32 size = std::max<Uint32>(s_gpu.vertexBufferBytes * 2, 1u << 20);
  while (size < byteCount) {
    size *= 2;
  }
  SDL_GPUBufferCreateInfo info;
  SDL_zero(info);
  info.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
  info.size = size;
  s_gpu.vertexBuffer = thandor::sdl3::CreateGpuBufferLogged(s_gpu.device, &info, "3D vertex buffer");
  s_gpu.vertexBufferBytes = (s_gpu.vertexBuffer != nullptr) ? size : 0;
  return s_gpu.vertexBuffer != nullptr;
}

bool EnsureTransferBuffer(SDL_GPUTransferBuffer *&buffer, Uint32 &bufferBytes, SDL_GPUTransferBufferUsage usage,
                          Uint32 byteCount) noexcept
{
  if ((buffer != nullptr) && (bufferBytes >= byteCount)) {
    return true;
  }
  SDL_ReleaseGPUTransferBuffer(s_gpu.device, buffer);
  const Uint32 size = thandor::sdl3::TransferBufferSize(byteCount, 1u << 20);
  SDL_GPUTransferBufferCreateInfo info;
  SDL_zero(info);
  info.usage = usage;
  info.size = size;
  buffer = thandor::sdl3::CreateGpuTransferBufferLogged(
      s_gpu.device, &info, (usage == SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD) ? "renderer upload" : "renderer download");
  bufferBytes = (buffer != nullptr) ? size : 0;
  return buffer != nullptr;
}

/* --- drawing a scene --------------------------------------------------------------------------------------- */

/* Records a copy pass with a scene's changed atlas regions and its vertices (into s_gpu.vertexBuffer). False when
   a buffer cannot be had. */
bool RecordSceneUploads(SDL_GPUCommandBuffer *commands, const std::vector<GpuVertex> &vertices,
                        const std::vector<uint32_t> &staging, const std::vector<PendingUpload> &uploads) noexcept
{
  const Uint32 vertexBytes = static_cast<Uint32>(vertices.size() * sizeof(GpuVertex));
  const Uint32 textureBytes = static_cast<Uint32>(staging.size() * sizeof(uint32_t));
  if ((vertexBytes == 0) && uploads.empty()) {
    return true;
  }
  s_gpu.uploadBufferUse.Need(vertexBytes + textureBytes + 4);
  if (!EnsureTransferBuffer(s_gpu.uploadBuffer, s_gpu.uploadBufferBytes, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                            vertexBytes + textureBytes + 4) ||
      ((vertexBytes != 0) && !EnsureVertexBuffer(vertexBytes))) {
    return false;
  }
  /* cycle: an earlier scene of this or the previous frame may still read the buffer */
  auto *mapped = static_cast<uint8_t *>(
      thandor::sdl3::MapGpuTransferBufferLogged(s_gpu.device, s_gpu.uploadBuffer, true, "3D scene upload"));
  if (mapped == nullptr) {
    return false;
  }
  /* textures first, so their offsets keep the staging alignment; the vertices after them */
  if (textureBytes != 0) {
    std::memcpy(mapped, staging.data(), textureBytes);
  }
  if (vertexBytes != 0) {
    std::memcpy(mapped + textureBytes, vertices.data(), vertexBytes);
  }
  SDL_UnmapGPUTransferBuffer(s_gpu.device, s_gpu.uploadBuffer);

  SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(commands);
  if (vertexBytes != 0) {
    SDL_GPUTransferBufferLocation location{s_gpu.uploadBuffer, textureBytes};
    SDL_GPUBufferRegion region{s_gpu.vertexBuffer, 0, vertexBytes};
    SDL_UploadToGPUBuffer(copyPass, &location, &region, true);
  }
  for (const PendingUpload &upload : uploads) {
    SDL_GPUTextureTransferInfo source;
    SDL_zero(source);
    source.transfer_buffer = s_gpu.uploadBuffer;
    source.offset = static_cast<Uint32>(upload.stagingOffset * sizeof(uint32_t));
    source.pixels_per_row = upload.rowPixels;
    source.rows_per_layer = upload.height;
    SDL_GPUTextureRegion destination;
    SDL_zero(destination);
    destination.texture = s_gpu.atlas;
    destination.mip_level = upload.level;
    destination.x = upload.x;
    destination.y = upload.y;
    destination.w = upload.width;
    destination.h = upload.height;
    destination.d = 1;
    SDL_UploadToGPUTexture(copyPass, &source, &destination, false);
  }
  SDL_EndGPUCopyPass(copyPass);
  return true;
}

/* Direct3D 12 descriptor budget. SDL 3.2.16's Direct3D 12 backend copies a pipeline's sampler and texture
   descriptors into its command buffer's shader-visible heaps on the first draw after every pipeline bind (and after
   a changed sampler binding): one sampler and one view descriptor for each of our pipelines and for a blit. A
   sampler heap holds 2048, a view heap 65536. When the sampler heap is full, SDL creates another pair and loses the
   old one (never returned to its pool), so such frames leak heaps until the driver refuses one and SDL dereferences
   NULL (the 1.0.7 crashes). The heaps a command buffer started with go back to the pool when it completes, so the
   frame is split into several command buffers instead: before a draw that could pass kDescriptorWriteBudget
   (pipeline binds of the 3D scenes, 2D batches, the cursor pass and the blit, each counted as one write), the open
   render pass ends, the command buffer is submitted and a new one continues where it stopped (render passes loading
   the colour and the depth target). One queue runs them in order, so the picture stays the same. The copy passes
   use no shader-visible descriptors; the swapchain is acquired on the last command buffer, which presents. */
constexpr uint32_t kDescriptorWriteBudget = 1900;

/* True when writes more descriptor writes would pass the current command buffer's budget (Direct3D 12 only). */
bool DescriptorBudgetExceeded(uint32_t writes) noexcept
{
  return s_gpu.splitCommandBuffers && (s_gpu.descriptorWrites + writes > kDescriptorWriteBudget);
}

/* Submits commands (no render or copy pass open) and returns a new command buffer for the rest of the frame,
   nullptr when none can be had. */
SDL_GPUCommandBuffer *SplitCommandBuffer(SDL_GPUCommandBuffer *commands) noexcept
{
  if (!s_gpu.splitLogged) {
    Thandor_Log("SDL_GPU: frame split into several command buffers (%u descriptor writes, Direct3D 12 budget)",
                s_gpu.descriptorWrites);
    s_gpu.splitLogged = true;
  }
  if (!SDL_SubmitGPUCommandBuffer(commands)) {
    thandor::sdl3::LogGpuFailure("SDL_SubmitGPUCommandBuffer frame part");
    s_gpu.partFailed = true;
  }
  s_gpu.descriptorWrites = 0;
  return thandor::sdl3::AcquireGpuCommandBufferLogged(s_gpu.device, "frame part");
}

/* Frames in flight. SDL waits for a frame slot only when it hands out a swapchain texture; frames without one (a
   minimized or unclaimed window, a mailbox frame the non-waiting acquire drops) were submitted without any wait, so
   a CPU faster than the GPU queued command buffers - each with its descriptor heaps, uniform buffers and cycled
   transfer buffers and textures - without limit until the driver refused one. SubmitFrame keeps a fence of each
   frame and waits for the one of kFramesInFlight frames ago: with a swapchain SDL has already waited longer (two
   frames), so only a GPU that falls behind holds the game up. */
constexpr uint32_t kFramesInFlight = sizeof(GpuState::frameFences) / sizeof(SDL_GPUFence *);

/* Counts a frame for GpuDeviceFailed: failed when no command buffer could be had or a submit of it failed. */
void NoteFrameResult(bool failed) noexcept
{
  failed = failed || s_gpu.partFailed;
  s_gpu.partFailed = false;
  s_gpu.failedFrames = failed ? s_gpu.failedFrames + 1 : 0;
}

/* Submits the frame's (last) command buffer, then waits for the frame kFramesInFlight frames ago. False when the
   submit fails. */
bool SubmitFrame(SDL_GPUCommandBuffer *commands) noexcept
{
  SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
  NoteFrameResult(fence == nullptr);
  if (fence == nullptr) {
    return false;
  }
  SDL_GPUFence *&oldest = s_gpu.frameFences[s_gpu.nextFrameFence];
  if (oldest != nullptr) {
    SDL_WaitForGPUFences(s_gpu.device, true, &oldest, 1);
    SDL_ReleaseGPUFence(s_gpu.device, oldest);
  }
  oldest = fence;
  s_gpu.nextFrameFence = (s_gpu.nextFrameFence + 1) % kFramesInFlight;
  return true;
}

/* Records a render pass drawing a scene's runs (vertices uploaded by RecordSceneUploads) into colorTexture with
   s_gpu.depthTarget (cleared to far). loadColor keeps the colour target's pixels (the GPU frame: the 2D draw
   list cleared the scene's rectangle before), else it is cleared to black. On Direct3D 12 the pass may continue in
   a new command buffer (SplitCommandBuffer): commands is then the new one, nullptr when none could be had. */
void RecordSceneRuns(SDL_GPUCommandBuffer *&commands, SDL_GPUTexture *colorTexture, bool loadColor,
                     const std::vector<GpuRun> &runs, bool haveVertices, int grafikShader, const float *mapEdge,
                     SDL_GPUTexture *depthTexture = nullptr, int scissorScale = 1) noexcept
{
  /* grafikShader: 0 the standard pipelines, 1 the scene pipelines of Jdnr Grafik taking the nearest texel (only
     ground or water wanted), 2 the same filtering the textures */
  const bool filtered = grafikShader != 0;
  /* Jdnr Grafik, texture filter: a scene collected for the filtered pipelines is drawn with them (its height masks
     carry their flags); their uniforms go to every command buffer the pass uses */
  SDL_GPUGraphicsPipeline *const *const pipelines = filtered ? s_gpu.filterPipelines : s_gpu.pipelines;
  /* half a level sharper than the footprint asks for: the ground keeps its grain without flickering */
  const bool reliefActive = AiImproved_GrafikTextureReliefActive();
  const bool textureFilterActive = (grafikShader == 2) && AiImproved_GrafikTextureFilterActive();
  const thandor::sdl3::GrafikSceneUniforms filterUniforms{
      textureFilterActive ? 16.0f : 0.0f,
      -0.5f,
      static_cast<float>(std::fmod(static_cast<double>(SDL_GetTicks()) / 1000.0, 3600.0)),
      reliefActive ? 1.0f : 0.0f,
      mapEdge[0],
      mapEdge[1],
      mapEdge[2],
      1.0f, /* Wasser 2.0 wave normals + Fresnel when wasser is active */
      1.0f, /* soilReliefStrength */
      0.55f, /* modelSharpenStrength (CAS) */
      0.85f, /* specularStrength (bevel relief + metallic sheen) */
      0.0f};
  /* Jdnr Grafik (RecordGrafikScene): the large targets - their own depth texture, kept for the resolve pass, and the
     runs' scissors (target pixels of the frame target) x the factor; the clip-space vertices need no change */
  const bool grafik = depthTexture != nullptr;
  if (!grafik) {
    depthTexture = s_gpu.depthTarget;
  }
  /* resume: the continuation of the scene's pass in a new command buffer, loading both targets */
  auto beginPass = [&](bool resume) {
    SDL_GPUColorTargetInfo colorTarget;
    SDL_zero(colorTarget);
    colorTarget.texture = colorTexture;
    colorTarget.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 1.0f};
    colorTarget.load_op = (loadColor || resume) ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    colorTarget.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo depthTarget;
    SDL_zero(depthTarget);
    depthTarget.texture = depthTexture;
    depthTarget.clear_depth = 1.0f;
    depthTarget.load_op = resume ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    /* kept where a split may continue the pass, and for the resolve pass of Jdnr Grafik (contours) */
    depthTarget.store_op =
        (s_gpu.splitCommandBuffers || grafik) ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE;
    depthTarget.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    depthTarget.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    return SDL_BeginGPURenderPass(commands, &colorTarget, 1, &depthTarget);
  };
  SDL_GPURenderPass *renderPass = beginPass(false);
  if (renderPass == nullptr) {
    return;
  }
  if (haveVertices) {
    SDL_GPUBufferBinding binding{s_gpu.vertexBuffer, 0};
    SDL_BindGPUVertexBuffers(renderPass, 0, &binding, 1);
    SDL_GPUTextureSamplerBinding atlasBinding{s_gpu.atlas, s_gpu.sampler};
    SDL_GPUGraphicsPipeline *const depthPassPipeline = pipelines[GPU_PIPELINE_ALPHA_DEPTH];
    if (filtered) {
      SDL_PushGPUFragmentUniformData(commands, 0, &filterUniforms, sizeof filterUniforms);
    }
    SDL_GPUGraphicsPipeline *boundPipeline = nullptr;
    SDL_Rect boundScissor{0, 0, 0, 0};
    bool scissorBound = false;
    /* Every pipeline bind costs a sampler descriptor on Direct3D 12 (see kDescriptorWriteBudget), so as few
       pipeline switches as possible. */
    auto bind = [&](SDL_GPUGraphicsPipeline *pipeline) {
      if (pipeline != boundPipeline) {
        SDL_BindGPUGraphicsPipeline(renderPass, pipeline);
        SDL_BindGPUFragmentSamplers(renderPass, 0, &atlasBinding, 1);
        boundPipeline = pipeline;
        s_gpu.descriptorWrites++;
      }
    };
    for (const GpuRun &run : runs) {
      /* a run binds at most two pipelines */
      if (DescriptorBudgetExceeded(2)) {
        SDL_EndGPURenderPass(renderPass);
        commands = SplitCommandBuffer(commands);
        renderPass = (commands != nullptr) ? beginPass(true) : nullptr;
        if (renderPass == nullptr) {
          return;
        }
        SDL_BindGPUVertexBuffers(renderPass, 0, &binding, 1);
        boundPipeline = nullptr;
        scissorBound = false;
        if (filtered) {
          SDL_PushGPUFragmentUniformData(commands, 0, &filterUniforms, sizeof filterUniforms);
        }
      }
      const SDL_Rect wantedScissor = (scissorScale == 1) ? run.scissor : ScaledScissor(run.scissor, scissorScale);
      if (!scissorBound || wantedScissor.x != boundScissor.x || wantedScissor.y != boundScissor.y ||
          wantedScissor.w != boundScissor.w || wantedScissor.h != boundScissor.h) {
        SDL_SetGPUScissor(renderPass, &wantedScissor);
        boundScissor = wantedScissor;
        scissorBound = true;
      }
      /* An alpha-tested run draws its colour pass (alpha pipeline) and its depth pass, in either order: no pixel is
         covered by two of its packets (AppendPacket), so the depth pass only writes where the same triangle's colour
         fragment lies, at the same depth (one pass-through vertex shader, the same rasterizer state), and the colour
         pass's LESS_OR_EQUAL test passes there exactly when it passed against the depth before the run (the depth
         pass wrote only where that test passed). So the run starts with the pass whose pipeline is still bound:
         a chain of such runs (foliage, split where packets overlap) costs one switch per run instead of two. */
      const bool depthFirst = (run.kind == GPU_RUN_ALPHA_WRITES_DEPTH) && (boundPipeline == depthPassPipeline);
      if (depthFirst) {
        SDL_DrawGPUPrimitives(renderPass, run.vertexCount, 1, run.firstVertex, 0);
      }
      switch (run.kind) {
      case GPU_RUN_OPAQUE:
        bind(pipelines[GPU_PIPELINE_OPAQUE]);
        break;
      case GPU_RUN_ADDITIVE:
        bind(pipelines[GPU_PIPELINE_ADDITIVE]);
        break;
      default:
        bind(pipelines[GPU_PIPELINE_ALPHA]);
        break;
      }
      SDL_DrawGPUPrimitives(renderPass, run.vertexCount, 1, run.firstVertex, 0);
      if ((run.kind == GPU_RUN_ALPHA_WRITES_DEPTH) && !depthFirst) {
        bind(depthPassPipeline);
        SDL_DrawGPUPrimitives(renderPass, run.vertexCount, 1, run.firstVertex, 0);
      }
    }
  }
  SDL_EndGPURenderPass(renderPass);
}

#ifdef THANDOR_DEV_TOOLS
void WriteBmp(const char *path, const uint32_t *pixels, int width, int height) noexcept
{
  FILE *file = std::fopen(path, "wb");
  if (file == nullptr) {
    return;
  }
  const int rowBytes = (width * 3 + 3) & ~3;
  const uint32_t imageBytes = static_cast<uint32_t>(rowBytes * height);
  uint8_t header[54] = {'B', 'M'};
  auto put32 = [&](int offset, uint32_t value) { Thandor_StoreU32(header + offset, value); };
  put32(2, 54 + imageBytes);
  put32(10, 54);
  put32(14, 40);
  put32(18, static_cast<uint32_t>(width));
  put32(22, static_cast<uint32_t>(height));
  header[26] = 1;
  header[28] = 24;
  put32(34, imageBytes);
  std::fwrite(header, 1, sizeof header, file);
  std::vector<uint8_t> row(static_cast<size_t>(rowBytes), 0);
  for (int y = height - 1; y >= 0; y--) {
    for (int x = 0; x < width; x++) {
      const uint32_t argb = pixels[static_cast<size_t>(y) * width + x];
      row[x * 3 + 0] = static_cast<uint8_t>(argb);
      row[x * 3 + 1] = static_cast<uint8_t>(argb >> 8);
      row[x * 3 + 2] = static_cast<uint8_t>(argb >> 16);
    }
    std::fwrite(row.data(), 1, row.size(), file);
  }
  std::fclose(file);
}

/* Compare mode: the difference statistics of one area (mean channel difference, largest, pixels > 8). */
struct CompareStats {
  uint64_t pixels = 0;
  uint64_t sum = 0;
  uint64_t over8 = 0;
  int largest = 0;

  void Add(int largestChannel, int channelSum) noexcept
  {
    pixels++;
    sum += static_cast<uint64_t>(channelSum);
    over8 += (largestChannel > 8) ? 1 : 0;
    largest = std::max(largest, largestChannel);
  }
  [[nodiscard]] double Mean() const noexcept
  {
    return (pixels == 0) ? 0.0 : static_cast<double>(sum) / (static_cast<double>(pixels) * 3.0);
  }
  [[nodiscard]] double Over8Percent() const noexcept
  {
    return (pixels == 0) ? 0.0 : 100.0 * static_cast<double>(over8) / static_cast<double>(pixels);
  }
};

/* Compare mode: the software picture (framebuffer) against the downloaded GPU frame (s_gpu.compareGpu), both
   width x height: writes the three pictures and logs the statistics of the whole frame and of the UI alone (the
   pixels outside s_gpu.compareScenes) with the verdict. */
void ComparePictures(int width, int height) noexcept
{
  std::vector<uint32_t> software(static_cast<size_t>(width) * height);
  std::vector<uint32_t> difference(software.size());
  CompareStats whole;
  CompareStats ui;
  for (int y = 0; y < height; y++) {
    const uint8_t *sourceRow = g_DisplayFramebufferAccess.pixels + static_cast<size_t>(y) * g_FramebufferRowStrideBytes;
    for (int x = 0; x < width; x++) {
      const size_t index = static_cast<size_t>(y) * width + x;
      const uint32_t pixel = Thandor_LoadU32(sourceRow + static_cast<size_t>(x) * 4);
      software[index] = pixel;
      const uint32_t gpu = s_gpu.compareGpu[index];
      int largest = 0;
      int channelSum = 0;
      for (int shift = 0; shift < 24; shift += 8) {
        const int delta = std::abs(static_cast<int>((pixel >> shift) & 0xFF) - static_cast<int>((gpu >> shift) & 0xFF));
        largest = std::max(largest, delta);
        channelSum += delta;
      }
      bool inScene = false;
      for (const SDL_Rect &scene : s_gpu.compareScenes) {
        inScene = inScene || ((x >= scene.x) && (x < scene.x + scene.w) && (y >= scene.y) && (y < scene.y + scene.h));
      }
      whole.Add(largest, channelSum);
      if (!inScene) {
        ui.Add(largest, channelSum);
      }
      const auto grey = static_cast<uint32_t>(std::min(255, largest * 4));
      difference[index] = inScene ? (grey << 16) | ((grey / 2) << 8) | (grey / 2) : (grey << 16) | (grey << 8) | grey;
    }
  }
  CreateDirectoryA("shots", nullptr);
  char path[64];
  std::snprintf(path, sizeof path, "shots\\gpucmp_%04u_sw.bmp", s_gpu.compareNumber);
  WriteBmp(path, software.data(), width, height);
  std::snprintf(path, sizeof path, "shots\\gpucmp_%04u_gpu.bmp", s_gpu.compareNumber);
  WriteBmp(path, s_gpu.compareGpu.data(), width, height);
  std::snprintf(path, sizeof path, "shots\\gpucmp_%04u_diff.bmp", s_gpu.compareNumber);
  WriteBmp(path, difference.data(), width, height);
  /* the plan's thresholds for the UI (docs/plans/step9_gpu_ui.md, work package 7) */
  const bool pass = (ui.Mean() < 0.5) && (ui.Over8Percent() < 0.1);
  Thandor_Log("SDL_GPU compare %04u: %dx%d, %u 3D scenes; frame: mean %.3f, max %d, > 8: %.3f%%; UI only (%llu "
              "pixels): mean %.3f, max %d, > 8: %.3f%% -> %s",
              s_gpu.compareNumber, width, height, static_cast<unsigned>(s_gpu.compareScenes.size()), whole.Mean(),
              whole.largest, whole.Over8Percent(), static_cast<unsigned long long>(ui.pixels), ui.Mean(), ui.largest,
              ui.Over8Percent(), pass ? "PASS" : "FAIL");
  s_gpu.compareNumber++;
}
#endif

/* The rasterization of a starting device: OPEN_THANDOR_GPU_RASTER=smooth|exact, else the ini key [graphics]
   gpu_rasterization (PERSISTENT_SETTING_GPU_RASTERIZATION, smooth by default); compare mode measures the
   difference to the software picture and takes the exact one unless the variable asks for smooth. */
GpuRasterization ChooseRasterization(bool compare) noexcept
{
  if (const char *value = SDL_getenv("OPEN_THANDOR_GPU_RASTER")) {
    if (SDL_strcasecmp(value, "exact") == 0) {
      return GPU_RASTERIZATION_EXACT;
    }
    if (SDL_strcasecmp(value, "smooth") == 0) {
      return GPU_RASTERIZATION_SMOOTH;
    }
    Thandor_Log("SDL_GPU renderer: OPEN_THANDOR_GPU_RASTER=%s ignored (smooth or exact)", value);
  }
  if (compare) {
    return GPU_RASTERIZATION_EXACT;
  }
  return (PersistentSettings_Read(PERSISTENT_GPU_RASTERIZATION_SMOOTH, PERSISTENT_SETTING_GPU_RASTERIZATION) ==
          PERSISTENT_GPU_RASTERIZATION_EXACT)
             ? GPU_RASTERIZATION_EXACT
             : GPU_RASTERIZATION_SMOOTH;
}

const char *RasterizationName(GpuRasterization rasterization) noexcept
{
  return (rasterization == GPU_RASTERIZATION_EXACT) ? "software-exact" : "smooth";
}

double TicksToMs(uint64_t ticks) noexcept
{
  return static_cast<double>(ticks) * 1000.0 / static_cast<double>(SDL_GetPerformanceFrequency());
}

/* Every 10 s: average per scene of the collection (queue copy, texture hashing/conversion), the GPU submit +
   download wait + framebuffer write and, in compare mode, the software rasterizer. */
void LogStatistics() noexcept
{
  const uint64_t now = SDL_GetPerformanceCounter();
  if (s_gpu.statsStart == 0) {
    s_gpu.statsStart = now;
    return;
  }
  if ((TicksToMs(now - s_gpu.statsStart) < 10000.0) || (s_gpu.times.scenes == 0)) {
    return;
  }
  const double scenes = s_gpu.times.scenes;
  char software[48] = "";
  if (s_gpu.mode == GPU_MODE_COMPARE) {
    std::snprintf(software, sizeof software, ", software %.2f ms", TicksToMs(s_gpu.times.software) / scenes);
  }
  Thandor_Log("SDL_GPU renderer (%s, %s): %u scenes in %.1f s, per scene: collect %.2f ms, GPU %.2f ms%s, %.0f GPU "
              "triangles, %.0f runs, %.0f texels converted",
              SDL_GetGPUDeviceDriver(s_gpu.device), RasterizationName(s_gpu.rasterization), s_gpu.times.scenes, TicksToMs(now - s_gpu.statsStart) / 1000.0, TicksToMs(s_gpu.times.collect) / scenes,
              TicksToMs(s_gpu.times.submit) / scenes, software, s_gpu.times.vertices / scenes / 3.0,
              s_gpu.times.runs / scenes, s_gpu.times.uploadedTexels / scenes);
  s_gpu.times = GpuTimes{};
  s_gpu.statsStart = now;
}

/* --- hooks ------------------------------------------------------------------------------------------------- */

void GpuRenderer_SetViewportAndClearDepth(GraphicsScreenCoordinate clipMaxY, GraphicsScreenCoordinate clipMaxX,
                                          GraphicsScreenCoordinate clipMinY, GraphicsScreenCoordinate clipMinX)
{
  SoftwareRenderer_ClearViewport(clipMaxY, clipMaxX, clipMinY, clipMinX);
  s_gpu.sceneOpen = EnsureTargets();
  s_gpu.sceneSerial++;
  /* entries of released texture sets stay in the atlas: start it over between scenes once it is three quarters
     full, so it rarely runs full inside a scene (then the packets drawn before see overwritten texels) */
  if (s_gpu.shelvesBottom > kAtlasSize / 4 * 3) {
    ResetAtlas();
  }
  /* Jdnr Grafik, texture filter: decided per scene. The atlas entries of unfiltered scenes have no smaller levels,
     so when the filter starts or stops every texture is converted again (scenes still waiting keep their texels:
     each scene's uploads are recorded right before its own draws) */
  s_gpu.sceneFiltered = s_gpu.sceneOpen && TextureFilterWanted();
  if (s_gpu.sceneFiltered != s_gpu.atlasFiltered) {
    s_gpu.atlasFiltered = s_gpu.sceneFiltered;
    ForgetAtlasContent();
  }
  s_gpu.sceneGround = false;
  s_gpu.sceneWater = false;
  s_gpu.sceneSky = false;
  s_gpu.sceneSkyEdge = false;
  s_gpu.sceneSlopes = false;
  s_gpu.sceneHasTerrain = false;
  g_JdnrTerrainGrid = nullptr; /* "haenge": only the grid the terrain pass of this scene draws is read */
  if (s_gpu.sceneOpen) {
    DecideTerrainEffects();
  }
  s_gpu.vertices.clear();
  s_gpu.runs.clear();
  s_gpu.runBounds.clear();
  const int logicalWidth = static_cast<int>(s_gpu.targetWidth) / s_gpu.targetScale;
  const int logicalHeight = static_cast<int>(s_gpu.targetHeight) / s_gpu.targetScale;
  const int minX = std::clamp(static_cast<int>(clipMinX), 0, logicalWidth);
  const int minY = std::clamp(static_cast<int>(clipMinY), 0, logicalHeight);
  const int maxX = std::clamp(static_cast<int>(clipMaxX), minX, logicalWidth);
  const int maxY = std::clamp(static_cast<int>(clipMaxY), minY, logicalHeight);
  s_gpu.sceneClip = SDL_Rect{minX, minY, maxX - minX, maxY - minY}; /* logical, as the EXTERNAL_3D item's clip */
}

void GpuRenderer_DrawPrimitiveQueue(GraphicsScreenCoordinate clipMaxY, GraphicsScreenCoordinate clipMaxX,
                                    GraphicsScreenCoordinate clipMinY, GraphicsScreenCoordinate clipMinX,
                                    GraphicsPrimitiveQueue *queue)
{
  if (!s_gpu.sceneOpen) {
    SoftwareRenderer_DrawPrimitiveQueueBridge(clipMaxY, clipMaxX, clipMinY, clipMinX, queue);
    return;
  }
  const uint64_t start = SDL_GetPerformanceCounter();
  const int logicalWidth = static_cast<int>(s_gpu.targetWidth) / s_gpu.targetScale;
  const int logicalHeight = static_cast<int>(s_gpu.targetHeight) / s_gpu.targetScale;
  const int minX = std::clamp(static_cast<int>(clipMinX), 0, logicalWidth);
  const int minY = std::clamp(static_cast<int>(clipMinY), 0, logicalHeight);
  const int maxX = std::clamp(static_cast<int>(clipMaxX), minX, logicalWidth);
  const int maxY = std::clamp(static_cast<int>(clipMaxY), minY, logicalHeight);
  const SDL_Rect scissor = ScaledScissor(SDL_Rect{minX, minY, maxX - minX, maxY - minY}, s_gpu.targetScale);
  if ((scissor.w > 0) && (scissor.h > 0)) {
    /* walk the sorted nodes without moving the queue's own cursor, so the software renderer can still walk it */
    GraphicsPrimitiveQueueNode *const cursor = queue->traversalCursor;
    for (GraphicsPrimitivePacket *packet = GraphicsPrimitiveQueue_Begin(queue); packet != nullptr;
         packet = GraphicsPrimitiveQueue_Next(queue)) {
      AppendPacket(packet, scissor);
    }
    queue->traversalCursor = cursor;
  }
  const uint64_t collected = SDL_GetPerformanceCounter();
  s_gpu.times.collect += collected - start;
  if (s_gpu.mode == GPU_MODE_COMPARE) {
    SoftwareRenderer_DrawPrimitiveQueueBridge(clipMaxY, clipMaxX, clipMinY, clipMinX, queue);
    s_gpu.times.software += SDL_GetPerformanceCounter() - collected;
    return;
  }
  g_PrimitiveDrawCallCount += GraphicsPrimitiveQueue_GetCount(queue);
}

void GpuRenderer_EndScene()
{
  if (!s_gpu.sceneOpen) {
    return;
  }
  s_gpu.sceneOpen = false;
  const uint64_t start = SDL_GetPerformanceCounter();
  s_gpu.times.scenes++;
  s_gpu.times.vertices += static_cast<uint32_t>(s_gpu.vertices.size());
  s_gpu.times.runs += static_cast<uint32_t>(s_gpu.runs.size());
  /* the GPU frame (compare mode too): the scene waits for its EXTERNAL_3D item of the draw list
     (PresentGpuFrame); the vectors are swapped with a recycled scene's, so their capacity is kept */
  PendingScene scene;
  if (!s_gpu.scenePool.empty()) {
    scene = std::move(s_gpu.scenePool.back());
    s_gpu.scenePool.pop_back();
  }
  /* Jdnr Grafik, "himmel": the battlefield (a scene with terrain) gets a dim evening sky behind everything instead
     of the black the scene's rectangle was cleared to: one opaque rectangle at the far end of the depth range,
     drawn first. Unexplored ground is drawn (black) by the original and covers it. */
  if (s_gpu.sceneSky && s_gpu.sceneHasTerrain && (s_gpu.sceneClip.w > 0) && (s_gpu.sceneClip.h > 0)) {
    const Uint32 firstVertex = static_cast<Uint32>(s_gpu.vertices.size());
    static const float corners[6][2] = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {-1.0f, 1.0f},
                                        {-1.0f, 1.0f},  {1.0f, -1.0f}, {1.0f, 1.0f}};
    for (const float *corner : corners) {
      GpuVertex vertex;
      SDL_zero(vertex);
      vertex.x = corner[0];
      vertex.y = corner[1];
      vertex.z = 1.0f;
      vertex.w = 1.0f;
      vertex.colorArgb = kSkyColorArgb;
      vertex.widthMask = kUntexturedMask;
      vertex.heightMask = kUntexturedMask;
      s_gpu.vertices.push_back(vertex);
    }
    s_gpu.runs.insert(s_gpu.runs.begin(),
                      GpuRun{GPU_RUN_OPAQUE, ScaledScissor(s_gpu.sceneClip, s_gpu.targetScale), firstVertex, 6});
  }
  scene.clip = s_gpu.sceneClip;
  const bool skyEdge = s_gpu.sceneSkyEdge && s_gpu.sceneHasTerrain && (g_JdnrTerrainGridSize[0] > 1) &&
                       (g_JdnrTerrainGridSize[1] > 1);
  scene.filtered = s_gpu.sceneFiltered || s_gpu.sceneGround || s_gpu.sceneWater || skyEdge;
  scene.textureFilter = s_gpu.sceneFiltered;
  scene.battlefield = s_gpu.sceneHasTerrain;
  scene.mapEdge[0] = skyEdge ? static_cast<float>(g_JdnrTerrainGridSize[0] - 1) : 0.0f;
  scene.mapEdge[1] = skyEdge ? static_cast<float>(g_JdnrTerrainGridSize[1] - 1) : 0.0f;
  scene.mapEdge[2] = skyEdge ? kSkyEdgeCells : 0.0f;
  {
    /* Project -g_TerrainLightDirection (pointing TOWARD sun) into screen space using the live view basis */
    const GraphicsFixedVec3 lightRay = FieldGrid_GetTerrainLightDirection();
    const double lx = -static_cast<double>(lightRay.x);
    const double ly = -static_cast<double>(lightRay.y);
    const double lz = -static_cast<double>(lightRay.z);
    const double vx = static_cast<double>(g_ViewProjectionMatrixFixed.basisRow0[0]) * lx +
                      static_cast<double>(g_ViewProjectionMatrixFixed.basisRow0[1]) * ly +
                      static_cast<double>(g_ViewProjectionMatrixFixed.basisRow0[2]) * lz;
    const double vy = static_cast<double>(g_ViewProjectionMatrixFixed.basisRow1[0]) * lx +
                      static_cast<double>(g_ViewProjectionMatrixFixed.basisRow1[1]) * ly +
                      static_cast<double>(g_ViewProjectionMatrixFixed.basisRow1[2]) * lz;
    const double len = std::hypot(vx, vy);
    if (len > 1e-6) {
      scene.sunDir[0] = static_cast<float>(vx / len);
      scene.sunDir[1] = static_cast<float>(vy / len);
    }
    else {
      scene.sunDir[0] = -0.68f;
      scene.sunDir[1] = -0.73f;
    }
  }
  scene.vertices.swap(s_gpu.vertices);
  scene.runs.swap(s_gpu.runs);
  scene.staging.swap(s_gpu.staging);
  scene.uploads.swap(s_gpu.uploads);
  s_gpu.vertices.clear();
  s_gpu.runs.clear();
  s_gpu.staging.clear();
  s_gpu.uploads.clear();
  s_gpu.pendingScenes.push_back(std::move(scene));
  s_gpu.times.submit += SDL_GetPerformanceCounter() - start;
  LogStatistics();
}

/* --- the GPU frame (GPU_MODE_ON and compare mode, step 9) --------------------------------------------------------- */

/* g_Draw2DSpriteRecorded: looks the sprite's image up in the UI texture cache while it is recorded (the cache
   converts the texels into its staging buffer at once), because the simulation, which runs between the 3D passes
   of the world view (menu_room.cpp, render spin lock), may release or rewrite the asset before the frame is
   flushed. The draw list records a paletted subresource with its entry's bank and a direct-colour one with
   DRAW2D_PALETTE_BANK_DIRECT, which is the cache's GPU_UI_TEX_ENTRY_PALETTE ("the entry's own bank", ignored for
   direct colour), so the bank is passed on as it is. */
static_assert(DRAW2D_PALETTE_BANK_DIRECT == GPU_UI_TEX_ENTRY_PALETTE);

void RecordSpriteRegion(uint32_t itemIndex, const Draw2DItem *item)
{
  if (itemIndex >= s_gpu.spriteRegions.size()) {
    s_gpu.spriteRegions.resize(static_cast<size_t>(itemIndex) + 1);
  }
  GpuUiTexRegion region{nullptr, 0.0f, 0.0f, 0.0f, 0.0f, 0, 0};
  if (item->Op() == DRAW2D_OP_ROTATED_BILINEAR) {
    /* the minimap: subresource 0 (direct colour, checked by the recorder) in a texture of its own with a black
       border, uploaded again only when the texture was rebuilt (its content generation) */
    const auto *entry = reinterpret_cast<const GraphicsTextureSourceEntry *>(
        reinterpret_cast<const uint8_t *>(item->asset) + item->asset->tableDescriptor.subresourceTableOffset);
    const auto *pixels =
        reinterpret_cast<const uint32_t *>(reinterpret_cast<const uint8_t *>(item->asset) + entry->dataOffset);
    const int width = static_cast<int>(entry->pixelWidth);
    if (!GpuUiTextures_DedicatedImage(item->asset, item->contentGeneration, pixels, width,
                                      static_cast<int>(entry->pixelHeight), width * 4, &region)) {
      region.page = nullptr;
    }
  }
  else if (item->Op() == DRAW2D_OP_IMAGE_BILINEAR) {
    /* work package 5: the movie frame's texels or the credits' grey levels, streamed for this frame (copied into
       the staging buffer now: a movie frame is rewritten by the next decode) */
    region = GpuUiTextures_UploadRegion(item->pixels, item->src[2], item->src[3], item->pitchBytes);
  }
  else {
    /* the high-resolution font (ui/text/hd_font.h) at UI scale 2 / 3: a glyph of the loaded fonts comes from its
       (width * N) x (height * N) form; AppendUiQuad maps the region over the same logical rectangle, so every target
       pixel samples its own texel. A glyph without that form keeps the 1x texels. */
    const GraphicsTextureSourceAsset *hdFont =
        (item->Blend() == DRAW2D_BLEND_MODULATED) ? HdFont_GlyphSource(item->asset, s_uiScale) : nullptr;
    if ((hdFont == nullptr) || !GpuUiTextures_Lookup(hdFont, item->subresource, GPU_UI_TEX_ENTRY_PALETTE, &region)) {
      if (!GpuUiTextures_Lookup(item->asset, item->subresource, item->paletteBank, &region)) {
        region.page = nullptr;
      }
    }
  }
  s_gpu.spriteRegions[itemIndex] = region;
}

/* The frame target (colour target, sampled by the present blit, copied by captures) and the present target in
   framebuffer size x the UI scale. A new frame target starts black. */
bool EnsureFrameTargets() noexcept
{
  const int scale = s_uiScale;
  const Uint32 width = g_FramebufferWidth * static_cast<Uint32>(scale);
  const Uint32 height = g_FramebufferHeight * static_cast<Uint32>(scale);
  if ((s_gpu.frameTarget != nullptr) && (s_gpu.presentTarget != nullptr) && (s_gpu.frameTargetWidth == width) &&
      (s_gpu.frameTargetHeight == height) && (s_gpu.frameScale == scale)) {
    return true;
  }
  SDL_ReleaseGPUTexture(s_gpu.device, s_gpu.frameTarget);
  SDL_ReleaseGPUTexture(s_gpu.device, s_gpu.presentTarget);
  s_gpu.frameTarget = nullptr;
  s_gpu.presentTarget = nullptr;
  s_gpu.frameTargetWidth = 0;
  s_gpu.frameTargetHeight = 0;
  if ((width == 0) || (height == 0)) {
    return false;
  }
  constexpr SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
  s_gpu.frameTarget = CreateTexture(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, usage, width, height, "frame target");
  s_gpu.presentTarget = CreateTexture(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, usage, width, height, "present target");
  if ((s_gpu.frameTarget == nullptr) || (s_gpu.presentTarget == nullptr)) {
    Thandor_Log("SDL_GPU: frame target %ux%u failed: %s", width, height, SDL_GetError());
    return false;
  }
  s_gpu.frameTargetWidth = width;
  s_gpu.frameTargetHeight = height;
  s_gpu.frameScale = scale;
  s_gpu.frameTargetFresh = true;
  return true;
}

/* Appends the quad of dst (logical pixels, x1/y1 exclusive) cut to clip, sampling region (whose w x h texels cover
   dst one to one; page nullptr for fills), to the batch of (page, blend) - the last batch when it matches, else a
   new one. Cutting the quad instead of a scissor per item keeps the batches long; with 1:1 texels and nearest
   sampling the cut is exact. The corners become target pixels (x the frame's UI scale N): each texel covers N x N
   target pixels, still sampled nearest, so the scaled UI stays crisp. */
void AppendUiQuad(const int32_t *dst, const int32_t *clip, const GpuUiTexRegion *region, uint32_t tint,
                  uint32_t flags, uint8_t blend) noexcept
{
  const int32_t x0 = std::max(dst[0], clip[0]);
  const int32_t y0 = std::max(dst[1], clip[1]);
  const int32_t x1 = std::min(dst[2], clip[2]);
  const int32_t y1 = std::min(dst[3], clip[3]);
  if ((x1 <= x0) || (y1 <= y0)) {
    return;
  }
  float u0 = 0.0f;
  float v0 = 0.0f;
  float u1 = 0.0f;
  float v1 = 0.0f;
  SDL_GPUTexture *page = nullptr;
  if (region != nullptr) {
    page = region->page;
    const float du = (region->u1 - region->u0) / static_cast<float>(dst[2] - dst[0]);
    const float dv = (region->v1 - region->v0) / static_cast<float>(dst[3] - dst[1]);
    u0 = region->u0 + du * static_cast<float>(x0 - dst[0]);
    u1 = region->u0 + du * static_cast<float>(x1 - dst[0]);
    v0 = region->v0 + dv * static_cast<float>(y0 - dst[1]);
    v1 = region->v0 + dv * static_cast<float>(y1 - dst[1]);
  }
  if (s_gpu.uiBatches.empty() || s_gpu.uiBatches.back().scene || (s_gpu.uiBatches.back().page != page) ||
      (s_gpu.uiBatches.back().blend != blend)) {
    s_gpu.uiBatches.push_back(UiBatch{page, blend, false, static_cast<uint32_t>(s_gpu.uiVertices.size()), 0, {}});
  }
  const auto scale = static_cast<float>(s_gpu.frameScale);
  const float fx0 = static_cast<float>(x0) * scale;
  const float fy0 = static_cast<float>(y0) * scale;
  const float fx1 = static_cast<float>(x1) * scale;
  const float fy1 = static_cast<float>(y1) * scale;
  const GpuUiVertex corners[6] = {
      {fx0, fy0, u0, v0, tint, flags}, {fx1, fy0, u1, v0, tint, flags}, {fx0, fy1, u0, v1, tint, flags},
      {fx1, fy0, u1, v0, tint, flags}, {fx1, fy1, u1, v1, tint, flags}, {fx0, fy1, u0, v1, tint, flags},
  };
  s_gpu.uiVertices.insert(s_gpu.uiVertices.end(), std::begin(corners), std::end(corners));
  s_gpu.uiBatches.back().vertexCount += 6;
}

/* The texture coordinates of an IMAGE_BILINEAR item (work package 5): region (the streamed image, w x h texels)
   mapped over dst as the software scalers do (SoftwareTextureSource_StretchDirectColorBilinear32,
   SoftwareTexture_BilinearBlendScaleSubresources): destination pixel i samples texel position i * step / 256 with
   the truncated 8.8 step (w - 1) * 256 / (dstWidth - 1) (0 for a single row), texel centres at j + 0.5. That is
   linear in x, so the quad's corners get the positions at the destination's edges (pixel centre x = i + 0.5):
   (x - 0.5) * step / 256 + 0.5, which AppendUiQuad interpolates and cuts to the clip. The truncated step makes the
   image end short of its last texel, as in software (2 texels for 320 -> 640). At UI scale N > 1 AppendUiQuad
   scales the corners; the texture position stays linear in the logical position, so the target pixels in between
   sample the weights in between. */
GpuUiTexRegion BilinearRegion(const GpuUiTexRegion &region, const int32_t *dst) noexcept
{
  const auto edge = [](float base, float size, int texels, int destination) {
    const uint64_t step =
        (destination > 1) ? (static_cast<uint64_t>(texels - 1) << 8) / static_cast<uint64_t>(destination - 1) : 0;
    const float scale = static_cast<float>(step) / 256.0f;
    const float texel = size / static_cast<float>(texels);
    return std::pair<float, float>{base + (0.5f - 0.5f * scale) * texel,
                                   base + ((static_cast<float>(destination) - 0.5f) * scale + 0.5f) * texel};
  };
  GpuUiTexRegion mapped = region;
  const auto [u0, u1] = edge(region.u0, region.u1 - region.u0, region.w, dst[2] - dst[0]);
  const auto [v0, v1] = edge(region.v0, region.v1 - region.v0, region.h, dst[3] - dst[1]);
  mapped.u0 = u0;
  mapped.u1 = u1;
  mapped.v0 = v0;
  mapped.v1 = v1;
  return mapped;
}

/* Appends the quad of a ROTATED_BILINEAR item (the minimap) to the batch of (region's page, MINIMAP): its
   clipped rectangle, each corner with the texture position the software sampler's Q12 walk gives there. Pixel
   (dst[0] + i, dst[1] + j) samples start + i * pixelStep + j * rowStep, texel (c, r) at (c << 12, r << 12); the GPU
   samples pixel centres, so a corner at offset (x, y) from dst's corner maps to start + (x - 0.5) * pixelStep +
   (y - 0.5) * rowStep, and texel c's centre is u0 + (c + 0.5) * du in the region. The corners become target
   pixels (x the UI scale N); the texture position stays a linear function of the logical position, so at N > 1 the
   target pixels between sample the bilinear weights in between. */
void AppendRotatedQuad(const Draw2DItem &item, const GpuUiTexRegion &region) noexcept
{
  const int32_t x0 = std::max(item.dst[0], item.clip[0]);
  const int32_t y0 = std::max(item.dst[1], item.clip[1]);
  const int32_t x1 = std::min(item.dst[2], item.clip[2]);
  const int32_t y1 = std::min(item.dst[3], item.clip[3]);
  if ((x1 <= x0) || (y1 <= y0) || (region.w <= 0) || (region.h <= 0)) {
    return;
  }
  const double du = static_cast<double>(region.u1 - region.u0) / region.w;
  const double dv = static_cast<double>(region.v1 - region.v0) / region.h;
  constexpr double kQ12 = 1.0 / 4096.0;
  auto corner = [&](int32_t x, int32_t y) noexcept {
    const double offsetX = static_cast<double>(x - item.dst[0]) - 0.5;
    const double offsetY = static_cast<double>(y - item.dst[1]) - 0.5;
    const double texelU = (item.q12[0] + offsetX * item.q12[2] + offsetY * item.q12[4]) * kQ12;
    const double texelV = (item.q12[1] + offsetX * item.q12[3] + offsetY * item.q12[5]) * kQ12;
    return GpuUiVertex{static_cast<float>(x * s_gpu.frameScale), static_cast<float>(y * s_gpu.frameScale),
                       static_cast<float>(region.u0 + (texelU + 0.5) * du),
                       static_cast<float>(region.v0 + (texelV + 0.5) * dv), ARGB8888_OPAQUE_WHITE, 0u};
  };
  if (s_gpu.uiBatches.empty() || s_gpu.uiBatches.back().scene || (s_gpu.uiBatches.back().page != region.page) ||
      (s_gpu.uiBatches.back().blend != GPU_UI_BLEND_MINIMAP)) {
    s_gpu.uiBatches.push_back(UiBatch{region.page, GPU_UI_BLEND_MINIMAP, false,
                                      static_cast<uint32_t>(s_gpu.uiVertices.size()), 0, {}});
  }
  const GpuUiVertex topLeft = corner(x0, y0);
  const GpuUiVertex topRight = corner(x1, y0);
  const GpuUiVertex bottomLeft = corner(x0, y1);
  const GpuUiVertex bottomRight = corner(x1, y1);
  const GpuUiVertex corners[6] = {topLeft, topRight, bottomLeft, topRight, bottomRight, bottomLeft};
  s_gpu.uiVertices.insert(s_gpu.uiVertices.end(), std::begin(corners), std::end(corners));
  s_gpu.uiBatches.back().vertexCount += 6;
}

/* Turns the frame's draw list into quads and batches (and the IMAGE_REGION pixels into streaming uploads). */
void BuildUiBatches(const Draw2DItem *items, uint32_t count) noexcept
{
  s_gpu.uiVertices.clear();
  s_gpu.uiBatches.clear();
  for (uint32_t index = 0; index < count; index++) {
    const Draw2DItem &item = items[index];
    switch (item.Op()) {
    case DRAW2D_OP_SPRITE: {
      if ((index >= s_gpu.spriteRegions.size()) || (s_gpu.spriteRegions[index].page == nullptr) ||
          (item.dst[2] <= item.dst[0]) || (item.dst[3] <= item.dst[1]) || (item.Blend() > DRAW2D_BLEND_OPAQUE)) {
        break;
      }
      const uint32_t flags = (item.paletteBank != DRAW2D_PALETTE_BANK_DIRECT) ? GPU_UI_VERTEX_FLAG_PALETTED : 0u;
      AppendUiQuad(item.dst, item.clip, &s_gpu.spriteRegions[index], item.tintArgb, flags, item.blend);
      break;
    }
    case DRAW2D_OP_FILL:
      /* alpha 0xFF is written, anything else blended (the recorder dropped alpha 0) */
      AppendUiQuad(item.dst, item.clip, nullptr, item.tintArgb, 0, GPU_UI_BLEND_FILL);
      break;
    case DRAW2D_OP_IMAGE_REGION: {
      const GpuUiTexRegion region = GpuUiTextures_UploadRegion(item.pixels, item.src[2], item.src[3], item.pitchBytes);
      if ((region.page == nullptr) || (item.dst[2] - item.dst[0] != region.w) ||
          (item.dst[3] - item.dst[1] != region.h)) {
        break;
      }
      s_gpu.frameTimes.imageRegions++;
      AppendUiQuad(item.dst, item.clip, &region, ARGB8888_OPAQUE_WHITE, 0, GPU_UI_BLEND_OPAQUE);
      break;
    }
    case DRAW2D_OP_IMAGE_BILINEAR: {
      if ((index >= s_gpu.spriteRegions.size()) || (s_gpu.spriteRegions[index].page == nullptr) ||
          (s_gpu.spriteRegions[index].w != item.src[2]) || (s_gpu.spriteRegions[index].h != item.src[3]) ||
          (item.dst[2] - item.dst[0] < 2) || (item.dst[3] <= item.dst[1])) {
        break;
      }
      s_gpu.frameTimes.imageRegions++;
      const GpuUiTexRegion mapped = BilinearRegion(s_gpu.spriteRegions[index], item.dst);
      AppendUiQuad(item.dst, item.clip, &mapped, ARGB8888_OPAQUE_WHITE, 0, GPU_UI_BLEND_OPAQUE_LINEAR);
      break;
    }
    case DRAW2D_OP_ROTATED_BILINEAR:
      if ((index < s_gpu.spriteRegions.size()) && (s_gpu.spriteRegions[index].page != nullptr)) {
        AppendRotatedQuad(item, s_gpu.spriteRegions[index]);
      }
      break;
    case DRAW2D_OP_EXTERNAL_3D:
      s_gpu.uiBatches.push_back(UiBatch{nullptr, 0, true, static_cast<uint32_t>(s_gpu.uiVertices.size()), 0,
                                        SDL_Rect{item.clip[0], item.clip[1], item.clip[2] - item.clip[0],
                                                 item.clip[3] - item.clip[1]}});
      break;
    default:
      break;
    }
  }
}

/* --- Jdnr mod "grafik": Glaettung and Konturen (from Open Thandor Rust, see GrafikState) ------------------------- */

/* The largest texture side every Direct3D 12 (feature level 11) and Vulkan device of this game can have. */
constexpr Uint32 kGrafikMaxTextureSize = 16384;

/* The wanted state: factor 2 with "glaettung", else 1; contours with "konturen". False when neither is on (the scene is
   drawn straight into the frame target as in 1.0.8) and in compare mode (its pictures compare the original's). */
bool GrafikWanted(int *factor, Sint32 *flagsMask) noexcept
{
  const bool smooth = AiImproved_GrafikSmoothingActive();
  const bool ultra = smooth && AiImproved_GrafikUltraSmoothingActive();
  *factor = ultra ? 3 : (smooth ? 2 : 1);
  Sint32 flags = 0;
  if (AiImproved_GrafikOutlinesActive()) flags |= thandor::sdl3::kGrafikResolveFlagOutlines;
  if (AiImproved_GrafikContactShadowsActive()) flags |= thandor::sdl3::kGrafikResolveFlagContactAo;
  if (AiImproved_GrafikBloomActive()) flags |= thandor::sdl3::kGrafikResolveFlagBloom;
  if (AiImproved_GrafikAtmosphereActive()) flags |= thandor::sdl3::kGrafikResolveFlagAtmosphere;
  *flagsMask = flags;
  if (s_gpu.mode == GPU_MODE_COMPARE) {
    return false;
  }
  if ((*factor != s_grafik.loggedFactor) || (flags != s_grafik.loggedFlags)) {
    s_grafik.loggedFactor = *factor;
    s_grafik.loggedFlags = flags;
    Thandor_Log("Jdnr Grafik Ultra: Glaettung %dx, Konturen %s, Kontaktschatten %s, Bloom %s, Atmosphaere %s",
                *factor,
                (flags & thandor::sdl3::kGrafikResolveFlagOutlines) ? "an" : "aus",
                (flags & thandor::sdl3::kGrafikResolveFlagContactAo) ? "an" : "aus",
                (flags & thandor::sdl3::kGrafikResolveFlagBloom) ? "an" : "aus",
                (flags & thandor::sdl3::kGrafikResolveFlagAtmosphere) ? "an" : "aus");
  }
  return (*factor > 1) || (flags != 0);
}

void ReleaseGrafikTargets() noexcept
{
  SDL_ReleaseGPUTexture(s_gpu.device, s_grafik.color);
  SDL_ReleaseGPUTexture(s_gpu.device, s_grafik.depth);
  SDL_ReleaseGPUTexture(s_gpu.device, s_grafik.bloomA);
  SDL_ReleaseGPUTexture(s_gpu.device, s_grafik.bloomB);
  s_grafik.color = nullptr;
  s_grafik.depth = nullptr;
  s_grafik.bloomA = nullptr;
  s_grafik.bloomB = nullptr;
  s_grafik.width = 0;
  s_grafik.height = 0;
  s_grafik.bloomWidth = 0;
  s_grafik.bloomHeight = 0;
  s_grafik.factor = 0;
}

/* The resolve + bloom pipelines, tried once per device (gpu_grafik.cpp makes their shaders). */
bool EnsureGrafikPipeline() noexcept
{
  if (s_grafik.pipelineTried) {
    return s_grafik.resolve != nullptr;
  }
  s_grafik.pipelineTried = true;
  s_grafik.depthSampling = SDL_GPUTextureSupportsFormat(
      s_gpu.device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D,
      SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
  if (!s_grafik.depthSampling) {
    Thandor_Log("Jdnr Grafik: das Geraet kann die Tiefe nicht lesen - Grafik Ultra Resolve bleibt aus");
    return false;
  }
  SDL_GPUSamplerCreateInfo linInfo;
  SDL_zero(linInfo);
  linInfo.min_filter = SDL_GPU_FILTER_LINEAR;
  linInfo.mag_filter = SDL_GPU_FILTER_LINEAR;
  linInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
  linInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  linInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  linInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  s_grafik.linearSampler = thandor::sdl3::CreateGpuSamplerLogged(s_gpu.device, &linInfo, "Jdnr Grafik linear");

  SDL_GPUShader *vertex = nullptr;
  SDL_GPUShader *fragment = nullptr;
  if (!thandor::sdl3::CreateGrafikResolveShaders(s_gpu.device, s_gpu.shaderFormat, &vertex, &fragment)) {
    Thandor_Log("Jdnr Grafik: keine Resolve-Shader - Grafik Ultra bleibt aus");
    return false;
  }
  SDL_GPUColorTargetDescription colorTarget;
  SDL_zero(colorTarget);
  colorTarget.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
  SDL_GPUGraphicsPipelineCreateInfo info;
  SDL_zero(info);
  info.vertex_shader = vertex;
  info.fragment_shader = fragment;
  info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
  info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
  info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
  info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
  info.target_info.color_target_descriptions = &colorTarget;
  info.target_info.num_color_targets = 1;
  s_grafik.resolve = thandor::sdl3::CreateGpuPipelineLogged(s_gpu.device, &info, "Jdnr Grafik Resolve");
  SDL_ReleaseGPUShader(s_gpu.device, vertex);
  SDL_ReleaseGPUShader(s_gpu.device, fragment);
  if (s_grafik.resolve == nullptr) {
    Thandor_Log("Jdnr Grafik: Resolve-Pipeline nicht angelegt (%s)", SDL_GetError());
    return false;
  }

  /* Bloom pipelines (optional: if they fail, resolve still works cleanly without bloom) */
  SDL_GPUShader *bloomVert = nullptr;
  SDL_GPUShader *bloomExt = nullptr;
  SDL_GPUShader *bloomBlur = nullptr;
  if (thandor::sdl3::CreateGrafikBloomShaders(s_gpu.device, s_gpu.shaderFormat, &bloomVert, &bloomExt, &bloomBlur)) {
    info.vertex_shader = bloomVert;
    info.fragment_shader = bloomExt;
    s_grafik.bloomExtract = thandor::sdl3::CreateGpuPipelineLogged(s_gpu.device, &info, "Jdnr Grafik Bloom Extract");
    info.fragment_shader = bloomBlur;
    s_grafik.bloomBlur = thandor::sdl3::CreateGpuPipelineLogged(s_gpu.device, &info, "Jdnr Grafik Bloom Blur");
    SDL_ReleaseGPUShader(s_gpu.device, bloomVert);
    SDL_ReleaseGPUShader(s_gpu.device, bloomExt);
    SDL_ReleaseGPUShader(s_gpu.device, bloomBlur);
  }
  Thandor_Log("Jdnr Grafik Ultra: bereit (%s, Bloom %s)",
              (s_gpu.shaderFormat == SDL_GPU_SHADERFORMAT_SPIRV) ? "Vulkan, SPIR-V" : "DirectX 12, DXBC aus D3DCompile",
              (s_grafik.bloomExtract != nullptr && s_grafik.bloomBlur != nullptr) ? "bereit" : "aus");
  return true;
}

/* The colour, depth and half-res bloom textures of factor x the frame target's size. */
bool EnsureGrafikTargets(int factor, bool needBloom) noexcept
{
  const Uint32 width = s_gpu.frameTargetWidth * static_cast<Uint32>(factor);
  const Uint32 height = s_gpu.frameTargetHeight * static_cast<Uint32>(factor);
  const Uint32 bloomW = std::max<Uint32>(1u, s_gpu.frameTargetWidth / 2u);
  const Uint32 bloomH = std::max<Uint32>(1u, s_gpu.frameTargetHeight / 2u);
  const bool baseOk = (s_grafik.color != nullptr) && (s_grafik.depth != nullptr) && (s_grafik.width == width) &&
                      (s_grafik.height == height);
  const bool bloomOk = !needBloom || ((s_grafik.bloomA != nullptr) && (s_grafik.bloomB != nullptr) &&
                                      (s_grafik.bloomWidth == bloomW) && (s_grafik.bloomHeight == bloomH));
  if (baseOk && bloomOk) {
    return true;
  }
  if (!baseOk) {
    ReleaseGrafikTargets();
    if ((width == 0) || (height == 0) || (width > kGrafikMaxTextureSize) || (height > kGrafikMaxTextureSize) ||
        ((s_grafik.failedWidth == width) && (s_grafik.failedHeight == height))) {
      return false;
    }
    s_grafik.color = CreateTexture(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
                                   SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, width, height,
                                   "Jdnr Grafik colour target");
    s_grafik.depth = CreateTexture(SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
                                   SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, width,
                                   height, "Jdnr Grafik depth target");
    if ((s_grafik.color == nullptr) || (s_grafik.depth == nullptr)) {
      Thandor_Log("Jdnr Grafik: Ziele %ux%u nicht angelegt (%s)", width, height, SDL_GetError());
      ReleaseGrafikTargets();
      s_grafik.failedWidth = width;
      s_grafik.failedHeight = height;
      return false;
    }
    s_grafik.width = width;
    s_grafik.height = height;
    s_grafik.factor = factor;
    Thandor_Log("Jdnr Grafik: Ziele %ux%u (Faktor %d)", width, height, factor);
  }
  if (needBloom && ((s_grafik.bloomA == nullptr) || (s_grafik.bloomB == nullptr) ||
                    (s_grafik.bloomWidth != bloomW) || (s_grafik.bloomHeight != bloomH))) {
    SDL_ReleaseGPUTexture(s_gpu.device, s_grafik.bloomA);
    SDL_ReleaseGPUTexture(s_gpu.device, s_grafik.bloomB);
    s_grafik.bloomA = CreateTexture(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
                                    SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, bloomW, bloomH,
                                    "Jdnr Grafik bloom A");
    s_grafik.bloomB = CreateTexture(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
                                    SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, bloomW, bloomH,
                                    "Jdnr Grafik bloom B");
    if ((s_grafik.bloomA != nullptr) && (s_grafik.bloomB != nullptr)) {
      s_grafik.bloomWidth = bloomW;
      s_grafik.bloomHeight = bloomH;
    }
    else {
      SDL_ReleaseGPUTexture(s_gpu.device, s_grafik.bloomA);
      SDL_ReleaseGPUTexture(s_gpu.device, s_grafik.bloomB);
      s_grafik.bloomA = nullptr;
      s_grafik.bloomB = nullptr;
      s_grafik.bloomWidth = 0;
      s_grafik.bloomHeight = 0;
    }
  }
  return true;
}

bool RecordGrafikScene(SDL_GPUCommandBuffer *&commands, const PendingScene &scene) noexcept
{
  int factor = 1;
  Sint32 flags = 0;
  if (!GrafikWanted(&factor, &flags)) {
    return false;
  }
  if (!scene.battlefield) {
    flags = 0; /* menus/room keep clean supersampling without battlefield outlines/SSAO/bloom/haze */
  }
  if (((factor <= 1) && (flags == 0)) || !EnsureGrafikPipeline()) {
    return false;
  }
  const bool wantBloom = ((flags & thandor::sdl3::kGrafikResolveFlagBloom) != 0) &&
                         (s_grafik.bloomExtract != nullptr) && (s_grafik.bloomBlur != nullptr) &&
                         (s_grafik.linearSampler != nullptr);
  bool targets = EnsureGrafikTargets(factor, wantBloom);
  if (!targets && (factor > 2)) {
    factor = 2; /* 3x too large for VRAM: step down to 2x */
    targets = EnsureGrafikTargets(factor, wantBloom);
  }
  if (!targets && (factor > 1)) {
    factor = 1; /* no room for SSAA: still run post-process effects */
    targets = (flags != 0) && EnsureGrafikTargets(factor, wantBloom);
  }
  if (!targets) {
    return false;
  }
  const SDL_Rect clip = ScaledScissor(scene.clip, s_gpu.frameScale);
  if ((clip.w <= 0) || (clip.h <= 0)) {
    return true;
  }
  if (DescriptorBudgetExceeded(1)) {
    commands = SplitCommandBuffer(commands);
    if (commands == nullptr) {
      return true;
    }
  }
  SDL_GPUBlitInfo blit;
  SDL_zero(blit);
  blit.source.texture = s_gpu.frameTarget;
  blit.source.x = static_cast<Uint32>(clip.x);
  blit.source.y = static_cast<Uint32>(clip.y);
  blit.source.w = static_cast<Uint32>(clip.w);
  blit.source.h = static_cast<Uint32>(clip.h);
  blit.destination.texture = s_grafik.color;
  blit.destination.x = static_cast<Uint32>(clip.x * factor);
  blit.destination.y = static_cast<Uint32>(clip.y * factor);
  blit.destination.w = static_cast<Uint32>(clip.w * factor);
  blit.destination.h = static_cast<Uint32>(clip.h * factor);
  blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
  blit.filter = SDL_GPU_FILTER_NEAREST;
  SDL_BlitGPUTexture(commands, &blit);
  s_gpu.descriptorWrites++;
  /* (2) Draw 3D scene into high-res colour + depth targets */
  RecordSceneRuns(commands, s_grafik.color, true, scene.runs, true,
                  scene.filtered ? (scene.textureFilter ? 2 : 1) : 0, scene.mapEdge, s_grafik.depth, factor);
  if (commands == nullptr) {
    return true;
  }

  /* (3) Quarter/half-res multi-pass Bloom (extract + 2x separable 9-tap Gaussian blur) */
  const bool runBloom = wantBloom && (s_grafik.bloomA != nullptr) && (s_grafik.bloomB != nullptr);
  if (runBloom) {
    const float invSceneW = 1.0f / static_cast<float>(s_grafik.width);
    const float invSceneH = 1.0f / static_cast<float>(s_grafik.height);
    const float invBloomW = 1.0f / static_cast<float>(s_grafik.bloomWidth);
    const float invBloomH = 1.0f / static_cast<float>(s_grafik.bloomHeight);
    const float clipUvMinX = (static_cast<float>(clip.x * factor) + 1.0f) * invSceneW;
    const float clipUvMinY = (static_cast<float>(clip.y * factor) + 1.0f) * invSceneH;
    const float clipUvMaxX = (static_cast<float>((clip.x + clip.w) * factor) - 1.0f) * invSceneW;
    const float clipUvMaxY = (static_cast<float>((clip.y + clip.h) * factor) - 1.0f) * invSceneH;
    SDL_Rect bloomClip{clip.x / 2, clip.y / 2, std::max(1, (clip.w + 1) / 2), std::max(1, (clip.h + 1) / 2)};
    if (bloomClip.x + bloomClip.w > static_cast<int>(s_grafik.bloomWidth)) {
      bloomClip.w = static_cast<int>(s_grafik.bloomWidth) - bloomClip.x;
    }
    if (bloomClip.y + bloomClip.h > static_cast<int>(s_grafik.bloomHeight)) {
      bloomClip.h = static_cast<int>(s_grafik.bloomHeight) - bloomClip.y;
    }

    auto runBloomPass = [&](SDL_GPUTexture *dstTex, SDL_GPUGraphicsPipeline *pipe,
                            const SDL_GPUTextureSamplerBinding *binds, Uint32 bindCount, const void *uni,
                            Uint32 uniSize) {
      if (DescriptorBudgetExceeded(1)) {
        commands = SplitCommandBuffer(commands);
        if (commands == nullptr) return;
      }
      SDL_GPUColorTargetInfo ct;
      SDL_zero(ct);
      ct.texture = dstTex;
      ct.load_op = SDL_GPU_LOADOP_CLEAR;
      ct.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 0.0f};
      ct.store_op = SDL_GPU_STOREOP_STORE;
      SDL_GPURenderPass *bp = SDL_BeginGPURenderPass(commands, &ct, 1, nullptr);
      if (bp == nullptr) return;
      SDL_BindGPUGraphicsPipeline(bp, pipe);
      SDL_SetGPUScissor(bp, &bloomClip);
      SDL_BindGPUFragmentSamplers(bp, 0, binds, bindCount);
      SDL_PushGPUFragmentUniformData(commands, 0, uni, uniSize);
      SDL_DrawGPUPrimitives(bp, 3, 1, 0, 0);
      SDL_EndGPURenderPass(bp);
      s_gpu.descriptorWrites++;
    };

    const thandor::sdl3::GrafikBloomExtractUniforms extU{
        invBloomW, invBloomH, invSceneW, invSceneH, clipUvMinX, clipUvMinY, clipUvMaxX, clipUvMaxY};
    const SDL_GPUTextureSamplerBinding extBinds[2] = {
        {s_grafik.color, s_grafik.linearSampler}, {s_grafik.depth, s_gpu.sampler}};
    runBloomPass(s_grafik.bloomA, s_grafik.bloomExtract, extBinds, 2, &extU, sizeof extU);

    if (commands != nullptr) {
      const float bloomUvMinX = (static_cast<float>(bloomClip.x) + 0.5f) * invBloomW;
      const float bloomUvMinY = (static_cast<float>(bloomClip.y) + 0.5f) * invBloomH;
      const float bloomUvMaxX = (static_cast<float>(bloomClip.x + bloomClip.w) - 0.5f) * invBloomW;
      const float bloomUvMaxY = (static_cast<float>(bloomClip.y + bloomClip.h) - 0.5f) * invBloomH;
      const thandor::sdl3::GrafikBloomBlurUniforms blurH1{
          invBloomW * 1.15f, 0.0f, invBloomW, invBloomH, bloomUvMinX, bloomUvMinY, bloomUvMaxX, bloomUvMaxY};
      const thandor::sdl3::GrafikBloomBlurUniforms blurV1{
          0.0f, invBloomH * 1.15f, invBloomW, invBloomH, bloomUvMinX, bloomUvMinY, bloomUvMaxX, bloomUvMaxY};
      const thandor::sdl3::GrafikBloomBlurUniforms blurH2{
          invBloomW * 2.35f, 0.0f, invBloomW, invBloomH, bloomUvMinX, bloomUvMinY, bloomUvMaxX, bloomUvMaxY};
      const thandor::sdl3::GrafikBloomBlurUniforms blurV2{
          0.0f, invBloomH * 2.35f, invBloomW, invBloomH, bloomUvMinX, bloomUvMinY, bloomUvMaxX, bloomUvMaxY};
      const SDL_GPUTextureSamplerBinding bindA{s_grafik.bloomA, s_grafik.linearSampler};
      const SDL_GPUTextureSamplerBinding bindB{s_grafik.bloomB, s_grafik.linearSampler};
      runBloomPass(s_grafik.bloomB, s_grafik.bloomBlur, &bindA, 1, &blurH1, sizeof blurH1);
      if (commands != nullptr) runBloomPass(s_grafik.bloomA, s_grafik.bloomBlur, &bindB, 1, &blurV1, sizeof blurV1);
      if (commands != nullptr) runBloomPass(s_grafik.bloomB, s_grafik.bloomBlur, &bindA, 1, &blurH2, sizeof blurH2);
      if (commands != nullptr) runBloomPass(s_grafik.bloomA, s_grafik.bloomBlur, &bindB, 1, &blurV2, sizeof blurV2);
    }
    if (commands == nullptr) {
      return true;
    }
  }
  else {
    flags &= ~thandor::sdl3::kGrafikResolveFlagBloom;
  }

  /* (4) Resolve pass into frameTarget: SSAA + Konturen 2.0 + SSAO + Bloom composite + Atmosphaere */
  if (DescriptorBudgetExceeded(1)) {
    commands = SplitCommandBuffer(commands);
    if (commands == nullptr) {
      return true;
    }
  }
  SDL_GPUColorTargetInfo colorTarget;
  SDL_zero(colorTarget);
  colorTarget.texture = s_gpu.frameTarget;
  colorTarget.load_op = SDL_GPU_LOADOP_LOAD;
  colorTarget.store_op = SDL_GPU_STOREOP_STORE;
  SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &colorTarget, 1, nullptr);
  if (pass == nullptr) {
    return true;
  }
  SDL_BindGPUGraphicsPipeline(pass, s_grafik.resolve);
  SDL_SetGPUScissor(pass, &clip);
  SDL_GPUSampler *bloomSampler = (s_grafik.linearSampler != nullptr) ? s_grafik.linearSampler : s_gpu.sampler;
  const SDL_GPUTextureSamplerBinding bindings[3] = {
      {s_grafik.color, s_gpu.sampler},
      {s_grafik.depth, s_gpu.sampler},
      {runBloom ? s_grafik.bloomA : s_grafik.color, bloomSampler}};
  SDL_BindGPUFragmentSamplers(pass, 0, bindings, 3);
  const float resScale = std::clamp(static_cast<float>(s_gpu.frameTargetHeight) / 1080.0f, 0.6f, 2.2f);
  const thandor::sdl3::GrafikResolveUniforms uniforms{
      factor,
      2 * factor, /* ~2 logical pixels contour width */
      flags,
      0,
      clip.x * factor,
      clip.y * factor,
      (clip.x + clip.w) * factor - 1,
      (clip.y + clip.h) * factor - 1,
      1.0f / static_cast<float>(s_grafik.width),
      1.0f / static_cast<float>(s_grafik.height),
      runBloom ? 0.42f : 0.0f, /* bloomStrength */
      0.95f,                   /* shadowStrength (Contact AO + Sun Cast Shadows) */
      0.08f,                   /* fogStrength (subtle dark dusk horizon depth) */
      0.12f,                   /* vibrance (luminance-preserving) */
      0.18f,                   /* rimStrength (subtle live-sun rim) */
      resScale,
      scene.sunDir[0],
      scene.sunDir[1],
      0.0f,
      0.0f};
  SDL_PushGPUFragmentUniformData(commands, 0, &uniforms, sizeof uniforms);
  SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
  SDL_EndGPURenderPass(pass);
  s_gpu.descriptorWrites++;
  return true;
}

/* Records a scene into the frame target: its uploads, then its runs over the 2D content drawn so far. A scene
   whose depth target does not fit the frame target (a display mode switch in between) only uploads. commands may
   be replaced (see RecordSceneRuns). */
void RecordPendingScene(SDL_GPUCommandBuffer *&commands, const PendingScene &scene, bool draw) noexcept
{
  if (!RecordSceneUploads(commands, scene.vertices, scene.staging, scene.uploads)) {
    if (!s_gpu.renderFailureLogged) {
      Thandor_Log("SDL_GPU renderer: drawing a scene failed (%s)", SDL_GetError());
      s_gpu.renderFailureLogged = true;
    }
    if (!scene.uploads.empty()) {
      ForgetAtlasContent();
    }
    return;
  }
  if (draw && !scene.vertices.empty() && (s_gpu.depthTarget != nullptr) &&
      (s_gpu.targetWidth == s_gpu.frameTargetWidth) && (s_gpu.targetHeight == s_gpu.frameTargetHeight) &&
      !RecordGrafikScene(commands, scene)) {
    RecordSceneRuns(commands, s_gpu.frameTarget, true, scene.runs, true,
                    scene.filtered ? (scene.textureFilter ? 2 : 1) : 0, scene.mapEdge);
  }
}

/* Every 10 s: the GPU frame's averages per frame. */
void LogFrameStatistics() noexcept
{
  FrameTimes &times = s_gpu.frameTimes;
  const uint64_t now = SDL_GetPerformanceCounter();
  if (times.start == 0) {
    times.start = now;
    return;
  }
  const double elapsedMs = TicksToMs(now - times.start);
  if ((elapsedMs < 10000.0) || (times.frames == 0)) {
    return;
  }
  const double frames = times.frames;
  Thandor_Log("SDL_GPU frame (%s): %u frames in %.1f s (%.2f ms apart, %u without swapchain), per frame: flush "
              "%.2f ms, %.0f draw-list items, %.0f quads, %.0f batches, %.0f 2D draw calls, %.1f image regions",
              SDL_GetGPUDeviceDriver(s_gpu.device), times.frames, elapsedMs / 1000.0, elapsedMs / frames,
              times.minimizedFrames, TicksToMs(times.flush) / frames, static_cast<double>(times.items) / frames,
              static_cast<double>(times.quads) / frames, static_cast<double>(times.batches) / frames,
              static_cast<double>(times.drawCalls) / frames, static_cast<double>(times.imageRegions) / frames);
  times = FrameTimes{};
  times.start = now;
}

/* Recycles the frame's scenes and starts the next draw-list frame. */
void EndGpuFrame() noexcept
{
  for (PendingScene &scene : s_gpu.pendingScenes) {
    scene.vertices.clear();
    scene.runs.clear();
    scene.staging.clear();
    scene.uploads.clear();
    if (s_gpu.scenePool.size() < 4) {
      s_gpu.scenePool.push_back(std::move(scene));
    }
  }
  s_gpu.pendingScenes.clear();
  s_gpu.spriteRegions.clear();
  Draw2D_BeginFrame();
}

/* Ends a frame that is not drawn (no frame target, no command buffer): the UI cache and the 3D atlas drop what was
   staged for them (converted again on the next use). */
void DropGpuFrame() noexcept
{
  GpuUiTextures_DropUploads();
  for (const PendingScene &scene : s_gpu.pendingScenes) {
    if (!scene.uploads.empty()) {
      ForgetAtlasContent();
      break;
    }
  }
  EndGpuFrame();
  GpuUiTextures_ReleaseRetired();
}

/* Starts the 2D drawing of the GPU frame: the UI texture cache and the 2D pipelines on the device, the draw list
   recording (backend GPU_RECORD, or COMPARE: software drawing as well). False (logged, nothing left behind) when a
   part fails. */
bool StartGpuFrame(Draw2DBackend backend) noexcept
{
  if (!GpuUiTextures_Init(s_gpu.device)) {
    Thandor_Log("SDL_GPU: UI texture cache failed (%s)", SDL_GetError());
    return false;
  }
  if (!GpuUi2D_Init(s_gpu.device, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM)) {
    GpuUiTextures_Shutdown(s_gpu.device);
    return false;
  }
  g_Draw2DSpriteRecorded = RecordSpriteRegion;
  Draw2D_SetBackend(backend);
  return true;
}

/* Puts the 2D drawing back on the software blits (before the device goes). */
void StopGpuFrame() noexcept
{
  if (Draw2D_GetBackend() != DRAW2D_BACKEND_SOFTWARE) {
    Draw2D_SetBackend(DRAW2D_BACKEND_SOFTWARE);
  }
  g_Draw2DSpriteRecorded = nullptr;
  if (s_gpu.device != nullptr) {
    GpuUi2D_Shutdown(s_gpu.device);
    GpuUiTextures_Shutdown(s_gpu.device);
  }
}

/* --- device --------------------------------------------------------------------------------------------- */

/* SDL's driver name and the shader format of a GPU renderer. */
const char *DriverName(uint32_t renderer) noexcept
{
  return (renderer == PERSISTENT_RENDERER_VULKAN) ? "vulkan" : "direct3d12";
}

SDL_GPUShaderFormat ShaderFormatOf(uint32_t renderer) noexcept
{
  return (renderer == PERSISTENT_RENDERER_VULKAN) ? SDL_GPU_SHADERFORMAT_SPIRV : SDL_GPU_SHADERFORMAT_DXBC;
}

/* Device creation properties for a GPU renderer (the caller destroys them). */
SDL_PropertiesID DeviceProperties(uint32_t renderer) noexcept
{
  const SDL_PropertiesID properties = SDL_CreateProperties();
  SDL_SetStringProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, DriverName(renderer));
  SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN,
                         ShaderFormatOf(renderer) == SDL_GPU_SHADERFORMAT_SPIRV);
  SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXBC_BOOLEAN,
                         ShaderFormatOf(renderer) == SDL_GPU_SHADERFORMAT_DXBC);
  SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, false);
  return properties;
}

void ReleaseDevice() noexcept
{
  if (s_gpu.device == nullptr) {
    return;
  }
  /* nothing may still use the textures and buffers released below */
  SDL_WaitForGPUIdle(s_gpu.device);
  StopGpuFrame();
  for (SDL_GPUGraphicsPipeline *&pipeline : s_gpu.pipelines) {
    SDL_ReleaseGPUGraphicsPipeline(s_gpu.device, pipeline);
    pipeline = nullptr;
  }
  for (SDL_GPUGraphicsPipeline *&pipeline : s_gpu.filterPipelines) {
    SDL_ReleaseGPUGraphicsPipeline(s_gpu.device, pipeline);
    pipeline = nullptr;
  }
  /* Jdnr Grafik */
  ReleaseGrafikTargets();
  SDL_ReleaseGPUGraphicsPipeline(s_gpu.device, s_grafik.resolve);
  SDL_ReleaseGPUGraphicsPipeline(s_gpu.device, s_grafik.bloomExtract);
  SDL_ReleaseGPUGraphicsPipeline(s_gpu.device, s_grafik.bloomBlur);
  SDL_ReleaseGPUSampler(s_gpu.device, s_grafik.linearSampler);
  s_grafik = GrafikState{};
  SDL_ReleaseGPUSampler(s_gpu.device, s_gpu.sampler);
  SDL_ReleaseGPUTexture(s_gpu.device, s_gpu.atlas);
  SDL_ReleaseGPUTexture(s_gpu.device, s_gpu.depthTarget);
  SDL_ReleaseGPUTexture(s_gpu.device, s_gpu.frameTexture);
  SDL_ReleaseGPUBuffer(s_gpu.device, s_gpu.vertexBuffer);
  SDL_ReleaseGPUTransferBuffer(s_gpu.device, s_gpu.uploadBuffer);
  SDL_ReleaseGPUTransferBuffer(s_gpu.device, s_gpu.frameUpload);
  SDL_ReleaseGPUTexture(s_gpu.device, s_gpu.frameTarget);
  SDL_ReleaseGPUTexture(s_gpu.device, s_gpu.presentTarget);
  SDL_ReleaseGPUTransferBuffer(s_gpu.device, s_gpu.captureDownload);
  for (SDL_GPUFence *fence : s_gpu.frameFences) {
    if (fence != nullptr) {
      SDL_ReleaseGPUFence(s_gpu.device, fence);
    }
  }
  if ((s_gpu.window != nullptr) && s_gpu.windowClaimed) {
    SDL_ReleaseWindowFromGPUDevice(s_gpu.device, s_gpu.window);
  }
  SDL_DestroyGPUDevice(s_gpu.device);
  s_gpu = GpuState{};
}

/* The swapchain's present mode. VSync on (s_vsync): vsync, and the swapchain texture is acquired waiting, so the
   frame loop is paced by the display. VSync off: mailbox (no tearing, never waits) where the driver has it, else
   immediate, else vsync; the swapchain texture is then acquired without waiting (unless a frame limit is set), so a
   frame is dropped rather than the game held up. Applied at every window claim and by SetGpuVsync. */
void ChoosePresentMode() noexcept
{
  SDL_GPUPresentMode presentMode = SDL_GPU_PRESENTMODE_VSYNC;
  if (!s_vsync) {
    if (SDL_WindowSupportsGPUPresentMode(s_gpu.device, s_gpu.window, SDL_GPU_PRESENTMODE_MAILBOX)) {
      presentMode = SDL_GPU_PRESENTMODE_MAILBOX;
    }
    else if (SDL_WindowSupportsGPUPresentMode(s_gpu.device, s_gpu.window, SDL_GPU_PRESENTMODE_IMMEDIATE)) {
      presentMode = SDL_GPU_PRESENTMODE_IMMEDIATE;
    }
  }
  if (!SDL_SetGPUSwapchainParameters(s_gpu.device, s_gpu.window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, presentMode)) {
    Thandor_Log("SDL_GPU: swapchain parameters not set (%s)", SDL_GetError());
    return;
  }
  static const char *const kPresentModeNames[] = {"vsync", "immediate", "mailbox"};
  const auto modeIndex = static_cast<size_t>(presentMode);
  Thandor_Log("SDL_GPU: present mode %s (vsync %s)",
              (modeIndex < SDL_arraysize(kPresentModeNames)) ? kPresentModeNames[modeIndex] : "?",
              s_vsync ? "on" : "off");
}

/* True when the device really holds the window's swapchain: SDL_GetGPUSwapchainTextureFormat fails only for an
   unclaimed window (see GpuState::windowClaimed). */
bool WindowHasSwapchain() noexcept
{
  return SDL_GetGPUSwapchainTextureFormat(s_gpu.device, s_gpu.window) != SDL_GPU_TEXTUREFORMAT_INVALID;
}

/* Claims s_gpu.window for the device's swapchain. False when SDL refuses (error set). True when SDL accepts it;
   s_gpu.windowClaimed then says whether the swapchain exists (else the claim is repeated after a restore). */
bool ClaimWindow() noexcept
{
  if (!SDL_ClaimWindowForGPUDevice(s_gpu.device, s_gpu.window)) {
    return false;
  }
  s_gpu.windowClaimed = WindowHasSwapchain();
  if (s_gpu.windowClaimed) {
    ChoosePresentMode();
  }
  return true;
}

constexpr uint32_t kClaimRetryFrames = 120;

/* Claims a window that is still unclaimed (minimized at the start) once it is no longer minimized: right after a
   window event (GpuWindowChanged), else every kClaimRetryFrames frames as a fallback. A minimized window is never
   claimed: SDL would only create and drop a surface again. */
void RetryWindowClaim() noexcept
{
  if (s_gpu.windowClaimed) {
    return;
  }
  s_gpu.claimWaitFrames++;
  if (!s_gpu.claimRetry && (s_gpu.claimWaitFrames < kClaimRetryFrames)) {
    return;
  }
  s_gpu.claimRetry = false;
  s_gpu.claimWaitFrames = 0;
  int width = 0;
  int height = 0;
  if (((SDL_GetWindowFlags(s_gpu.window) & SDL_WINDOW_MINIMIZED) != 0) ||
      !SDL_GetWindowSizeInPixels(s_gpu.window, &width, &height) || (width <= 0) || (height <= 0)) {
    return;
  }
  if (!ClaimWindow()) {
    Thandor_Log("SDL_GPU: window claim failed (%s)", SDL_GetError());
    return;
  }
  Thandor_Log("SDL_GPU: window %dx%d claimed for the swapchain%s", width, height,
              s_gpu.windowClaimed ? "" : ", still without a swapchain (retried later)");
}

constexpr uint32_t kSizeMismatchFrames = 30;

/* SDL recreates a claimed window's swapchain on its own pixel size events (fullscreen and size switches). A
   swapchain made while the window was minimized can keep a wrong size without such an event (Direct3D 12: 8x8
   after the restore). When the last swapchain texture differs from the window for kSizeMismatchFrames frames in a
   row, the window is released and claimed again (once per window size, so a backend whose swapchain legitimately
   differs is not recreated over and over). Runs before the acquire: no swapchain texture is pending then. */
void CheckSwapchainSize() noexcept
{
  int width = 0;
  int height = 0;
  if (!s_gpu.windowClaimed || (s_gpu.swapchainWidth == 0) ||
      ((SDL_GetWindowFlags(s_gpu.window) & SDL_WINDOW_MINIMIZED) != 0) ||
      !SDL_GetWindowSizeInPixels(s_gpu.window, &width, &height) || (width <= 0) || (height <= 0) ||
      ((static_cast<Uint32>(width) == s_gpu.swapchainWidth) && (static_cast<Uint32>(height) == s_gpu.swapchainHeight)) ||
      ((width == s_gpu.recreatedForWidth) && (height == s_gpu.recreatedForHeight))) {
    s_gpu.sizeMismatchFrames = 0;
    return;
  }
  if (++s_gpu.sizeMismatchFrames < kSizeMismatchFrames) {
    return;
  }
  s_gpu.sizeMismatchFrames = 0;
  s_gpu.recreatedForWidth = width;
  s_gpu.recreatedForHeight = height;
  Thandor_Log("SDL_GPU: swapchain %ux%u does not follow the window %dx%d, window claimed again", s_gpu.swapchainWidth,
              s_gpu.swapchainHeight, width, height);
  SDL_ReleaseWindowFromGPUDevice(s_gpu.device, s_gpu.window);
  s_gpu.windowClaimed = false;
  if (!ClaimWindow()) {
    Thandor_Log("SDL_GPU: window claim failed (%s)", SDL_GetError());
  }
}

/* The swapchain texture for this frame's command buffer, nullptr when there is none: an unclaimed window (minimized
   at the start), a minimized window, or a frame the non-waiting acquire (VSync off, no frame limit) drops (mailbox,
   all images in flight). With VSync on or a frame limit the acquire waits for a free swapchain image instead.
   None of these is an error; the frame is drawn and submitted without the present. */
SDL_GPUTexture *AcquireSwapchain(SDL_GPUCommandBuffer *commands, Uint32 *width, Uint32 *height) noexcept
{
  RetryWindowClaim();
  CheckSwapchainSize();
  SDL_GPUTexture *swapchain = nullptr;
  if (s_gpu.windowClaimed &&
      !((s_vsync || s_frameLimited) ? SDL_WaitAndAcquireGPUSwapchainTexture(commands, s_gpu.window, &swapchain, width, height)
                : SDL_AcquireGPUSwapchainTexture(commands, s_gpu.window, &swapchain, width, height))) {
    thandor::sdl3::LogGpuFailure("swapchain texture acquire");
    if (!s_gpu.presentFailureLogged) {
      Thandor_Log("SDL_GPU: no swapchain texture (%s)", SDL_GetError());
      s_gpu.presentFailureLogged = true;
    }
    swapchain = nullptr;
  }
  if (swapchain == nullptr) {
    s_gpu.framesWithoutSwapchain++;
    return nullptr;
  }
  /* a dropped mailbox frame is no news; a minimized or unclaimed stretch is */
  if ((s_gpu.framesWithoutSwapchain >= 30) || s_gpu.presentFailureLogged) {
    Thandor_Log("SDL_GPU: swapchain texture %ux%u acquired again after %u frames without", *width, *height,
                s_gpu.framesWithoutSwapchain);
  }
  else if ((*width != s_gpu.swapchainWidth) || (*height != s_gpu.swapchainHeight)) {
    Thandor_Log("SDL_GPU: swapchain %ux%u", *width, *height);
  }
  s_gpu.swapchainWidth = *width;
  s_gpu.swapchainHeight = *height;
  s_gpu.framesWithoutSwapchain = 0;
  s_gpu.presentFailureLogged = false;
  return swapchain;
}

/* The framebuffer texture in the framebuffer's size, B8G8R8A8 (the XRGB8888 framebuffer's bit layout). */
bool EnsureFrameTexture(Uint32 width, Uint32 height) noexcept
{
  constexpr SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
  if ((s_gpu.frameTexture != nullptr) && (s_gpu.frameWidth == width) && (s_gpu.frameHeight == height) &&
      (s_gpu.frameFormat == format)) {
    return true;
  }
  SDL_ReleaseGPUTexture(s_gpu.device, s_gpu.frameTexture);
  s_gpu.frameTexture = CreateTexture(format, SDL_GPU_TEXTUREUSAGE_SAMPLER, width, height, "software frame");
  s_gpu.frameFormat = format;
  s_gpu.frameWidth = width;
  s_gpu.frameHeight = height;
  return s_gpu.frameTexture != nullptr;
}

} // namespace

namespace thandor::sdl3 {

bool GpuRendererSupported(uint32_t renderer) noexcept
{
#ifndef THANDOR_GPU_SHADERS_SPIRV
  if (renderer == PERSISTENT_RENDERER_VULKAN) {
    return false; /* built without dxc: no SPIR-V shaders */
  }
#endif
  const SDL_PropertiesID properties = DeviceProperties(renderer);
  const bool supported = SDL_GPUSupportsProperties(properties);
  SDL_DestroyProperties(properties);
  return supported;
}

bool StartGpuDevice(uint32_t renderer, SDL_Window *window, bool compare) noexcept
{
  ReleaseDevice();
  thandor::sdl3::LogGpuAdapters();
  thandor::sdl3::LogAddressSpace("before the GPU device");
  const SDL_PropertiesID properties = DeviceProperties(renderer);
  s_gpu.device = SDL_CreateGPUDeviceWithProperties(properties);
  SDL_DestroyProperties(properties);
  if (s_gpu.device == nullptr) {
    Thandor_Log("SDL_GPU: no %s device (%s)", DriverName(renderer), SDL_GetError());
    thandor::sdl3::LogAddressSpaceDetail("after the failed GPU device");
    return false;
  }
  Thandor_Log("SDL_GPU: %s device created, driver %s", DriverName(renderer), SDL_GetGPUDeviceDriver(s_gpu.device));
  s_gpu.splitCommandBuffers = (SDL_strcmp(SDL_GetGPUDeviceDriver(s_gpu.device), "direct3d12") == 0);
  thandor::sdl3::LogAddressSpaceDetail("after the GPU device");
  s_gpu.shaderFormat = ShaderFormatOf(renderer);
  s_gpu.window = window;
  if (!ClaimWindow()) {
    Thandor_Log("SDL_GPU: %s cannot present to the window (%s)", DriverName(renderer), SDL_GetError());
    s_gpu.window = nullptr;
    ReleaseDevice();
    return false;
  }
  if (!s_gpu.windowClaimed) {
    Thandor_Log("SDL_GPU: %s has no swapchain for the minimized window yet, claimed again when it is restored",
                DriverName(renderer));
  }
  thandor::sdl3::LogAddressSpaceDetail("after the window claim");
  SDL_GPUSamplerCreateInfo samplerInfo;
  SDL_zero(samplerInfo);
  samplerInfo.min_filter = SDL_GPU_FILTER_NEAREST;
  samplerInfo.mag_filter = SDL_GPU_FILTER_NEAREST;
  samplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
  samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  s_gpu.sampler = thandor::sdl3::CreateGpuSamplerLogged(s_gpu.device, &samplerInfo, "3D scene");
  /* the smaller levels are filled and read by the texture filter of Jdnr Grafik only */
  s_gpu.atlas = CreateTexture(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER, kAtlasSize,
                              kAtlasSize, "texture atlas", kAtlasLevels);
  if ((s_gpu.sampler == nullptr) || (s_gpu.atlas == nullptr) || !CreatePipelines()) {
    Thandor_Log("SDL_GPU: %s setup failed (%s)", DriverName(renderer), SDL_GetError());
    ReleaseDevice();
    return false;
  }
  /* GPU_MODE_ON draws the whole frame on the GPU (the 2D draw list records the UI); compare mode draws it in
     software as well and shows the software picture */
  thandor::sdl3::LogAddressSpaceDetail("after the 3D pipelines");
  if (!StartGpuFrame(compare ? DRAW2D_BACKEND_COMPARE : DRAW2D_BACKEND_GPU_RECORD)) {
    Thandor_Log("SDL_GPU: %s 2D setup failed", DriverName(renderer));
    ReleaseDevice();
    return false;
  }
  s_gpu.mode = compare ? GPU_MODE_COMPARE : GPU_MODE_ON;
  s_gpu.rasterization = ChooseRasterization(compare);
#ifdef THANDOR_DEV_TOOLS
  if (const char *interval = SDL_getenv("OPEN_THANDOR_GPU_COMPARE_MS")) {
    s_gpu.compareIntervalMs = static_cast<uint32_t>(std::max(1, SDL_atoi(interval)));
  }
  s_gpu.lastCompareTick = Thandor_TickCount();
#endif
  g_GraphicsSetViewportAndClearDepth = GpuRenderer_SetViewportAndClearDepth;
  g_GraphicsDrawPrimitiveQueue = GpuRenderer_DrawPrimitiveQueue;
  g_GraphicsEndScene = GpuRenderer_EndScene;
  Thandor_Log("SDL_GPU renderer: %s (%s) on %s (%s shaders), presenting through SDL_GPU%s",
              (s_gpu.mode == GPU_MODE_COMPARE) ? "compare mode" : "primitive rasterization",
              RasterizationName(s_gpu.rasterization), SDL_GetGPUDeviceDriver(s_gpu.device),
              (s_gpu.shaderFormat == SDL_GPU_SHADERFORMAT_SPIRV) ? "SPIR-V" : "DXBC",
              (s_gpu.mode == GPU_MODE_COMPARE) ? " (software picture shown, shots\\gpucmp_*)" : "");
  return true;
}

void StopGpuDevice() noexcept
{
  GpuStartMarker_Clear(); /* a renderer that stops normally did start */
  if (s_gpu.device == nullptr) {
    return;
  }
  g_GraphicsSetViewportAndClearDepth = SoftwareRenderer_ClearViewport;
  g_GraphicsDrawPrimitiveQueue = SoftwareRenderer_DrawPrimitiveQueueBridge;
  g_GraphicsEndScene = SoftwareGraphicsDispatch_NoOp;
  ReleaseDevice();
}

void GpuWindowChanged() noexcept
{
  if ((s_gpu.device != nullptr) && !s_gpu.windowClaimed) {
    s_gpu.claimRetry = true;
  }
}

bool GpuDeviceRunning() noexcept
{
  return s_gpu.device != nullptr;
}

bool GpuDeviceFailed() noexcept
{
  /* a few frames in a row: one failed submit (a driver hiccup) is no reason to restart */
  constexpr uint32_t kDeviceFailureFrames = 10;
  return (s_gpu.device != nullptr) && (s_gpu.failedFrames >= kDeviceFailureFrames);
}

bool GpuFrameActive() noexcept
{
  return (s_gpu.device != nullptr) && (s_gpu.mode == GPU_MODE_ON);
}

void SetGpuUiScale(int scale) noexcept
{
  s_uiScale = std::clamp(scale, 1, kMaxGpuUiScale);
}

void SetGpuRasterizationExact(bool exact) noexcept
{
  if ((s_gpu.device == nullptr) || (s_gpu.mode != GPU_MODE_ON)) {
    return;
  }
  s_gpu.rasterization = exact ? GPU_RASTERIZATION_EXACT : GPU_RASTERIZATION_SMOOTH;
  Thandor_Log("SDL_GPU renderer: %s rasterization from the next scene on", RasterizationName(s_gpu.rasterization));
}

void SetGpuFrameLimited(bool limited) noexcept
{
  s_frameLimited = limited;
}

void SetGpuVsync(bool on) noexcept
{
  if (s_vsync == on) {
    return;
  }
  s_vsync = on;
  if ((s_gpu.device != nullptr) && s_gpu.windowClaimed) {
    ChoosePresentMode();
  }
}

bool PresentGpuFrame(const GpuCursorSprite *cursor) noexcept
{
  if ((s_gpu.device == nullptr) || (s_gpu.mode == GPU_MODE_OFF)) {
    return false; /* compare mode draws the frame target here too, but does not show it */
  }
  const uint64_t start = SDL_GetPerformanceCounter();
  Draw2D_EndFrame();
  uint32_t itemCount = 0;
  const Draw2DItem *items = Draw2D_FrameItems(&itemCount);
  if (!EnsureFrameTargets()) {
    DropGpuFrame();
    return false;
  }
  BuildUiBatches(items, itemCount);
  const size_t frameQuads = s_gpu.uiVertices.size() / 6;
  const size_t frameBatches = s_gpu.uiBatches.size();
  const int targetWidth = static_cast<int>(s_gpu.frameTargetWidth);
  const int targetHeight = static_cast<int>(s_gpu.frameTargetHeight);
  const int logicalWidth = targetWidth / s_gpu.frameScale;
  const int logicalHeight = targetHeight / s_gpu.frameScale;

  /* the cursor: its image is looked up before the uploads are recorded, its quad is the last batch (drawn at
     present, BlitSourceAlpha = DRAW2D_BLEND_SRC_ALPHA_SKIP0) */
  GpuUiTexRegion cursorRegion{nullptr, 0.0f, 0.0f, 0.0f, 0.0f, 0, 0};
  bool cursorQuad = false;
  if ((cursor != nullptr) && (cursor->asset != nullptr) && (cursor->asset->common.magic == ASSET_MAGIC_GFX) &&
      (cursor->subresource < cursor->asset->tableDescriptor.subresourceCount) &&
      GpuUiTextures_Lookup(cursor->asset, cursor->subresource, GPU_UI_TEX_ENTRY_PALETTE, &cursorRegion)) {
    const auto *entry = reinterpret_cast<const GraphicsTextureSourceEntry *>(
                            reinterpret_cast<const uint8_t *>(cursor->asset) +
                            cursor->asset->tableDescriptor.subresourceTableOffset) +
                        cursor->subresource;
    const int32_t cursorRect[4] = {cursor->drawX + entry->originX, cursor->drawY + entry->originY,
                                   cursor->drawX + entry->originX + cursorRegion.w,
                                   cursor->drawY + entry->originY + cursorRegion.h};
    const int32_t screen[4] = {0, 0, logicalWidth, logicalHeight};
    s_gpu.uiBatches.push_back(UiBatch{nullptr, 0, true, static_cast<uint32_t>(s_gpu.uiVertices.size()), 0, {}});
    AppendUiQuad(cursorRect, screen, &cursorRegion, ARGB8888_OPAQUE_WHITE,
                 (entry->paletteIndex != -1) ? GPU_UI_VERTEX_FLAG_PALETTED : 0u, GPU_UI_BLEND_SRC_ALPHA_SKIP0);
    cursorQuad = (s_gpu.uiBatches.size() == frameBatches + 2);
  }

  SDL_GPUCommandBuffer *commands = thandor::sdl3::AcquireGpuCommandBufferLogged(s_gpu.device, "frame");
  if (commands == nullptr) {
    if (!s_gpu.frameFailureLogged) {
      Thandor_Log("SDL_GPU: no command buffer for the frame (%s)", SDL_GetError());
      s_gpu.frameFailureLogged = true;
    }
    NoteFrameResult(true);
    DropGpuFrame();
    return false;
  }
  s_gpu.descriptorWrites = 0;
  /* copy passes first: the UI images converted since the last frame, the streamed image regions, the quads */
  GpuUiTextures_FlushUploads(commands);
  const bool uploaded =
      GpuUi2D_Upload(commands, s_gpu.uiVertices.data(), static_cast<uint32_t>(s_gpu.uiVertices.size()));
  if (!uploaded) {
    s_gpu.uiBatches.resize(frameBatches);
    for (UiBatch &batch : s_gpu.uiBatches) {
      batch.vertexCount = 0; /* the scenes are still drawn */
    }
    cursorQuad = false;
  }

  const SDL_Rect wholeTarget{0, 0, targetWidth, targetHeight};
  SDL_GPURenderPass *renderPass = nullptr;
  auto openPass = [&]() {
    if ((renderPass != nullptr) || (commands == nullptr)) {
      return;
    }
    SDL_GPUColorTargetInfo colorTarget;
    SDL_zero(colorTarget);
    colorTarget.texture = s_gpu.frameTarget;
    colorTarget.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 1.0f};
    /* persistent: what this frame does not draw stays from the frames before (intro movie, transition frames) */
    colorTarget.load_op = s_gpu.frameTargetFresh ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    colorTarget.store_op = SDL_GPU_STOREOP_STORE;
    s_gpu.frameTargetFresh = false;
    renderPass = SDL_BeginGPURenderPass(commands, &colorTarget, 1, nullptr);
  };
  auto closePass = [&]() {
    if (renderPass != nullptr) {
      SDL_EndGPURenderPass(renderPass);
      renderPass = nullptr;
    }
  };
  size_t nextScene = 0;
  uint64_t drawCalls = 0;
  for (size_t batchIndex = 0; batchIndex < frameBatches; batchIndex++) {
    const UiBatch &batch = s_gpu.uiBatches[batchIndex];
    if (batch.scene) {
      /* the 3D scene of this EXTERNAL_3D item: the next pending scene with its clip rectangle (scenes skipped on the
         way, e.g. one whose item was not recorded, only upload, so the 3D atlas stays consistent) */
      size_t match = nextScene;
      while ((match < s_gpu.pendingScenes.size()) && !SDL_RectsEqual(&s_gpu.pendingScenes[match].clip, &batch.clip)) {
        match++;
      }
      if (match == s_gpu.pendingScenes.size()) {
        continue;
      }
      closePass();
      if (s_gpu.frameTargetFresh) {
        openPass(); /* clears the new target first */
        closePass();
      }
      for (; (nextScene <= match) && (commands != nullptr); nextScene++) {
        RecordPendingScene(commands, s_gpu.pendingScenes[nextScene], nextScene == match);
      }
      if (commands == nullptr) {
        break;
      }
      continue;
    }
    if (batch.vertexCount == 0) {
      continue;
    }
    /* a batch binds a pipeline and its page: one descriptor write (kDescriptorWriteBudget) */
    if (DescriptorBudgetExceeded(1)) {
      closePass();
      commands = SplitCommandBuffer(commands);
      if (commands == nullptr) {
        break;
      }
    }
    openPass();
    if (renderPass == nullptr) {
      break;
    }
    GpuUi2D_Draw(renderPass, commands, batch.page, batch.firstVertex, batch.vertexCount, wholeTarget, batch.blend,
                 targetWidth, targetHeight);
    s_gpu.descriptorWrites++;
    drawCalls++;
  }
  if (s_gpu.frameTargetFresh) {
    openPass();
  }
  closePass();
  for (; (nextScene < s_gpu.pendingScenes.size()) && (commands != nullptr); nextScene++) {
    RecordPendingScene(commands, s_gpu.pendingScenes[nextScene], false);
  }
  /* the cursor pass and the blit: two more descriptor writes, on the command buffer that presents */
  if ((commands != nullptr) && DescriptorBudgetExceeded(2)) {
    commands = SplitCommandBuffer(commands);
  }
  if (commands == nullptr) {
    /* the frame parts recorded so far are submitted; this frame is not presented */
    if (!s_gpu.frameFailureLogged) {
      Thandor_Log("SDL_GPU: no command buffer for the rest of the frame (%s)", SDL_GetError());
      s_gpu.frameFailureLogged = true;
    }
    NoteFrameResult(true);
    EndGpuFrame();
    GpuUiTextures_ReleaseRetired();
    return false;
  }

  /* present: the frame target (with the cursor on a copy of it) letterboxed into the swapchain; without a
     swapchain texture (minimized window) the frame target is still drawn, so captures keep working */
  Uint32 swapchainWidth = 0;
  Uint32 swapchainHeight = 0;
  /* compare mode shows the software picture (PresentWithGpu): no swapchain texture here */
  SDL_GPUTexture *swapchain =
      (s_gpu.mode == GPU_MODE_ON) ? AcquireSwapchain(commands, &swapchainWidth, &swapchainHeight) : nullptr;
  if (swapchain != nullptr) {
    SDL_GPUTexture *shown = s_gpu.frameTarget;
    if (cursorQuad) {
      SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(commands);
      SDL_GPUTextureLocation source;
      SDL_zero(source);
      source.texture = s_gpu.frameTarget;
      SDL_GPUTextureLocation destination;
      SDL_zero(destination);
      destination.texture = s_gpu.presentTarget;
      SDL_CopyGPUTextureToTexture(copyPass, &source, &destination, s_gpu.frameTargetWidth, s_gpu.frameTargetHeight, 1,
                                  true);
      SDL_EndGPUCopyPass(copyPass);
      SDL_GPUColorTargetInfo colorTarget;
      SDL_zero(colorTarget);
      colorTarget.texture = s_gpu.presentTarget;
      colorTarget.load_op = SDL_GPU_LOADOP_LOAD;
      colorTarget.store_op = SDL_GPU_STOREOP_STORE;
      SDL_GPURenderPass *cursorPass = SDL_BeginGPURenderPass(commands, &colorTarget, 1, nullptr);
      if (cursorPass != nullptr) {
        const UiBatch &cursorBatch = s_gpu.uiBatches.back();
        GpuUi2D_Draw(cursorPass, commands, cursorBatch.page, cursorBatch.firstVertex, cursorBatch.vertexCount,
                     wholeTarget, cursorBatch.blend, targetWidth, targetHeight);
        SDL_EndGPURenderPass(cursorPass);
        shown = s_gpu.presentTarget;
      }
    }
    /* centred unscaled when the swapchain is the display mode (at UI scale N the frame target is N x the
       framebuffer, up to N - 1 pixels smaller than the mode), else letterboxed: the largest rectangle of the
       framebuffer's aspect, centred, black around it */
    const SDL_FRect box =
        PresentRect(static_cast<float>(swapchainWidth), static_cast<float>(swapchainHeight),
                    static_cast<float>(s_gpu.frameTargetWidth), static_cast<float>(s_gpu.frameTargetHeight),
                    s_gpu.frameScale);
    SDL_GPUBlitInfo blit;
    SDL_zero(blit);
    blit.source.texture = shown;
    blit.source.w = s_gpu.frameTargetWidth;
    blit.source.h = s_gpu.frameTargetHeight;
    blit.destination.texture = swapchain;
    blit.destination.x = static_cast<Uint32>(box.x);
    blit.destination.y = static_cast<Uint32>(box.y);
    blit.destination.w = std::max<Uint32>(1, static_cast<Uint32>(box.w));
    blit.destination.h = std::max<Uint32>(1, static_cast<Uint32>(box.h));
    blit.load_op = SDL_GPU_LOADOP_CLEAR;
    blit.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 1.0f};
    blit.filter = SDL_GPU_FILTER_LINEAR;
    SDL_BlitGPUTexture(commands, &blit);
  }
  const bool submitted = SubmitFrame(commands);
  if (!submitted) {
    thandor::sdl3::LogGpuFailure("SDL_SubmitGPUCommandBuffer frame");
  }
  else {
    thandor::sdl3::GpuNoteFrameSubmitted(swapchain != nullptr);
  }
  if (!submitted && !s_gpu.frameFailureLogged) {
    Thandor_Log("SDL_GPU: frame submit failed (%s)", SDL_GetError());
    s_gpu.frameFailureLogged = true;
  }

  FrameTimes &times = s_gpu.frameTimes;
  times.frames++;
  times.minimizedFrames += (swapchain == nullptr) ? 1 : 0;
  times.items += itemCount;
  times.quads += frameQuads;
  times.batches += frameBatches;
  times.drawCalls += drawCalls;
  thandor::sdl3::TrimTransferBuffer(s_gpu.device, s_gpu.uploadBuffer, s_gpu.uploadBufferBytes, s_gpu.uploadBufferUse,
                                    1u << 20);
  EndGpuFrame();
  /* the cache pages given up at the flush were still drawn from above: released now that the frame is submitted */
  GpuUiTextures_ReleaseRetired();
  times.flush += SDL_GetPerformanceCounter() - start;
  LogFrameStatistics();
  return submitted;
}

bool ReadGpuFrame(int x, int y, int width, int height, uint32_t *outArgb) noexcept
{
  /* x, y, width, height in logical pixels; the frame target holds N x N target pixels per logical pixel (UI scale
     N, step 9 WP8): the region is downloaded at N x and point-sampled back to logical size (the target pixel
     (N - 1) / 2 of each block: the centre one for odd N), so captures, autoshots and the compare mode keep the
     logical size at every scale */
  const int scale = s_gpu.frameScale;
  if ((s_gpu.device == nullptr) || (s_gpu.mode == GPU_MODE_OFF) || (s_gpu.frameTarget == nullptr) || (outArgb == nullptr) || (x < 0) || (y < 0) ||
      (width <= 0) || (height <= 0) || (static_cast<Uint32>((x + width) * scale) > s_gpu.frameTargetWidth) ||
      (static_cast<Uint32>((y + height) * scale) > s_gpu.frameTargetHeight)) {
    return false;
  }
  const int targetW = width * scale;
  const int targetH = height * scale;
  /* D3D12 wants 256-byte download rows */
  const Uint32 rowPixels =
      (static_cast<Uint32>(targetW) + kUploadPitchPixels - 1) / kUploadPitchPixels * kUploadPitchPixels;
  if (!EnsureTransferBuffer(s_gpu.captureDownload, s_gpu.captureDownloadBytes, SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
                            rowPixels * static_cast<Uint32>(targetH) * 4)) {
    return false;
  }
  SDL_GPUCommandBuffer *commands = thandor::sdl3::AcquireGpuCommandBufferLogged(s_gpu.device, "frame");
  if (commands == nullptr) {
    return false;
  }
  SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(commands);
  SDL_GPUTextureRegion source;
  SDL_zero(source);
  source.texture = s_gpu.frameTarget;
  source.x = static_cast<Uint32>(x * scale);
  source.y = static_cast<Uint32>(y * scale);
  source.w = static_cast<Uint32>(targetW);
  source.h = static_cast<Uint32>(targetH);
  source.d = 1;
  SDL_GPUTextureTransferInfo destination;
  SDL_zero(destination);
  destination.transfer_buffer = s_gpu.captureDownload;
  destination.pixels_per_row = rowPixels;
  destination.rows_per_layer = static_cast<Uint32>(targetH);
  SDL_DownloadFromGPUTexture(copyPass, &source, &destination);
  SDL_EndGPUCopyPass(copyPass);
  /* the frames submitted before draw first (one queue), so this is the last presented frame without the cursor */
  SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
  if (fence == nullptr) {
    return false;
  }
  SDL_WaitForGPUFences(s_gpu.device, true, &fence, 1);
  SDL_ReleaseGPUFence(s_gpu.device, fence);
  const auto *pixels =
      static_cast<const uint32_t *>(
          thandor::sdl3::MapGpuTransferBufferLogged(s_gpu.device, s_gpu.captureDownload, false, "frame capture"));
  if (pixels == nullptr) {
    return false;
  }
  /* B8G8R8A8 in memory is 0xAARRGGBB, the framebuffer's layout; the alpha byte is forced as the CPU capture does */
  const int sample = (scale - 1) / 2;
  for (int row = 0; row < height; row++) {
    const uint32_t *sourceRow = pixels + static_cast<size_t>(row * scale + sample) * rowPixels + sample;
    uint32_t *destinationRow = outArgb + static_cast<size_t>(row) * static_cast<size_t>(width);
    for (int column = 0; column < width; column++) {
      destinationRow[column] = sourceRow[static_cast<size_t>(column) * scale] | ARGB8888_ALPHA_MASK;
    }
  }
#ifdef THANDOR_DEV_TOOLS
  /* OPEN_THANDOR_GPU_NATIVE_SHOTS=1 (developer tools): a whole-frame capture at a UI scale N > 1 also writes the
     frame at its full resolution, shots\gpunative_NNNN.bmp, to check the scaled UI and 3D view by eye */
  if ((scale > 1) && (x == 0) && (y == 0) && (width * scale == static_cast<int>(s_gpu.frameTargetWidth)) &&
      (height * scale == static_cast<int>(s_gpu.frameTargetHeight)) && (SDL_getenv("OPEN_THANDOR_GPU_NATIVE_SHOTS") != nullptr)) {
    static unsigned nativeShotNumber = 0;
    std::vector<uint32_t> native(static_cast<size_t>(targetW) * targetH);
    for (int row = 0; row < targetH; row++) {
      std::copy_n(pixels + static_cast<size_t>(row) * rowPixels, targetW, native.data() + static_cast<size_t>(row) * targetW);
    }
    CreateDirectoryA("shots", nullptr);
    char path[64];
    std::snprintf(path, sizeof path, "shots\\gpunative_%04u.bmp", nativeShotNumber++);
    WriteBmp(path, native.data(), targetW, targetH);
  }
#endif
  SDL_UnmapGPUTransferBuffer(s_gpu.device, s_gpu.captureDownload);
  return true;
}

void CompareGpuFrame() noexcept
{
  if ((s_gpu.device == nullptr) || (s_gpu.mode != GPU_MODE_COMPARE)) {
    return;
  }
#ifdef THANDOR_DEV_TOOLS
  /* the frame's 3D scene rectangles, before PresentGpuFrame ends the draw list */
  uint32_t itemCount = 0;
  const Draw2DItem *items = Draw2D_FrameItems(&itemCount);
  std::vector<SDL_Rect> scenes;
  for (uint32_t index = 0; index < itemCount; index++) {
    if (items[index].Op() == DRAW2D_OP_EXTERNAL_3D) {
      const int32_t *clip = items[index].clip;
      scenes.push_back(SDL_Rect{clip[0], clip[1], clip[2] - clip[0], clip[3] - clip[1]});
    }
  }
#endif
  PresentGpuFrame(nullptr);
#ifdef THANDOR_DEV_TOOLS
  const unsigned now = Thandor_TickCount();
  if (now - s_gpu.lastCompareTick < s_gpu.compareIntervalMs) {
    return;
  }
  /* logical size: ReadGpuFrame point-samples a UI scale N > 1 back to it */
  const int width = static_cast<int>(s_gpu.frameTargetWidth) / s_gpu.frameScale;
  const int height = static_cast<int>(s_gpu.frameTargetHeight) / s_gpu.frameScale;
  if ((width <= 0) || (height <= 0) || (static_cast<uint32_t>(width) != g_DisplayFramebufferAccess.width) ||
      (static_cast<uint32_t>(height) != g_DisplayFramebufferAccess.height) ||
      (g_DisplayFramebufferAccess.pixels == nullptr)) {
    return;
  }
  s_gpu.compareGpu.resize(static_cast<size_t>(width) * height);
  if (!ReadGpuFrame(0, 0, width, height, s_gpu.compareGpu.data())) {
    return;
  }
  s_gpu.lastCompareTick = now;
  s_gpu.compareScenes = std::move(scenes);
  ComparePictures(width, height);
#endif
}

bool PresentWithGpu(const std::byte *pixels, int pitchBytes, int width, int height) noexcept
{
  if ((s_gpu.device == nullptr) || (width <= 0) || (height <= 0)) {
    return false;
  }
  const auto frameWidth = static_cast<Uint32>(width);
  const auto frameHeight = static_cast<Uint32>(height);
  if (!EnsureFrameTexture(frameWidth, frameHeight)) {
    if (!s_gpu.presentFailureLogged) {
      Thandor_Log("SDL_GPU: frame texture %dx%d failed: %s", width, height, SDL_GetError());
      s_gpu.presentFailureLogged = true;
    }
    return false;
  }
  const Uint32 rowBytes = frameWidth * 4;
  if (!EnsureTransferBuffer(s_gpu.frameUpload, s_gpu.frameUploadBytes, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                            rowBytes * frameHeight)) {
    return false;
  }
  /* cycle: the previous frame's upload may still be in flight */
  auto *mapped = static_cast<std::byte *>(
      thandor::sdl3::MapGpuTransferBufferLogged(s_gpu.device, s_gpu.frameUpload, true, "software frame upload"));
  if (mapped == nullptr) {
    return false;
  }
  for (Uint32 row = 0; row < frameHeight; row++) {
    const std::byte *source = pixels + static_cast<size_t>(row) * static_cast<size_t>(pitchBytes);
    std::copy_n(source, rowBytes, mapped + static_cast<size_t>(row) * rowBytes);
  }
  SDL_UnmapGPUTransferBuffer(s_gpu.device, s_gpu.frameUpload);

  SDL_GPUCommandBuffer *commands = thandor::sdl3::AcquireGpuCommandBufferLogged(s_gpu.device, "frame");
  if (commands == nullptr) {
    NoteFrameResult(true);
    return false;
  }
  SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(commands);
  SDL_GPUTextureTransferInfo source;
  SDL_zero(source);
  source.transfer_buffer = s_gpu.frameUpload;
  source.pixels_per_row = frameWidth;
  source.rows_per_layer = frameHeight;
  SDL_GPUTextureRegion destination;
  SDL_zero(destination);
  destination.texture = s_gpu.frameTexture;
  destination.w = frameWidth;
  destination.h = frameHeight;
  destination.d = 1;
  SDL_UploadToGPUTexture(copyPass, &source, &destination, true);
  SDL_EndGPUCopyPass(copyPass);

  Uint32 swapchainWidth = 0;
  Uint32 swapchainHeight = 0;
  SDL_GPUTexture *swapchain = AcquireSwapchain(commands, &swapchainWidth, &swapchainHeight);
  if (swapchain != nullptr) {
    /* where the frame target would go (PresentRect for N x the framebuffer), else letterboxed */
    const SDL_FRect box = PresentRect(static_cast<float>(swapchainWidth), static_cast<float>(swapchainHeight),
                                      static_cast<float>(frameWidth * s_uiScale),
                                      static_cast<float>(frameHeight * s_uiScale), s_uiScale);
    SDL_GPUBlitInfo blit;
    SDL_zero(blit);
    blit.source.texture = s_gpu.frameTexture;
    blit.source.w = frameWidth;
    blit.source.h = frameHeight;
    blit.destination.texture = swapchain;
    blit.destination.x = static_cast<Uint32>(box.x);
    blit.destination.y = static_cast<Uint32>(box.y);
    blit.destination.w = std::max<Uint32>(1, static_cast<Uint32>(box.w));
    blit.destination.h = std::max<Uint32>(1, static_cast<Uint32>(box.h));
    blit.load_op = SDL_GPU_LOADOP_CLEAR;
    blit.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 1.0f};
    blit.filter = SDL_GPU_FILTER_LINEAR;
    SDL_BlitGPUTexture(commands, &blit);
  }
  const bool submitted = SubmitFrame(commands);
  if (!submitted) {
    thandor::sdl3::LogGpuFailure("SDL_SubmitGPUCommandBuffer software frame");
  }
  else {
    thandor::sdl3::GpuNoteFrameSubmitted(swapchain != nullptr);
  }
  return submitted;
}

} // namespace thandor::sdl3
