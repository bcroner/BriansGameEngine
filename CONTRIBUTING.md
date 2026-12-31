# Contributing to BriansGameEngine

Thank you for your interest in contributing to **BriansGameEngine**! All contributions are licensed under the **GNU Affero General Public License v3.0 (AGPL-3.0)**.

## Development Setup

1. Clone the repository and configure CMake:
   ```bash
   git clone --recursive https://github.com/bcroner/BriansGameEngine.git
   cd BriansGameEngine
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build -j
   ```
2. Verify both native targets compile cleanly:
   * `./build/BriansGameEditor` (Full dockable IDE)
   * `./build/BriansGamePlayer` (Standalone stripped runtime)

## Coding Guidelines

* **Language Standard**: Modern **C++20** (`CMAKE_CXX_STANDARD 20`). Prefer RAII, `std::unique_ptr`, `std::filesystem`, and standard containers over raw owning pointers.
* **Thread Safety**: Any system or background thread (such as `AIBridgeServer`) that reads or mutates `BGE::Scene::Registry()` must hold `std::lock_guard lock(scene.Mutex());`.
* **ECS Architecture**:
  * Keep component structs in `Engine/ECS/Components.hpp` as plain data aggregates with sensible default member initializers.
  * When adding a new component, update `Engine/Serialization/ComponentJson.cpp`. Scenes, prefabs and the Play/Stop snapshot all use it.
* **Cross-Platform Compatibility**: Ensure OpenGL shaders use `#version 330 core` and avoid platform-specific headers outside `#ifdef __APPLE__` / `#ifdef _WIN32` guards.

## Submitting Changes

1. Create a feature branch from `main`.
2. Run `ctest --test-dir build --output-on-failure`, then try your changes in both `BriansGameEditor` and `BriansGamePlayer`.
3. Open a Pull Request describing the subsystem affected and any new components or shaders added.
