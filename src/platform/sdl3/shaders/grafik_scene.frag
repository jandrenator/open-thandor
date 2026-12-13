#version 450
/* Open Thandor Jdnr, mod "grafik" (texturfilter, boden, wasser; as Open Thandor Rust draws its battle): the fragment
   shader of the 3D scenes' own pipelines (see grafik_scene.vert).

   Texture filter. primitives.hlsl takes the nearest texel; this one filters (uFilter.x >= 1): bilinear between the
   four texels around the sample, between two mip levels of the atlas (the CPU makes four smaller levels of every
   texture, gpu_renderer.cpp QueueTextureLevels), and with several taps along the longer axis of the pixel's footprint
   where the surface is seen at a flat angle (anisotropic). The textures share one atlas, so the sampler cannot
   filter for us (it would blend in the neighbour textures): the texels are fetched one by one and wrapped by the
   texture's own size, in every level. A sample never leaves the packet's own texel bounds (less half a texel): the
   original's nearest texel never did, and many packets end exactly at the edge of their texture or of a picture
   inside it (the ground's soil rows, the models' 64 x 64 tiles), where a bilinear tap would otherwise pull in the
   opposite edge or the neighbour picture.

   Ground (flag 13). The original lays its soil picture on every triangle of the map turned and mirrored (the
   texture coordinates of the soil packet table), so the same stars and hexagons show everywhere. Here the colour
   comes from the terrain tile - the soil rows of the same picture made seamless on the CPU (gpu_renderer.cpp
   QueueTileConversion) - at the world position; a second, turned layer fades in and out over areas several tiles
   wide and a gentle change of brightness and tint follows over still larger areas (varied_soil of Open Thandor
   Rust's world.wgsl). The alpha (the ragged edge of the blend packets) still comes from the packet's own texture.

   Slopes ("haenge", inSlope not 0). The ground picture lies on the map from above, so on steep ground it is drawn
   out into long streaks. There the picture is also laid on from the two sides (world Y/Z and X/Z) and the three are
   mixed by the ground's normal (terrain_color of world.wgsl): the grain stays as fine as on level ground.

   Water (flag 14). Two layers of the water tile drift against each other; their mix keeps the contrast of one, and
   where both are bright the water glints a little (water_color of world.wgsl). uFilter.z is the time in seconds.

   Sky (bit 15 of inTile.w, uMapEdge.z > 0). The original never shows the outermost cells of the map, so its ground
   ends black. With the sky behind the map a black rim would stand against it: towards the edge of the map the
   terrain (ground, its blends, water) is at least as bright as the sky, at the edge exactly the sky's colour.

   ALPHA_TEST (compiled a second time with it): the depth pass of the alpha-blended modes that write depth, as
   FragmentAlphaTestMain. */
layout(location = 0) in vec2 inTexel;
layout(location = 1) in vec4 inColor;
layout(location = 2) flat in uvec4 inAtlas;
layout(location = 3) flat in vec4 inBounds;
layout(location = 4) in vec3 inWorld;
layout(location = 5) flat in uvec4 inTile;
layout(location = 6) in vec2 inSlope; /* X and Y of the ground's unit normal (0: level) */

layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uAtlas;

layout(std140, set = 3, binding = 0) uniform SceneParams
{
    vec4 uFilter; /* x: the most taps along the footprint (1..16; 0: the nearest texel as primitives.hlsl), y: added
                     to the mip level, z: seconds (moving water) */
    vec4 uMapEdge; /* x, y: the last column and row of the map's grid, z: cells over which the ground fades into the
                      sky's colour towards the edge of the map (0: no sky) */
};

