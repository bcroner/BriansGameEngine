#include "ViewportRenderer.hpp"
#include "../ECS/Components.hpp"
#include "../Platform/GL.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <chrono>
#include <cstdio>

using Clock = std::chrono::high_resolution_clock;

namespace {
const char* kSkyVS = R"(#version 330 core
layout (location = 0) in vec3 aPos; uniform mat4 uInvVP; out vec3 vRayDir;
void main() { vec4 f = uInvVP * vec4(aPos.xy, 1.0, 1.0); vRayDir = f.xyz / f.w; gl_Position = vec4(aPos.xy, 0.9999, 1.0); })";
const char* kSkyFS = R"(#version 330 core
in vec3 vRayDir; out vec4 FragColor;
uniform vec3 uToSun; uniform vec3 uSunColor; uniform vec3 uAmbient;
void main() {
    vec3 d = normalize(vRayDir);
    vec3 horizon = vec3(0.45, 0.56, 0.70);
    vec3 sky = mix(horizon, vec3(0.11, 0.21, 0.38), pow(clamp(d.y, 0.0, 1.0), 0.65));
    vec3 col = (d.y >= 0.0) ? sky : mix(horizon, vec3(0.12, 0.13, 0.15), pow(clamp(-d.y * 4.0, 0.0, 1.0), 0.6));
    col *= clamp(uAmbient / 0.22, 0.0, 1.5);
    // Warm glow around a low sun
    float glow = pow(max(dot(d, uToSun), 0.0), 6.0) * (1.0 - clamp(uToSun.y * 1.5, 0.0, 1.0));
    col += uSunColor * (glow * 0.6 + 1.3 * pow(max(dot(d, uToSun), 0.0), 256.0));
    FragColor = vec4(col, 1.0);
})";

const char* kParticleVS = R"(#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec4 aCol;
layout (location = 2) in float aSize;
uniform mat4 uVP; out vec4 vCol;
void main() {
    vCol = aCol;
    gl_Position = uVP * vec4(aPos, 1.0);
    gl_PointSize = clamp(aSize * (8.0 / max(1.0, gl_Position.w)), 2.0, 64.0);
})";
const char* kParticleFS = R"(#version 330 core
in vec4 vCol; out vec4 FragColor;
void main() {
    vec2 c = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(c, c);
    if (r2 > 1.0) discard;
    float soft = exp(-r2 * 2.8);
    FragColor = vec4(vCol.rgb, vCol.a * soft);
})";

const char* kPostVS = R"(#version 330 core
layout (location = 0) in vec3 aPos; out vec2 vUV;
void main() { vUV = aPos.xy * 0.5 + 0.5; gl_Position = vec4(aPos.xy, 0.0, 1.0); })";
const char* kBrightFS = R"(#version 330 core
in vec2 vUV; out vec4 FragColor; uniform sampler2D uTex; uniform float uThreshold;
void main() {
    vec3 c = min(texture(uTex, vUV).rgb, vec3(50.0));
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    FragColor = vec4(c * max(l - uThreshold, 0.0) / max(l, 1e-4), 1.0);
})";
const char* kBlurFS = R"(#version 330 core
in vec2 vUV; out vec4 FragColor; uniform sampler2D uTex; uniform vec2 uStep;
const float w[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
void main() {
    vec3 c = texture(uTex, vUV).rgb * w[0];
    for (int i = 1; i < 5; ++i) c += (texture(uTex, vUV + uStep * float(i)).rgb + texture(uTex, vUV - uStep * float(i)).rgb) * w[i];
    FragColor = vec4(c, 1.0);
})";
const char* kPostFS = R"(#version 330 core
in vec2 vUV; out vec4 FragColor;
uniform sampler2D uHDRTex; uniform sampler2D uBloomTex; uniform int uEnableBloom; uniform int uEnableACES;
uniform float uExposure; uniform float uBloomInt;
vec3 ACESFilm(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    vec3 hdr = texture(uHDRTex, vUV).rgb;
    if (uEnableBloom == 1) hdr += texture(uBloomTex, vUV).rgb * uBloomInt;
    vec3 mapped = hdr * uExposure;
    mapped = (uEnableACES == 1) ? ACESFilm(mapped) : (mapped / (mapped + vec3(1.0)));
    FragColor = vec4(mapped, 1.0);
})";
// Fast approximate anti-aliasing: finds edges from luma contrast and blends along them.
const char* kFxaaFS = R"(#version 330 core
in vec2 vUV; out vec4 FragColor; uniform sampler2D uTex; uniform int uEnable;
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
void main() {
    vec2 px = 1.0 / vec2(textureSize(uTex, 0));
    vec3 m = texture(uTex, vUV).rgb;
    if (uEnable == 0) { FragColor = vec4(m, 1.0); return; }
    float lNW = luma(texture(uTex, vUV + vec2(-1.0, -1.0) * px).rgb), lNE = luma(texture(uTex, vUV + vec2(1.0, -1.0) * px).rgb);
    float lSW = luma(texture(uTex, vUV + vec2(-1.0, 1.0) * px).rgb), lSE = luma(texture(uTex, vUV + vec2(1.0, 1.0) * px).rgb), lM = luma(m);
    float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE))), lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
    if (lMax - lMin < max(0.0312, lMax * 0.125)) { FragColor = vec4(m, 1.0); return; }
    vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)), (lNW + lSW) - (lNE + lSE));
    float reduce = max((lNW + lNE + lSW + lSE) * 0.03125, 0.0078125);
    dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), vec2(-8.0), vec2(8.0)) * px;
    vec3 a = 0.5 * (texture(uTex, vUV + dir * (1.0 / 3.0 - 0.5)).rgb + texture(uTex, vUV + dir * (2.0 / 3.0 - 0.5)).rgb);
    vec3 b = a * 0.5 + 0.25 * (texture(uTex, vUV - dir * 0.5).rgb + texture(uTex, vUV + dir * 0.5).rgb);
    float lB = luma(b);
    FragColor = vec4((lB < lMin || lB > lMax) ? a : b, 1.0);
})";

