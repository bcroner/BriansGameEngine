#include "ViewportRenderer.hpp"
#include "../ECS/Components.hpp"
#include "GLHeaders.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <chrono>

using Clock = std::chrono::high_resolution_clock;

namespace {
const char* kSkyVS = R"(#version 330 core
layout (location = 0) in vec3 aPos; uniform mat4 uInvVP; out vec3 vRayDir;
void main() { vec4 f = uInvVP * vec4(aPos.xy, 1.0, 1.0); vRayDir = f.xyz / f.w; gl_Position = vec4(aPos.xy, 0.9999, 1.0); })";
const char* kSkyFS = R"(#version 330 core
in vec3 vRayDir; out vec4 FragColor;
void main() {
    vec3 d = normalize(vRayDir);
    vec3 sky = mix(vec3(0.45, 0.56, 0.70), vec3(0.11, 0.21, 0.38), pow(clamp(d.y, 0.0, 1.0), 0.65));
    vec3 col = (d.y >= 0.0) ? sky : mix(vec3(0.45, 0.56, 0.70), vec3(0.12, 0.13, 0.15), pow(clamp(-d.y * 4.0, 0.0, 1.0), 0.6));
    col += vec3(1.4, 1.3, 1.1) * pow(max(dot(d, normalize(vec3(0.6, 1.0, 0.4))), 0.0), 256.0);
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
const char* kPostFS = R"(#version 330 core
in vec2 vUV; out vec4 FragColor;
uniform sampler2D uHDRTex; uniform int uEnableBloom; uniform int uEnableACES; uniform int uEnableFXAA;
uniform float uExposure; uniform float uBloomThresh; uniform float uBloomInt;
vec3 ACESFilm(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    vec2 texel = 1.0 / textureSize(uHDRTex, 0);
    vec3 hdr = texture(uHDRTex, vUV).rgb;
    if (uEnableFXAA == 1) {
        vec3 n = texture(uHDRTex, vUV + vec2(0.0, texel.y)).rgb, s = texture(uHDRTex, vUV - vec2(0.0, texel.y)).rgb;
        vec3 e = texture(uHDRTex, vUV + vec2(texel.x, 0.0)).rgb, w = texture(uHDRTex, vUV - vec2(texel.x, 0.0)).rgb;
        hdr = mix(hdr, 0.25 * (n + s + e + w), 0.35);
    }
    if (uEnableBloom == 1) {
        vec3 bloom = vec3(0.0);
        for (int x = -2; x <= 2; ++x) for (int y = -2; y <= 2; ++y) {
            vec3 c = texture(uHDRTex, vUV + vec2(x, y) * texel * 2.5).rgb;
            if (dot(c, vec3(0.2126, 0.7152, 0.0722)) > uBloomThresh) bloom += c;
        }
        hdr += (bloom / 25.0) * uBloomInt;
    }
    vec3 mapped = hdr * uExposure;
    mapped = (uEnableACES == 1) ? ACESFilm(mapped) : (mapped / (mapped + vec3(1.0)));
    FragColor = vec4(mapped, 1.0);
})";

const char* kTerrainVS = R"(#version 330 core
layout (location = 0) in vec3 aPos; layout (location = 1) in vec3 aNorm; layout (location = 2) in vec2 aUV;
uniform mat4 uVP; out vec3 vNorm;
void main() { vNorm = aNorm; gl_Position = uVP * vec4(aPos, 1.0); })";
const char* kTerrainFS = R"(#version 330 core
in vec3 vNorm; out vec4 FragColor;
void main() {
    float diff = max(dot(normalize(vNorm), normalize(vec3(0.6, 1.0, 0.4))), 0.25);
    float slope = 1.0 - clamp(normalize(vNorm).y, 0.0, 1.0);
    FragColor = vec4(mix(vec3(0.22, 0.42, 0.20), vec3(0.38, 0.36, 0.34), smoothstep(0.15, 0.55, slope)) * diff, 1.0);
})";

