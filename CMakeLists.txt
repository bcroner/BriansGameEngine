cmake_minimum_required(VERSION 3.22)
project(BriansGameEngine VERSION 0.2.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)

if(EMSCRIPTEN)
    if(EXISTS "${CMAKE_SOURCE_DIR}/build/_deps/glm-src")
        set(FETCHCONTENT_SOURCE_DIR_GLM "${CMAKE_SOURCE_DIR}/build/_deps/glm-src" CACHE PATH "" FORCE)
    endif()
    if(EXISTS "${CMAKE_SOURCE_DIR}/build/_deps/json-src")
        set(FETCHCONTENT_SOURCE_DIR_JSON "${CMAKE_SOURCE_DIR}/build/_deps/json-src" CACHE PATH "" FORCE)
    endif()
    FetchContent_Declare(glm  GIT_REPOSITORY "https://github.com/g-truc/glm.git"    GIT_TAG 1.0.1)
    FetchContent_Declare(json GIT_REPOSITORY "https://github.com/nlohmann/json.git" GIT_TAG v3.11.3)
    FetchContent_MakeAvailable(glm json)
else()
FetchContent_Declare(glfw     GIT_REPOSITORY "https://github.com/glfw/glfw.git"            GIT_TAG 3.4)
FetchContent_Declare(glm      GIT_REPOSITORY "https://github.com/g-truc/glm.git"          GIT_TAG 1.0.1)
FetchContent_Declare(entt     GIT_REPOSITORY "https://github.com/skypjack/entt.git"       GIT_TAG v3.13.2)
FetchContent_Declare(json     GIT_REPOSITORY "https://github.com/nlohmann/json.git"       GIT_TAG v3.11.3)
FetchContent_Declare(imgui    GIT_REPOSITORY "https://github.com/ocornut/imgui.git"       GIT_TAG docking)
set(LUA_BUILD_TESTS OFF CACHE INTERNAL "" FORCE)
FetchContent_Declare(lua      GIT_REPOSITORY "https://github.com/walterschell/Lua.git"    GIT_TAG v5.4.5)
FetchContent_Declare(sol2     GIT_REPOSITORY "https://github.com/ThePhD/sol2.git"         GIT_TAG v3.3.1)
FetchContent_Declare(httplib  GIT_REPOSITORY "https://github.com/yhirose/cpp-httplib.git" GIT_TAG v0.18.0)
FetchContent_Declare(tinygltf GIT_REPOSITORY "https://github.com/syoyo/tinygltf.git"      GIT_TAG v2.9.2)
FetchContent_Declare(jolt     GIT_REPOSITORY "https://github.com/jrouwe/JoltPhysics.git"  GIT_TAG v5.2.0 SOURCE_SUBDIR Build)

set(TINYGLTF_HEADER_ONLY ON CACHE INTERNAL "" FORCE)
set(TINYGLTF_INSTALL OFF CACHE INTERNAL "" FORCE)
set(TARGET_UNIT_TESTS OFF CACHE INTERNAL "" FORCE)
set(TARGET_HELLO_WORLD OFF CACHE INTERNAL "" FORCE)
set(TARGET_PERFORMANCE_TEST OFF CACHE INTERNAL "" FORCE)
set(TARGET_SAMPLES OFF CACHE INTERNAL "" FORCE)
set(TARGET_VIEWER OFF CACHE INTERNAL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE INTERNAL "" FORCE)

FetchContent_MakeAvailable(glfw glm entt json imgui lua sol2 httplib tinygltf jolt)

