#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <nlohmann/json.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <fstream>
#include <string>
#include <vector>
#include <unordered_map>

using json = nlohmann::json;

struct GpuMesh {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    GLsizei indexCount = 0;
    bool indexed = false;
};

struct WebEntity {
    std::string name;
    std::string tag;
    std::string meshKey;
    glm::vec3 position{0.0f};
    glm::vec3 rotationDeg{0.0f};
    glm::vec3 scale{1.0f};
    glm::vec3 velocity{0.0f};
    glm::vec3 albedo{0.75f};
    glm::vec3 emissive{0.0f};
    float radius = 0.6f;
    float lifeTime = -1.0f;
    int hp = 1;
    bool alive = true;
};

static GLFWwindow* g_Window = nullptr;
static GLuint g_Program = 0;
static std::unordered_map<std::string, GpuMesh> g_Meshes;
static std::vector<WebEntity> g_Entities;
static std::string g_CurrentScenePath = "/Sandbox/ArenaWaveShooter/ArenaWaveShooter.bge.json";

static glm::vec3 g_AmbientLight{0.14f, 0.18f, 0.26f};
static glm::vec3 g_LightDir{-0.45f, -0.85f, -0.35f};
static glm::vec3 g_LightColor{1.0f, 0.96f, 0.90f};
static float g_LightIntensity = 2.0f;

static float g_Time = 0.0f;
static float g_CamYaw = 0.35f;
static float g_CamPitch = 0.56f;
static float g_CamDist = 28.0f;
static bool g_Dragging = false;
static double g_LastX = 0.0, g_LastY = 0.0;

// Live Playable Arena Physics & Wave State
static glm::vec3 g_PlayerFacing{0.0f, 0.0f, -1.0f};
static float g_FireCooldown = 0.0f;
static float g_DashCooldown = 0.0f;
static float g_SpawnTimer = 1.0f;
static int g_Wave = 1;
static int g_DronesToSpawn = 4;
static int g_Score = 0;
static int g_PlayerHP = 100;

static const char* kVertSrc = R"(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
uniform mat4 uMVP;
uniform mat4 uModel;
out vec3 vNormal;
out vec3 vWorldPos;
void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vNormal = mat3(uModel) * aNormal;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* kFragSrc = R"(#version 300 es
precision highp float;
in vec3 vNormal;
in vec3 vWorldPos;
uniform vec3 uAlbedo;
uniform vec3 uEmissive;
uniform vec3 uAmbient;
uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform float uLightIntensity;
uniform vec3 uCamPos;
out vec4 FragColor;

void main() {
    vec3 N = normalize(vNormal);
    vec3 L = normalize(-uLightDir);
    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 H = normalize(L + V);

    float diff = max(dot(N, L), 0.0);
    float spec = pow(max(dot(N, H), 0.0), 32.0) * 0.35;
    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.0) * 0.18;

    vec3 color = uAlbedo * (uAmbient + uLightColor * (diff * uLightIntensity))
               + uLightColor * spec
               + vec3(0.18, 0.42, 0.78) * fresnel
               + uEmissive;
    color = color / (color + vec3(1.0));
    color = pow(max(color, vec3(0.0)), vec3(1.0 / 2.2));
    FragColor = vec4(color, 1.0);
}
)";

static GLuint CompileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}

static GpuMesh UploadMesh(const std::vector<float>& interleavedPosNorm, const std::vector<uint32_t>& indices) {
    GpuMesh m{};
    glGenVertexArrays(1, &m.vao);
    glGenBuffers(1, &m.vbo);
    glBindVertexArray(m.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, interleavedPosNorm.size() * sizeof(float), interleavedPosNorm.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);

    if (!indices.empty()) {
        glGenBuffers(1, &m.ebo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint32_t), indices.data(), GL_STATIC_DRAW);
        m.indexCount = static_cast<GLsizei>(indices.size());
        m.indexed = true;
    } else {
        m.indexCount = static_cast<GLsizei>(interleavedPosNorm.size() / 6);
        m.indexed = false;
    }
    glBindVertexArray(0);
    return m;
}

