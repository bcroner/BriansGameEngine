#include "ViewportRenderer.hpp"
#include "../ECS/Components.hpp"
#include <OpenGL/gl3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace {
const char* kPBRVS = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aUV;
uniform mat4 uMVP;
uniform mat4 uModel;
out vec3 vWorldPos; out vec3 vNormal; out vec2 vUV;
void main() {
    vWorldPos = vec3(uModel * vec4(aPos, 1.0));
    vNormal = mat3(transpose(inverse(uModel))) * aNormal;
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* kPBRFS = R"(
#version 330 core
in vec3 vWorldPos; in vec3 vNormal; in vec2 vUV;
uniform vec4 uColor; uniform float uMetallic; uniform float uRoughness; uniform vec3 uCamPos;
uniform sampler2D uAlbedoMap; uniform sampler2D uNormalMap;
uniform int uHasAlbedo; uniform int uHasNormal;
out vec4 FragColor;
void main() {
    vec3 albedo = uColor.rgb;
    if (uHasAlbedo == 1) albedo *= texture(uAlbedoMap, vUV).rgb;
    vec3 N = normalize(vNormal);
    if (length(N) < 0.01) N = normalize(cross(dFdx(vWorldPos), dFdy(vWorldPos)));
    if (uHasNormal == 1) N = normalize(N + (texture(uNormalMap, vUV).xyz * 2.0 - 1.0) * 0.5);
    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 L = normalize(vec3(0.6, 1.0, 0.4));
    vec3 H = normalize(V + L);
    float diff = max(dot(N, L), 0.18);
    float shininess = mix(128.0, 8.0, clamp(uRoughness, 0.05, 1.0));
    float spec = pow(max(dot(N, H), 0.0), shininess) * mix(0.25, 1.0, uMetallic);
    FragColor = vec4(albedo * diff + vec3(1.0, 0.98, 0.95) * spec, uColor.a);
}
)";

const char* kGridVS = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 uVP;
out vec3 vPos;
void main() { vPos = aPos; gl_Position = uVP * vec4(aPos, 1.0); }
)";

const char* kGridFS = R"(
#version 330 core
in vec3 vPos;
out vec4 FragColor;
void main() {
    vec2 grid = abs(fract(vPos.xz - 0.5) - 0.5) / fwidth(vPos.xz);
    float alpha = 1.0 - min(min(grid.x, grid.y), 1.0);
    float fade = max(0.0, 1.0 - length(vPos.xz) / 30.0);
    FragColor = vec4(0.45, 0.48, 0.52, alpha * 0.5 * fade);
}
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
    float cubeVerts[] = { -0.5f,-0.5f,-0.5f, 0.5f,-0.5f,-0.5f, 0.5f,0.5f,-0.5f, -0.5f,0.5f,-0.5f, -0.5f,-0.5f,0.5f, 0.5f,-0.5f,0.5f, 0.5f,0.5f,0.5f, -0.5f,0.5f,0.5f };
    float cubeNorms[24] = {0}, cubeUVs[16] = {0};
    uint32_t cubeIdx[] = { 0,1,2, 2,3,0, 4,5,6, 6,7,4, 0,4,7, 7,3,0, 1,5,6, 6,2,1, 3,2,6, 6,7,3, 0,1,5, 5,4,0 };
    glGenVertexArrays(1, &m_CubeMesh.vao); glGenBuffers(1, &m_CubeMesh.vboPos); glGenBuffers(1, &m_CubeMesh.vboNorm); glGenBuffers(1, &m_CubeMesh.vboUV); glGenBuffers(1, &m_CubeMesh.ebo);
    glBindVertexArray(m_CubeMesh.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboPos); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeVerts), cubeVerts, GL_STATIC_DRAW); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboNorm); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeNorms), cubeNorms, GL_STATIC_DRAW); glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vboUV); glBufferData(GL_ARRAY_BUFFER, sizeof(cubeUVs), cubeUVs, GL_STATIC_DRAW); glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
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
}

