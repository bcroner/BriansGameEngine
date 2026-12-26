cmake_minimum_required(VERSION 3.22)
project(BriansGameEngine VERSION 0.2.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)

set(s "/")
FetchContent_Declare(glfw     GIT_REPOSITORY "https:${s}${s}github.com${s}glfw${s}glfw.git"         GIT_TAG 3.4)
FetchContent_Declare(glm      GIT_REPOSITORY "https:${s}${s}github.com${s}g-truc${s}glm.git"       GIT_TAG 1.0.1)
FetchContent_Declare(entt     GIT_REPOSITORY "https:${s}${s}github.com${s}skypjack${s}entt.git"    GIT_TAG v3.13.2)
FetchContent_Declare(json     GIT_REPOSITORY "https:${s}${s}github.com${s}nlohmann${s}json.git"    GIT_TAG v3.11.3)
FetchContent_Declare(imguizmo GIT_REPOSITORY "https://github.com/CedricGuillemet/ImGuizmo.git" GIT_TAG master)
FetchContent_Declare(imgui    GIT_REPOSITORY "https:${s}${s}github.com${s}ocornut${s}imgui.git"    GIT_TAG docking)
FetchContent_Declare(lua      GIT_REPOSITORY "https:${s}${s}github.com${s}walterschell${s}Lua.git" GIT_TAG v5.4.5)
FetchContent_Declare(sol2     GIT_REPOSITORY "https:${s}${s}github.com${s}ThePhD${s}sol2.git"      GIT_TAG v3.3.1)
FetchContent_Declare(httplib  GIT_REPOSITORY "https:${s}${s}github.com${s}yhirose${s}cpp-httplib.git" GIT_TAG v0.18.0)
FetchContent_Declare(tinygltf GIT_REPOSITORY "https:${s}${s}github.com${s}syoyo${s}tinygltf.git"   GIT_TAG v2.9.2)
FetchContent_Declare(jolt     GIT_REPOSITORY "https:${s}${s}github.com${s}jrouwe${s}JoltPhysics.git" GIT_TAG v5.2.0 SOURCE_SUBDIR Build)

set(TINYGLTF_HEADER_ONLY ON CACHE INTERNAL "" FORCE)
set(TINYGLTF_INSTALL OFF CACHE INTERNAL "" FORCE)
set(TARGET_UNIT_TESTS OFF CACHE INTERNAL "" FORCE)
set(TARGET_HELLO_WORLD OFF CACHE INTERNAL "" FORCE)
set(TARGET_PERFORMANCE_TEST OFF CACHE INTERNAL "" FORCE)
set(TARGET_SAMPLES OFF CACHE INTERNAL "" FORCE)
set(TARGET_VIEWER OFF CACHE INTERNAL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE INTERNAL "" FORCE)

FetchContent_MakeAvailable(glfw glm entt json imgui lua sol2 httplib tinygltf jolt imguizmo)

add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imguizmo_SOURCE_DIR}/ImGuizmo.cpp
    ${imgui_SOURCE_DIR}/backends ${imguizmo_SOURCE_DIR}/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends ${imguizmo_SOURCE_DIR}/imgui_impl_opengl3.cpp
)
target_include_directories(imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${imguizmo_SOURCE_DIR})
target_link_libraries(imgui_lib PUBLIC glfw)

if(APPLE)
    find_library(OPENGL_LIBRARY OpenGL REQUIRED)
    target_link_libraries(imgui_lib PUBLIC ${OPENGL_LIBRARY})
    target_compile_definitions(imgui_lib PUBLIC GL_SILENCE_DEPRECATION)
else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(imgui_lib PUBLIC OpenGL::GL)
endif()

add_library(BriansEngineCore STATIC
    Engine/ECS/Scene.cpp
    Engine/Scripting/ScriptEngine.cpp
    Engine/Scripting/AIBridgeServer.cpp
    Engine/Serialization/SceneSerializer.cpp
    Engine/Serialization/GLBAssetLoader.cpp
    Engine/Renderer/ViewportRenderer.cpp
    Engine/Physics/PhysicsWorld.cpp
)
target_include_directories(BriansEngineCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Engine ${tinygltf_SOURCE_DIR})
target_link_libraries(BriansEngineCore PUBLIC
    EnTT::EnTT
    glm::glm
    nlohmann_json::nlohmann_json
    lua_static
    sol2::sol2
    httplib::httplib
    Jolt
)
if(APPLE)
    target_link_libraries(BriansEngineCore PUBLIC ${OPENGL_LIBRARY})
    target_compile_definitions(BriansEngineCore PUBLIC GL_SILENCE_DEPRECATION)
endif()

add_executable(BriansGameEditor Editor/main.cpp)
target_link_libraries(BriansGameEditor PRIVATE BriansEngineCore imgui_lib)
