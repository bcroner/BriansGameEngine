# Contributing to BriansGameEngine

Thank you for your interest in contributing to **BriansGameEngine**! All contributions are licensed under the **GNU Affero General Public License v3.0 (AGPL-3.0)**.

## Development Setup

1. Clone the repository and configure CMake:
   ```bash
   git clone https://github.com
   cd BriansGameEngine
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build -j
   ```
2. Verify both native targets compile cleanly:
   * `./build/BriansGameEditor` (Full dockable IDE)
   * `./build/BriansGamePlayer` (Standalone stripped runtime)

## Coding Guidelines

* **Language Standard**: Modern **C++20** (`CMAKE_CXX_STANDARD 20`). Prefer RAII, `std::unique_ptr`, `std::filesystem`, and standard containers over raw owning pointers.
* **Thread Safety**: Any system or background thread (such as `AIBridgeServer`) that reads or mutates `BGE::Scene::Registry()` must lock `std::lock_guard<std::mutex> lock(scene.Mutex());`.
* **ECS Architecture**:
  * Keep component structs in `Engine/ECS/Components.hpp` as plain data aggregates with sensible default member initializers.
  * When adding a new component, update both `Engine/Serialization/SceneSerializer.cpp` and `Engine/Serialization/PrefabSystem.cpp` so scenes and `.prefab.json` blueprints serialize it cleanly.
* **Cross-Platform Compatibility**: Ensure OpenGL shaders use `#version 330 core` and avoid platform-specific headers outside `#ifdef __APPLE__` / `#ifdef _WIN32` guards.

## Submitting Changes

1. Create a feature branch from `main`.
2. Build and test your changes in both `BriansGameEditor` and `BriansGamePlayer`.
3. Open a Pull Request describing the subsystem affected and any new components or shaders added.
