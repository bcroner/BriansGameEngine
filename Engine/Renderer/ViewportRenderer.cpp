#include "ViewportRenderer.hpp"
#include "../ECS/Components.hpp"
#include <OpenGL/gl3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>

namespace {
const char* kShadowVS = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 uLightSpaceMVP;
void main() { gl_Position = uLightSpaceMVP * vec4(aPos, 1.0); }
)";
const char* kShadowFS = R"(
#version 330 core
void main() {}
)";
const char* kSkyVS = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 uInvVP;
out vec3 vRayDir;
void main() {
    vec4 farPos = uInvVP * vec4(aPos.xy, 1.0, 1.0);
    vRayDir = farPos.xyz / farPos.w;
    gl_Position = vec4(aPos.xy, 0.9999, 1.0);
}
)";
const char* kSkyFS = R"(
#version 330 core
in vec3 vRayDir;
out vec4 FragColor;
void main() {
    vec3 d = normalize(vRayDir);
    vec3 horizon = vec3(0.45, 0.56, 0.70);
    vec3 zenith  = vec3(0.11, 0.21, 0.38);
    vec3 ground  = vec3(0.12, 0.13, 0.15);
    vec3 sky = mix(horizon, zenith, pow(clamp(d.y, 0.0, 1.0), 0.65));
    vec3 col = (d.y >= 0.0) ? sky : mix(horizon, ground, pow(clamp(-d.y * 4.0, 0.0, 1.0), 0.6));
    float sun = pow(max(dot(d, normalize(vec3(0.6, 1.0, 0.4))), 0.0), 256.0);
    FragColor = vec4(col + vec3(1.0, 0.95, 0.85) * sun * 1.4, 1.0);
}
)";

const char* kPBRVS = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aUV;
layout (location = 3) in uvec4 aJoints;
layout (location = 4) in vec4 aWeights;
uniform mat4 uMVP; uniform mat4 uModel; uniform mat4 uLightSpace;
uniform int uUseSkin;
uniform mat4 uBones[64];
out vec3 vWorldPos; out vec3 vNormal; out vec2 vUV; out vec4 vLightSpacePos;
void main() {
    vec4 localPos = vec4(aPos, 1.0);
    vec3 localNorm = aNormal;
    if (uUseSkin == 1) {
        mat4 skinMat = aWeights.x * uBones[aJoints.x] + aWeights.y * uBones[aJoints.y]
                     + aWeights.z * uBones[aJoints.z] + aWeights.w * uBones[aJoints.w];
        localPos = skinMat * localPos;
        localNorm = mat3(skinMat) * localNorm;
    }
    vec4 wp = uModel * localPos;
    vWorldPos = wp.xyz;
    vNormal = mat3(transpose(inverse(uModel))) * localNorm;
    vUV = aUV;
    vLightSpacePos = uLightSpace * wp;
    gl_Position = uMVP * localPos;
}
)";

const char* kPBRFS = R"(
#version 330 core
in vec3 vWorldPos; in vec3 vNormal; in vec2 vUV; in vec4 vLightSpacePos;
uniform vec4 uColor; uniform float uMetallic; uniform float uRoughness; uniform vec3 uCamPos;
uniform sampler2D uAlbedoMap; uniform sampler2D uNormalMap; uniform sampler2D uShadowMap;
uniform int uHasAlbedo; uniform int uHasNormal;

uniform int uLightCount;
uniform vec4 uLightPosType[8];
uniform vec4 uLightColorInt[8];
uniform vec4 uLightDirRange[8];
uniform vec2 uLightSpotCutoffs[8];
out vec4 FragColor;

float CalcShadow(vec4 lsPos, vec3 N, vec3 L) {
    vec3 proj = lsPos.xyz / lsPos.w * 0.5 + 0.5;
    if (proj.z > 1.0 || proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) return 0.0;
    float bias = max(0.004 * (1.0 - dot(N, L)), 0.001);
    return (proj.z - bias > texture(uShadowMap, proj.xy).r) ? 1.0 : 0.0;
}