// Shared by every shader that receives the sun's shadow.
#define BGE_SHADOW_GLSL \
    "uniform sampler2DShadow uShadowMap; uniform mat4 uLightVP; uniform int uShadows;\n" \
    "uniform vec3 uToSun; uniform vec3 uSunColor; uniform vec3 uAmbient;\n" \
    "float SunVisibility(vec3 wp, vec3 n) {\n" \
    "    if (uShadows == 0) return 1.0;\n" \
    "    vec4 lp = uLightVP * vec4(wp + n * 0.04, 1.0);\n" \
    "    vec3 p = lp.xyz / lp.w * 0.5 + 0.5;\n" \
    "    if (any(lessThan(p, vec3(0.0))) || any(greaterThan(p, vec3(1.0)))) return 1.0;\n" \
    "    float bias = mix(0.0025, 0.0006, clamp(dot(n, uToSun), 0.0, 1.0)), sum = 0.0;\n" \
    "    vec2 px = 1.0 / vec2(textureSize(uShadowMap, 0));\n" \
    "    for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) sum += texture(uShadowMap, vec3(p.xy + vec2(x, y) * px, p.z - bias));\n" \
    "    return sum / 9.0;\n" \
    "}\n"

const char* kShadowVS = R"(#version 330 core
layout (location = 0) in vec3 aPos; layout (location = 3) in uvec4 aJoints; layout (location = 4) in vec4 aWeights;
uniform mat4 uMVP; uniform int uUseSkin; uniform mat4 uBones[64];
void main() {
    vec4 lp = vec4(aPos, 1.0);
    if (uUseSkin == 1) lp = (aWeights.x*uBones[aJoints.x] + aWeights.y*uBones[aJoints.y] + aWeights.z*uBones[aJoints.z] + aWeights.w*uBones[aJoints.w]) * lp;
    gl_Position = uMVP * lp;
})";
const char* kShadowFS = "#version 330 core\nvoid main() {}\n";

const char* kTerrainVS = R"(#version 330 core
layout (location = 0) in vec3 aPos; layout (location = 1) in vec3 aNorm; layout (location = 2) in vec2 aUV;
uniform mat4 uVP; out vec3 vNorm; out vec3 vWorldPos;
void main() { vNorm = aNorm; vWorldPos = aPos; gl_Position = uVP * vec4(aPos, 1.0); })";
const char* kTerrainFS = "#version 330 core\n" BGE_SHADOW_GLSL R"(
in vec3 vNorm; in vec3 vWorldPos; out vec4 FragColor;
void main() {
    vec3 N = normalize(vNorm);
    vec3 base = mix(vec3(0.22, 0.42, 0.20), vec3(0.38, 0.36, 0.34), smoothstep(0.15, 0.55, 1.0 - clamp(N.y, 0.0, 1.0)));
    FragColor = vec4(base * (uAmbient + uSunColor * max(dot(N, uToSun), 0.0) * SunVisibility(vWorldPos, N)), 1.0);
})";

const char* kFoliageVS = R"(#version 330 core
layout (location = 0) in vec3 aPos; layout (location = 3) in mat4 aInstModel;
uniform mat4 uVP; uniform float uTime; out float vH;
void main() { vH = aPos.y + 0.5; vec3 p = aPos; p.x += sin(uTime * 2.5 + aInstModel[3][0]) * 0.08 * vH; gl_Position = uVP * aInstModel * vec4(p, 1.0); })";
const char* kFoliageFS = R"(#version 330 core
in float vH; out vec4 FragColor; uniform vec3 uSunColor; uniform vec3 uAmbient;
void main() { FragColor = vec4(mix(vec3(0.14, 0.32, 0.12), vec3(0.36, 0.68, 0.24), vH) * min(uAmbient + uSunColor * 0.8, vec3(1.5)), 1.0); })";

const char* kPBRVS = R"(#version 330 core
layout (location = 0) in vec3 aPos; layout (location = 1) in vec3 aNormal; layout (location = 2) in vec2 aUV;
layout (location = 3) in uvec4 aJoints; layout (location = 4) in vec4 aWeights;
uniform mat4 uMVP; uniform mat4 uModel; uniform int uUseSkin; uniform mat4 uBones[64];
out vec3 vWorldPos; out vec3 vNormal; out vec2 vUV;
void main() {
    vec4 lp = vec4(aPos, 1.0); vec3 ln = aNormal;
    if (uUseSkin == 1) {
        mat4 sm = aWeights.x*uBones[aJoints.x] + aWeights.y*uBones[aJoints.y] + aWeights.z*uBones[aJoints.z] + aWeights.w*uBones[aJoints.w];
        lp = sm * lp; ln = mat3(sm) * ln;
    }
    vec4 wp = uModel * lp; vWorldPos = wp.xyz; vNormal = mat3(transpose(inverse(uModel))) * ln;
    vUV = aUV; gl_Position = uMVP * lp;
})";

