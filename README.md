# BriansGameEngine (`BGE`)

[![License: AGPL v3](https://shields.io)](https://gnu.org)
[![C++20](https://shields.io)](https://isocpp.org)
[![OpenGL 3.3+](https://shields.io)](https://opengl.org)

**BriansGameEngine** is an open-source, cross-platform **3D game engine and dockable editor IDE** written in modern **C++20** and licensed under **GNU AGPL-3.0**. Designed for rapid native and AI-assisted game creation, it pairs a multi-threaded **EnTT** Entity-Component-System core with a live **OpenGL PBR + HDR** viewport, **Jolt Physics**, dual **Lua 5.4 + C# (.NET CoreCLR)** scripting, **3D spatial audio**, **NavMesh crowd pathfinding**, and standalone desktop + **WebAssembly / WebGL2** export targets.

---

## Core Architecture & Features

### 1. Core Engine & Scene Serialization
* **Entity-Component-System (`EnTT`)**: Thread-safe registry (`BGE::Scene`) with mutex synchronization between the main render loop, physics stepper, and background AI REST server.
* **JSON Scene & Prefab Blueprints (`nlohmann/json`)**:
  * Save and load full levels as human-readable `.bge.json` files.
  * Save any configured entity as a reusable `.prefab.json` blueprint and double-click prefabs in the **Asset Browser** to instantiate copies on the fly.
* **glTF 2.0 / `.glb` Asset Pipeline (`tinygltf`)**: Loads binary `.glb` and ASCII `.gltf` meshes, normals, UVs, PBR factors, embedded albedo/normal map textures, skinning weights, and skeletal animations.

### 2. Real-Time 3D Rendering & Post-Processing
* **Physically Based Rendering (PBR)**: Metallic/roughness workflow with embedded albedo and normal map support, directional shadow mapping, procedural atmospheric skybox, and up to 8 dynamic **Point & Spot Lights** with range attenuation and inner/outer spotlight cones.
* **HDR Post-Processing Pipeline**: Floating-point `GL_RGBA16F` framebuffer with **HDR Bloom**, **ACES Filmic Tone Mapping**, **FXAA** anti-aliasing, and live exposure controls.
* **Skeletal Animation & GPU Skinning**: Evaluates hierarchical bone transforms and uploads `uBones[64]` skinning matrices directly to the vertex shader.
* **Terrain & Instanced Foliage**: Real-time heightmap terrain sculpting brush (`Raise` / `Lower`) with slope-based grass/rock shading and hardware-instanced animated foliage (`glDrawArraysInstanced`).
* **Point-Sprite Particle System**: Additive soft point-sprite emitter supporting **Fire**, **Smoke**, and **Sparks** presets.

### 3. Physics, Audio & AI Navigation
* **3D Rigid Body Physics (`JoltPhysics`)**: Static and dynamic rigid body simulation with live `Play` / `Stop` editor state management.
* **3D Spatial Audio (`miniaudio`)**: Distance-attenuated 3D positional audio playback (`AudioSourceComponent`) synced to the active viewport camera listener.
* **NavMesh & Crowd Pathfinding**: Grid obstacle baking from static scene colliders, A* pathfinding, and local crowd separation steering for autonomous NPCs.

### 4. Dual Scripting & AI Scene Generator
* **Lua 5.4 (`sol2`)**: Hot-reloadable gameplay scripts (`OnUpdate(dt)`) with exposed engine bindings (`GetPosition`, `SetPosition`, `SpawnEntity`).
* **C# (.NET CoreCLR `hostfxr`)**: Dynamically discovers installed `.NET SDK` runtimes at startup and invokes managed `[UnmanagedCallersOnly]` C# methods alongside Lua.
* **Local AI Bridge & Prompt Bar (`cpp-httplib`)**: Embedded HTTP server (`127.0.0.1:8090`) and in-editor **AI Scene Generator** prompt bar (`/api/scene`, `/api/entity/spawn`, `/api/ai/prompt`, `/api/lua/exec`) for natural-language level building.

### Furniture Studio (`BriansFurnishings`)
* Press **Furniture Studio** in the menu bar, or start with `BriansGameEditor --furniture`, for a full-window workspace that designs furniture from templates or from scratch.
* **Use in game** puts a design in the open scene, or refreshes every copy after a change. Designs also go in the **Room Planner** panel, which checks collisions and walkways.
* Built automatically from a `BriansFurnishings` folder beside this one, or fetched from GitHub. Turn it off with `-DBGE_BUILD_FURNISHINGS=OFF`.

### 5. Dockable Editor IDE & Multi-Target Export
* **Dear ImGui (Docking) + ImGuizmo**: Interactive `Translate (W)`, `Rotate (E)`, and `Scale (R)` 3D viewport gizmos, right-click fly camera (`RMB + WASD`), **Scene Hierarchy**, **Inspector**, **Visual Asset Browser**, **Console**, and **Profiler & Frame Debugger** (live FPS graph, draw-call counter, and per-pass millisecond timings).
* **Starter Game Template**: Includes a playable **Arena Wave Shooter** (`Sandbox/ArenaWaveShooter/`) with Lua hero movement, wave spawners, C# turret templates, and `.prefab.json` blueprints.
* **Standalone & WebAssembly Exporters**:
  * **Desktop Player (`BriansGamePlayer`)**: One-click **File -> Export Standalone Build** packages a stripped runtime executable + `scene.bge.json` into `ExportedGame/`.
  * **WebAssembly / WebGL2 (`Web/build_web.sh`)**: Compiles via Emscripten (`emcc`) into `WebBuild/index.html` + `.wasm`.

---

## Project Structure

```text
BriansGameEngine/
├── Engine/
│   ├── AI/             # NavMesh obstacle baking, A* pathfinding & crowd steering
│   ├── Audio/          # miniaudio 3D spatial sound engine
│   ├── ECS/            # EnTT scene wrapper & component definitions
│   ├── FX/             # Point-sprite particle system (Fire, Smoke, Sparks)
│   ├── Physics/        # Jolt Physics integration
│   ├── Renderer/       # OpenGL 3.3 PBR, HDR bloom/ACES/FXAA, skinning & skybox
│   ├── Scripting/      # Lua 5.4 (sol2), C# CoreCLR host & AI REST bridge
│   ├── Serialization/  # JSON scene serializer, .prefab.json & GLB loader
│   └── World/          # Heightmap terrain sculpting & instanced foliage
├── Editor/             # Dockable Dear ImGui + ImGuizmo IDE (BriansGameEditor)
├── Runtime/            # Standalone stripped game player (BriansGamePlayer)
├── Web/                # Emscripten WebAssembly / WebGL2 shell & build script
├── Sandbox/            # Arena Wave Shooter template, C# & Lua sample scripts
└── CMakeLists.txt      # C++20 CMake build configuration
```

---

## Building & Running (macOS / Linux)

### Prerequisites
* **CMake 3.20+**
* **C++20 Compiler** (Apple Clang / GCC / Clang)
* **OpenGL 3.3+**
* *(Optional)* **.NET 8+ SDK** for C# scripting (`dotnet build Sandbox/CSharpScripts/GameScripts.csproj`)
* *(Optional)* **Emscripten (`emcc`)** for WebAssembly exports (`brew install emscripten`)

### Build & Launch the Editor
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j\$(sysctl -n hw.ncpu)
./build/BriansGameEditor
```

### Quick Controls
* **Right-Click + `W A S D` / `Q E`**: Fly camera around the 3D Viewport
* **`W` / `E` / `R`**: Switch ImGuizmo between Translate, Rotate, and Scale
* **File -> Load Arena Wave Shooter Template**: Load the built-in playable wave shooter scene
* **File -> Export Standalone Build**: Package a standalone playable binary into `ExportedGame/`

---

## License
This project is licensed under the **GNU Affero General Public License v3.0 (AGPL-3.0)**.