void main() {
    vec3 albedo = uColor.rgb;
    if (uHasAlbedo == 1) albedo *= texture(uAlbedoMap, vUV).rgb;
    vec3 N = normalize(vNormal);
    if (length(N) < 0.01) N = normalize(cross(dFdx(vWorldPos), dFdy(vWorldPos)));
    if (uHasNormal == 1) N = normalize(N + (texture(uNormalMap, vUV).xyz * 2.0 - 1.0) * 0.5);
    vec3 V = normalize(uCamPos - vWorldPos);
    float shininess = mix(128.0, 8.0, clamp(uRoughness, 0.05, 1.0));

    vec3 L = normalize(vec3(0.6, 1.0, 0.4));
    vec3 H = normalize(V + L);
    float shadow = CalcShadow(vLightSpacePos, N, L);
    vec3 totalLight = albedo * 0.22;
    totalLight += albedo * max(dot(N, L), 0.0) * (1.0 - shadow * 0.75);
    totalLight += vec3(1.0, 0.98, 0.95) * pow(max(dot(N, H), 0.0), shininess) * mix(0.25, 1.0, uMetallic) * (1.0 - shadow);

    for (int i = 0; i < uLightCount; ++i) {
        vec3 lPos = uLightPosType[i].xyz;
        int lType = int(uLightPosType[i].w);
        vec3 lCol = uLightColorInt[i].rgb * uLightColorInt[i].a;
        float range = max(0.1, uLightDirRange[i].w);
        vec3 toL = lPos - vWorldPos;
        float dist = length(toL);
        if (dist > range) continue;
        vec3 ld = toL / dist;
        float atten = pow(1.0 - dist / range, 2.0);
        if (lType == 1) {
            float theta = dot(ld, normalize(-uLightDirRange[i].xyz));
            float eps = max(0.001, uLightSpotCutoffs[i].x - uLightSpotCutoffs[i].y);
            atten *= clamp((theta - uLightSpotCutoffs[i].y) / eps, 0.0, 1.0);
        }
        vec3 lh = normalize(V + ld);
        float ndotl = max(dot(N, ld), 0.0);
        float sp = pow(max(dot(N, lh), 0.0), shininess) * mix(0.25, 1.0, uMetallic);
        totalLight += (albedo * ndotl + lCol * sp) * lCol * atten;
    }

    FragColor = vec4(totalLight, uColor.a);
}
)";

const char* kGridVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
uniform mat4 uVP;
out vec3 vPos;
void main(){vPos=aPos;gl_Position=uVP*vec4(aPos,1.0);}
)";
const char* kGridFS = R"(#version 330 core
in vec3 vPos;
out vec4 FragColor;
void main(){vec2 g=abs(fract(vPos.xz-0.5)-0.5)/fwidth(vPos.xz);float a=1.0-min(min(g.x,g.y),1.0);float f=max(0.0,1.0-length(vPos.xz)/30.0);FragColor=vec4(0.65,0.70,0.78,a*0.45*f);}
)";

uint32_t CompileProg(const char* vsS, const char* fsS) {
    uint32_t vs = glCreateShader(GL_VERTEX_SHADER); glShaderSource(vs, 1, &vsS, nullptr); glCompileShader(vs);
    uint32_t fs = glCreateShader(GL_FRAGMENT_SHADER); glShaderSource(fs, 1, &fsS, nullptr); glCompileShader(fs);
    uint32_t p = glCreateProgram(); glAttachShader(p, vs); glAttachShader(p, fs); glLinkProgram(p);
    glDeleteShader(vs); glDeleteShader(fs);
    return p;
}
} // namespace

