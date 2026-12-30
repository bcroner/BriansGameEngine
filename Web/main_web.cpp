#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include "../include/generative_bridge/DdgSceneRuntime.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace brians_engine::ddg;

struct CrystalEntry {
    const char* title;
    const char* path;
    const char* desc;
};

static const CrystalEntry kCrystals[] = {
    {"ZnCl2 (Zinc Chloride)", "/Crystals/zncl2_network.bdb", "3D tetrahedral network (CN=4)"},
    {"CdI2 (Cadmium Iodide)", "/Crystals/cdi2_layers.bdb", "2D layered octahedral sheets (CN=6)"},
    {"HgCl2 (Mercury(II) Chloride)", "/Crystals/hgcl2_crystal.bdb", "Linear molecular solid (CN=2)"},
    {"NaCl (Rock-Salt / Halite)", "/Crystals/nacl_rocksalt.bdb", "FCC rock-salt lattice (Fm-3m)"},
    {"Diamond Cubic (C / Si)", "/Crystals/diamond_cubic.bdb", "sp3 tetrahedral network (Fd-3m)"},
    {"Hexagonal Ice Ih (H2O)", "/Crystals/ice_ih_hexagonal.bdb", "Puckered hexagonal cage (P6_3/mmc)"},
    {"Cubic Perovskite (CaTiO3)", "/Crystals/perovskite_catio3.bdb", "TiO6 octahedra + Ca2+ cage (Pm-3m)"},
    {"Rutile TiO2 (CIF)", "/Crystals/rutile_tio2.bdb", "Tetragonal TiO6 chains (P4_2/mnm)"},
    {"Alpha-Quartz SiO2 (CIF)", "/Crystals/alpha_quartz_sio2.bdb", "Chiral helical SiO4 framework (P3_121)"},
    {"Fluorite CaF2 (COD 2x2x2)", "/Crystals/cod_fluorite_2x2x2.bdb", "Cubic fluorite supercell (Fm-3m)"},
    {"Calcite CaCO3 (COD 2x2x2)", "/Crystals/cod_calcite_2x2x2.bdb", "Trigonal carbonate supercell (R-3c)"}
};
static constexpr int kCrystalCount = sizeof(kCrystals) / sizeof(kCrystals[0]);

static GLFWwindow* g_Window = nullptr;
static GLuint g_Program = 0, g_VAO = 0, g_VBO = 0;
static GLsizei g_VertCount = 0;
static int g_CurrentIdx = 0;
static bool g_PhononOn = true;
static float g_Time = 0.0f, g_Yaw = 0.45f, g_Pitch = 0.35f, g_Zoom = 4.6f;
static bool g_Dragging = false;
static double g_LastX = 0.0, g_LastY = 0.0;

static glm::vec3 ZToCpkColor(uint8_t z) {
    switch (z) {
        case 0:  return {0.90f, 0.92f, 0.95f};
        case 1:  return {0.98f, 0.98f, 1.00f};
        case 6:  return {0.35f, 0.37f, 0.41f};
        case 8:  return {0.94f, 0.13f, 0.13f};
        case 9:  return {0.56f, 0.88f, 0.31f};
        case 11: return {0.67f, 0.36f, 0.95f};
        case 14: return {0.94f, 0.78f, 0.63f};
        case 17: return {0.12f, 0.94f, 0.12f};
        case 20: return {0.24f, 0.88f, 0.00f};
        case 22: return {0.61f, 0.73f, 0.84f};
        case 30: return {0.49f, 0.50f, 0.69f};
        case 48: return {1.00f, 0.85f, 0.56f};
        case 53: return {0.58f, 0.00f, 0.58f};
        case 80: return {0.72f, 0.72f, 0.82f};
        default: return {0.45f, 0.82f, 0.98f};
    }
}

static const char* kVertSrc = R"(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
uniform mat4 uMVP;
uniform mat4 uModel;
out vec3 vNormal;
out vec3 vColor;
void main() {
    vNormal = mat3(uModel) * aNormal;
    vColor = aColor;
    gl_Position = uMVP * vec4(aPos, 1.0);
})";