const char* kFoliageVS = R"(#version 330 core
layout (location = 0) in vec3 aPos; layout (location = 3) in mat4 aInstModel;
uniform mat4 uVP; uniform float uTime; out float vH;
void main() { vH = aPos.y + 0.5; vec3 p = aPos; p.x += sin(uTime * 2.5 + aInstModel[3][0]) * 0.08 * vH; gl_Position = uVP * aInstModel * vec4(p, 1.0); })";
const char* kFoliageFS = R"(#version 330 core
in float vH; out vec4 FragColor;
void main() { FragColor = vec4(mix(vec3(0.14, 0.32, 0.12), vec3(0.36, 0.68, 0.24), vH), 1.0); })";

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

const char* kPBRFS = R"(#version 330 core
in vec3 vWorldPos; in vec3 vNormal; in vec2 vUV;
uniform vec4 uColor; uniform float uMetallic; uniform float uRoughness; uniform vec3 uCamPos;
uniform sampler2D uAlbedoMap; uniform sampler2D uNormalMap; uniform int uHasAlbedo; uniform int uHasNormal;
uniform int uLightCount; uniform vec4 uLightPosType[8]; uniform vec4 uLightColorInt[8]; uniform vec4 uLightDirRange[8]; uniform vec2 uLightSpotCutoffs[8];
out vec4 FragColor;
void main() {
    vec3 albedo = uColor.rgb;
    if (uHasAlbedo == 1) albedo *= texture(uAlbedoMap, vUV).rgb;
    vec3 N = normalize(vNormal);
    if (length(N) < 0.01) N = normalize(cross(dFdx(vWorldPos), dFdy(vWorldPos)));
    if (uHasNormal == 1) N = normalize(N + (texture(uNormalMap, vUV).xyz * 2.0 - 1.0) * 0.5);
    vec3 V = normalize(uCamPos - vWorldPos);
    float shininess = mix(128.0, 8.0, clamp(uRoughness, 0.05, 1.0));
    vec3 L = normalize(vec3(0.6, 1.0, 0.4)); vec3 H = normalize(V + L);
    vec3 total = albedo * 0.22 + albedo * max(dot(N, L), 0.0) + vec3(1.0, 0.98, 0.95) * pow(max(dot(N, H), 0.0), shininess) * mix(0.25, 1.0, uMetallic);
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
        total += (albedo * max(dot(N, ld), 0.0) + lCol * pow(max(dot(N, lh), 0.0), shininess) * mix(0.25, 1.0, uMetallic)) * lCol * atten;
    }
    FragColor = vec4(total, uColor.a);
})";

uint32_t CompileProg(const char* vsS, const char* fsS) {
    uint32_t vs = glCreateShader(GL_VERTEX_SHADER); glShaderSource(vs, 1, &vsS, nullptr); glCompileShader(vs);
    uint32_t fs = glCreateShader(GL_FRAGMENT_SHADER); glShaderSource(fs, 1, &fsS, nullptr); glCompileShader(fs);
    uint32_t p = glCreateProgram(); glAttachShader(p, vs); glAttachShader(p, fs); glLinkProgram(p);
    glDeleteShader(vs); glDeleteShader(fs); return p;
}
} // namespace