namespace BGE {

ViewportRenderer::ViewportRenderer() {
    m_Shader = CompileProg(kPBRVS, kPBRFS);
    m_GridShader = CompileProg(kGridVS, kGridFS);
    m_ShadowShader = CompileProg(kShadowVS, kShadowFS);
    m_SkyShader = CompileProg(kSkyVS, kSkyFS);

    glGenFramebuffers(1, &m_ShadowFBO); glGenTextures(1, &m_ShadowDepthTex);
    glBindTexture(GL_TEXTURE_2D, m_ShadowDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, 2048, 2048, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    float border[4] = {1.0f, 1.0f, 1.0f, 1.0f}; glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glBindFramebuffer(GL_FRAMEBUFFER, m_ShadowFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_ShadowDepthTex, 0);
    glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE); glBindFramebuffer(GL_FRAMEBUFFER, 0);

    float skyVerts[] = { -1,-1,0, 1,-1,0, 1,1,0, -1,-1,0, 1,1,0, -1,1,0 };
    uint32_t skyVBO; glGenVertexArrays(1, &m_SkyVAO); glGenBuffers(1, &skyVBO);
    glBindVertexArray(m_SkyVAO); glBindBuffer(GL_ARRAY_BUFFER, skyVBO); glBufferData(GL_ARRAY_BUFFER, sizeof(skyVerts), skyVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);

    float cubeVerts[] = { -0.5f,-0.5f,-0.5f, 0.5f,-0.5f,-0.5f, 0.5f,0.5f,-0.5f, -0.5f,0.5f,-0.5f, -0.5f,-0.5f,0.5f, 0.5f,-0.5f,0.5f, 0.5f,0.5f,0.5f, -0.5f,0.5f,0.5f };
    float cubeNorms[24] = {0}, cubeUVs[16] = {0}, cubeWeights[32] = {0};
    uint16_t cubeJoints[32] = {0};
    uint32_t cubeIdx[] = { 0,1,2, 2,3,0, 4,5,6, 6,7,4, 0,4,7, 7,3,0, 1,5,6, 6,2,1, 3,2,6, 6,7,3, 0,1,5, 5,4,0 };
    glGenVertexArrays(1, &m_CubeMesh.vao);
    glGenBuffers(1, &m_CubeMesh.vboPos); glGenBuffers(1, &m_CubeMesh.vboNorm); glGenBuffers(1, &m_CubeMesh.vboUV);
    glGenBuffers(1, &m_CubeMesh.vboJoints); glGenBuffers(1, &m_CubeMesh.vboWeights); glGenBuffers(1, &m_CubeMesh.ebo);
    glBindVertexArray(m_CubeMesh.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboPos); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeVerts), cubeVerts, GL_STATIC_DRAW); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboNorm); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeNorms), cubeNorms, GL_STATIC_DRAW); glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboUV); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeUVs), cubeUVs, GL_STATIC_DRAW); glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboJoints); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeJoints), cubeJoints, GL_STATIC_DRAW); glEnableVertexAttribArray(3); glVertexAttribIPointer(3, 4, GL_UNSIGNED_SHORT, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboWeights); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeWeights), cubeWeights, GL_STATIC_DRAW); glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_CubeMesh.ebo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(cubeIdx), cubeIdx, GL_STATIC_DRAW);
    m_CubeMesh.indexCount = 36;

    float gridVerts[] = { -30,0,-30, 30,0,-30, 30,0,30, -30,0,-30, 30,0,30, -30,0,30 };
    uint32_t gridVBO; glGenVertexArrays(1, &m_GridVAO); glGenBuffers(1, &gridVBO);
    glBindVertexArray(m_GridVAO); glBindBuffer(GL_ARRAY_BUFFER, gridVBO); glBufferData(GL_ARRAY_BUFFER, sizeof(gridVerts), gridVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    Resize(m_Width, m_Height);
}

ViewportRenderer::~ViewportRenderer() {
    if (m_FBO) glDeleteFramebuffers(1, &m_FBO);
    if (m_ColorTex) glDeleteTextures(1, &m_ColorTex);
    if (m_DepthRBO) glDeleteRenderbuffers(1, &m_DepthRBO);
    if (m_ShadowFBO) glDeleteFramebuffers(1, &m_ShadowFBO);
    if (m_ShadowDepthTex) glDeleteTextures(1, &m_ShadowDepthTex);
}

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
    if (width == 0 || height == 0 || (m_FBO && width == m_Width && height == m_Height)) return;
    m_Width = width; m_Height = height;
    if (m_FBO) { glDeleteFramebuffers(1, &m_FBO); glDeleteTextures(1, &m_ColorTex); glDeleteRenderbuffers(1, &m_DepthRBO); }
    glGenFramebuffers(1, &m_FBO); glBindFramebuffer(GL_FRAMEBUFFER, m_FBO);
    glGenTextures(1, &m_ColorTex); glBindTexture(GL_TEXTURE_2D, m_ColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m_Width, m_Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_ColorTex, 0);
    glGenRenderbuffers(1, &m_DepthRBO); glBindRenderbuffer(GL_RENDERBUFFER, m_DepthRBO);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, m_Width, m_Height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_DepthRBO);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

glm::vec3 ViewportRenderer::GetCameraForward() const {
    return glm::normalize(glm::vec3(cos(glm::radians(m_Yaw))*cos(glm::radians(m_Pitch)), sin(glm::radians(m_Pitch)), sin(glm::radians(m_Yaw))*cos(glm::radians(m_Pitch))));
}