const uint kUntextured = 0xFFFFu;
const uint kHeightMaskBits = 0x0FFFu;
const uint kFlagWeighted = 0x1000u; /* blended packets: texels count by their alpha (no fringe of hidden colours) */
const uint kFlagGround = 0x2000u;
const uint kFlagWater = 0x4000u;
const uint kFlagOpaqueTile = 0x8000u;
const uint kTileFlagSkyEdge = 0x8000u; /* in inTile.w: terrain, fades into the sky at the edge of the map */
const vec3 kSkyColor = vec3(27.0, 33.0, 46.0) / 255.0; /* gpu_renderer.cpp kSkyColorArgb */
/* the field grid in world units: a column, the X shift of a row, a row (PckCodec_GenerateFieldGridWorldCoordinates) */
const float kColumnStepX = 0.56274;
const float kRowStepX = 0.28125;
const float kRowStepY = -0.48804;
const int kLastLevel = 4;
/* texels of the soil and water pictures per world unit: the original lays 128 texels on one edge of a map triangle */
const float kTexelsPerUnit = 227.46;
const vec4 kNoBounds = vec4(-1.0e9, -1.0e9, 1.0e9, 1.0e9);

vec4 TexelAt(ivec2 position, ivec2 origin, ivec2 mask, int level, bool weighted)
{
    vec4 texel = texelFetch(uAtlas, origin + (position & mask), level);
    if (weighted) {
        texel.rgb *= texel.a;
    }
    return texel;
}

/* The bilinear sample of one level at texel (U/V in texels of level 0), kept inside bounds. */
vec4 Bilinear(vec2 texel, vec4 bounds, ivec2 atlasOrigin, int level, ivec2 fullMask, bool weighted)
{
    float size = float(1 << level);
    vec2 middle = 0.5 * (bounds.xy + bounds.zw);
    vec2 low = min(bounds.xy + 0.5 * size, middle);
    vec2 high = max(bounds.zw - 0.5 * size, middle);
    vec2 position = clamp(texel, low, high) / size - 0.5;
    vec2 corner = floor(position);
    vec2 weight = position - corner;
    ivec2 first = ivec2(corner);
    ivec2 origin = atlasOrigin >> level;
    ivec2 mask = fullMask >> level;
    vec4 upper = mix(TexelAt(first, origin, mask, level, weighted),
                     TexelAt(first + ivec2(1, 0), origin, mask, level, weighted), weight.x);
    vec4 lower = mix(TexelAt(first + ivec2(0, 1), origin, mask, level, weighted),
                     TexelAt(first + ivec2(1, 1), origin, mask, level, weighted), weight.x);
    return mix(upper, lower, weight.y);
}

int LastLevelOf(ivec2 fullMask)
{
    ivec2 sizeLog2 = findMSB(fullMask + 1);
    return min(kLastLevel, min(sizeLog2.x, sizeLog2.y));
}

/* The filtered sample at texel with the steps of U/V to the next pixel right and down. */
vec4 Filtered(vec2 at, vec2 stepX, vec2 stepY, vec4 bounds, ivec2 atlasOrigin, ivec2 fullMask, bool weighted,
              float mostTaps)
{
    float lastLevel = float(LastLevelOf(fullMask));
    float lengthX = length(stepX);
    float lengthY = length(stepY);
    float longer = max(lengthX, lengthY);
    float shorter = min(lengthX, lengthY);
    vec2 axis = (lengthX >= lengthY) ? stepX : stepY;
    float taps = 1.0;
    if (longer > 1.0) {
        taps = clamp(ceil(longer / max(shorter, 1.0)), 1.0, max(mostTaps, 1.0));
    }
    float level = clamp(log2(max(longer / taps, 1.0e-6)) + uFilter.y, 0.0, lastLevel);
    int nearLevel = int(level);
    float farShare = level - float(nearLevel);
    vec4 sum = vec4(0.0);
    for (float tap = 0.0; tap < taps; tap += 1.0) {
        vec2 texel = at + axis * ((tap + 0.5) / taps - 0.5);
        vec4 color = Bilinear(texel, bounds, atlasOrigin, nearLevel, fullMask, weighted);
        if (farShare > 0.01) {
            color = mix(color, Bilinear(texel, bounds, atlasOrigin, nearLevel + 1, fullMask, weighted), farShare);
        }
        sum += color;
    }
    sum /= taps;
    if (weighted) {
        sum.rgb = (sum.a > 0.0) ? sum.rgb / sum.a : vec3(0.0);
    }
    return sum;
}