const char* kPBRFS = "#version 330 core\n" BGE_SHADOW_GLSL R"(
in vec3 vWorldPos; in vec3 vNormal; in vec2 vUV;
uniform vec4 uColor; uniform float uMetallic; uniform float uRoughness; uniform vec3 uEmissive; uniform vec3 uCamPos;
uniform sampler2D uAlbedoMap; uniform sampler2D uNormalMap; uniform int uHasAlbedo; uniform int uHasNormal;
uniform int uLightCount; uniform vec4 uLightPosType[8]; uniform vec4 uLightColorInt[8]; uniform vec4 uLightDirRange[8]; uniform vec2 uLightSpotCutoffs[8];
out vec4 FragColor;
void main() {
    vec3 albedo = uColor.rgb;
    if (uHasAlbedo == 1) albedo *= texture(uAlbedoMap, vUV).rgb;
    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 N = dot(vNormal, vNormal) > 1e-8 ? normalize(vNormal) : normalize(cross(dFdx(vWorldPos), dFdy(vWorldPos)));
    if (dot(N, V) < -0.2) N = -N; // seen from behind: thin or open surfaces are lit on both sides
    if (uHasNormal == 1) {
        // Tangent frame from screen-space derivatives, so meshes need no tangent attribute.
        vec3 dp1 = dFdx(vWorldPos), dp2 = dFdy(vWorldPos); vec2 du1 = dFdx(vUV), du2 = dFdy(vUV);
        vec3 p2 = cross(dp2, N), p1 = cross(N, dp1);
        vec3 T = p2 * du1.x + p1 * du2.x, B = p2 * du1.y + p1 * du2.y;
        float m = max(dot(T, T), dot(B, B));
        if (m > 1e-12) N = normalize(mat3(T / sqrt(m), B / sqrt(m), N) * (texture(uNormalMap, vUV).xyz * 2.0 - 1.0));
    }
    float shininess = mix(128.0, 8.0, clamp(uRoughness, 0.05, 1.0));
    float specScale = mix(0.25, 1.0, uMetallic) * (1.0 - 0.75 * clamp(uRoughness, 0.0, 1.0));
    vec3 specTint = mix(vec3(1.0), albedo, uMetallic);
    vec3 H = normalize(V + uToSun);
    vec3 total = albedo * uAmbient + uEmissive
               + (albedo * max(dot(N, uToSun), 0.0) + specTint * pow(max(dot(N, H), 0.0), shininess) * specScale) * uSunColor * SunVisibility(vWorldPos, N);
    for (int i = 0; i < uLightCount; ++i) {
        vec3 lPos = uLightPosType[i].xyz; int lType = int(uLightPosType[i].w);
        vec3 lCol = uLightColorInt[i].rgb * uLightColorInt[i].a; float range = max(0.1, uLightDirRange[i].w);
        vec3 toL = lPos - vWorldPos; float dist = length(toL);
        if (dist > range) continue;
        vec3 ld = toL / dist; float atten = pow(1.0 - dist / range, 2.0);
        if (lType == 1) {
            float theta = dot(ld, normalize(-uLightDirRange[i].xyz));
            atten *= clamp((theta - uLightSpotCutoffs[i].y) / max(0.001, uLightSpotCutoffs[i].x - uLightSpotCutoffs[i].y), 0.0, 1.0);
        }
        vec3 lh = normalize(V + ld);
        total += (albedo * max(dot(N, ld), 0.0) + specTint * pow(max(dot(N, lh), 0.0), shininess) * specScale) * lCol * atten;
    }
    FragColor = vec4(total, uColor.a);
})";

uint32_t CompileShader(GLenum type, const char* src, const char* name) {
    const uint32_t id = glCreateShader(type);
    glShaderSource(id, 1, &src, nullptr);
    glCompileShader(id);
    GLint ok = 0;
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetShaderInfoLog(id, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[Renderer] %s shader failed to compile: %s\n", name, log);
    }
    return id;
}

uint32_t CompileProg(const char* name, const char* vsS, const char* fsS) {
    const uint32_t vs = CompileShader(GL_VERTEX_SHADER, vsS, name), fs = CompileShader(GL_FRAGMENT_SHADER, fsS, name);
    const uint32_t p = glCreateProgram();
    glAttachShader(p, vs); glAttachShader(p, fs); glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[Renderer] %s program failed to link: %s\n", name, log);
    }
    glDeleteShader(vs); glDeleteShader(fs);
    return p;
}

void Set(uint32_t p, const char* n, int v) { glUniform1i(glGetUniformLocation(p, n), v); }
void Set(uint32_t p, const char* n, float v) { glUniform1f(glGetUniformLocation(p, n), v); }
void Set(uint32_t p, const char* n, const glm::vec2& v) { glUniform2fv(glGetUniformLocation(p, n), 1, glm::value_ptr(v)); }
void Set(uint32_t p, const char* n, const glm::vec3& v) { glUniform3fv(glGetUniformLocation(p, n), 1, glm::value_ptr(v)); }
void Set(uint32_t p, const char* n, const glm::vec4& v) { glUniform4fv(glGetUniformLocation(p, n), 1, glm::value_ptr(v)); }
void Set(uint32_t p, const char* n, const glm::mat4& v) { glUniformMatrix4fv(glGetUniformLocation(p, n), 1, GL_FALSE, glm::value_ptr(v)); }

void SetBones(uint32_t p, const std::vector<glm::mat4>& bones) {
    Set(p, "uUseSkin", bones.empty() ? 0 : 1);
    if (!bones.empty()) glUniformMatrix4fv(glGetUniformLocation(p, "uBones"), static_cast<GLsizei>(std::min<size_t>(64, bones.size())), GL_FALSE, glm::value_ptr(bones[0]));
}

void CreateColorTarget(uint32_t& fbo, uint32_t& tex, GLenum format, GLenum type, uint32_t w, uint32_t h) {
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(format), static_cast<GLsizei>(w), static_cast<GLsizei>(h), 0, GL_RGBA, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
}