static void BuildBuiltinPrimitives() {
    const float cubeVerts[] = {
        -0.5f,-0.5f, 0.5f,  0,0,1,   0.5f,-0.5f, 0.5f,  0,0,1,   0.5f, 0.5f, 0.5f,  0,0,1,
        -0.5f,-0.5f, 0.5f,  0,0,1,   0.5f, 0.5f, 0.5f,  0,0,1,  -0.5f, 0.5f, 0.5f,  0,0,1,
        -0.5f,-0.5f,-0.5f,  0,0,-1, -0.5f, 0.5f,-0.5f,  0,0,-1,  0.5f, 0.5f,-0.5f,  0,0,-1,
        -0.5f,-0.5f,-0.5f,  0,0,-1,  0.5f, 0.5f,-0.5f,  0,0,-1,  0.5f,-0.5f,-0.5f,  0,0,-1,
        -0.5f, 0.5f,-0.5f,  0,1,0,  -0.5f, 0.5f, 0.5f,  0,1,0,   0.5f, 0.5f, 0.5f,  0,1,0,
        -0.5f, 0.5f,-0.5f,  0,1,0,   0.5f, 0.5f, 0.5f,  0,1,0,   0.5f, 0.5f,-0.5f,  0,1,0,
        -0.5f,-0.5f,-0.5f,  0,-1,0,  0.5f,-0.5f,-0.5f,  0,-1,0,  0.5f,-0.5f, 0.5f,  0,-1,0,
        -0.5f,-0.5f,-0.5f,  0,-1,0,  0.5f,-0.5f, 0.5f,  0,-1,0, -0.5f,-0.5f, 0.5f,  0,-1,0,
         0.5f,-0.5f,-0.5f,  1,0,0,   0.5f, 0.5f,-0.5f,  1,0,0,   0.5f, 0.5f, 0.5f,  1,0,0,
         0.5f,-0.5f,-0.5f,  1,0,0,   0.5f, 0.5f, 0.5f,  1,0,0,   0.5f,-0.5f, 0.5f,  1,0,0,
        -0.5f,-0.5f,-0.5f, -1,0,0,  -0.5f,-0.5f, 0.5f, -1,0,0,  -0.5f, 0.5f, 0.5f, -1,0,0,
        -0.5f,-0.5f,-0.5f, -1,0,0,  -0.5f, 0.5f, 0.5f, -1,0,0,  -0.5f, 0.5f,-0.5f, -1,0,0
    };
    g_Meshes["Primitives/Cube"] = UploadMesh(std::vector<float>(cubeVerts, cubeVerts + 216), {});

    std::vector<float> sVerts;
    std::vector<uint32_t> sIdx;
    const int stacks = 16, slices = 24;
    for (int i = 0; i <= stacks; ++i) {
        float v = static_cast<float>(i) / stacks;
        float phi = v * 3.14159265f;
        for (int j = 0; j <= slices; ++j) {
            float u = static_cast<float>(j) / slices;
            float theta = u * 6.2831853f;
            float x = std::sin(phi) * std::cos(theta);
            float y = std::cos(phi);
            float z = std::sin(phi) * std::sin(theta);
            sVerts.insert(sVerts.end(), {x * 0.5f, y * 0.5f, z * 0.5f, x, y, z});
        }
    }
    for (int i = 0; i < stacks; ++i) {
        for (int j = 0; j < slices; ++j) {
            uint32_t a = i * (slices + 1) + j;
            uint32_t b = a + slices + 1;
            sIdx.insert(sIdx.end(), {a, b, a + 1, b, b + 1, a + 1});
        }
    }
    GpuMesh sphere = UploadMesh(sVerts, sIdx);
    g_Meshes["Primitives/Sphere"] = sphere;
    g_Meshes["Primitives/Capsule"] = sphere;
}