static const char* kFragSrc = R"(#version 300 es
precision highp float;
in vec3 vNormal;
in vec3 vColor;
uniform vec3 uLightDir;
out vec4 FragColor;
void main() {
    vec3 N = normalize(vNormal);
    vec3 L = normalize(uLightDir);
    float diff = max(dot(N, L), 0.18);
    vec3 H = normalize(L + vec3(0.0, 0.0, 1.0));
    float spec = pow(max(dot(N, H), 0.0), 48.0) * 0.35;
    vec3 rim = vec3(0.10, 0.22, 0.42) * pow(1.0 - max(dot(N, vec3(0.0, 0.0, 1.0)), 0.0), 3.0);
    FragColor = vec4(vColor * diff + vec3(spec) + rim, 1.0);
})";

static void LoadCrystalByIndex(int idx) {
    if (idx < 0 || idx >= kCrystalCount) return;
    g_CurrentIdx = idx;
    const auto& entry = kCrystals[idx];
    try {
        LoadedDdgMesh ddg = DdgSceneRuntime::load_from_file(entry.path);
        Vec3f bmin{1e9f, 1e9f, 1e9f}, bmax{-1e9f, -1e9f, -1e9f};
        for (const auto& v : ddg.vertices) {
            bmin.x = std::min(bmin.x, v.x); bmin.y = std::min(bmin.y, v.y); bmin.z = std::min(bmin.z, v.z);
            bmax.x = std::max(bmax.x, v.x); bmax.y = std::max(bmax.y, v.y); bmax.z = std::max(bmax.z, v.z);
        }
        Vec3f center = (bmin + bmax) * 0.5f;
        float ext = std::max({bmax.x - bmin.x, bmax.y - bmin.y, bmax.z - bmin.z, 1e-4f});
        float scale = 2.6f / ext;
        bool hasZ = (ddg.atomic_numbers.size() == ddg.vertices.size());

        std::vector<float> buf;
        buf.reserve(ddg.faces.size() * 6 * 9);
        for (const auto& f : ddg.faces) {
            if (f[0] >= ddg.vertices.size() || f[1] >= ddg.vertices.size() || f[2] >= ddg.vertices.size()) continue;
            Vec3f p0 = (ddg.vertices[f[0]] - center) * scale;
            Vec3f p1 = (ddg.vertices[f[1]] - center) * scale;
            Vec3f p2 = (ddg.vertices[f[2]] - center) * scale;
            Vec3f fn = cross(p1 - p0, p2 - p0);
            float nl = length(fn);
            if (nl < 1e-7f) continue;
            fn = fn * (1.0f / nl);
            glm::vec3 col = hasZ ? ZToCpkColor(ddg.atomic_numbers[f[0]]) : glm::vec3(0.45f, 0.85f, 1.0f);

            auto pushTri = [&](Vec3f a, Vec3f b, Vec3f c, Vec3f n) {
                Vec3f pts[3] = {a, b, c};
                for (int k = 0; k < 3; ++k) {
                    buf.insert(buf.end(), {pts[k].x, pts[k].y, pts[k].z, n.x, n.y, n.z, col.r, col.g, col.b});
                }
            };
            pushTri(p0, p1, p2, fn);
            pushTri(p0, p2, p1, fn * -1.0f);
        }

        glBindVertexArray(g_VAO);
        glBindBuffer(GL_ARRAY_BUFFER, g_VBO);
        glBufferData(GL_ARRAY_BUFFER, buf.size() * sizeof(float), buf.data(), GL_STATIC_DRAW);
        g_VertCount = static_cast<GLsizei>(buf.size() / 9);

        double sumH = 0.0;
        for (float h : ddg.mean_curvature) sumH += h;
        float avgH = ddg.mean_curvature.empty() ? 0.0f : static_cast<float>(sumH / ddg.mean_curvature.size());

        char hud[512];
        std::snprintf(hud, sizeof(hud),
            "<strong>%s</strong><br>%s<br>Verts: %zu | Faces: %zu | Cotan Edges: %zu<br>DEC Mean Curvature (H): %.4f | Z-Tags: %s",
            entry.title, entry.desc, ddg.vertices.size(), ddg.faces.size(), ddg.cotan_edges.size(),
            avgH, hasZ ? "Exact (0x0004)" : "Legacy");
        EM_ASM({ var el = document.getElementById("hud"); if (el) el.innerHTML = UTF8ToString($0); }, hud);
    } catch (...) {
        std::printf("[WebGL2] Failed to load %s\n", entry.path);
    }
}

