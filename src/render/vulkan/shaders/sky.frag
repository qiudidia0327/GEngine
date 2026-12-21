#version 450
layout(location = 0) in vec2 vNDC;
layout(push_constant) uniform SkyPush {
    vec4 camPosAspect;
    vec4 forwardTan;
    vec4 zenith;
    vec4 horizon;
    vec4 sunDir;
    vec4 sunColor;
} pc;
layout(location = 0) out vec4 FragColor;
void main() {
    vec3 fwd = normalize(pc.forwardTan.xyz);
    float tanHalfFov = max(pc.forwardTan.w, 0.01);
    float aspect = max(pc.camPosAspect.w, 0.01);
    vec3 worldUp = abs(fwd.y) > 0.99 ? vec3(0.0, 0.0, -1.0) : vec3(0.0, 1.0, 0.0);
    vec3 right = normalize(cross(fwd, worldUp));
    vec3 up = cross(right, fwd);
    // Vulkan NDC y grows downward, so flip for the sky ray.
    vec2 ndc = vec2(vNDC.x, -vNDC.y);
    vec3 dir = normalize(fwd + right * (ndc.x * aspect * tanHalfFov) + up * (ndc.y * tanHalfFov));
    float h = dir.y;
    vec3 ground = pc.horizon.rgb * 0.45;
    vec3 col = mix(pc.horizon.rgb, pc.zenith.rgb, pow(clamp(h, 0.0, 1.0), 0.55));
    if (h < 0.0) col = mix(pc.horizon.rgb, ground, clamp(-h * 2.2, 0.0, 1.0));
    float band = exp(-abs(h) * 9.0);
    col += pc.horizon.rgb * 0.18 * band;
    float sd = max(dot(dir, normalize(pc.sunDir.xyz)), 0.0);
    col += pc.sunColor.rgb * (pow(sd, 350.0) * 1.6 + pow(sd, 12.0) * 0.18);
    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
    col = pow(clamp(col, 0.0, 1.0), vec3(1.0 / 2.2));
    FragColor = vec4(col, 1.0);
}