static bool LoadBdbMesh(const std::string& path) {
    if (g_Meshes.count(path)) return true;
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return false;

    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (buf.size() < 20 || std::memcmp(buf.data(), "BDB1", 4) != 0) return false;

    uint32_t vertCount = 0, triCount = 0;
    std::memcpy(&vertCount, buf.data() + 8, 4);
    std::memcpy(&triCount, buf.data() + 12, 4);

    size_t offset = 20;
    size_t posBytes = static_cast<size_t>(vertCount) * 3 * sizeof(float);
    size_t idxBytes = static_cast<size_t>(triCount) * 3 * sizeof(uint32_t);
    if (buf.size() < offset + posBytes + idxBytes || vertCount == 0) return false;

    std::vector<glm::vec3> positions(vertCount);
    std::memcpy(positions.data(), buf.data() + offset, posBytes);
    offset += posBytes;

    std::vector<uint32_t> indices(triCount * 3);
    std::memcpy(indices.data(), buf.data() + offset, idxBytes);

    std::vector<glm::vec3> normals(vertCount, glm::vec3(0.0f));
    for (uint32_t t = 0; t < triCount; ++t) {
        uint32_t i0 = indices[t * 3 + 0], i1 = indices[t * 3 + 1], i2 = indices[t * 3 + 2];
        if (i0 < vertCount && i1 < vertCount && i2 < vertCount) {
            glm::vec3 fn = glm::cross(positions[i1] - positions[i0], positions[i2] - positions[i0]);
            normals[i0] += fn; normals[i1] += fn; normals[i2] += fn;
        }
    }

    std::vector<float> interleaved;
    interleaved.reserve(vertCount * 6);
    for (uint32_t i = 0; i < vertCount; ++i) {
        glm::vec3 n = glm::length(normals[i]) > 1e-6f ? glm::normalize(normals[i]) : glm::vec3(0.0f, 1.0f, 0.0f);
        interleaved.insert(interleaved.end(), {positions[i].x, positions[i].y, positions[i].z, n.x, n.y, n.z});
    }

    g_Meshes[path] = UploadMesh(interleaved, indices);
    std::printf("[BGE WebGL2] Loaded .bdb mesh %s (%u verts, %u tris)\n", path.c_str(), vertCount, triCount);
    return true;
}

static glm::vec3 ReadVec3(const json& obj, const char* key, glm::vec3 defVal) {
    if (obj.contains(key) && obj[key].is_array() && obj[key].size() >= 3) {
        return glm::vec3(obj[key][0].get<float>(), obj[key][1].get<float>(), obj[key][2].get<float>());
    }
    return defVal;
}

extern "C" EMSCRIPTEN_KEEPALIVE bool LoadBgeScene(const char* scenePath) {
    std::ifstream f(scenePath);
    if (!f.is_open()) return false;

    json doc;
    try { f >> doc; } catch (...) { return false; }

    g_CurrentScenePath = scenePath;
    g_Entities.clear();
    g_Wave = 1;
    g_DronesToSpawn = 4;
    g_SpawnTimer = 0.8f;
    g_Score = 0;
    g_PlayerHP = 100;

    if (doc.contains("environment")) {
        const auto& env = doc["environment"];
        g_AmbientLight = ReadVec3(env, "ambientLight", g_AmbientLight);
        if (env.contains("directionalLight")) {
            const auto& dl = env["directionalLight"];
            g_LightDir = ReadVec3(dl, "direction", g_LightDir);
            g_LightColor = ReadVec3(dl, "color", g_LightColor);
            g_LightIntensity = dl.value("intensity", 2.0f);
        }
    }

    if (doc.contains("entities") && doc["entities"].is_array()) {
        for (const auto& item : doc["entities"]) {
            WebEntity ent;
            ent.name = item.value("name", "Entity");
            ent.tag = item.value("tag", "Untagged");
            if (item.contains("transform")) {
                ent.position = ReadVec3(item["transform"], "position", glm::vec3(0.0f));
                ent.rotationDeg = ReadVec3(item["transform"], "rotation", glm::vec3(0.0f));
                ent.scale = ReadVec3(item["transform"], "scale", glm::vec3(1.0f));
            }
            if (item.contains("meshRenderer")) {
                const auto& mr = item["meshRenderer"];
                ent.meshKey = mr.value("mesh", "Primitives/Cube");
                ent.albedo = ReadVec3(mr, "albedo", glm::vec3(0.75f));
                ent.emissive = ReadVec3(mr, "emissive", glm::vec3(0.0f));
                if (ent.meshKey.size() > 4 && ent.meshKey.substr(ent.meshKey.size() - 4) == ".bdb") {
                    LoadBdbMesh(ent.meshKey);
                }
            }
            if (!ent.meshKey.empty()) {
                ent.radius = (ent.tag == "Player") ? 0.65f : 0.7f;
                g_Entities.push_back(std::move(ent));
            }
        }
    }
    return true;
}

