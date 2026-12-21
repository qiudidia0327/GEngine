#version 450
layout(push_constant) uniform LinePush {
    vec4 uColor;
    vec4 uOffset;
} pc;

layout(location = 0) out vec4 FragColor;

void main() { FragColor = pc.uColor; }