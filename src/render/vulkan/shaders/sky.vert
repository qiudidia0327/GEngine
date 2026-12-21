#version 450
// Fullscreen procedural sky-gradient triangle (no vertex buffer needed).
layout(location = 0) out vec2 vNDC;
layout(push_constant) uniform SkyPush {
    vec4 camPosAspect; // xyz = camera pos, w = aspect
    vec4 forwardTan;   // xyz = camera forward, w = tan(fovY/2)
    vec4 zenith;       // rgb = sky zenith color
    vec4 horizon;      // rgb = horizon color
    vec4 sunDir;       // xyz = direction to sun
    vec4 sunColor;     // rgb = sun glow tint
} pc;
void main() {
    float x = float((gl_VertexIndex << 1) & 2) * 2.0 - 1.0;
    float y = float(gl_VertexIndex & 2) * 2.0 - 1.0;
    vNDC = vec2(x, y);
    gl_Position = vec4(x, y, 1.0, 1.0);
}