/* Smooth value noise for large areas that do not follow the tiles (world.wgsl soft_noise). */
float LatticeValue(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float SoftNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(LatticeValue(i), LatticeValue(i + vec2(1.0, 0.0)), u.x),
               mix(LatticeValue(i + vec2(0.0, 1.0)), LatticeValue(i + vec2(1.0, 1.0)), u.x), u.y);
}

/* world.wgsl SOIL_TURN: a turn by about 37 degrees. */
vec2 Turn(vec2 v)
{
    return vec2(0.8 * v.x - 0.6 * v.y, 0.6 * v.x + 0.8 * v.y);
}

vec3 Soil(vec2 world, vec2 worldX, vec2 worldY, ivec2 origin, ivec2 mask)
{
    vec2 texel = world * kTexelsPerUnit;
    vec2 stepX = worldX * kTexelsPerUnit;
    vec2 stepY = worldY * kTexelsPerUnit;
    vec2 uv = texel / 256.0; /* the unit of world.wgsl: one width of the soil picture */
    int last = LastLevelOf(mask);
    vec3 a = Filtered(texel, stepX, stepY, kNoBounds, origin, mask, false, 16.0).rgb;
    vec2 turned = Turn(texel) + vec2(0.37, 0.71) * 256.0;
    vec3 b = Filtered(turned, Turn(stepX), Turn(stepY), kNoBounds, origin, mask, false, 4.0).rgb;
    /* every soil picture has its own pattern of the two layers */
    vec2 shift = vec2(float(origin.x), float(origin.y)) * vec2(0.0121, 0.0301);
    float t = smoothstep(0.25, 0.75, SoftNoise(Turn(uv) * 0.41 + shift));
    vec3 mean = mix(Bilinear(texel, kNoBounds, origin, last, mask, false).rgb,
                    Bilinear(turned, kNoBounds, origin, last, mask, false).rgb, t);
    vec3 color = mean + (mix(a, b, t) - mean) / max(sqrt(t * t + (1.0 - t) * (1.0 - t)), 0.7071);
    vec2 large = Turn(Turn(uv));
    float tone = SoftNoise(large * 0.093 + vec2(17.0, 5.0)) * 0.65 + SoftNoise(uv * 0.21 + vec2(3.0, 11.0)) * 0.35;
    float tint = SoftNoise(large * 0.061 + vec2(41.0, 23.0)) - 0.5;
    return max(color, vec3(0.0)) * (0.93 + tone * 0.14) * (vec3(1.0) + tint * vec3(0.05, 0.0, -0.05));
}

/* The ground's colour on a slope: the soil seen from above and from the two sides, mixed by the fourth power of the
   normal's parts (planes of world.wgsl land_surface); nearly level ground takes the one from above alone. */
vec3 SoilOnSlope(vec3 world, vec3 worldX, vec3 worldY, vec2 slope, ivec2 origin, ivec2 mask)
{
    vec3 normal = vec3(slope, sqrt(max(1.0 - dot(slope, slope), 0.0)));
    vec3 planes = normal * normal;
    planes = max(planes * planes - vec3(0.02), vec3(0.0));
    planes /= max(planes.x + planes.y + planes.z, 0.00001);
    if (planes.z >= 0.98) {
        return Soil(world.xy, worldX.xy, worldY.xy, origin, mask);
    }
    vec3 color = vec3(0.0);
    if (planes.x > 0.0) {
        color += Soil(world.yz, worldX.yz, worldY.yz, origin, mask) * planes.x;
    }
    if (planes.y > 0.0) {
        color += Soil(world.xz, worldX.xz, worldY.xz, origin, mask) * planes.y;
    }
    if (planes.z > 0.0) {
        color += Soil(world.xy, worldX.xy, worldY.xy, origin, mask) * planes.z;
    }
    /* a mix of pictures that do not match is duller than each of them: spread it around the picture's mean again
       (as Soil does for its two layers) */
    vec3 mean = Bilinear(world.xy * kTexelsPerUnit, kNoBounds, origin, LastLevelOf(mask), mask, false).rgb;
    return max(mean + (color - mean) / max(sqrt(dot(planes, planes)), 0.6), vec3(0.0));
}

