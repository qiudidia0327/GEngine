#version 450
// 3D lit mesh vertex shader (Vulkan / SPIR-V). Mirrors the OpenGL lit vertex shader:
// world-space position, inverse-transpose normal matrix, UV tiling/offset.
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;

layout(set = 0, binding = 2) uniform FrameBlock {
    mat4 uViewProj;       // Vulkan-remapped (Y flipped, depth 0..1)
    mat4 uLightViewProj;  // Vulkan-remapped shadow matrix
    vec4 uCameraPos;
    vec4 uLightDir;
    vec4 uLightColor;
    vec4 uFogColor;
    vec4 uPointPos[4];
    vec4 uPointColorRadius[4];
    vec4 uParams;         // x=fogDensity y=shadowEnabled z=pointCount
} uFrame;

layout(push_constant) uniform DrawPush {
    mat4 uModel;
    vec4 uColor;
    vec4 uMaterial;       // x=emissive y=metallic z=roughness w=hasTexture
    vec2 uUVTiling;
    vec2 uUVOffset;
} pc;

layout(location = 0) out vec3 vWorldPos;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec2 vUV;

void main() {
    vec4 wp = pc.uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vNormal = transpose(inverse(mat3(pc.uModel))) * aNormal;
    vUV = aUV * pc.uUVTiling + pc.uUVOffset;
    gl_Position = uFrame.uViewProj * wp;
}