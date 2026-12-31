cmake_minimum_required(VERSION 3.22)
project(BriansGameEngine VERSION 1.3.0 LANGUAGES CXX C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
# Some pinned dependencies predate CMake 4, which refuses their old policy version without this.
if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(WIN32)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
endif()
if(MSVC)
    add_compile_options(/utf-8 /bigobj)
endif()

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
FetchContent_Declare(imgui    GIT_REPOSITORY "https://github.com/ocornut/imgui.git"       GIT_TAG b8287e786bd5003f5c9f6e41949a2bf9f66ed819)
set(LUA_ENABLE_TESTING OFF CACHE INTERNAL "" FORCE)
set(LUA_ENABLE_SHARED OFF CACHE INTERNAL "" FORCE)
set(LUA_BUILD_BINARY OFF CACHE INTERNAL "" FORCE)
set(LUA_BUILD_COMPILER OFF CACHE INTERNAL "" FORCE)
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
set(GLFW_BUILD_DOCS OFF CACHE INTERNAL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE INTERNAL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE INTERNAL "" FORCE)
set(TINYGLTF_BUILD_LOADER_EXAMPLE OFF CACHE INTERNAL "" FORCE)
# Only talks to local servers over plain HTTP, so do not pick up optional system libraries.
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE INTERNAL "" FORCE)
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE INTERNAL "" FORCE)
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE INTERNAL "" FORCE)
# Use the same C runtime as everything else on Windows.
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE INTERNAL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE INTERNAL "" FORCE)
# Jolt treats warnings as errors, including ones that come from newer Windows SDK headers.
set(ENABLE_ALL_WARNINGS OFF CACHE INTERNAL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE INTERNAL "" FORCE)

FetchContent_MakeAvailable(glfw glm entt json imgui lua sol2 httplib tinygltf jolt)

# Patch sol2 optional<T&> on modern AppleClang / Clang 17+
if(EXISTS "${sol2_SOURCE_DIR}/include/sol/optional_implementation.hpp")
    file(READ "${sol2_SOURCE_DIR}/include/sol/optional_implementation.hpp" SOL2_OPT_SRC)
    string(REPLACE "this->construct(std::forward<Args>(args)...);"
                   "this->m_value = std::addressof(std::forward<Args>(args)...);"
                   SOL2_OPT_SRC "${SOL2_OPT_SRC}")
    file(WRITE "${sol2_SOURCE_DIR}/include/sol/optional_implementation.hpp" "${SOL2_OPT_SRC}")
endif()

# ImGuizmo is a git submodule. Fetch the same revision when the repository was cloned without
# --recursive or downloaded as a zip.
set(BGE_IMGUIZMO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/ImGuizmo")
if(NOT EXISTS "${BGE_IMGUIZMO_DIR}/src/ImGuizmo.cpp")
    FetchContent_Declare(imguizmo GIT_REPOSITORY "https://github.com/CedricGuillemet/ImGuizmo.git"
        GIT_TAG 5b473bc30438dc128520b90b688745bca85c4a91 SOURCE_SUBDIR do-not-configure)
    FetchContent_MakeAvailable(imguizmo)
    set(BGE_IMGUIZMO_DIR "${imguizmo_SOURCE_DIR}")
endif()

add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${BGE_IMGUIZMO_DIR}/src/ImGuizmo.cpp
)
target_include_directories(imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${BGE_IMGUIZMO_DIR}/src)
target_link_libraries(imgui_lib PUBLIC glfw)

if(APPLE)
    find_library(OPENGL_LIBRARY OpenGL REQUIRED)
    target_link_libraries(imgui_lib PUBLIC ${OPENGL_LIBRARY})
    target_compile_definitions(imgui_lib PUBLIC GL_SILENCE_DEPRECATION)
else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(imgui_lib PUBLIC OpenGL::GL)
endif()

find_package(Threads REQUIRED)

add_library(BriansEngineCore STATIC
    Engine/AI/NavMeshSystem.cpp
    Engine/AI/SceneCommands.cpp
    Engine/Audio/AudioEngine.cpp
    Engine/Audio/MiniaudioImpl.cpp
    Engine/Audio/SpatialAudioEngine.cpp
    Engine/ECS/Scene.cpp
    Engine/Export/GameExporter.cpp
    Engine/FX/ParticleSystem.cpp
    Engine/Gameplay/GameplayApi.cpp
    Engine/Gameplay/PlaySession.cpp
    Engine/Net/LanAddress.cpp
    Engine/Net/LocalHttp.cpp
    Engine/Physics/PhysicsWorld.cpp
    Engine/Platform/GL.cpp
    Engine/Renderer/ViewportRenderer.cpp
    Engine/Scripting/AIBridgeServer.cpp
    Engine/Scripting/CSharpHost.cpp
    Engine/Scripting/ScriptEngine.cpp
    Engine/Serialization/ComponentJson.cpp
    Engine/Serialization/GLBAssetLoader.cpp
    Engine/Serialization/PrefabSystem.cpp
    Engine/Serialization/SceneSerializer.cpp
    Engine/World/TerrainSystem.cpp
)
target_include_directories(BriansEngineCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty
    ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/glad/include
    ${tinygltf_SOURCE_DIR}
)
target_compile_definitions(BriansEngineCore PUBLIC GLFW_INCLUDE_NONE GLM_ENABLE_EXPERIMENTAL SOL_ALL_SAFETIES_ON=1)
target_link_libraries(BriansEngineCore PUBLIC
    EnTT::EnTT
    glm::glm
    nlohmann_json::nlohmann_json
    lua_static
    sol2::sol2
    httplib::httplib
    Jolt
    Threads::Threads
    ${CMAKE_DL_LIBS}
)
if(APPLE)
    target_link_libraries(BriansEngineCore PUBLIC ${OPENGL_LIBRARY}
        "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreFoundation")
    target_compile_definitions(BriansEngineCore PUBLIC GL_SILENCE_DEPRECATION)
