#version 450
/* Open Thandor Jdnr, mod "grafik" (glaettung, konturen; from Open Thandor Rust): writes the scene, drawn at factor x
   the target's size into its own colour and depth texture, into the frame target. Each frame target pixel is the
   average of its factor x factor texels (supersampling: 4 samples per pixel at factor 2); with "konturen" every texel
   is first darkened where the depth steps towards the viewer (one-sided contours from the depth Laplacian).
   The depth target holds view depth / 2^32 (linear, 1.0 = nothing drawn); 1 / depth is affine on a plane in screen
   space, so its discrete Laplacian is about zero on flat ground and roofs and only steps and creases remain; divided
   by the centre it does not depend on the distance. SDL_GPU (Vulkan): fragment samplers in set 2, uniforms in set 3. */
layout(set = 2, binding = 0) uniform sampler2D sceneColor;
layout(set = 2, binding = 1) uniform sampler2D sceneDepth;
layout(set = 3, binding = 0, std140) uniform GrafikResolve {
    ivec4 params; /* x: factor (1..3), y: contour radius in texels, z: contours on (1) or off (0) */
    ivec4 clip;   /* the scene's rectangle in texels: min x, min y, max x, max y (inclusive) */
};
layout(location = 0) out vec4 outColor;

/* The neighbour's depth for the contours; where nothing or only the sky was drawn there (1.0) the centre's own: the
   edge of the map gets no contour against the sky (the ground has the sky's colour there, a dark line would show). */
float depthAt(ivec2 texel, float center)
{
    float depth = texelFetch(sceneDepth, clamp(texel, clip.xy, clip.zw), 0).r;
    return (depth >= 1.0) ? center : depth;
}

vec4 outlined(ivec2 texel)
{
    vec4 color = texelFetch(sceneColor, texel, 0);
    if (params.z == 0) {
        return color;
    }
    float center = texelFetch(sceneDepth, texel, 0).r;
    if (center >= 1.0) {
        return color;
    }
    int radius = params.y;
    /* (2 / c - 1 / a - 1 / b) / (1 / c) for the two neighbours a and b on each axis */
    float x = center / max(depthAt(texel + ivec2(radius, 0), center), 1e-30) +
              center / max(depthAt(texel - ivec2(radius, 0), center), 1e-30);
    float y = center / max(depthAt(texel + ivec2(0, radius), center), 1e-30) +
              center / max(depthAt(texel - ivec2(0, radius), center), 1e-30);
    float rise = max(2.0 - x, 2.0 - y);
    float edge = smoothstep(0.003, 0.012, rise);
    return vec4(mix(color.rgb, color.rgb * 0.25, edge * 0.85), color.a);
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    int factor = params.x;
    vec4 sum = vec4(0.0);
    for (int row = 0; row < factor; row++) {
        for (int column = 0; column < factor; column++) {
            sum += outlined(pixel * factor + ivec2(column, row));
        }
    }
    outColor = sum / float(factor * factor);
}