// Unit cube, 1 m on each side, with flat normals.
BGE::MeshData MakeCube() {
    BGE::MeshData m;
    const glm::vec3 axes[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const auto& n : axes) {
        const glm::vec3 u = std::abs(n.y) > 0.5f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0), v = glm::cross(n, u);
        const auto base = static_cast<uint32_t>(m.Positions.size() / 3);
        const float c[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (const auto& k : c) {
            const glm::vec3 p = 0.5f * (n + u * k[0] + v * k[1]);
            m.Positions.insert(m.Positions.end(), {p.x, p.y, p.z});
            m.Normals.insert(m.Normals.end(), {n.x, n.y, n.z});
            m.UVs.insert(m.UVs.end(), {k[0] * 0.5f + 0.5f, k[1] * 0.5f + 0.5f});
        }
        m.Indices.insert(m.Indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    m.Valid = true;
    return m;
}

// Sphere of diameter 1. capHeight below 0.5 gives a capsule that still fits a unit box, so its
// scale means the same thing as a cube's: a scale of (1, 1.8, 1) is a 1.8 m tall character.
BGE::MeshData MakeRound(float capHeight) {
    BGE::MeshData m;
    constexpr int rings = 24, segments = 32;
    for (int i = 0; i <= rings + 1; ++i) {
        const bool lower = i > rings / 2;
        const float phi = 3.14159265f * static_cast<float>(lower ? i - 1 : i) / rings;
        for (int j = 0; j <= segments; ++j) {
            const float th = 6.2831853f * static_cast<float>(j) / segments;
            const glm::vec3 d(std::sin(phi) * std::cos(th), std::cos(phi), std::sin(phi) * std::sin(th));
            const glm::vec3 p(d.x * 0.5f, d.y * capHeight + (lower ? -1.0f : 1.0f) * (0.5f - capHeight), d.z * 0.5f);
            const glm::vec3 n = glm::normalize(glm::vec3(d.x / 0.5f, d.y / capHeight, d.z / 0.5f));
            m.Positions.insert(m.Positions.end(), {p.x, p.y, p.z});
            m.Normals.insert(m.Normals.end(), {n.x, n.y, n.z});
            m.UVs.insert(m.UVs.end(), {static_cast<float>(j) / segments, static_cast<float>(i) / (rings + 1)});
        }
    }
    for (uint32_t i = 0; i <= rings; ++i) for (uint32_t j = 0; j < segments; ++j) {
        const uint32_t a = i * (segments + 1) + j, b = a + segments + 1;
        m.Indices.insert(m.Indices.end(), {a, a + 1, b, b, a + 1, b + 1});
    }
    m.Valid = true;
    return m;
}
} // namespace

namespace BGE {

ViewportRenderer::ViewportRenderer() {
    m_Shader = CompileProg("Mesh", kPBRVS, kPBRFS);
    m_ShadowShader = CompileProg("Shadow", kShadowVS, kShadowFS);
    m_SkyShader = CompileProg("Sky", kSkyVS, kSkyFS);
    m_BrightShader = CompileProg("Bloom threshold", kPostVS, kBrightFS);
    m_BlurShader = CompileProg("Bloom blur", kPostVS, kBlurFS);
    m_PostShader = CompileProg("Tone mapping", kPostVS, kPostFS);
    m_FxaaShader = CompileProg("FXAA", kPostVS, kFxaaFS);
    m_TerrainShader = CompileProg("Terrain", kTerrainVS, kTerrainFS);
    m_FoliageShader = CompileProg("Foliage", kFoliageVS, kFoliageFS);
    m_ParticleShader = CompileProg("Particle", kParticleVS, kParticleFS);

    const float skyVerts[] = { -1,-1,0, 1,-1,0, 1,1,0, -1,-1,0, 1,1,0, -1,1,0 };
    glGenVertexArrays(1, &m_SkyVAO); glGenBuffers(1, &m_SkyVBO);
    glBindVertexArray(m_SkyVAO); glBindBuffer(GL_ARRAY_BUFFER, m_SkyVBO); glBufferData(GL_ARRAY_BUFFER, sizeof(skyVerts), skyVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);

    glGenVertexArrays(1, &m_ParticleVAO); glGenBuffers(1, &m_ParticleVBO);
    glBindVertexArray(m_ParticleVAO); glBindBuffer(GL_ARRAY_BUFFER, m_ParticleVBO);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ParticleVertex), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(ParticleVertex), (void*)sizeof(glm::vec3));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(ParticleVertex), (void*)(sizeof(glm::vec3) + sizeof(glm::vec4)));

    m_Cube = CreateMesh(MakeCube());
    m_Sphere = CreateMesh(MakeRound(0.5f));
    m_Capsule = CreateMesh(MakeRound(0.28f));

    const float bladeVerts[] = { -0.15f,-0.5f,0.0f, 0.15f,-0.5f,0.0f, 0.0f,0.5f,0.0f };
    glGenVertexArrays(1, &m_FoliageVAO); glGenBuffers(1, &m_BladeVBO); glGenBuffers(1, &m_FoliageInstanceVBO);
    glBindVertexArray(m_FoliageVAO); glBindBuffer(GL_ARRAY_BUFFER, m_BladeVBO); glBufferData(GL_ARRAY_BUFFER, sizeof(bladeVerts), bladeVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_FoliageInstanceVBO);
    for (int i = 0; i < 4; ++i) { glEnableVertexAttribArray(3 + i); glVertexAttribPointer(3 + i, 4, GL_FLOAT, GL_FALSE, sizeof(glm::mat4), (void*)(sizeof(glm::vec4) * i)); glVertexAttribDivisor(3 + i, 1); }

    glGenVertexArrays(1, &m_TerrainVAO); glGenBuffers(1, &m_TerrainVBO); glGenBuffers(1, &m_TerrainEBO);

    glGenFramebuffers(1, &m_ShadowFBO); glBindFramebuffer(GL_FRAMEBUFFER, m_ShadowFBO);
    glGenTextures(1, &m_ShadowTex); glBindTexture(GL_TEXTURE_2D, m_ShadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_ShadowTex, 0);
    glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    Resize(m_Width, m_Height);
}

ViewportRenderer::GPUMesh::~GPUMesh() {
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(6, buffers);
    for (const auto& p : parts) { glDeleteTextures(1, &p.albedoTex); glDeleteTextures(1, &p.normalTex); }
}

ViewportRenderer::~ViewportRenderer() {
    ReleaseTargets();
    for (uint32_t p : {m_Shader, m_ShadowShader, m_SkyShader, m_BrightShader, m_BlurShader, m_PostShader, m_FxaaShader, m_TerrainShader, m_FoliageShader, m_ParticleShader}) glDeleteProgram(p);
    for (uint32_t v : {m_SkyVAO, m_ParticleVAO, m_FoliageVAO, m_TerrainVAO}) glDeleteVertexArrays(1, &v);
    for (uint32_t b : {m_SkyVBO, m_ParticleVBO, m_BladeVBO, m_FoliageInstanceVBO, m_TerrainVBO, m_TerrainEBO}) glDeleteBuffers(1, &b);
    glDeleteFramebuffers(1, &m_ShadowFBO);
    glDeleteTextures(1, &m_ShadowTex);
}