# ImGuizmo is a pinned submodule; fetch the same commit when it was not checked out.
set(IMGUIZMO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/ImGuizmo")
if(NOT EXISTS "${IMGUIZMO_DIR}/src/ImGuizmo.cpp")
    FetchContent_Declare(imguizmo GIT_REPOSITORY "https://github.com/CedricGuillemet/ImGuizmo.git" GIT_TAG 5b473bc30438dc128520b90b688745bca85c4a91 SOURCE_SUBDIR none)
    FetchContent_MakeAvailable(imguizmo)
    set(IMGUIZMO_DIR "${imguizmo_SOURCE_DIR}")
endif()

add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${IMGUIZMO_DIR}/src/ImGuizmo.cpp
)
target_include_directories(imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${IMGUIZMO_DIR}/src)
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
    Engine/Physics/PhysicsWorld.cpp
    Engine/Audio/AudioEngine.cpp
    Engine/World/TerrainSystem.cpp
    Engine/FX/ParticleSystem.cpp
    Engine/AI/NavMeshSystem.cpp
    Engine/Scripting/ScriptEngine.cpp
    Engine/Scripting/CSharpHost.cpp
    Engine/Scripting/AIBridgeServer.cpp
    Engine/Serialization/SceneSerializer.cpp
    Engine/Serialization/PrefabSystem.cpp
    Engine/Serialization/GLBAssetLoader.cpp
    Engine/Renderer/ViewportRenderer.cpp
)
target_include_directories(BriansEngineCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Engine ${tinygltf_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty)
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
else()
    target_link_libraries(BriansEngineCore PUBLIC OpenGL::GL ${CMAKE_DL_LIBS})
endif()

include_directories(include)
add_executable(BriansGameEditor Editor/main.cpp
    Engine/AI/AssetGeneratorBridge.cpp)
target_link_libraries(BriansGameEditor PRIVATE BGEAudioProfiler BriansEngineCore imgui_lib)

add_executable(BriansGamePlayer Runtime/main.cpp)
target_link_libraries(BriansGamePlayer PRIVATE BriansEngineCore glfw)

set_target_properties(BriansGameEditor PROPERTIES ENABLE_EXPORTS ON)


# --- Spatial Audio & Profiler Library ---
if(NOT EMSCRIPTEN)
    add_library(BGEAudioProfiler STATIC
        Engine/Audio/SpatialAudioEngine.cpp
        Editor/Panels/ProfilerPanel.cpp
    )
    target_include_directories(BGEAudioProfiler PUBLIC
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Engine
        ${CMAKE_SOURCE_DIR}/ThirdParty/miniaudio
        ${CMAKE_BINARY_DIR}/_deps/glm-src
        ${CMAKE_BINARY_DIR}/_deps/imgui-src
    )
    target_link_libraries(BGEAudioProfiler PUBLIC glm imgui_lib)
    if(APPLE)
        target_link_libraries(BGEAudioProfiler PUBLIC "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreFoundation")
    elseif(UNIX)
        target_link_libraries(BGEAudioProfiler PUBLIC pthread dl m)
    endif()
endif()


# Patch sol2 optional<T&> on modern AppleClang / Clang 17+
if(EXISTS "${CMAKE_BINARY_DIR}/_deps/sol2-src/include/sol/optional_implementation.hpp")
    file(READ "${CMAKE_BINARY_DIR}/_deps/sol2-src/include/sol/optional_implementation.hpp" SOL2_OPT_SRC)
    string(REPLACE "this->construct(std::forward<Args>(args)...);"
                   "this->m_value = std::addressof(std::forward<Args>(args)...);"
                   SOL2_OPT_SRC "${SOL2_OPT_SRC}")
    file(WRITE "${CMAKE_BINARY_DIR}/_deps/sol2-src/include/sol/optional_implementation.hpp" "${SOL2_OPT_SRC}")
endif()

# --- BWGF3DModelingTool External / Subproject Integration ---
option(BGE_BUILD_MODELING_TOOL "Build BWGF3DModelingTool alongside BriansGameEditor" ON)
if(BGE_BUILD_MODELING_TOOL)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../BWGF3DModelingTool/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../BWGF3DModelingTool" "${CMAKE_BINARY_DIR}/bwgf_modeler_subbuild")
    else()
        include(FetchContent)
        set(_BWGF_GH "github.com")
        string(JOIN "/" _BWGF_MODELER_REPO "https:/" "${_BWGF_GH}" "bcroner" "BWGF3DModelingTool")
        FetchContent_Declare(
            bwgf_modeling_tool
            GIT_REPOSITORY "${_BWGF_MODELER_REPO}"
            GIT_TAG main
        )
        FetchContent_MakeAvailable(bwgf_modeling_tool)
    endif()

    if(TARGET bwgf_modeler AND TARGET BriansGameEditor)
        add_dependencies(BriansGameEditor bwgf_modeler)
        target_compile_definitions(BriansGameEditor PRIVATE
            BWGF_MODELER_EXE_PATH="$<TARGET_FILE:bwgf_modeler>"
        )
    endif()
endif()



# --- BriansFurnishings Parametric Interior CAD Integration ---
option(BGE_BUILD_FURNISHINGS "Build and link BriansFurnishings into BriansGameEditor" ON)
if(BGE_BUILD_FURNISHINGS)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../BriansFurnishings/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../BriansFurnishings" "${CMAKE_BINARY_DIR}/brians_furnishings_subbuild")
    else()
        include(FetchContent)
        set(_BF_GH "github.com")
        string(JOIN "/" _BF_REPO "https:/" "${_BF_GH}" "bcroner" "BriansFurnishings")
        FetchContent_Declare(
            brians_furnishings_ext
            GIT_REPOSITORY "${_BF_REPO}"
            GIT_TAG main
        )
        FetchContent_MakeAvailable(brians_furnishings_ext)
    endif()

    if(TARGET BriansFurnishings AND TARGET BriansGameEditor)
        target_link_libraries(BriansGameEditor PRIVATE BriansFurnishings)
        target_compile_definitions(BriansGameEditor PRIVATE BGE_HAS_BRIANS_FURNISHINGS=1)
        if(TARGET BriansFurnitureStudio)
            target_link_libraries(BriansGameEditor PRIVATE BriansFurnitureStudio)
            target_compile_definitions(BriansGameEditor PRIVATE BGE_HAS_FURNITURE_STUDIO=1)
        endif()
        if(WIN32)
            add_custom_command(TARGET BriansGameEditor POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:BriansFurnishings>
                $<TARGET_FILE_DIR:BriansGameEditor>
            )
        endif()
    endif()
endif()

# --- Unit Tests for SpatialAudioEngine, ProfilerPanel & SceneSerializer ---
if(NOT EMSCRIPTEN)
    enable_testing()
    add_executable(audio_profiler_serializer_test tests/audio_profiler_serializer_test.cpp)
    target_link_libraries(audio_profiler_serializer_test PRIVATE BGEAudioProfiler BriansEngineCore)
    add_test(NAME audio_profiler_serializer_test COMMAND audio_profiler_serializer_test)
endif()

endif() # NOT EMSCRIPTEN

# --- WebAssembly / WebGL2 Standalone Player Target ---
if(EMSCRIPTEN)
    add_executable(BriansGamePlayer Web/main_web.cpp)
    target_include_directories(BriansGamePlayer PRIVATE Engine ${glm_SOURCE_DIR} ${json_SOURCE_DIR}/include)
    target_link_libraries(BriansGamePlayer PRIVATE glm::glm nlohmann_json::nlohmann_json)
    set_target_properties(BriansGamePlayer PROPERTIES SUFFIX ".html")
    target_link_options(BriansGamePlayer PRIVATE
        "-sUSE_WEBGL2=1"
        "-sUSE_GLFW=3"
        "-sFULL_ES3=1"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sEXPORTED_RUNTIME_METHODS=['ccall','cwrap']"
        "--shell-file=${CMAKE_SOURCE_DIR}/Web/shell.html"
    )
    if(EXISTS "${CMAKE_SOURCE_DIR}/Sandbox")
        target_link_options(BriansGamePlayer PRIVATE "--preload-file=${CMAKE_SOURCE_DIR}/Sandbox@/Sandbox")
    endif()
endif()
