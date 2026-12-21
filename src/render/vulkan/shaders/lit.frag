#version 450
// 3D lit mesh fragment shader (Vulkan / SPIR-V). Mirrors the OpenGL lit shader:
// hemispheric ambient, 3x3 PCF soft shadows, metallic/roughness specular (direct + point
// lights), environment reflection, ACES filmic tone mapping and sRGB gamma output.
layout(location = 0) in vec3 vWorldPos;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vUV;

layout(set = 0, binding = 0) uniform sampler2D uTexture;
layout(set = 0, binding = 1) uniform sampler2D uShadowMap;

layout(set = 0, binding = 2) uniform FrameBlock {
    mat4 uViewProj;
    mat4 uLightViewProj;
    vec4 uCameraPos;
    vec4 uLightDir;
    vec4 uLightColor;
    vec4 uFogColor;
    vec4 uPointPos[4];
    vec4 uPointColorRadius[4];
    vec4 uParams; // x=fogDensity y=shadowEnabled z=pointCount w=shadowTexel
} uFrame;

layout(push_constant) uniform DrawPush {
    mat4 uModel;
    vec4 uColor;
    vec4 uMaterial; // x=emissive y=metallic z=roughness w=hasTexture
    vec2 uUVTiling;
    vec2 uUVOffset;
} pc;

layout(location = 0) out vec4 FragColor;

vec3 ToLinear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }

float ShadowFactor(vec3 worldPos, vec3 N) {
    if (uFrame.uParams.y < 0.5) return 1.0;
    vec3 Ldir = normalize(uFrame.uLightDir.xyz);
    float ndl = max(dot(N, Ldir), 0.0);
    vec4 lightClip = uFrame.uLightViewProj * vec4(worldPos + N * (0.02 + 0.06 * (1.0 - ndl)), 1.0);
    vec3 proj = lightClip.xyz / lightClip.w;
    vec2 uv = proj.xy * 0.5 + 0.5;
    // Vulkan clip depth is already [0, 1]; only XY needs the [-1,1] -> [0,1] remap.
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || proj.z > 1.0) return 1.0;
    float bias = 0.0012 + 0.0022 * (1.0 - ndl);
    float texel = max(uFrame.uParams.w, 1e-5);
    float lit = 0.0;
    for (int sy = -1; sy <= 1; ++sy) {
        for (int sx = -1; sx <= 1; ++sx) {
            vec2 off = vec2(float(sx), float(sy)) * texel * 1.5;
            float closest = texture(uShadowMap, uv + off).r;
            lit += (proj.z - bias > closest) ? 0.0 : 1.0;
        }
    }
    return mix(0.30, 1.0, lit / 9.0);
}

float D_Blinn(float ndh, float rough) {
    float a = max(rough * rough, 0.02);
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / (3.14159265 * d * d + 1e-4);
}

void main() {
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    vec3 V = normalize(uFrame.uCameraPos.xyz - vWorldPos);
    vec3 Ldir = normalize(uFrame.uLightDir.xyz);
    vec4 texel = pc.uMaterial.w > 0.5 ? texture(uTexture, vUV) : vec4(1.0);
    vec3 base = ToLinear(pc.uColor.rgb * texel.rgb);
    float alpha = pc.uColor.a * texel.a;
    float metallic = clamp(pc.uMaterial.y, 0.0, 1.0);
    float rough = clamp(pc.uMaterial.z, 0.06, 1.0);
    vec3 skyAmb = vec3(0.20, 0.25, 0.35);
    vec3 groundAmb = vec3(0.09, 0.08, 0.075);
    vec3 ambient = mix(groundAmb, skyAmb, clamp(N.y * 0.5 + 0.5, 0.0, 1.0));
    ambient += vec3(0.035, 0.04, 0.055) *
               max(dot(N, normalize(vec3(-Ldir.x, 0.2, -Ldir.z))), 0.0);
    float ndl = max(dot(N, Ldir), 0.0);
    float shadow = ShadowFactor(vWorldPos, N);
    vec3 diffAlbedo = base * (1.0 - 0.75 * metallic);
    vec3 F0 = mix(vec3(0.04), base, metallic);
    vec3 H = normalize(Ldir + V);
    float ndh = max(dot(N, H), 0.0);
    float ndv = max(dot(N, V), 0.001);
    float fresnel = pow(1.0 - ndv, 5.0);
    vec3 F = F0 + (1.0 - F0) * fresnel * (1.0 - rough);
    float spec = D_Blinn(ndh, rough) * mix(0.35, 0.9, 1.0 - rough);
    vec3 color = diffAlbedo * (ambient * 1.05 + uFrame.uLightColor.xyz * ndl * shadow) +
                 F * uFrame.uLightColor.xyz * spec * ndl * shadow * 1.8;
    int pointCount = int(uFrame.uParams.z + 0.5);
    for (int i = 0; i < 4; ++i) {
        if (i >= pointCount) break;
        vec3 toL = uFrame.uPointPos[i].xyz - vWorldPos;
        float pdist = length(toL);
        vec3 Lp = toL / max(pdist, 0.0001);
        float radius = max(uFrame.uPointColorRadius[i].w, 0.001);
        float att = clamp(1.0 - pdist / radius, 0.0, 1.0);
        att *= att;
        float pndl = max(dot(N, Lp), 0.0);
        vec3 pcol = uFrame.uPointColorRadius[i].rgb;
        vec3 Hp = normalize(Lp + V);
        float pspec = D_Blinn(max(dot(N, Hp), 0.0), rough) * mix(0.3, 0.8, 1.0 - rough);
        color += (diffAlbedo * pndl + F * pspec * pndl * 1.6) * pcol * att;
    }
    vec3 R = reflect(-V, N);
    float upRefl = clamp(R.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 envRefl = mix(vec3(0.05, 0.055, 0.07), vec3(0.28, 0.36, 0.52), upRefl);
    color += envRefl * F * (1.0 - rough) * (1.0 - rough) * 0.6;
    color += base * pc.uMaterial.x * 1.15;
    float rim = pow(1.0 - ndv, 3.0) * (0.10 + 0.25 * metallic) * (1.0 - 0.6 * rough);
    color += mix(vec3(0.35, 0.5, 0.85), base, metallic) * rim;
    float camDist = length(uFrame.uCameraPos.xyz - vWorldPos);
    float fog = clamp(1.0 - exp(-camDist * uFrame.uParams.x), 0.0, 1.0);
    color = mix(color, ToLinear(uFrame.uFogColor.xyz), fog);
    // ACES filmic tone mapping + sRGB gamma.
    color = (color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14);
    color = pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2));
    FragColor = vec4(color, alpha);
}