uint32_t ViewportRenderer::CreateGLTexture(const EmbeddedTexture& tex) {
    if (!tex.Valid || tex.Channels < 1 || tex.Channels > 4) return 0;
    const size_t texels = static_cast<size_t>(tex.Width) * tex.Height * tex.Channels;
    // glTF may also carry 16-bit images; keep the high byte of each channel.
    std::vector<uint8_t> narrow;
    const uint8_t* pixels = tex.Pixels.data();
    if (tex.Pixels.size() == texels * 2) {
        narrow.resize(texels);
        for (size_t i = 0; i < texels; ++i) narrow[i] = tex.Pixels[i * 2 + 1];
        pixels = narrow.data();
    } else if (tex.Pixels.size() < texels) return 0;
    const GLenum fmt[] = {0, GL_RED, GL_RG, GL_RGB, GL_RGBA};
    const GLint internal[] = {0, GL_R8, GL_RG8, GL_RGB8, GL_RGBA8};
    uint32_t id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, internal[tex.Channels], tex.Width, tex.Height, 0, fmt[tex.Channels], GL_UNSIGNED_BYTE, pixels);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return id;
}

void ViewportRenderer::ReleaseTargets() {
    if (!m_HDRFBO) return;
    for (uint32_t f : {m_HDRFBO, m_LdrFBO, m_BloomFBO[0], m_BloomFBO[1], m_PostFBO}) glDeleteFramebuffers(1, &f);
    for (uint32_t t : {m_HDRColorTex, m_LdrTex, m_BloomTex[0], m_BloomTex[1], m_PostTex}) glDeleteTextures(1, &t);
    glDeleteRenderbuffers(1, &m_HDRDepthRBO);
    m_HDRFBO = 0;
}

void ViewportRenderer::Resize(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0 || (m_HDRFBO && width == m_Width && height == m_Height)) return;
    ReleaseTargets();
    m_Width = width; m_Height = height;
    CreateColorTarget(m_HDRFBO, m_HDRColorTex, GL_RGBA16F, GL_FLOAT, width, height);
    glGenRenderbuffers(1, &m_HDRDepthRBO); glBindRenderbuffer(GL_RENDERBUFFER, m_HDRDepthRBO);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_HDRDepthRBO);
    for (int i = 0; i < 2; ++i) CreateColorTarget(m_BloomFBO[i], m_BloomTex[i], GL_RGBA16F, GL_FLOAT, std::max(1u, width / 4), std::max(1u, height / 4));
    CreateColorTarget(m_LdrFBO, m_LdrTex, GL_RGBA8, GL_UNSIGNED_BYTE, width, height);
    CreateColorTarget(m_PostFBO, m_PostTex, GL_RGBA8, GL_UNSIGNED_BYTE, width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

glm::vec3 ViewportRenderer::GetCameraForward() const {
    return glm::normalize(glm::vec3(cos(glm::radians(m_Yaw))*cos(glm::radians(m_Pitch)), sin(glm::radians(m_Pitch)), sin(glm::radians(m_Yaw))*cos(glm::radians(m_Pitch))));
}
void ViewportRenderer::UpdateCamera(float dt, bool hovered, bool rmb, float dx, float dy, bool fwd, bool back, bool left, bool right, bool up, bool down) {
    if (!hovered || !rmb) return;
    m_Yaw += dx * 0.15f; m_Pitch = glm::clamp(m_Pitch - dy * 0.15f, -89.0f, 89.0f);
    glm::vec3 front = GetCameraForward(); glm::vec3 rightVec = glm::normalize(glm::cross(front, glm::vec3(0, 1, 0)));
    float speed = 6.0f * dt;
    if (fwd) m_CamPos += front * speed; if (back) m_CamPos -= front * speed;
    if (right) m_CamPos += rightVec * speed; if (left) m_CamPos -= rightVec * speed;
    if (up) m_CamPos.y += speed; if (down) m_CamPos.y -= speed;
}
glm::mat4 ViewportRenderer::GetViewMatrix() const { return glm::lookAt(m_CamPos, m_CamPos + GetCameraForward(), glm::vec3(0, 1, 0)); }
glm::mat4 ViewportRenderer::GetProjectionMatrix() const { return glm::perspective(glm::radians(60.0f), static_cast<float>(m_Width) / m_Height, 0.1f, 200.0f); }

ViewportRenderer::MeshPtr ViewportRenderer::CreateMesh(const MeshData& data) {
    auto mesh = std::make_shared<GPUMesh>();
    const size_t verts = data.Positions.size() / 3;
    // Every attribute needs one value per vertex, whatever the source supplied.
    auto padded = [](auto v, size_t n) { if (v.size() < n) v.resize(n); return v; };
    const auto normals = padded(data.Normals, verts * 3);
    const auto uvs = padded(data.UVs, verts * 2);
    const auto joints = padded(data.Joints, verts * 4);
    const auto weights = padded(data.Weights, verts * 4);

    glGenVertexArrays(1, &mesh->vao);
    glGenBuffers(6, mesh->buffers);
    glBindVertexArray(mesh->vao);
    auto attribute = [&](int slot, int size, const std::vector<float>& v) {
        glBindBuffer(GL_ARRAY_BUFFER, mesh->buffers[slot]);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(slot);
        glVertexAttribPointer(slot, size, GL_FLOAT, GL_FALSE, 0, nullptr);
    };
    attribute(0, 3, data.Positions);
    attribute(1, 3, normals);
    attribute(2, 2, uvs);
    attribute(4, 4, weights);
    glBindBuffer(GL_ARRAY_BUFFER, mesh->buffers[3]);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(joints.size() * sizeof(uint16_t)), joints.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(3);
    glVertexAttribIPointer(3, 4, GL_UNSIGNED_SHORT, 0, nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh->buffers[5]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.Indices.size() * sizeof(uint32_t)), data.Indices.data(), GL_STATIC_DRAW);
    glBindVertexArray(0);

    if (data.SubMeshes.empty()) {
        GPUSubMesh p;
        p.count = static_cast<uint32_t>(data.Indices.size());
        p.albedoTex = CreateGLTexture(data.AlbedoTexture);
        p.normalTex = CreateGLTexture(data.NormalTexture);
        mesh->parts.push_back(p);
    }
    for (const auto& s : data.SubMeshes)
        mesh->parts.push_back({s.IndexOffset, s.IndexCount, CreateGLTexture(s.AlbedoTexture), CreateGLTexture(s.NormalTexture), s.BaseColorFactor, s.MetallicFactor, s.RoughnessFactor});
    mesh->skeleton = data.Skeleton;
    return mesh;
}

