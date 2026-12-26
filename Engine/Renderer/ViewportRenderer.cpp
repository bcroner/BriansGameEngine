#include "ViewportRenderer.hpp"
#include "../ECS/Components.hpp"
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <vector>

namespace {
const char* kMeshVS = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 uMVP;
uniform mat4 uModel;
out vec3 vWorldPos;
void main() {
    vWorldPos = vec3(uModel * vec4(aPos, 1.0));
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* kMeshFS = R"(
#version 330 core
in vec3 vWorldPos;
uniform vec4 uColor;
out vec4 FragColor;
void main() {
    vec3 dx = dFdx(vWorldPos);
    vec3 dy = dFdy(vWorldPos);
    vec3 n = normalize(cross(dx, dy));
    vec3 lightDir = normalize(vec3(0.5, 1.0, 0.3));
    float diff = max(dot(n, lightDir), 0.25);
    FragColor = vec4(uColor.rgb * diff, uColor.a);
}
)";

const char* kGridVS = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 uVP;
out vec3 vPos;
void main() {
    vPos = aPos;
    gl_Position = uVP * vec4(aPos, 1.0);
}
)";

const char* kGridFS = R"(
#version 330 core
in vec3 vPos;
out vec4 FragColor;
void main() {
    vec2 coord = vPos.xz;
    vec2 grid = abs(fract(coord - 0.5) - 0.5) / fwidth(coord);
    float line = min(grid.x, grid.y);
    float alpha = 1.0 - min(line, 1.0);
    float distFade = max(0.0, 1.0 - length(coord) / 30.0);
    FragColor = vec4(0.45, 0.48, 0.52, alpha * 0.5 * distFade);
}
)";

uint32_t CompileProgram(const char* vsSrc, const char* fsSrc) {
    uint32_t vs = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vs, 1, &vsSrc, nullptr);
    glCompileShader(vs);
    uint32_t fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fs, 1, &fsSrc, nullptr);
    glCompileShader(fs);
    uint32_t prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    return prog;
}
} // namespace

