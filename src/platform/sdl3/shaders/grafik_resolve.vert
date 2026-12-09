#version 450
/* Open Thandor Jdnr, mod "grafik" (glaettung, konturen; from Open Thandor Rust): one triangle over the whole target.
   The resolve pass draws it with the scene's rectangle as the scissor. Compiled to SPIR-V for Vulkan by
   tools/grafik/compile_shaders.sh into compiled/gpu_shader_grafik_resolve_spirv.h; Direct3D 12 compiles the same
   pass from the HLSL text in gpu_grafik.cpp when the device starts. */
void main()
{
    const vec2 corners[3] = vec2[](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
    gl_Position = vec4(corners[gl_VertexIndex], 0.0, 1.0);
}