void ViewportRenderer::UploadMeshForEntity(uint32_t entityKey, const MeshData& data) {
    if (data.Valid) m_EntityMeshes[entityKey] = CreateMesh(data);
}

const ViewportRenderer::GPUMesh& ViewportRenderer::MeshFor(uint32_t entityKey, const std::string& assetPath) const {
    if (assetPath == "Primitives/Cube") return *m_Cube;
    if (assetPath == "Primitives/Sphere") return *m_Sphere;
    if (assetPath == "Primitives/Capsule") return *m_Capsule;
    const auto it = m_EntityMeshes.find(entityKey);
    return it != m_EntityMeshes.end() ? *it->second : *m_Cube;
}

// Loads models for entities that came from a scene file, a prefab or a script.
void ViewportRenderer::LoadPendingMeshes(Scene& scene) {
    auto& reg = scene.Registry();
    std::vector<entt::entity> pending;
    for (auto e : reg.view<MeshRendererComponent>()) if (reg.get<MeshRendererComponent>(e).PendingUpload) pending.push_back(e);
    for (auto e : pending) {
        auto& mc = reg.get<MeshRendererComponent>(e);
        mc.PendingUpload = false;
        const auto key = static_cast<uint32_t>(e);
        if (mc.AssetPath.empty() || mc.AssetPath.rfind("Primitives/", 0) == 0) { m_EntityMeshes.erase(key); mc.Loaded = true; continue; }

        MeshPtr mesh = m_AssetMeshes[mc.AssetPath].lock();
        if (!mesh) {
            const MeshData data = LoadMeshAsset(mc.AssetPath);
            if (!data.Valid) {
                std::fprintf(stderr, "[Renderer] Could not load %s; drawing a cube instead\n", mc.AssetPath.c_str());
                mc.Loaded = false;
                m_EntityMeshes.erase(key);
                continue;
            }
            mesh = CreateMesh(data);
            m_AssetMeshes[mc.AssetPath] = mesh;
        }
        m_EntityMeshes[key] = mesh;
        mc.Loaded = true;
        mc.IndexCount = 0;
        for (const auto& p : mesh->parts) mc.IndexCount += p.count;
        mc.HasAlbedoTex = mesh->parts[0].albedoTex != 0;
        mc.HasNormalTex = mesh->parts[0].normalTex != 0;
        mc.HasSkin = mesh->skeleton.HasSkin;
        if (mc.HasSkin) reg.get_or_emplace<AnimatorComponent>(e);
    }
}

void ViewportRenderer::AdvanceAnimations(Scene& scene, float deltaTime, bool isPlaying) {
    auto view = scene.Registry().view<AnimatorComponent, MeshRendererComponent>();
    for (auto e : view) {
        auto& ac = view.get<AnimatorComponent>(e);
        const auto& skel = MeshFor(static_cast<uint32_t>(e), view.get<MeshRendererComponent>(e).AssetPath).skeleton;
        if (!skel.HasSkin) continue;
        if (!ac.ActiveClip.empty() && !skel.Clips.empty()) {
            const int resolved = skel.FindClipIndex(ac.ActiveClip);
            if (resolved != ac.ClipIndex) {
                ac.PreviousClipIndex = ac.ClipIndex;
                ac.PreviousTime = ac.CurrentTime;
                ac.ClipIndex = resolved;
                ac.CurrentTime = 0.0f;
                ac.BlendElapsed = 0.0f;
            }
        }
        if (!isPlaying || !ac.Playing) continue;
        ac.CurrentTime += deltaTime * ac.PlaybackSpeed;
        ac.PreviousTime += deltaTime * ac.PlaybackSpeed;
        ac.BlendElapsed = std::min(ac.BlendDuration, ac.BlendElapsed + deltaTime);
    }
}

std::vector<glm::mat4> ViewportRenderer::BonesFor(Scene& scene, entt::entity e, const GPUMesh& mesh) const {
    const auto* ac = mesh.skeleton.HasSkin ? scene.Registry().try_get<AnimatorComponent>(e) : nullptr;
    if (!ac) return {};
    const float blend = ac->BlendDuration > 0.0001f ? ac->BlendElapsed / ac->BlendDuration : 1.0f;
    return mesh.skeleton.EvaluateBoneMatrices(ac->CurrentTime, ac->ClipIndex, ac->PreviousClipIndex, ac->PreviousTime, blend);
}

void ViewportRenderer::RenderShadowMap(Scene& scene, const glm::vec3& toSun) {
    // Cover the area in front of the camera, moving in whole texels so edges do not shimmer.
    constexpr float extent = 28.0f;
    const glm::vec3 up = std::abs(toSun.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    const glm::mat4 rot = glm::lookAt(glm::vec3(0.0f), -toSun, up);
    glm::vec3 c = glm::vec3(rot * glm::vec4(m_CamPos + GetCameraForward() * (extent * 0.6f), 1.0f));
    const float texel = 2.0f * extent / kShadowSize;
    c.x = std::floor(c.x / texel) * texel;
    c.y = std::floor(c.y / texel) * texel;
    m_LightVP = glm::ortho(c.x - extent, c.x + extent, c.y - extent, c.y + extent, -c.z - 80.0f, -c.z + 80.0f) * rot;

    glBindFramebuffer(GL_FRAMEBUFFER, m_ShadowFBO);
    glViewport(0, 0, kShadowSize, kShadowSize);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 2.0f);
    glUseProgram(m_ShadowShader);
    auto view = scene.Registry().view<TransformComponent, MeshRendererComponent>();
    for (auto e : view) {
        const auto& mc = view.get<MeshRendererComponent>(e);
        if (mc.BaseColor.a < 0.99f) continue;
        const GPUMesh& mesh = MeshFor(static_cast<uint32_t>(e), mc.AssetPath);
        Set(m_ShadowShader, "uMVP", m_LightVP * view.get<TransformComponent>(e).GetTransform());
        SetBones(m_ShadowShader, BonesFor(scene, e, mesh));
        glBindVertexArray(mesh.vao);
        for (const auto& p : mesh.parts) {
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(p.count), GL_UNSIGNED_INT, (void*)(static_cast<uintptr_t>(p.offset) * sizeof(uint32_t)));
            m_Stats.DrawCalls++;
        }
    }
    if (m_TerrainIndexCount > 0) {
        Set(m_ShadowShader, "uMVP", m_LightVP);
        Set(m_ShadowShader, "uUseSkin", 0);
        glBindVertexArray(m_TerrainVAO);
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(m_TerrainIndexCount), GL_UNSIGNED_INT, nullptr);
        m_Stats.DrawCalls++;
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
}