namespace BGE {

ViewportRenderer::ViewportRenderer() {
    m_Shader = CompileProg(kPBRVS, kPBRFS); m_SkyShader = CompileProg(kSkyVS, kSkyFS);
    m_PostShader = CompileProg(kPostVS, kPostFS); m_TerrainShader = CompileProg(kTerrainVS, kTerrainFS);
    m_FoliageShader = CompileProg(kFoliageVS, kFoliageFS); m_ParticleShader = CompileProg(kParticleVS, kParticleFS);

    float skyVerts[] = { -1,-1,0, 1,-1,0, 1,1,0, -1,-1,0, 1,1,0, -1,1,0 };
    uint32_t skyVBO; glGenVertexArrays(1, &m_SkyVAO); glGenBuffers(1, &skyVBO);
    glBindVertexArray(m_SkyVAO); glBindBuffer(GL_ARRAY_BUFFER, skyVBO); glBufferData(GL_ARRAY_BUFFER, sizeof(skyVerts), skyVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);

    glGenVertexArrays(1, &m_ParticleVAO); glGenBuffers(1, &m_ParticleVBO);
    glBindVertexArray(m_ParticleVAO); glBindBuffer(GL_ARRAY_BUFFER, m_ParticleVBO);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ParticleVertex), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(ParticleVertex), (void*)sizeof(glm::vec3));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(ParticleVertex), (void*)(sizeof(glm::vec3) + sizeof(glm::vec4)));

    float cubeVerts[] = { -0.5f,-0.5f,-0.5f, 0.5f,-0.5f,-0.5f, 0.5f,0.5f,-0.5f, -0.5f,0.5f,-0.5f, -0.5f,-0.5f,0.5f, 0.5f,-0.5f,0.5f, 0.5f,0.5f,0.5f, -0.5f,0.5f,0.5f };
    float cubeNorms[24] = {0}, cubeUVs[16] = {0}, cubeWeights[32] = {0}; uint16_t cubeJoints[32] = {0};
    uint32_t cubeIdx[] = { 0,1,2, 2,3,0, 4,5,6, 6,7,4, 0,4,7, 7,3,0, 1,5,6, 6,2,1, 3,2,6, 6,7,3, 0,1,5, 5,4,0 };
    glGenVertexArrays(1, &m_CubeMesh.vao); glGenBuffers(1, &m_CubeMesh.vboPos); glGenBuffers(1, &m_CubeMesh.vboNorm); glGenBuffers(1, &m_CubeMesh.vboUV);
    glGenBuffers(1, &m_CubeMesh.vboJoints); glGenBuffers(1, &m_CubeMesh.vboWeights); glGenBuffers(1, &m_CubeMesh.ebo);
    glBindVertexArray(m_CubeMesh.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboPos); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeVerts), cubeVerts, GL_STATIC_DRAW); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboNorm); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeNorms), cubeNorms, GL_STATIC_DRAW); glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboUV); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeUVs), cubeUVs, GL_STATIC_DRAW); glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboJoints); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeJoints), cubeJoints, GL_STATIC_DRAW); glEnableVertexAttribArray(3); glVertexAttribIPointer(3, 4, GL_UNSIGNED_SHORT, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboWeights); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeWeights), cubeWeights, GL_STATIC_DRAW); glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_CubeMesh.ebo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(cubeIdx), cubeIdx, GL_STATIC_DRAW);
    m_CubeMesh.indexCount = 36;

    float bladeVerts[] = { -0.15f,-0.5f,0.0f, 0.15f,-0.5f,0.0f, 0.0f,0.5f,0.0f };
    uint32_t bladeVBO; glGenVertexArrays(1, &m_FoliageVAO); glGenBuffers(1, &bladeVBO); glGenBuffers(1, &m_FoliageInstanceVBO);
    glBindVertexArray(m_FoliageVAO); glBindBuffer(GL_ARRAY_BUFFER, bladeVBO); glBufferData(GL_ARRAY_BUFFER, sizeof(bladeVerts), bladeVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_FoliageInstanceVBO);
    for (int i = 0; i < 4; ++i) { glEnableVertexAttribArray(3 + i); glVertexAttribPointer(3 + i, 4, GL_FLOAT, GL_FALSE, sizeof(glm::mat4), (void*)(sizeof(glm::vec4) * i)); glVertexAttribDivisor(3 + i, 1); }

    glGenVertexArrays(1, &m_TerrainVAO); glGenBuffers(1, &m_TerrainVBO); glGenBuffers(1, &m_TerrainEBO);
    Resize(m_Width, m_Height);
}

ViewportRenderer::~ViewportRenderer() {}