static void SpawnPlasmaBolt(const glm::vec3& origin, const glm::vec3& dir) {
    WebEntity bolt;
    bolt.name = "PlasmaBolt";
    bolt.tag = "Projectile";
    bolt.meshKey = "Primitives/Cube";
    bolt.position = origin + dir * 1.1f;
    bolt.scale = glm::vec3(0.24f, 0.24f, 0.68f);
    bolt.rotationDeg.y = glm::degrees(std::atan2(dir.x, dir.z));
    bolt.velocity = dir * 28.0f;
    bolt.albedo = glm::vec3(0.10f, 0.98f, 0.65f);
    bolt.emissive = glm::vec3(0.25f, 1.8f, 1.2f);
    bolt.radius = 0.35f;
    bolt.lifeTime = 1.5f;
    g_Entities.push_back(std::move(bolt));
}

static void SpawnSeekerDrone(int wave) {
    float angle = static_cast<float>(std::rand() % 628) * 0.01f;
    float r = 16.0f;
    WebEntity drone;
    drone.name = "SeekerDrone";
    drone.tag = "Enemy";
    drone.meshKey = g_Meshes.count("/Sandbox/GeneratedAssets/cyber_interceptor.bdb")
                        ? "/Sandbox/GeneratedAssets/cyber_interceptor.bdb"
                        : "Primitives/Sphere";
    drone.position = glm::vec3(std::cos(angle) * r, 1.2f, std::sin(angle) * r);
    drone.scale = glm::vec3(1.15f);
    drone.albedo = glm::vec3(0.95f, 0.22f, 0.28f);
    drone.emissive = glm::vec3(0.45f, 0.05f, 0.08f);
    drone.radius = 0.72f;
    drone.hp = (wave >= 3) ? 3 : 2;
    g_Entities.push_back(std::move(drone));
}