void ViewportRenderer::RenderPostProcess() {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(m_SkyVAO);
    auto pass = [&](uint32_t fbo, uint32_t w, uint32_t h, uint32_t program, uint32_t tex) {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h));
        glUseProgram(program);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex);
    };
    auto draw = [&] { glDrawArrays(GL_TRIANGLES, 0, 6); m_Stats.DrawCalls++; };

    const uint32_t bw = std::max(1u, m_Width / 4), bh = std::max(1u, m_Height / 4);
    if (m_PostSettings.EnableBloom) {
        pass(m_BloomFBO[0], bw, bh, m_BrightShader, m_HDRColorTex);
        Set(m_BrightShader, "uTex", 0);
        Set(m_BrightShader, "uThreshold", m_PostSettings.BloomThreshold);
        draw();
        for (int i = 0; i < 4; ++i) { // horizontal, vertical, twice; the result ends in target 0
            pass(m_BloomFBO[1 - i % 2], bw, bh, m_BlurShader, m_BloomTex[i % 2]);
            Set(m_BlurShader, "uTex", 0);
            Set(m_BlurShader, "uStep", i % 2 == 0 ? glm::vec2(1.0f / bw, 0.0f) : glm::vec2(0.0f, 1.0f / bh));
            draw();
        }
    }
    pass(m_LdrFBO, m_Width, m_Height, m_PostShader, m_HDRColorTex);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, m_BloomTex[0]);
    Set(m_PostShader, "uHDRTex", 0);
    Set(m_PostShader, "uBloomTex", 1);
    Set(m_PostShader, "uEnableBloom", m_PostSettings.EnableBloom ? 1 : 0);
    Set(m_PostShader, "uEnableACES", m_PostSettings.EnableACES ? 1 : 0);
    Set(m_PostShader, "uExposure", m_PostSettings.Exposure);
    Set(m_PostShader, "uBloomInt", m_PostSettings.BloomIntensity);
    draw();
    pass(m_PostFBO, m_Width, m_Height, m_FxaaShader, m_LdrTex);
    Set(m_FxaaShader, "uTex", 0);
    Set(m_FxaaShader, "uEnable", m_PostSettings.EnableFXAA ? 1 : 0);
    draw();
}