elseif(WIN32)
    target_link_libraries(BriansEngineCore PUBLIC ws2_32)
endif()

add_executable(BriansGameEditor
    Editor/main.cpp
    Editor/Panels/ProfilerPanel.cpp
    Engine/AI/AssetGeneratorBridge.cpp
)
target_link_libraries(BriansGameEditor PRIVATE BriansEngineCore imgui_lib)
if(WIN32)
    target_link_libraries(BriansGameEditor PRIVATE psapi)
endif()

add_executable(BriansGamePlayer Runtime/main.cpp)
target_link_libraries(BriansGamePlayer PRIVATE BriansEngineCore glfw)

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
            GIT_SUBMODULES ""  # the repository records a submodule it never configured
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
            GIT_TAG furniture-studio
            GIT_SUBMODULES ""  # the repository records a submodule it never configured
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

# --- Tests ---
option(BGE_BUILD_TESTS "Build the test suite" ON)
if(BGE_BUILD_TESTS)
    enable_testing()
    add_executable(audio_profiler_serializer_test tests/audio_profiler_serializer_test.cpp Editor/Panels/ProfilerPanel.cpp)
    target_link_libraries(audio_profiler_serializer_test PRIVATE BriansEngineCore imgui_lib)

    add_executable(engine_test tests/engine_test.cpp)
    target_link_libraries(engine_test PRIVATE BriansEngineCore)

    add_executable(generative_bridge_integration_test tests/generative_bridge_integration_test.cpp)
    target_link_libraries(generative_bridge_integration_test PRIVATE BriansEngineCore)

    foreach(t audio_profiler_serializer_test engine_test generative_bridge_integration_test)
        add_test(NAME ${t} COMMAND ${t} WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
        # The tests are built on assert(), which Release builds would otherwise compile out.
        if(MSVC)
            target_compile_options(${t} PRIVATE /UNDEBUG)
        else()
            target_compile_options(${t} PRIVATE -UNDEBUG)
        endif()
    endforeach()

    # Reads a mesh written by BriansAssetGenerator, so it needs that repository next to this one.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../BriansAssetGenerator/bag/ddg_exporter.py")
        add_executable(ddg_scene_runtime_test tests/ddg_scene_runtime_test.cpp)
        target_link_libraries(ddg_scene_runtime_test PRIVATE BriansEngineCore)
        target_compile_options(ddg_scene_runtime_test PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/UNDEBUG,-UNDEBUG>)
        add_test(NAME ddg_scene_runtime_test COMMAND ddg_scene_runtime_test WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
    endif()
endif()

endif() # NOT EMSCRIPTEN

# --- WebAssembly / WebGL2 Standalone Player Target ---
if(EMSCRIPTEN)
    add_executable(BriansGamePlayer Web/main_web.cpp)
    target_include_directories(BriansGamePlayer PRIVATE Engine include ${glm_SOURCE_DIR} ${json_SOURCE_DIR}/include)
    target_link_libraries(BriansGamePlayer PRIVATE glm::glm nlohmann_json::nlohmann_json)
    # The .bdb reader reports bad files with exceptions, which Emscripten disables by default.
    target_compile_options(BriansGamePlayer PRIVATE -fexceptions)
    target_link_options(BriansGamePlayer PRIVATE -fexceptions)
    set_target_properties(BriansGamePlayer PROPERTIES SUFFIX ".html")
    target_link_options(BriansGamePlayer PRIVATE
        "-sUSE_WEBGL2=1"
        "-sUSE_GLFW=3"
        "-sFULL_ES3=1"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sMINIFY_HTML=0"
        "-sEXPORTED_RUNTIME_METHODS=['ccall','cwrap','requestFullscreen']"
        "--shell-file=${CMAKE_SOURCE_DIR}/Web/shell.html"
    )
    # -DBGE_WEB_GAME=<folder> packages a game exported by the editor instead of the bundled arena.
    set(BGE_WEB_GAME "" CACHE PATH "Exported game folder to embed in the web build")
    if(BGE_WEB_GAME)
        target_link_options(BriansGamePlayer PRIVATE "--preload-file=${BGE_WEB_GAME}@/")
    else()
        foreach(dir ArenaWaveShooter Crystals)
            target_link_options(BriansGamePlayer PRIVATE "--preload-file=${CMAKE_SOURCE_DIR}/Sandbox/${dir}@/Sandbox/${dir}")
        endforeach()
        target_link_options(BriansGamePlayer PRIVATE
            "--preload-file=${CMAKE_SOURCE_DIR}/Sandbox/GeneratedAssets/cyber_interceptor.bdb@/Sandbox/GeneratedAssets/cyber_interceptor.bdb")
    endif()
endif()
