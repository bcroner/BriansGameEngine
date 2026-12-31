# BriansGameEngine Architecture

**BriansGameEngine (`BGE`)** is built around a thread-safe **EnTT** Entity-Component-System (ECS) core that decouples data storage from rendering, physics, audio, AI navigation, scripting, and editor tooling.

## High-Level System Diagram

```mermaid
flowchart TD
    subgraph Core["BGE Core (libBriansEngineCore.a)"]
        ECS["EnTT Scene Registry<br/>(Thread-Safe Mutex)"]
        Ser["Scene & Prefab Serializer<br/>(.bge.json / .prefab.json / .glb)"]
        Phys["Jolt Physics World<br/>(Rigid Bodies & Colliders)"]
        Audio["miniaudio Engine<br/>(3D Spatial Listener & Sources)"]
        Nav["NavMesh & Crowd AI<br/>(Grid Baking, A* & Steering)"]
        FX["Point-Sprite Particles<br/>(Fire, Smoke, Sparks)"]
        Terrain["Heightmap Terrain<br/>(Sculpting & Instanced Foliage)"]
        Lua["Lua 5.4 VM (sol2)"]
        CS["C# CoreCLR Host (hostfxr)"]
        AI["AI REST Bridge<br/>(cpp-httplib :8090)"]
    end

    subgraph Render["OpenGL 3.3+ Render Pipeline"]
        Shadow["2048x2048 Directional Shadow Pass"]
        HDR["HDR Floating-Point FBO (RGBA16F)<br/>Skybox + Terrain + PBR + Skinning + Particles"]
        Post["Post-Processing Pass<br/>Gaussian Bloom + ACES Tone Mapping + FXAA"]
        Shadow --> HDR --> Post
    end

    subgraph Targets["Executable Targets"]
        Editor["BriansGameEditor<br/>(Dear ImGui Docking + ImGuizmo)"]
        Player["BriansGamePlayer<br/>(Standalone Stripped Runtime)"]
        Web["WebAssembly / WebGL2<br/>(Emscripten Shell)"]
    end

    ECS <--> Ser
    ECS <--> Phys
    ECS <--> Audio
    ECS <--> Nav
    ECS <--> FX
    ECS <--> Terrain
    ECS <--> Lua
    ECS <--> CS
    AI <--> ECS
    AI <--> Lua
    ECS --> Render
    Post --> Editor
    Post --> Player
    ECS --> Web
```

## Per-Frame Execution Loop

1. **Input & Editor Docking (`GLFW` + `Dear ImGui` + `ImGuizmo`)**:
   * Processes viewport fly-camera controls (`RMB + WASD`), 3D gizmo manipulation (`W/E/R`), terrain sculpting raycasts, and UI events.
2. **Gameplay Scripting (`Lua 5.4` + `.NET CoreCLR`)**:
   * When in `Play` mode, runs `PlaySession::Update`, which calls `OnUpdate` across active `ScriptComponent` (Lua) and `CSharpScriptComponent` (C#) entities.
3. **Simulation Step (`JoltPhysics`, `NavMeshSystem`, `AudioEngine`, `ParticleSystem`)**:
   * Steps rigid body dynamics, computes A* paths and crowd avoidance steering for `NavAgentComponent` entities, updates 3D spatial listener/source coordinates, and advances particle lifetimes.
4. **Multi-Pass Rendering (`ViewportRenderer`)**:
   * **Pass 1 (Shadow Map)**: Renders scene geometry from the directional sun light into a `2048x2048` depth texture.
   * **Pass 2 (HDR Scene)**: Renders the procedural skybox, sculpted heightmap terrain, hardware-instanced foliage, GPU-skinned PBR meshes (with up to 8 dynamic Point/Spot lights), and additive point-sprite particles into a `GL_RGBA16F` target.
   * **Pass 3 (Post-FX)**: Applies bright-pass Gaussian bloom, ACES filmic tone mapping, and FXAA into the final `GL_RGBA8` output texture.
5. **Asynchronous AI Bridge (`AIBridgeServer`)**:
   * Runs on a background worker thread listening on `127.0.0.1:8090`, acquiring `Scene::Mutex()` whenever inspecting entities, spawning prefabs, or executing inline Lua commands. The main thread holds that lock for the whole frame, so requests are applied between frames.

## Where Things Live

* `Engine/Serialization/ComponentJson.cpp` is the only code that maps components to JSON. Scenes, prefabs and the Play/Stop snapshot all use it, so a new component is added there once.
* `Engine/Gameplay/GameplayApi` holds everything a script can do. Lua and C# are thin layers over it. Changing the C# function table means changing `NativeApi` in both `CSharpHost.cpp` and `BGE/Engine.cs`.
* `Engine/Gameplay/PlaySession` is the game loop shared by the editor and the standalone player.
* Euler angles are applied X, then Y, then Z everywhere (rendering, Jolt, ImGuizmo, web).