void ViewportRenderer::UpdateCamera(float dt, bool hovered, bool rmb, float dx, float dy, bool fwd, bool back, bool left, bool right, bool up, bool down) {
    if (!hovered || !rmb) return;
    m_Yaw += dx * 0.15f; m_Pitch = glm::clamp(m_Pitch - dy * 0.15f, -89.0f, 89.0f);
    glm::vec3 front = GetCameraForward();
    glm::vec3 rightVec = glm::normalize(glm::cross(front, glm::vec3(0, 1, 0)));
    float speed = 6.0f * dt;
    if (fwd) m_CamPos += front * speed; if (back) m_CamPos -= front * speed;
    if (right) m_CamPos += rightVec * speed; if (left) m_CamPos -= rightVec * speed;
    if (up) m_CamPos.y += speed; if (down) m_CamPos.y -= speed;
}

glm::mat4 ViewportRenderer::GetViewMatrix() const { return glm::lookAt(m_CamPos, m_CamPos + GetCameraForward(), glm::vec3(0, 1, 0)); }
glm::mat4 ViewportRenderer::GetProjectionMatrix() const { return glm::perspective(glm::radians(60.0f), static_cast<float>(m_Width) / m_Height, 0.1f, 200.0f); }

void ViewportRenderer::UploadMeshForEntity(uint32_t entityKey, const MeshData& data) {
    if (!data.Valid) return;
    GPUMesh gm; glGenVertexArrays(1, &gm.vao);
    glGenBuffers(1, &gm.vboPos); glGenBuffers(1, &gm.vboNorm); glGenBuffers(1, &gm.vboUV);
    glGenBuffers(1, &gm.vboJoints); glGenBuffers(1, &gm.vboWeights); glGenBuffers(1, &gm.ebo);
    glBindVertexArray(gm.vao);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboPos); glBufferData(GL_ARRAY_BUFFER, data.Positions.size() * sizeof(float), data.Positions.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboNorm); glBufferData(GL_ARRAY_BUFFER, data.Normals.size() * sizeof(float), data.Normals.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboUV); glBufferData(GL_ARRAY_BUFFER, data.UVs.size() * sizeof(float), data.UVs.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboJoints); glBufferData(GL_ARRAY_BUFFER, data.Joints.size() * sizeof(uint16_t), data.Joints.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(3); glVertexAttribIPointer(3, 4, GL_UNSIGNED_SHORT, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboWeights); glBufferData(GL_ARRAY_BUFFER, data.Weights.size() * sizeof(float), data.Weights.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gm.ebo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, data.Indices.size() * sizeof(uint32_t), data.Indices.data(), GL_STATIC_DRAW);
    gm.indexCount = static_cast<uint32_t>(data.Indices.size());
    gm.albedoTex = CreateGLTexture(data.AlbedoTexture); gm.normalTex = CreateGLTexture(data.NormalTexture);
    gm.hasAlbedo = (gm.albedoTex != 0); gm.hasNormal = (gm.normalTex != 0);
    gm.skeleton = data.Skeleton;
    m_EntityMeshes[entityKey] = std::move(gm);
}