uint32_t ViewportRenderer::CreateGLTexture(const EmbeddedTexture& tex) {
    if (!tex.Valid) return 0;
    uint32_t id = 0; glGenTextures(1, &id); glBindTexture(GL_TEXTURE_2D, id);
    GLenum fmt = (tex.Channels == 4) ? GL_RGBA : GL_RGB;
    glTexImage2D(GL_TEXTURE_2D, 0, fmt, tex.Width, tex.Height, 0, fmt, GL_UNSIGNED_BYTE, tex.Pixels.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return id;
}

void ViewportRenderer::Resize(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0 || (m_HDRFBO && width == m_Width && height == m_Height)) return;
    m_Width = width; m_Height = height;
    if (m_HDRFBO) { glDeleteFramebuffers(1, &m_HDRFBO); glDeleteTextures(1, &m_HDRColorTex); glDeleteRenderbuffers(1, &m_HDRDepthRBO); glDeleteFramebuffers(1, &m_PostFBO); glDeleteTextures(1, &m_PostTex); }
    glGenFramebuffers(1, &m_HDRFBO); glBindFramebuffer(GL_FRAMEBUFFER, m_HDRFBO);
    glGenTextures(1, &m_HDRColorTex); glBindTexture(GL_TEXTURE_2D, m_HDRColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, m_Width, m_Height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_HDRColorTex, 0);
    glGenRenderbuffers(1, &m_HDRDepthRBO); glBindRenderbuffer(GL_RENDERBUFFER, m_HDRDepthRBO);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, m_Width, m_Height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_HDRDepthRBO);
    glGenFramebuffers(1, &m_PostFBO); glBindFramebuffer(GL_FRAMEBUFFER, m_PostFBO);
    glGenTextures(1, &m_PostTex); glBindTexture(GL_TEXTURE_2D, m_PostTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m_Width, m_Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_PostTex, 0);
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

void ViewportRenderer::UploadMeshForEntity(uint32_t entityKey, const MeshData& data) {
    if (!data.Valid) return;
    // Panels re-upload while something is being dragged, so free what this replaces.
    if (auto old = m_EntityMeshes.find(entityKey); old != m_EntityMeshes.end()) {
        GPUMesh& o = old->second;
        glDeleteVertexArrays(1, &o.vao);
        const uint32_t buffers[] = {o.vboPos, o.vboNorm, o.vboUV, o.vboJoints, o.vboWeights, o.ebo};
        glDeleteBuffers(6, buffers);
        const uint32_t textures[] = {o.albedoTex, o.normalTex};
        glDeleteTextures(2, textures);
        for (const auto& part : o.parts) glDeleteTextures(1, &part.albedoTex);
    }
    GPUMesh gm; glGenVertexArrays(1, &gm.vao);
    glGenBuffers(1, &gm.vboPos); glGenBuffers(1, &gm.vboNorm); glGenBuffers(1, &gm.vboUV);
    glGenBuffers(1, &gm.vboJoints); glGenBuffers(1, &gm.vboWeights); glGenBuffers(1, &gm.ebo);
    glBindVertexArray(gm.vao);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboPos); glBufferData(GL_ARRAY_BUFFER, data.Positions.size() * sizeof(float), data.Positions.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboNorm); glBufferData(GL_ARRAY_BUFFER, data.Normals.size() * sizeof(float), data.Normals.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboUV); glBufferData(GL_ARRAY_BUFFER, data.UVs.size() * sizeof(float), data.UVs.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    const size_t vertCount = data.Positions.size() / 3;
    std::vector<uint16_t> fallbackJoints;
    std::vector<float> fallbackWeights;
    const uint16_t* jPtr = data.Joints.data();
    size_t jBytes = data.Joints.size() * sizeof(uint16_t);
    const float* wPtr = data.Weights.data();
    size_t wBytes = data.Weights.size() * sizeof(float);
    if (jBytes < vertCount * 4 * sizeof(uint16_t)) {
        fallbackJoints.assign(vertCount * 4, 0);
        jPtr = fallbackJoints.data();
        jBytes = fallbackJoints.size() * sizeof(uint16_t);
    }
    if (wBytes < vertCount * 4 * sizeof(float)) {
        fallbackWeights.assign(vertCount * 4, 0.0f);
        wPtr = fallbackWeights.data();
        wBytes = fallbackWeights.size() * sizeof(float);
    }
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboJoints); glBufferData(GL_ARRAY_BUFFER, jBytes, jPtr, GL_STATIC_DRAW); glEnableVertexAttribArray(3); glVertexAttribIPointer(3, 4, GL_UNSIGNED_SHORT, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboWeights); glBufferData(GL_ARRAY_BUFFER, wBytes, wPtr, GL_STATIC_DRAW); glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gm.ebo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, data.Indices.size() * sizeof(uint32_t), data.Indices.data(), GL_STATIC_DRAW);
    gm.indexCount = static_cast<uint32_t>(data.Indices.size());
    gm.albedoTex = CreateGLTexture(data.AlbedoTexture); gm.normalTex = CreateGLTexture(data.NormalTexture);
    gm.hasAlbedo = (gm.albedoTex != 0); gm.hasNormal = (gm.normalTex != 0); gm.skeleton = data.Skeleton;
    for (const auto& s : data.SubMeshes)
        gm.parts.push_back({s.IndexOffset, s.IndexCount, CreateGLTexture(s.AlbedoTexture), s.BaseColorFactor, s.MetallicFactor, s.RoughnessFactor});
    m_EntityMeshes[entityKey] = std::move(gm);
}

