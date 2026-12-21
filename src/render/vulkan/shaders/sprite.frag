#version 450
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vColor;

layout(set = 0, binding = 0) uniform sampler2D uTexture;

layout(location = 0) out vec4 FragColor;

void main() {
    vec4 t = texture(uTexture, vUV);
    FragColor = vec4(t.rgb * vColor.rgb, t.a * vColor.a);
}