void ViewportRenderer::Render(Scene& scene, float deltaTime, bool isPlaying) {
    glm::mat4 lightProj = glm::ortho(-18.0f, 18.0f, -18.0f, 18.0f, 1.0f, 50.0f);
    glm::mat4 lightView = glm::lookAt(glm::vec3(9.0f, 15.0f, 6.0f), glm::vec3(0.0f), glm::vec3(0, 1, 0));
    glm::mat4 lightSpace = lightProj * lightView;

    std::lock_guard<std::mutex> lock(scene.Mutex());
    auto regView = scene.Registry().view<TransformComponent, MeshRendererComponent>();

    glBindFramebuffer(GL_FRAMEBUFFER, m_ShadowFBO); glViewport(0, 0, 2048, 2048);
    glEnable(GL_DEPTH_TEST); glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(m_ShadowShader);
    for (auto e : regView) {
        glm::mat4 lsMVP = lightSpace * regView.get<TransformComponent>(e).GetTransform();
        glUniformMatrix4fv(glGetUniformLocation(m_ShadowShader, "uLightSpaceMVP"), 1, GL_FALSE, glm::value_ptr(lsMVP));
        uint32_t key = static_cast<uint32_t>(e);
        const GPUMesh& gm = m_EntityMeshes.contains(key) ? m_EntityMeshes[key] : m_CubeMesh;
        glBindVertexArray(gm.vao); glDrawElements(GL_TRIANGLES, gm.indexCount, GL_UNSIGNED_INT, nullptr);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, m_FBO); glViewport(0, 0, m_Width, m_Height);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glm::mat4 vp = GetProjectionMatrix() * GetViewMatrix();
    glDepthMask(GL_FALSE); glUseProgram(m_SkyShader);
    glUniformMatrix4fv(glGetUniformLocation(m_SkyShader, "uInvVP"), 1, GL_FALSE, glm::value_ptr(glm::inverse(vp)));
    glBindVertexArray(m_SkyVAO); glDrawArrays(GL_TRIANGLES, 0, 6);
    glDepthMask(GL_TRUE);

    glUseProgram(m_Shader);
    glUniform3fv(glGetUniformLocation(m_Shader, "uCamPos"), 1, glm::value_ptr(m_CamPos));
    glUniformMatrix4fv(glGetUniformLocation(m_Shader, "uLightSpace"), 1, GL_FALSE, glm::value_ptr(lightSpace));
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, m_ShadowDepthTex);
    glUniform1i(glGetUniformLocation(m_Shader, "uShadowMap"), 2);

    glm::vec4 lPosType[8], lColInt[8], lDirRange[8];
    glm::vec2 lCutoffs[8];
    int lCount = 0;
    for (auto le : scene.Registry().view<TransformComponent, LightComponent>()) {
        if (lCount >= 8) break;
        const auto& ltc = scene.Registry().get<TransformComponent>(le);
        const auto& lc = scene.Registry().get<LightComponent>(le);
        lPosType[lCount] = glm::vec4(ltc.Position, static_cast<float>(lc.Type));
        lColInt[lCount] = glm::vec4(lc.Color, lc.Intensity);
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), glm::radians(ltc.Rotation.y), {0,1,0}) * glm::rotate(glm::mat4(1.0f), glm::radians(ltc.Rotation.x), {1,0,0});
        glm::vec3 dir = glm::normalize(glm::vec3(rot * glm::vec4(0, -1, 0, 0)));
        lDirRange[lCount] = glm::vec4(dir, lc.Range);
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

    for (auto e : regView) {
        const auto& tc = regView.get<TransformComponent>(e); const auto& mc = regView.get<MeshRendererComponent>(e);
        glm::mat4 model = tc.GetTransform(); glm::mat4 mvp = vp * model;
        glUniformMatrix4fv(glGetUniformLocation(m_Shader, "uMVP"), 1, GL_FALSE, glm::value_ptr(mvp));
        glUniformMatrix4fv(glGetUniformLocation(m_Shader, "uModel"), 1, GL_FALSE, glm::value_ptr(model));
        glUniform4fv(glGetUniformLocation(m_Shader, "uColor"), 1, glm::value_ptr(mc.BaseColor));
        glUniform1f(glGetUniformLocation(m_Shader, "uMetallic"), mc.Metallic);
        glUniform1f(glGetUniformLocation(m_Shader, "uRoughness"), mc.Roughness);
        uint32_t key = static_cast<uint32_t>(e);
        const GPUMesh& gm = m_EntityMeshes.contains(key) ? m_EntityMeshes[key] : m_CubeMesh;

        bool skinned = gm.skeleton.HasSkin && scene.Registry().all_of<AnimatorComponent>(e);
        glUniform1i(glGetUniformLocation(m_Shader, "uUseSkin"), skinned ? 1 : 0);
        if (skinned) {
            auto& ac = scene.Registry().get<AnimatorComponent>(e);
            if (isPlaying && ac.Playing) ac.CurrentTime += deltaTime * ac.PlaybackSpeed;
            auto bones = gm.skeleton.EvaluateBoneMatrices(ac.CurrentTime);
            int bCount = std::min(64, static_cast<int>(bones.size()));
            glUniformMatrix4fv(glGetUniformLocation(m_Shader, "uBones"), bCount, GL_FALSE, glm::value_ptr(bones[0]));
        }

        glUniform1i(glGetUniformLocation(m_Shader, "uHasAlbedo"), gm.hasAlbedo ? 1 : 0);
        glUniform1i(glGetUniformLocation(m_Shader, "uHasNormal"), gm.hasNormal ? 1 : 0);
        if (gm.hasAlbedo) { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, gm.albedoTex); glUniform1i(glGetUniformLocation(m_Shader, "uAlbedoMap"), 0); }
        if (gm.hasNormal) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, gm.normalTex); glUniform1i(glGetUniformLocation(m_Shader, "uNormalMap"), 1); }
        glBindVertexArray(gm.vao); glDrawElements(GL_TRIANGLES, gm.indexCount, GL_UNSIGNED_INT, nullptr);
    }

    glUseProgram(m_GridShader); glUniformMatrix4fv(glGetUniformLocation(m_GridShader, "uVP"), 1, GL_FALSE, glm::value_ptr(vp));
    glBindVertexArray(m_GridVAO); glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

} // namespace BGE