static void StepPhysicsAndGameplay(float dt) {
    g_FireCooldown = std::max(0.0f, g_FireCooldown - dt);
    g_DashCooldown = std::max(0.0f, g_DashCooldown - dt);

    if (glfwGetKey(g_Window, GLFW_KEY_R) == GLFW_PRESS) {
        LoadBgeScene(g_CurrentScenePath.c_str());
        return;
    }

    WebEntity* player = nullptr;
    for (auto& e : g_Entities) {
        if (e.alive && e.tag == "Player") { player = &e; break; }
    }

    if (player && g_PlayerHP > 0) {
        glm::vec3 move(0.0f);
        if (glfwGetKey(g_Window, GLFW_KEY_W) == GLFW_PRESS || glfwGetKey(g_Window, GLFW_KEY_UP) == GLFW_PRESS) move.z -= 1.0f;
        if (glfwGetKey(g_Window, GLFW_KEY_S) == GLFW_PRESS || glfwGetKey(g_Window, GLFW_KEY_DOWN) == GLFW_PRESS) move.z += 1.0f;
        if (glfwGetKey(g_Window, GLFW_KEY_A) == GLFW_PRESS || glfwGetKey(g_Window, GLFW_KEY_LEFT) == GLFW_PRESS) move.x -= 1.0f;
        if (glfwGetKey(g_Window, GLFW_KEY_D) == GLFW_PRESS || glfwGetKey(g_Window, GLFW_KEY_RIGHT) == GLFW_PRESS) move.x += 1.0f;

        if (glm::length(move) > 0.01f) {
            g_PlayerFacing = glm::normalize(move);
            player->velocity = g_PlayerFacing * 9.5f;
            player->rotationDeg.y = glm::degrees(std::atan2(g_PlayerFacing.x, g_PlayerFacing.z));
        } else {
            player->velocity *= 0.80f;
        }

        if (glfwGetKey(g_Window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS && g_DashCooldown <= 0.0f) {
            player->position += g_PlayerFacing * 3.2f;
            g_DashCooldown = 1.1f;
        }

        if (glfwGetKey(g_Window, GLFW_KEY_SPACE) == GLFW_PRESS && g_FireCooldown <= 0.0f) {
            SpawnPlasmaBolt(player->position, g_PlayerFacing);
            g_FireCooldown = 0.16f;
        }
    }

    g_SpawnTimer -= dt;
    if (g_DronesToSpawn > 0 && g_SpawnTimer <= 0.0f) {
        SpawnSeekerDrone(g_Wave);
        g_DronesToSpawn--;
        g_SpawnTimer = std::max(0.45f, 1.6f - g_Wave * 0.12f);
    }

    int activeEnemies = 0;
    for (auto& e : g_Entities) {
        if (!e.alive) continue;

        if (e.tag == "Enemy") {
            activeEnemies++;
            if (player) {
                glm::vec3 toP = player->position - e.position;
                toP.y = 0.0f;
                float dist = glm::length(toP);
                if (dist > 0.05f) {
                    glm::vec3 dir = toP / dist;
                    e.velocity.x = dir.x * (4.4f + g_Wave * 0.35f);
                    e.velocity.z = dir.z * (4.4f + g_Wave * 0.35f);
                    e.rotationDeg.y = glm::degrees(std::atan2(dir.x, dir.z));
                }
                e.position.y = 1.2f + 0.25f * std::sin(g_Time * 4.5f + e.position.x);

                if (dist < (e.radius + player->radius) && g_PlayerHP > 0) {
                    g_PlayerHP = std::max(0, g_PlayerHP - 15);
                    e.alive = false;
                }
            }
        } else if (e.tag == "Projectile") {
            e.lifeTime -= dt;
            if (e.lifeTime <= 0.0f || std::abs(e.position.x) > 18.2f || std::abs(e.position.z) > 18.2f) {
                e.alive = false;
            } else {
                for (auto& target : g_Entities) {
                    if (!target.alive || target.tag != "Enemy") continue;
                    glm::vec2 diff(e.position.x - target.position.x, e.position.z - target.position.z);
                    if (glm::length(diff) < (e.radius + target.radius)) {
                        e.alive = false;
                        target.hp--;
                        if (target.hp <= 0) {
                            target.alive = false;
                            g_Score += 100;
                        }
                        break;
                    }
                }
            }
        }

        e.position += e.velocity * dt;
        if (e.tag == "Player" || e.tag == "Enemy") {
            e.position.x = glm::clamp(e.position.x, -17.8f, 17.8f);
            e.position.z = glm::clamp(e.position.z, -17.8f, 17.8f);
        }
    }

    if (g_DronesToSpawn == 0 && activeEnemies == 0 && g_PlayerHP > 0) {
        g_Wave++;
        g_DronesToSpawn = 3 + g_Wave * 2;
        g_SpawnTimer = 1.5f;
    }

    g_Entities.erase(std::remove_if(g_Entities.begin(), g_Entities.end(), [](const WebEntity& e) { return !e.alive; }), g_Entities.end());
}

static void MouseButtonCallback(GLFWwindow* win, int button, int action, int mods) {
    (void)mods;
    if (button == GLFW_MOUSE_BUTTON_LEFT) {
        g_Dragging = (action == GLFW_PRESS);
        glfwGetCursorPos(win, &g_LastX, &g_LastY);
    }
}

static void CursorPosCallback(GLFWwindow* win, double x, double y) {
    (void)win;
    if (!g_Dragging) return;
    g_CamYaw -= static_cast<float>(x - g_LastX) * 0.008f;
    g_CamPitch = glm::clamp(g_CamPitch + static_cast<float>(y - g_LastY) * 0.008f, 0.12f, 1.45f);
    g_LastX = x; g_LastY = y;
}

static void ScrollCallback(GLFWwindow* win, double xoff, double yoff) {
    (void)win; (void)xoff;
    g_CamDist = glm::clamp(g_CamDist - static_cast<float>(yoff) * 1.6f, 6.0f, 80.0f);
}

static void MainLoop() {
    const float dt = 0.016f;
    g_Time += dt;
    StepPhysicsAndGameplay(dt);

    int w = 1280, h = 720;
    glfwGetFramebufferSize(g_Window, &w, &h);
    if (h == 0) h = 1;
    glViewport(0, 0, w, h);

    glClearColor(0.05f, 0.07f, 0.11f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(g_Program);

    glm::vec3 camPos(
        g_CamDist * std::cos(g_CamPitch) * std::sin(g_CamYaw),
        g_CamDist * std::sin(g_CamPitch),
        g_CamDist * std::cos(g_CamPitch) * std::cos(g_CamYaw)
    );
    glm::mat4 proj = glm::perspective(glm::radians(50.0f), (float)w / (float)h, 0.1f, 250.0f);
    glm::mat4 view = glm::lookAt(camPos, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    GLint locMVP = glGetUniformLocation(g_Program, "uMVP");
    GLint locModel = glGetUniformLocation(g_Program, "uModel");
    GLint locAlbedo = glGetUniformLocation(g_Program, "uAlbedo");
    GLint locEmissive = glGetUniformLocation(g_Program, "uEmissive");
    glUniform3fv(glGetUniformLocation(g_Program, "uAmbient"), 1, glm::value_ptr(g_AmbientLight));
    glUniform3fv(glGetUniformLocation(g_Program, "uLightDir"), 1, glm::value_ptr(g_LightDir));
    glUniform3fv(glGetUniformLocation(g_Program, "uLightColor"), 1, glm::value_ptr(g_LightColor));
    glUniform1f(glGetUniformLocation(g_Program, "uLightIntensity"), g_LightIntensity);
    glUniform3fv(glGetUniformLocation(g_Program, "uCamPos"), 1, glm::value_ptr(camPos));

    for (const auto& ent : g_Entities) {
        auto it = g_Meshes.find(ent.meshKey);
        if (it == g_Meshes.end()) it = g_Meshes.find("Primitives/Cube");
        if (it == g_Meshes.end()) continue;

        glm::mat4 model = glm::translate(glm::mat4(1.0f), ent.position);
        model = glm::rotate(model, glm::radians(ent.rotationDeg.y), glm::vec3(0.0f, 1.0f, 0.0f));
        model = glm::rotate(model, glm::radians(ent.rotationDeg.x), glm::vec3(1.0f, 0.0f, 0.0f));
        model = glm::rotate(model, glm::radians(ent.rotationDeg.z), glm::vec3(0.0f, 0.0f, 1.0f));
        model = glm::scale(model, ent.scale);

        glm::mat4 mvp = proj * view * model;
        glUniformMatrix4fv(locModel, 1, GL_FALSE, glm::value_ptr(model));
        glUniformMatrix4fv(locMVP, 1, GL_FALSE, glm::value_ptr(mvp));
        glUniform3fv(locAlbedo, 1, glm::value_ptr(ent.albedo));
        glUniform3fv(locEmissive, 1, glm::value_ptr(ent.emissive));

        glBindVertexArray(it->second.vao);
        if (it->second.indexed) {
            glDrawElements(GL_TRIANGLES, it->second.indexCount, GL_UNSIGNED_INT, nullptr);
        } else {
            glDrawArrays(GL_TRIANGLES, 0, it->second.indexCount);
        }
    }

    if (static_cast<int>(g_Time * 10) % 5 == 0) {
        char hudCmd[256];
        std::snprintf(hudCmd, sizeof(hudCmd),
                      "if(Module.setStatus) Module.setStatus('Wave %d | Score: %d | HP: %d%% | WASD/Arrows Move, Space Fire, Shift Dash, R Reset');",
                      g_Wave, g_Score, g_PlayerHP);
        emscripten_run_script(hudCmd);
    }

    glfwSwapBuffers(g_Window);
    glfwPollEvents();
}

int main() {
    if (!glfwInit()) return -1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    g_Window = glfwCreateWindow(1280, 720, "BriansGameEngine WebGL2 Player", nullptr, nullptr);
    if (!g_Window) return -1;
    glfwMakeContextCurrent(g_Window);
    glfwSetMouseButtonCallback(g_Window, MouseButtonCallback);
    glfwSetCursorPosCallback(g_Window, CursorPosCallback);
    glfwSetScrollCallback(g_Window, ScrollCallback);

    GLuint vs = CompileShader(GL_VERTEX_SHADER, kVertSrc);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFragSrc);
    g_Program = glCreateProgram();
    glAttachShader(g_Program, vs);
    glAttachShader(g_Program, fs);
    glLinkProgram(g_Program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    glEnable(GL_DEPTH_TEST);

    BuildBuiltinPrimitives();
    LoadBdbMesh("/Sandbox/GeneratedAssets/cyber_interceptor.bdb");
    if (!LoadBgeScene("/Sandbox/ArenaWaveShooter/ArenaWaveShooter.bge.json")) {
        LoadBgeScene("/Sandbox/ArenaWaveShooter/arena_wave_shooter.bge.json");
    }

    emscripten_set_main_loop(MainLoop, 0, 1);
    return 0;
}