uint32_t ViewportRenderer::CreateGLTexture(const EmbeddedTexture& tex) {
    if (!tex.Valid) return 0;
    uint32_t id = 0; glGenTextures(1, &id); glBindTexture(GL_TEXTURE_2D, id);
    GLenum fmt = (tex.Channels == 4) ? GL_RGBA : GL_RGB;
    glTexImage2D(GL_TEXTURE_2D, 0, fmt, tex.Width, tex.Height, 0, fmt, GL_UNSIGNED_BYTE, tex.Pixels.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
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

void ViewportRenderer::UpdateCamera(float dt, bool hovered, bool rmb, float dx, float dy, bool fwd, bool back, bool left, bool right, bool up, bool down) {
    if (!hovered || !rmb) return;
    m_Yaw += dx * 0.15f; m_Pitch = glm::clamp(m_Pitch - dy * 0.15f, -89.0f, 89.0f);
    glm::vec3 front = glm::normalize(glm::vec3(cos(glm::radians(m_Yaw))*cos(glm::radians(m_Pitch)), sin(glm::radians(m_Pitch)), sin(glm::radians(m_Yaw))*cos(glm::radians(m_Pitch))));
    glm::vec3 rightVec = glm::normalize(glm::cross(front, glm::vec3(0, 1, 0)));
    float speed = 6.0f * dt;
    if (fwd) m_CamPos += front * speed; if (back) m_CamPos -= front * speed;
    if (right) m_CamPos += rightVec * speed; if (left) m_CamPos -= rightVec * speed;
    if (up) m_CamPos.y += speed; if (down) m_CamPos.y -= speed;
}

glm::mat4 ViewportRenderer::GetViewMatrix() const {
    glm::vec3 front = glm::normalize(glm::vec3(cos(glm::radians(m_Yaw))*cos(glm::radians(m_Pitch)), sin(glm::radians(m_Pitch)), sin(glm::radians(m_Yaw))*cos(glm::radians(m_Pitch))));
    return glm::lookAt(m_CamPos, m_CamPos + front, glm::vec3(0, 1, 0));
}

glm::mat4 ViewportRenderer::GetProjectionMatrix() const {
    return glm::perspective(glm::radians(60.0f), static_cast<float>(m_Width) / m_Height, 0.1f, 200.0f);
}

void ViewportRenderer::UploadMeshForEntity(uint32_t entityKey, const MeshData& data) {
    if (!data.Valid) return;
    GPUMesh gm; glGenVertexArrays(1, &gm.vao);
    glGenBuffers(1, &gm.vboPos); glGenBuffers(1, &gm.vboNorm); glGenBuffers(1, &gm.vboUV); glGenBuffers(1, &gm.ebo);
    glBindVertexArray(gm.vao);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboPos); glBufferData(GL_ARRAY_BUFFER, data.Positions.size() * sizeof(float), data.Positions.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboNorm); glBufferData(GL_ARRAY_BUFFER, data.Normals.size() * sizeof(float), data.Normals.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vboUV); glBufferData(GL_ARRAY_BUFFER, data.UVs.size() * sizeof(float), data.UVs.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gm.ebo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, data.Indices.size() * sizeof(uint32_t), data.Indices.data(), GL_STATIC_DRAW);
    gm.indexCount = static_cast<uint32_t>(data.Indices.size());
    gm.albedoTex = CreateGLTexture(data.AlbedoTexture); gm.normalTex = CreateGLTexture(data.NormalTexture);
    gm.hasAlbedo = (gm.albedoTex != 0); gm.hasNormal = (gm.normalTex != 0);
    m_EntityMeshes[entityKey] = gm;
}

void ViewportRenderer::Render(Scene& scene) {
    glBindFramebuffer(GL_FRAMEBUFFER, m_FBO); glViewport(0, 0, m_Width, m_Height);
    glEnable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.13f, 0.14f, 0.17f, 1.0f); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glm::mat4 vp = GetProjectionMatrix() * GetViewMatrix();
    glUseProgram(m_GridShader); glUniformMatrix4fv(glGetUniformLocation(m_GridShader, "uVP"), 1, GL_FALSE, glm::value_ptr(vp));
    glBindVertexArray(m_GridVAO); glDrawArrays(GL_TRIANGLES, 0, 6);

    glUseProgram(m_Shader); glUniform3fv(glGetUniformLocation(m_Shader, "uCamPos"), 1, glm::value_ptr(m_CamPos));
    std::lock_guard<std::mutex> lock(scene.Mutex());
    auto regView = scene.Registry().view<TransformComponent, MeshRendererComponent>();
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
        glUniform1i(glGetUniformLocation(m_Shader, "uHasAlbedo"), gm.hasAlbedo ? 1 : 0);
        glUniform1i(glGetUniformLocation(m_Shader, "uHasNormal"), gm.hasNormal ? 1 : 0);
        if (gm.hasAlbedo) { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, gm.albedoTex); glUniform1i(glGetUniformLocation(m_Shader, "uAlbedoMap"), 0); }
        if (gm.hasNormal) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, gm.normalTex); glUniform1i(glGetUniformLocation(m_Shader, "uNormalMap"), 1); }
        glBindVertexArray(gm.vao); glDrawElements(GL_TRIANGLES, gm.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

} // namespace BGE