extern "C" {
EMSCRIPTEN_KEEPALIVE void SelectCrystal(int idx) { LoadCrystalByIndex(idx); }
EMSCRIPTEN_KEEPALIVE int TogglePhonon() { g_PhononOn = !g_PhononOn; return g_PhononOn ? 1 : 0; }
}

static void MainLoop() {
    g_Time += 0.016f;
    int w = 1280, h = 720;
    glfwGetFramebufferSize(g_Window, &w, &h);
    if (h == 0) h = 1;
    glViewport(0, 0, w, h);
    glClearColor(0.05f, 0.07f, 0.11f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (g_VertCount > 0) {
        glUseProgram(g_Program);
        glBindVertexArray(g_VAO);

        glm::vec3 eye(
            g_Zoom * std::cos(g_Pitch) * std::sin(g_Yaw),
            g_Zoom * std::sin(g_Pitch),
            g_Zoom * std::cos(g_Pitch) * std::cos(g_Yaw)
        );
        glm::mat4 proj = glm::perspective(glm::radians(50.0f), (float)w / (float)h, 0.1f, 100.0f);
        glm::mat4 view = glm::lookAt(eye, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));

        glm::mat4 model(1.0f);
        if (g_PhononOn) {
            model = glm::rotate(model, g_Time * 0.55f, glm::vec3(0.0f, 1.0f, 0.0f));
            float breath = 1.0f + 0.04f * std::sin(g_Time * 4.2f);
            model = glm::scale(model, glm::vec3(breath));
        }
        glm::mat4 mvp = proj * view * model;
        glUniformMatrix4fv(glGetUniformLocation(g_Program, "uMVP"), 1, GL_FALSE, glm::value_ptr(mvp));
        glUniformMatrix4fv(glGetUniformLocation(g_Program, "uModel"), 1, GL_FALSE, glm::value_ptr(model));
        glUniform3f(glGetUniformLocation(g_Program, "uLightDir"), 0.55f, 1.0f, 0.65f);
        glDrawArrays(GL_TRIANGLES, 0, g_VertCount);
    }

    glfwSwapBuffers(g_Window);
    glfwPollEvents();
}

int main() {
    if (!glfwInit()) return -1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    g_Window = glfwCreateWindow(1280, 720, "BriansGameEngine WebGL2 Crystal Viewer", nullptr, nullptr);
    if (!g_Window) return -1;
    glfwMakeContextCurrent(g_Window);

    glfwSetMouseButtonCallback(g_Window, [](GLFWwindow* win, int btn, int action, int) {
        if (btn == GLFW_MOUSE_BUTTON_LEFT) {
            g_Dragging = (action == GLFW_PRESS);
            glfwGetCursorPos(win, &g_LastX, &g_LastY);
        }
    });
    glfwSetCursorPosCallback(g_Window, [](GLFWwindow*, double x, double y) {
        if (g_Dragging) {
            g_Yaw -= static_cast<float>(x - g_LastX) * 0.008f;
            g_Pitch = std::clamp(g_Pitch + static_cast<float>(y - g_LastY) * 0.008f, -1.45f, 1.45f);
            g_LastX = x; g_LastY = y;
        }
    });
    glfwSetScrollCallback(g_Window, [](GLFWwindow*, double, double dy) {
        g_Zoom = std::clamp(g_Zoom - static_cast<float>(dy) * 0.35f, 1.8f, 12.0f);
    });

    GLuint vs = glCreateShader(GL_VERTEX_SHADER); glShaderSource(vs, 1, &kVertSrc, nullptr); glCompileShader(vs);
    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER); glShaderSource(fs, 1, &kFragSrc, nullptr); glCompileShader(fs);
    g_Program = glCreateProgram(); glAttachShader(g_Program, vs); glAttachShader(g_Program, fs); glLinkProgram(g_Program);
    glDeleteShader(vs); glDeleteShader(fs);

    glGenVertexArrays(1, &g_VAO); glGenBuffers(1, &g_VBO);
    glBindVertexArray(g_VAO); glBindBuffer(GL_ARRAY_BUFFER, g_VBO);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)0); glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(3 * sizeof(float))); glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(6 * sizeof(float))); glEnableVertexAttribArray(2);
    glEnable(GL_DEPTH_TEST);

    LoadCrystalByIndex(0);
    emscripten_set_main_loop(MainLoop, 0, 1);
    return 0;
}
