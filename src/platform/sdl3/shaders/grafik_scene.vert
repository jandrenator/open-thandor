#version 450
/* Open Thandor Jdnr, mod "grafik" (texturfilter, boden, wasser; as Open Thandor Rust draws its battle): the vertex
   shader of the 3D scenes' own pipelines. The same pass-through as primitives.hlsl VertexMain (the CPU has lit,
   projected, clipped and sorted the packets) with three more attributes. Compiled to SPIR-V for Vulkan by
   tools/grafik/compile_shaders.sh into compiled/gpu_shader_grafik_scene_spirv.h; Direct3D 12 compiles the same
   shaders from the HLSL text in gpu_grafik.cpp when they are first needed.

   Vertex input (gpu_renderer.cpp, GpuVertex):
     0 position  vec4   clip-space position times w
     1 texel     vec2   U/V in texels of the packet's texture, not wrapped
     2 colour    unorm4 the packet's ARGB diffuse colour as stored in memory (B, G, R, A)
     3 atlas     uvec4  the texture's origin in the atlas, its width mask (0xFFFF: untextured) and its height mask
                        (bits 0..11) with the flags (bit 12: weigh the texels by their alpha; 13: ground, the colour
                        comes from the terrain tile at the world position; 14: water, as 13 with two drifting layers;
                        15: ground without alpha, the packet's own texture is not read)
     4 bounds    vec4   the smallest and largest U and V of the packet's three corners (min U, min V, max U, max V)
     5 world     ivec4  terrain packets: the corner's world X, Y and (ground, "haenge") Z in 1/128 world units; w:
                        the X and Y of the ground's unit normal x 127 in the low and the high byte (0: level)
     6 tile      uvec4  terrain packets: the terrain tile's origin in the atlas and its width and height masks */
layout(location = 0) in vec4 inPosition;
layout(location = 1) in vec2 inTexel;
layout(location = 2) in vec4 inColorBgra;
layout(location = 3) in uvec4 inAtlas;
layout(location = 4) in vec4 inBounds;
layout(location = 5) in ivec4 inWorld;
layout(location = 6) in uvec4 inTile;

layout(location = 0) out vec2 outTexel;
layout(location = 1) out vec4 outColor;
layout(location = 2) flat out uvec4 outAtlas;
layout(location = 3) flat out vec4 outBounds;
layout(location = 4) out vec3 outWorld;
layout(location = 5) flat out uvec4 outTile;
layout(location = 6) out vec2 outSlope;

void main()
{
    gl_Position = inPosition;
    outTexel = inTexel;
    outColor = inColorBgra.zyxw;
    outAtlas = inAtlas;
    outBounds = inBounds;
    outWorld = vec3(inWorld.xyz) / 128.0;
    outTile = inTile;
    outSlope = vec2(float((inWorld.w << 24) >> 24), float(inWorld.w >> 8)) / 127.0;
}