void ViewportRenderer::Render(Scene& scene, float deltaTime, bool isPlaying, TerrainSystem* terrain, ParticleSystem* particles) {
    std::lock_guard lock(scene.Mutex());
    m_Elapsed += deltaTime;
    m_Stats = {};
    const auto ms = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<float, std::milli>(b - a).count(); };
    auto t0 = Clock::now();
    auto& reg = scene.Registry();

    LoadPendingMeshes(scene);
    AdvanceAnimations(scene, deltaTime, isPlaying);
    // Entities destroyed during Play come back on Stop, so only drop meshes while editing.
    if (++m_FrameIndex % 120 == 0 && !isPlaying) std::erase_if(m_EntityMeshes, [&](const auto& kv) { return !reg.valid(static_cast<entt::entity>(kv.first)); });

    if (!terrain) { m_TerrainIndexCount = 0; m_FoliageInstanceCount = 0; }
    else if (terrain->IsDirty() || m_TerrainIndexCount == 0) {
        glBindVertexArray(m_TerrainVAO);
        glBindBuffer(GL_ARRAY_BUFFER, m_TerrainVBO); glBufferData(GL_ARRAY_BUFFER, terrain->GetVertices().size() * sizeof(float), terrain->GetVertices().data(), GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_TerrainEBO); glBufferData(GL_ELEMENT_ARRAY_BUFFER, terrain->GetIndices().size() * sizeof(uint32_t), terrain->GetIndices().data(), GL_DYNAMIC_DRAW);
        m_TerrainIndexCount = static_cast<uint32_t>(terrain->GetIndices().size());
        const auto& mats = terrain->GetFoliageMatrices(); m_FoliageInstanceCount = static_cast<uint32_t>(mats.size());
        glBindBuffer(GL_ARRAY_BUFFER, m_FoliageInstanceVBO); glBufferData(GL_ARRAY_BUFFER, mats.size() * sizeof(glm::mat4), mats.data(), GL_DYNAMIC_DRAW);
        terrain->ClearDirty();
    }

    const auto& env = scene.Environment();
    const glm::vec3 toSun = glm::length(env.LightDirection) > 1e-4f ? -glm::normalize(env.LightDirection) : glm::vec3(0, 1, 0);
    const glm::vec3 sunColor = env.LightColor * env.LightIntensity;
    if (env.CastShadows) RenderShadowMap(scene, toSun);
    auto t1 = Clock::now();
    m_Stats.ShadowMs = ms(t0, t1);

    glBindFramebuffer(GL_FRAMEBUFFER, m_HDRFBO); glViewport(0, 0, m_Width, m_Height);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const glm::mat4 vp = GetProjectionMatrix() * GetViewMatrix();

    glDepthMask(GL_FALSE); glUseProgram(m_SkyShader);
    // Rays start at the camera, so leave its position out of the matrix.
    Set(m_SkyShader, "uInvVP", glm::inverse(GetProjectionMatrix() * glm::mat4(glm::mat3(GetViewMatrix()))));
    Set(m_SkyShader, "uToSun", toSun); Set(m_SkyShader, "uSunColor", sunColor); Set(m_SkyShader, "uAmbient", env.AmbientLight);
    glBindVertexArray(m_SkyVAO); glDrawArrays(GL_TRIANGLES, 0, 6); m_Stats.DrawCalls++;
    glDepthMask(GL_TRUE);

    auto setSun = [&](uint32_t p) {
        Set(p, "uToSun", toSun); Set(p, "uSunColor", sunColor); Set(p, "uAmbient", env.AmbientLight);
        Set(p, "uLightVP", m_LightVP); Set(p, "uShadows", env.CastShadows ? 1 : 0); Set(p, "uShadowMap", 2);
        glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, m_ShadowTex);
    };
    if (m_TerrainIndexCount > 0) {
        glUseProgram(m_TerrainShader); Set(m_TerrainShader, "uVP", vp); setSun(m_TerrainShader);
        glBindVertexArray(m_TerrainVAO); glDrawElements(GL_TRIANGLES, m_TerrainIndexCount, GL_UNSIGNED_INT, nullptr);
        m_Stats.DrawCalls++; m_Stats.Triangles += m_TerrainIndexCount / 3;
    }
    if (m_FoliageInstanceCount > 0) {
        glUseProgram(m_FoliageShader); Set(m_FoliageShader, "uVP", vp); Set(m_FoliageShader, "uTime", m_Elapsed);
        Set(m_FoliageShader, "uSunColor", sunColor); Set(m_FoliageShader, "uAmbient", env.AmbientLight);
        glBindVertexArray(m_FoliageVAO); glDrawArraysInstanced(GL_TRIANGLES, 0, 3, m_FoliageInstanceCount);
        m_Stats.DrawCalls++; m_Stats.Triangles += m_FoliageInstanceCount;
    }
    auto t2 = Clock::now();
    m_Stats.SkyTerrainMs = ms(t1, t2);

    glUseProgram(m_Shader); Set(m_Shader, "uCamPos", m_CamPos); setSun(m_Shader);
    Set(m_Shader, "uAlbedoMap", 0); Set(m_Shader, "uNormalMap", 1);
    glm::vec4 lPosType[8], lColInt[8], lDirRange[8]; glm::vec2 lCutoffs[8]; int lCount = 0;
    for (auto le : reg.view<TransformComponent, LightComponent>()) {
        if (lCount >= 8) break;
        const auto& ltc = reg.get<TransformComponent>(le); const auto& lc = reg.get<LightComponent>(le);
        lPosType[lCount] = glm::vec4(ltc.Position, static_cast<float>(lc.Type)); lColInt[lCount] = glm::vec4(lc.Color, lc.Intensity);
        lDirRange[lCount] = glm::vec4(glm::normalize(glm::vec3(ltc.GetRotationMatrix() * glm::vec4(0, -1, 0, 0))), lc.Range); // unrotated spots point down
        lCutoffs[lCount] = glm::vec2(glm::cos(glm::radians(lc.InnerCutoffDeg)), glm::cos(glm::radians(lc.OuterCutoffDeg)));
        lCount++;
    }
    Set(m_Shader, "uLightCount", lCount);
    if (lCount > 0) {
        glUniform4fv(glGetUniformLocation(m_Shader, "uLightPosType"), lCount, glm::value_ptr(lPosType[0]));
        glUniform4fv(glGetUniformLocation(m_Shader, "uLightColorInt"), lCount, glm::value_ptr(lColInt[0]));
        glUniform4fv(glGetUniformLocation(m_Shader, "uLightDirRange"), lCount, glm::value_ptr(lDirRange[0]));
        glUniform2fv(glGetUniformLocation(m_Shader, "uLightSpotCutoffs"), lCount, glm::value_ptr(lCutoffs[0]));
    }

    auto drawEntity = [&](entt::entity e) {
        const auto& tc = reg.get<TransformComponent>(e); const auto& mc = reg.get<MeshRendererComponent>(e);
        const GPUMesh& mesh = MeshFor(static_cast<uint32_t>(e), mc.AssetPath);
        const glm::mat4 model = tc.GetTransform();
        Set(m_Shader, "uMVP", vp * model); Set(m_Shader, "uModel", model); Set(m_Shader, "uEmissive", mc.Emissive);
        SetBones(m_Shader, BonesFor(scene, e, mesh));
        glBindVertexArray(mesh.vao);
        for (const auto& p : mesh.parts) {
            Set(m_Shader, "uColor", mc.BaseColor * p.color);
            Set(m_Shader, "uMetallic", p.metallic >= 0.0f ? p.metallic : mc.Metallic);
            Set(m_Shader, "uRoughness", p.roughness >= 0.0f ? p.roughness : mc.Roughness);
            Set(m_Shader, "uHasAlbedo", p.albedoTex ? 1 : 0); Set(m_Shader, "uHasNormal", p.normalTex ? 1 : 0);
            glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, p.albedoTex);
            glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, p.normalTex);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(p.count), GL_UNSIGNED_INT, (void*)(static_cast<uintptr_t>(p.offset) * sizeof(uint32_t)));
            m_Stats.DrawCalls++; m_Stats.Triangles += p.count / 3;
        }
    };
    std::vector<std::pair<float, entt::entity>> transparent;
    for (auto e : reg.view<TransformComponent, MeshRendererComponent>()) {
        if (reg.get<MeshRendererComponent>(e).BaseColor.a < 0.99f) transparent.emplace_back(glm::length(reg.get<TransformComponent>(e).Position - m_CamPos), e);
        else drawEntity(e);
    }
    if (!transparent.empty()) { // far to near, after everything solid
        std::sort(transparent.begin(), transparent.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
        for (const auto& [d, e] : transparent) drawEntity(e);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    }
    auto t3 = Clock::now();
    m_Stats.PBRPassMs = ms(t2, t3);

    if (particles && !particles->GetRenderVertices().empty()) {
        const auto& verts = particles->GetRenderVertices();
        m_Stats.ActiveParticles = static_cast<uint32_t>(verts.size());
        glEnable(GL_PROGRAM_POINT_SIZE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); glDepthMask(GL_FALSE);
        glUseProgram(m_ParticleShader); Set(m_ParticleShader, "uVP", vp);
        glBindVertexArray(m_ParticleVAO); glBindBuffer(GL_ARRAY_BUFFER, m_ParticleVBO);
        glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(ParticleVertex), verts.data(), GL_DYNAMIC_DRAW);
        glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(verts.size())); m_Stats.DrawCalls++;
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    }
    auto t4 = Clock::now();
    m_Stats.ParticlePassMs = ms(t3, t4);

    RenderPostProcess();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
    m_Stats.PostFXMs = ms(t4, Clock::now());
}

} // namespace BGE
