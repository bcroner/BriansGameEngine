#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cstdio>
#include <cmath>

static GLFWwindow* g_Window = nullptr;
static GLuint g_Program = 0;
static GLuint g_VAO = 0;
static float g_Time = 0.0f;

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
uniform vec3 uColor;
uniform vec3 uLightDir;
out vec4 FragColor;
void main() {
    vec3 N = normalize(vNormal);
    vec3 L = normalize(uLightDir);
    float diff = max(dot(N, L), 0.15);
    vec3 rim = vec3(0.12, 0.28, 0.55) * pow(1.0 - max(dot(N, vec3(0.0, 0.0, 1.0)), 0.0), 3.0);
    FragColor = vec4(uColor * diff + rim, 1.0);
}
)";

static GLuint CompileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, 512, nullptr, log);
        std::printf("[BGE WebGL2] Shader error: %s\n", log);
    }
    return s;
}

static void InitScene() {
    GLuint vs = CompileShader(GL_VERTEX_SHADER, kVertSrc);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFragSrc);
    g_Program = glCreateProgram();
    glAttachShader(g_Program, vs);
    glAttachShader(g_Program, fs);
    glLinkProgram(g_Program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    const float verts[] = {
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

    GLuint vbo = 0;
    glGenVertexArrays(1, &g_VAO);
    glGenBuffers(1, &vbo);
    glBindVertexArray(g_VAO);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glEnable(GL_DEPTH_TEST);
}

static void MainLoop() {
    g_Time += 0.016f;
    int w = 1280, h = 720;
    glfwGetFramebufferSize(g_Window, &w, &h);
    if (h == 0) h = 1;
    glViewport(0, 0, w, h);

    glClearColor(0.06f, 0.07f, 0.10f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glUseProgram(g_Program);
    glBindVertexArray(g_VAO);

    glm::mat4 proj = glm::perspective(glm::radians(55.0f), (float)w / (float)h, 0.1f, 100.0f);
    glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 2.2f, 5.2f), glm::vec3(0.0f, 0.2f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    GLint locMVP = glGetUniformLocation(g_Program, "uMVP");
    GLint locModel = glGetUniformLocation(g_Program, "uModel");
    GLint locColor = glGetUniformLocation(g_Program, "uColor");
    GLint locLight = glGetUniformLocation(g_Program, "uLightDir");
    glUniform3f(locLight, 0.5f, 1.0f, 0.7f);

    // Ground platform
    glm::mat4 ground = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1.0f, 0.0f));
    ground = glm::scale(ground, glm::vec3(6.0f, 0.2f, 6.0f));
    glm::mat4 mvpGround = proj * view * ground;
    glUniformMatrix4fv(locModel, 1, GL_FALSE, glm::value_ptr(ground));
    glUniformMatrix4fv(locMVP, 1, GL_FALSE, glm::value_ptr(mvpGround));
    glUniform3f(locColor, 0.20f, 0.24f, 0.30f);
    glDrawArrays(GL_TRIANGLES, 0, 36);

    // Animated ECS Entity Hero Cube
    glm::mat4 hero = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.35f + 0.25f * std::sin(g_Time * 2.5f), 0.0f));
    hero = glm::rotate(hero, g_Time * 1.1f, glm::vec3(0.2f, 1.0f, 0.1f));
    glm::mat4 mvpHero = proj * view * hero;
    glUniformMatrix4fv(locModel, 1, GL_FALSE, glm::value_ptr(hero));
    glUniformMatrix4fv(locMVP, 1, GL_FALSE, glm::value_ptr(mvpHero));
    glUniform3f(locColor, 0.15f, 0.72f, 0.98f);
    glDrawArrays(GL_TRIANGLES, 0, 36);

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
    InitScene();
    std::printf("[BGE] BriansGamePlayer WebGL2 initialized.\n");
    emscripten_set_main_loop(MainLoop, 0, 1);
    return 0;
}