namespace BGE {

ViewportRenderer::ViewportRenderer() {
    m_Shader = CompileProgram(kMeshVS, kMeshFS);
    m_GridShader = CompileProgram(kGridVS, kGridFS);

    float cubeVerts[] = {
        -0.5f,-0.5f,-0.5f,  0.5f,-0.5f,-0.5f,  0.5f, 0.5f,-0.5f, -0.5f, 0.5f,-0.5f,
        -0.5f,-0.5f, 0.5f,  0.5f,-0.5f, 0.5f,  0.5f, 0.5f, 0.5f, -0.5f, 0.5f, 0.5f
    };
    uint32_t cubeIdx[] = {
        0,1,2, 2,3,0, 4,5,6, 6,7,4, 0,4,7, 7,3,0,
        1,5,6, 6,2,1, 3,2,6, 6,7,3, 0,1,5, 5,4,0
    };
    glGenVertexArrays(1, &m_CubeMesh.vao);
    glGenBuffers(1, &m_CubeMesh.vbo);
    glGenBuffers(1, &m_CubeMesh.ebo);
    glBindVertexArray(m_CubeMesh.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeMesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(cubeVerts), cubeVerts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_CubeMesh.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(cubeIdx), cubeIdx, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    m_CubeMesh.indexCount = 36;

    float gridVerts[] = { -30,0,-30, 30,0,-30, 30,0,30, -30,0,-30, 30,0,30, -30,0,30 };
    uint32_t gridVBO;
    glGenVertexArrays(1, &m_GridVAO);
    glGenBuffers(1, &gridVBO);
    glBindVertexArray(m_GridVAO);
    glBindBuffer(GL_ARRAY_BUFFER, gridVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(gridVerts), gridVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);

    Resize(m_Width, m_Height);
}

ViewportRenderer::~ViewportRenderer() {
    if (m_FBO) glDeleteFramebuffers(1, &m_FBO);
    if (m_ColorTex) glDeleteTextures(1, &m_ColorTex);
    if (m_DepthRBO) glDeleteRenderbuffers(1, &m_DepthRBO);
}

void ViewportRenderer::Resize(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) return;
    if (m_FBO && width == m_Width && height == m_Height) return;
    m_Width = width;
    m_Height = height;

    if (m_FBO) {
        glDeleteFramebuffers(1, &m_FBO);
        glDeleteTextures(1, &m_ColorTex);
        glDeleteRenderbuffers(1, &m_DepthRBO);
    }

    glGenFramebuffers(1, &m_FBO);
    glBindFramebuffer(GL_FRAMEBUFFER, m_FBO);

    glGenTextures(1, &m_ColorTex);
    glBindTexture(GL_TEXTURE_2D, m_ColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m_Width, m_Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_ColorTex, 0);

    glGenRenderbuffers(1, &m_DepthRBO);
    glBindRenderbuffer(GL_RENDERBUFFER, m_DepthRBO);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, m_Width, m_Height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_DepthRBO);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void ViewportRenderer::UpdateCamera(float dt, bool hovered, bool rmb, float dx, float dy,
                                    bool fwd, bool back, bool left, bool right, bool up, bool down) {
    if (!hovered || !rmb) return;
    m_Yaw += dx * 0.15f;
    m_Pitch = glm::clamp(m_Pitch - dy * 0.15f, -89.0f, 89.0f);

    glm::vec3 front;
    front.x = cos(glm::radians(m_Yaw)) * cos(glm::radians(m_Pitch));
    front.y = sin(glm::radians(m_Pitch));
    front.z = sin(glm::radians(m_Yaw)) * cos(glm::radians(m_Pitch));
    front = glm::normalize(front);
    glm::vec3 rightVec = glm::normalize(glm::cross(front, glm::vec3(0, 1, 0)));

    float speed = 6.0f * dt;
    if (fwd)   m_CamPos += front * speed;
    if (back)  m_CamPos -= front * speed;
    if (right) m_CamPos += rightVec * speed;
    if (left)  m_CamPos -= rightVec * speed;
    if (up)    m_CamPos.y += speed;
    if (down)  m_CamPos.y -= speed;
}

void ViewportRenderer::UploadMeshForEntity(uint32_t entityKey, const MeshData& data) {
    if (!data.Valid) return;
    GPUMesh gm;
    glGenVertexArrays(1, &gm.vao);
    glGenBuffers(1, &gm.vbo);
    glGenBuffers(1, &gm.ebo);
    glBindVertexArray(gm.vao);
    glBindBuffer(GL_ARRAY_BUFFER, gm.vbo);
    glBufferData(GL_ARRAY_BUFFER, data.Positions.size() * sizeof(float), data.Positions.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gm.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, data.Indices.size() * sizeof(uint32_t), data.Indices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    gm.indexCount = static_cast<uint32_t>(data.Indices.size());
    m_EntityMeshes[entityKey] = gm;
}

void ViewportRenderer::Render(Scene& scene) {
    glBindFramebuffer(GL_FRAMEBUFFER, m_FBO);
    glViewport(0, 0, m_Width, m_Height);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.13f, 0.14f, 0.17f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glm::vec3 front;
    front.x = cos(glm::radians(m_Yaw)) * cos(glm::radians(m_Pitch));
    front.y = sin(glm::radians(m_Pitch));
    front.z = sin(glm::radians(m_Yaw)) * cos(glm::radians(m_Pitch));
    front = glm::normalize(front);

    glm::mat4 view = glm::lookAt(m_CamPos, m_CamPos + front, glm::vec3(0, 1, 0));
    glm::mat4 proj = glm::perspective(glm::radians(60.0f), static_cast<float>(m_Width) / m_Height, 0.1f, 200.0f);
    glm::mat4 vp = proj * view;

    glUseProgram(m_GridShader);
    glUniformMatrix4fv(glGetUniformLocation(m_GridShader, "uVP"), 1, GL_FALSE, glm::value_ptr(vp));
    glBindVertexArray(m_GridVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glUseProgram(m_Shader);
    std::lock_guard<std::mutex> lock(scene.Mutex());
    auto regView = scene.Registry().view<TransformComponent, MeshRendererComponent>();
    for (auto e : regView) {
        const auto& tc = regView.get<TransformComponent>(e);
        const auto& mc = regView.get<MeshRendererComponent>(e);
        glm::mat4 model = tc.GetTransform();
        glm::mat4 mvp = vp * model;
        glUniformMatrix4fv(glGetUniformLocation(m_Shader, "uMVP"), 1, GL_FALSE, glm::value_ptr(mvp));
        glUniformMatrix4fv(glGetUniformLocation(m_Shader, "uModel"), 1, GL_FALSE, glm::value_ptr(model));
        glUniform4fv(glGetUniformLocation(m_Shader, "uColor"), 1, glm::value_ptr(mc.BaseColor));

        uint32_t key = static_cast<uint32_t>(e);
        const GPUMesh& gm = m_EntityMeshes.contains(key) ? m_EntityMeshes[key] : m_CubeMesh;
        glBindVertexArray(gm.vao);
        glDrawElements(GL_TRIANGLES, gm.indexCount, GL_UNSIGNED_INT, nullptr);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}


glm::mat4 ViewportRenderer::GetViewMatrix() const {
    glm::vec3 front = glm::normalize(glm::vec3(
        cos(glm::radians(m_Yaw)) * cos(glm::radians(m_Pitch)),
        sin(glm::radians(m_Pitch)),
        sin(glm::radians(m_Yaw)) * cos(glm::radians(m_Pitch))
    ));
    return glm::lookAt(m_CamPos, m_CamPos + front, glm::vec3(0, 1, 0));
}

glm::mat4 ViewportRenderer::GetProjectionMatrix() const {
    return glm::perspective(glm::radians(60.0f), static_cast<float>(m_Width) / m_Height, 0.1f, 200.0f);
}

} // namespace BGE