void ViewportRenderer::Render(Scene& scene, float deltaTime, bool isPlaying, TerrainSystem* terrain, ParticleSystem* particles) {
    static float elapsed = 0.0f; elapsed += deltaTime;
    m_Stats = {};
    auto t0 = Clock::now();

    if (terrain && terrain->IsDirty()) {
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

    glBindFramebuffer(GL_FRAMEBUFFER, m_HDRFBO); glViewport(0, 0, m_Width, m_Height);
    glEnable(GL_DEPTH_TEST); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glm::mat4 vp = GetProjectionMatrix() * GetViewMatrix();

    glDepthMask(GL_FALSE); glUseProgram(m_SkyShader);
    glUniformMatrix4fv(glGetUniformLocation(m_SkyShader, "uInvVP"), 1, GL_FALSE, glm::value_ptr(glm::inverse(vp)));
    glBindVertexArray(m_SkyVAO); glDrawArrays(GL_TRIANGLES, 0, 6); m_Stats.DrawCalls++;
    glDepthMask(GL_TRUE);

    if (m_TerrainIndexCount > 0) {
        glUseProgram(m_TerrainShader); glUniformMatrix4fv(glGetUniformLocation(m_TerrainShader, "uVP"), 1, GL_FALSE, glm::value_ptr(vp));
        // Floors usually lie exactly on flat terrain; push it back so it never flickers through them.
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.0f, 4.0f);
        glBindVertexArray(m_TerrainVAO); glDrawElements(GL_TRIANGLES, m_TerrainIndexCount, GL_UNSIGNED_INT, nullptr); m_Stats.DrawCalls++;
        glDisable(GL_POLYGON_OFFSET_FILL);
    }
    if (m_FoliageInstanceCount > 0) {
        glUseProgram(m_FoliageShader); glUniformMatrix4fv(glGetUniformLocation(m_FoliageShader, "uVP"), 1, GL_FALSE, glm::value_ptr(vp));
        glUniform1f(glGetUniformLocation(m_FoliageShader, "uTime"), elapsed);
        glBindVertexArray(m_FoliageVAO); glDrawArraysInstanced(GL_TRIANGLES, 0, 3, m_FoliageInstanceCount); m_Stats.DrawCalls++;
    }
    auto t1 = Clock::now();
    m_Stats.SkyTerrainMs = std::chrono::duration<float, std::milli>(t1 - t0).count();

    std::lock_guard<std::mutex> lock(scene.Mutex());
    glUseProgram(m_Shader); glUniform3fv(glGetUniformLocation(m_Shader, "uCamPos"), 1, glm::value_ptr(m_CamPos));
    glm::vec4 lPosType[8], lColInt[8], lDirRange[8]; glm::vec2 lCutoffs[8]; int lCount = 0;
    for (auto le : scene.Registry().view<TransformComponent, LightComponent>()) {
        if (lCount >= 8) break;
        const auto& ltc = scene.Registry().get<TransformComponent>(le); const auto& lc = scene.Registry().get<LightComponent>(le);
        lPosType[lCount] = glm::vec4(ltc.Position, static_cast<float>(lc.Type)); lColInt[lCount] = glm::vec4(lc.Color, lc.Intensity);
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), glm::radians(ltc.Rotation.y), {0,1,0}) * glm::rotate(glm::mat4(1.0f), glm::radians(ltc.Rotation.x), {1,0,0});
        lDirRange[lCount] = glm::vec4(glm::normalize(glm::vec3(rot * glm::vec4(0, -1, 0, 0))), lc.Range);
        lCutoffs[lCount] = glm::vec2(glm::cos(glm::radians(lc.InnerCutoffDeg)), glm::cos(glm::radians(lc.OuterCutoffDeg)));
        lCount++;
    }
    glUniform1i(glGetUniformLocation(m_Shader, "uLightCount"), lCount);
    if (lCount > 0) {
        glUniform4fv(glGetUniformLocation(m_Shader, "uLightPosType"), lCount, glm::value_ptr(lPosType[0]));
        glUniform4fv(glGetUniformLocation(m_Shader, "uLightColorInt"), lCount, glm::value_ptr(lColInt[0]));
        glUniform4fv(glGetUniformLocation(m_Shader, "uLightDirRange"), lCount, glm::value_ptr(lDirRange[0]));
        glUniform2fv(glGetUniformLocation(m_Shader, "uLightSpotCutoffs"), lCount, glm::value_ptr(lCutoffs[0]));
    }

    for (auto e : scene.Registry().view<TransformComponent, MeshRendererComponent>()) {
        const auto& tc = scene.Registry().get<TransformComponent>(e); const auto& mc = scene.Registry().get<MeshRendererComponent>(e);
        glm::mat4 model = tc.GetTransform(); glm::mat4 mvp = vp * model;
        glUniformMatrix4fv(glGetUniformLocation(m_Shader, "uMVP"), 1, GL_FALSE, glm::value_ptr(mvp));
        glUniformMatrix4fv(glGetUniformLocation(m_Shader, "uModel"), 1, GL_FALSE, glm::value_ptr(model));
        glUniform4fv(glGetUniformLocation(m_Shader, "uColor"), 1, glm::value_ptr(mc.BaseColor));
        glUniform1f(glGetUniformLocation(m_Shader, "uMetallic"), mc.Metallic); glUniform1f(glGetUniformLocation(m_Shader, "uRoughness"), mc.Roughness);
        uint32_t key = static_cast<uint32_t>(e);
        const GPUMesh& gm = m_EntityMeshes.contains(key) ? m_EntityMeshes[key] : m_CubeMesh;
        bool skinned = gm.skeleton.HasSkin && scene.Registry().all_of<AnimatorComponent>(e);
        glUniform1i(glGetUniformLocation(m_Shader, "uUseSkin"), skinned ? 1 : 0);
        if (skinned) {
            auto& ac = scene.Registry().get<AnimatorComponent>(e);
            if (!ac.ActiveClip.empty() && !gm.skeleton.Clips.empty()) {
                int resolved = gm.skeleton.FindClipIndex(ac.ActiveClip);
                if (resolved != ac.ClipIndex) {
                    ac.PreviousClipIndex = ac.ClipIndex;
                    ac.PreviousTime = ac.CurrentTime;
                    ac.ClipIndex = resolved;
                    ac.CurrentTime = 0.0f;
                    ac.BlendElapsed = 0.0f;
                }
            }
            if (isPlaying && ac.Playing) {
                ac.CurrentTime += deltaTime * ac.PlaybackSpeed;
                ac.PreviousTime += deltaTime * ac.PlaybackSpeed;
                if (ac.BlendElapsed < ac.BlendDuration) {
                    ac.BlendElapsed = std::min(ac.BlendDuration, ac.BlendElapsed + deltaTime);
                }
            }
            float blendAlpha = (ac.BlendDuration > 0.0001f) ? (ac.BlendElapsed / ac.BlendDuration) : 1.0f;
            auto bones = gm.skeleton.EvaluateBoneMatrices(ac.CurrentTime, ac.ClipIndex, ac.PreviousClipIndex, ac.PreviousTime, blendAlpha);
            glUniformMatrix4fv(glGetUniformLocation(m_Shader, "uBones"), std::min(64, (int)bones.size()), GL_FALSE, glm::value_ptr(bones[0]));
        }
        glUniform1i(glGetUniformLocation(m_Shader, "uHasAlbedo"), gm.hasAlbedo ? 1 : 0); glUniform1i(glGetUniformLocation(m_Shader, "uHasNormal"), gm.hasNormal ? 1 : 0);
        if (gm.hasAlbedo) { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, gm.albedoTex); glUniform1i(glGetUniformLocation(m_Shader, "uAlbedoMap"), 0); }
        if (gm.hasNormal) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, gm.normalTex); glUniform1i(glGetUniformLocation(m_Shader, "uNormalMap"), 1); }
        if (!gm.parts.empty()) {
            // One mesh, several materials: each part brings its own finish, tinted by the entity's colour.
            glBindVertexArray(gm.vao);
            glUniform1i(glGetUniformLocation(m_Shader, "uAlbedoMap"), 0);
            for (int pass = 0; pass < 2; ++pass) for (const auto& part : gm.parts) {
                glm::vec4 color = part.color * mc.BaseColor;
                if ((color.a < 0.99f) != (pass == 1)) continue;
                if (pass == 1) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
                glUniform4fv(glGetUniformLocation(m_Shader, "uColor"), 1, glm::value_ptr(color));
                glUniform1f(glGetUniformLocation(m_Shader, "uMetallic"), part.metallic); glUniform1f(glGetUniformLocation(m_Shader, "uRoughness"), part.roughness);
                glUniform1i(glGetUniformLocation(m_Shader, "uHasAlbedo"), part.albedoTex ? 1 : 0);
                glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, part.albedoTex);
                glDrawElements(GL_TRIANGLES, part.indexCount, GL_UNSIGNED_INT, reinterpret_cast<const void*>(static_cast<uintptr_t>(part.indexOffset) * sizeof(uint32_t)));
                m_Stats.DrawCalls++;
            }
            glDisable(GL_BLEND);
            continue;
        }
        if (mc.BaseColor.a < 0.99f) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
        glBindVertexArray(gm.vao); glDrawElements(GL_TRIANGLES, gm.indexCount, GL_UNSIGNED_INT, nullptr); m_Stats.DrawCalls++;
        glDisable(GL_BLEND);
    }
    auto t2 = Clock::now();
    m_Stats.PBRPassMs = std::chrono::duration<float, std::milli>(t2 - t1).count();

    if (particles && !particles->GetRenderVertices().empty()) {
        const auto& verts = particles->GetRenderVertices();
        m_Stats.ActiveParticles = static_cast<uint32_t>(verts.size());
        glEnable(GL_PROGRAM_POINT_SIZE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); glDepthMask(GL_FALSE);
        glUseProgram(m_ParticleShader); glUniformMatrix4fv(glGetUniformLocation(m_ParticleShader, "uVP"), 1, GL_FALSE, glm::value_ptr(vp));
        glBindVertexArray(m_ParticleVAO); glBindBuffer(GL_ARRAY_BUFFER, m_ParticleVBO);
        glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(ParticleVertex), verts.data(), GL_DYNAMIC_DRAW);
        glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(verts.size())); m_Stats.DrawCalls++;
        glDepthMask(GL_TRUE); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    auto t3 = Clock::now();
    m_Stats.ParticlePassMs = std::chrono::duration<float, std::milli>(t3 - t2).count();

    glBindFramebuffer(GL_FRAMEBUFFER, m_PostFBO); glViewport(0, 0, m_Width, m_Height);
    glDisable(GL_DEPTH_TEST); glUseProgram(m_PostShader);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, m_HDRColorTex);
    glUniform1i(glGetUniformLocation(m_PostShader, "uHDRTex"), 0);
    glUniform1i(glGetUniformLocation(m_PostShader, "uEnableBloom"), m_PostSettings.EnableBloom ? 1 : 0);
    glUniform1i(glGetUniformLocation(m_PostShader, "uEnableACES"), m_PostSettings.EnableACES ? 1 : 0);
    glUniform1i(glGetUniformLocation(m_PostShader, "uEnableFXAA"), m_PostSettings.EnableFXAA ? 1 : 0);
    glUniform1f(glGetUniformLocation(m_PostShader, "uExposure"), m_PostSettings.Exposure);
    glUniform1f(glGetUniformLocation(m_PostShader, "uBloomThresh"), m_PostSettings.BloomThreshold);
    glUniform1f(glGetUniformLocation(m_PostShader, "uBloomInt"), m_PostSettings.BloomIntensity);
    glBindVertexArray(m_SkyVAO); glDrawArrays(GL_TRIANGLES, 0, 6); m_Stats.DrawCalls++;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_Stats.PostFXMs = std::chrono::duration<float, std::milli>(Clock::now() - t3).count();
}

} // namespace BGE