vec3 Water(vec2 world, vec2 worldX, vec2 worldY, ivec2 origin, ivec2 mask)
{
    float seconds = uFilter.z;
    vec2 texel = world * kTexelsPerUnit;
    vec2 stepX = worldX * kTexelsPerUnit;
    vec2 stepY = worldY * kTexelsPerUnit;
    int last = LastLevelOf(mask);
    /* the drift of world.wgsl in world units per second, here in texels */
    vec2 first = texel + seconds * vec2(8.69, 5.38);
    vec2 second = Turn(texel) * 0.8545 - seconds * vec2(4.96, 7.86);
    vec3 a = Filtered(first, stepX, stepY, kNoBounds, origin, mask, false, 8.0).rgb;
    vec3 b = Filtered(second, Turn(stepX) * 0.8545, Turn(stepY) * 0.8545, kNoBounds, origin, mask, false, 8.0).rgb;
    vec3 mean = 0.5 * (Bilinear(first, kNoBounds, origin, last, mask, false).rgb +
                       Bilinear(second, kNoBounds, origin, last, mask, false).rgb);
    vec3 mixed = mean + ((a + b) * 0.5 - mean) * 1.41421;
    float glint = pow(max(dot(a, vec3(0.333333)) * dot(b, vec3(0.333333)) * 2.2 - 0.25, 0.0), 2.0);
    return max(mixed, vec3(0.0)) + vec3(glint * 0.35);
}

void main()
{
    /* the steps to the next pixel, taken before any branch */
    vec2 stepX = dFdx(inTexel);
    vec2 stepY = dFdy(inTexel);
    vec3 worldX = dFdx(inWorld);
    vec3 worldY = dFdy(inWorld);
    vec4 color = inColor;
    if (inAtlas.z != kUntextured) {
        uint flags = inAtlas.w;
        ivec2 origin = ivec2(inAtlas.xy);
        ivec2 fullMask = ivec2(int(inAtlas.z), int(flags & kHeightMaskBits));
        ivec2 tileOrigin = ivec2(inTile.xy);
        ivec2 tileMask = ivec2(int(inTile.z), int(inTile.w & kHeightMaskBits));
        vec4 texel = vec4(1.0);
        if ((flags & kFlagWater) != 0u) {
            texel.rgb = Water(inWorld.xy, worldX.xy, worldY.xy, tileOrigin, tileMask);
        }
        else {
            if ((flags & kFlagOpaqueTile) == 0u) {
                if (uFilter.x >= 1.0) {
                    texel = Filtered(inTexel, stepX, stepY, inBounds, origin, fullMask,
                                     (flags & kFlagWeighted) != 0u, uFilter.x);
                }
                else {
                    texel = texelFetch(uAtlas, origin + (ivec2(floor(inTexel)) & fullMask), 0);
                }
            }
            if ((flags & kFlagGround) != 0u) {
                texel.rgb = SoilOnSlope(inWorld, worldX, worldY, inSlope, tileOrigin, tileMask);
            }
        }
        color *= texel;
    }
    if (((inTile.w & kTileFlagSkyEdge) != 0u) && (uMapEdge.z > 0.0)) {
        float row = inWorld.y / kRowStepY;
        float column = (inWorld.x - row * kRowStepX) / kColumnStepX;
        float cells = min(min(column, uMapEdge.x - column), min(row, uMapEdge.y - row));
        float sky = 1.0 - smoothstep(0.0, uMapEdge.z, cells);
        color.rgb = max(color.rgb, kSkyColor * sky);
    }
#ifdef ALPHA_TEST
    if (color.a * 255.0 < 127.5) {
        discard;
    }
#endif
    outColor = color;
}
