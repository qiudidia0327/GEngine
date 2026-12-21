#version 450
// Editor ground grid line vertex shader.
layout(location = 0) in vec3 aPos;

layout(set = 0, binding = 2) uniform FrameBlock {
    mat4 uViewProj;
} uFrame;

layout(push_constant) uniform LinePush {
    vec4 uColor;
    vec4 uOffset;
} pc;

void main() { gl_Position = uFrame.uViewProj * vec4(aPos + pc.uOffset.xyz, 1.0); }