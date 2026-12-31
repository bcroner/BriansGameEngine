#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace BGE {

// Tag is the entity's name. Group is an optional category ("Player", "Enemy", "Wall") that
// gameplay code uses to look entities up and to decide what a collision means.
struct TagComponent {
    std::string Tag = "Entity";
    std::string Group;
};

struct TransformComponent {
    glm::vec3 Position{0.0f, 0.0f, 0.0f};
    glm::vec3 Rotation{0.0f, 0.0f, 0.0f};
    glm::vec3 Scale{1.0f, 1.0f, 1.0f};

    // Rotation is in degrees and applied X, then Y, then Z. Jolt (Quat::sEulerAngles) and ImGuizmo
    // (DecomposeMatrixToComponents) use the same order, so all three agree on what an angle means.
    glm::mat4 GetRotationMatrix() const {
        return glm::rotate(glm::mat4(1.0f), glm::radians(Rotation.z), {0, 0, 1})
             * glm::rotate(glm::mat4(1.0f), glm::radians(Rotation.y), {0, 1, 0})
             * glm::rotate(glm::mat4(1.0f), glm::radians(Rotation.x), {1, 0, 0});
    }

    glm::mat4 GetTransform() const {
        glm::mat4 rot = GetRotationMatrix();
        return glm::translate(glm::mat4(1.0f), Position) * rot * glm::scale(glm::mat4(1.0f), Scale);
    }
};

struct MeshRendererComponent {
    std::string AssetPath;
    glm::vec4 BaseColor{0.85f, 0.85f, 0.90f, 1.0f};
    float Metallic = 0.2f;
    float Roughness = 0.5f;
    glm::vec3 Emissive{0.0f, 0.0f, 0.0f};
    uint32_t VertexCount = 0;
    uint32_t IndexCount = 0;
    bool Loaded = false;
    bool HasAlbedoTex = false;
    bool HasNormalTex = false;
    bool HasSkin = false;
    bool PendingUpload = false; // set when AssetPath changed; the renderer loads it on the next frame
};

struct LightComponent {
    enum class LightType { Point = 0, Spot = 1 };
    LightType Type = LightType::Point;
    glm::vec3 Color{1.0f, 0.92f, 0.78f};
    float Intensity = 3.5f;
    float Range = 14.0f;
    float InnerCutoffDeg = 18.0f;
    float OuterCutoffDeg = 28.0f;
};

struct ParticleEmitterComponent {
    enum class Preset { Fire = 0, Smoke = 1, Sparks = 2 };
    Preset Style = Preset::Fire;
    float EmitRate = 45.0f;
    float Lifetime = 1.4f;
    float Speed = 2.4f;
    float PointSize = 18.0f;
    glm::vec4 StartColor{1.0f, 0.55f, 0.12f, 1.0f};
    glm::vec4 EndColor{0.9f, 0.15f, 0.05f, 0.0f};
    bool Active = true;
    float Accumulator = 0.0f;
};

struct NavAgentComponent {
    glm::vec3 Target{4.0f, 0.5f, 4.0f};
    float MoveSpeed = 2.8f;
    float AvoidanceRadius = 1.1f;
    bool AutoPatrol = true;
    int WaypointIndex = 0;
};

struct AudioSourceComponent {
    std::string AudioPath;
    float Volume = 1.0f;
    float MinDistance = 1.5f;
    float MaxDistance = 25.0f;
    bool Spatialize3D = true;
    bool Loop = true;
    bool PlayOnStart = true;
    bool IsPlaying = false;
};

struct AnimatorComponent { std::string ActiveClip = "Walk"; int ClipIndex = 0; int PreviousClipIndex = -1; float BlendDuration = 0.25f; float BlendElapsed = 0.25f; float PreviousTime = 0.0f; float PlaybackSpeed = 1.0f; float CurrentTime = 0.0f; bool Playing = true; };
struct RigidBodyComponent {
    enum class BodyType { Static = 0, Dynamic = 1, Kinematic = 2 };
    BodyType Type = BodyType::Dynamic;
    glm::vec3 BoxHalfExtents{0.5f, 0.5f, 0.5f};
    float Mass = 1.0f;
    float Friction = 0.55f;
    float Restitution = 0.45f;
    float GravityFactor = 1.0f;
    bool LockRotation = false;
    bool IsSensor = false; // reports overlaps but does not push anything

    // Runtime state owned by PhysicsWorld
    uint32_t JoltBodyID = 0xFFFFFFFF;
    bool Initialized = false;
    glm::vec3 SyncedPosition{0.0f};
    glm::vec3 SyncedRotation{0.0f};
};
struct ScriptComponent { std::string ScriptPath; bool Active = true; };
struct CSharpScriptComponent { std::string AssemblyPath; std::string ClassName = "GameScripts.PlayerController"; bool Active = true; };


struct CinemaCharacterComponent {
    std::string Role = "protagonist"; // "protagonist", "antagonist", or "custom"
    bool SyncWithLiveServer = true;
    bool AllowLethalResolution = true;
    float Openness = 0.65f;
    float Conscientiousness = 0.12f;
    float Extraversion = 0.70f;
    float Agreeableness = 0.35f;
    float Neuroticism = 0.30f;
};

} // namespace BGE
