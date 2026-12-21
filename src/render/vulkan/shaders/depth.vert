#version 450
// Directional shadow map depth-only vertex shader.
layout(location = 0) in vec3 aPos;

layout(set = 0, binding = 2) uniform FrameBlock {
    mat4 uViewProj;
    mat4 uLightViewProj;
} uFrame;

layout(push_constant) uniform DepthPush {
    mat4 uModel;
} pc;

void main() { gl_Position = uFrame.uLightViewProj * pc.uModel * vec4(aPos, 1.0); }