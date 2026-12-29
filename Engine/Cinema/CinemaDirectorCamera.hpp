#pragma once

#include "BriansCinemaAssetLoader.hpp"
#include "../ECS/Scene.hpp"
#include "../ECS/Components.hpp"
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <string>

namespace bge::cinema {

enum class DirectorShotMode {
    Act1_WideEstablishing,
    Act2_TenseConfrontation,
    Act3_VictorHeroFraming,
    Disabled
};

class CinemaDirectorCamera {
public:
    void SetEnabled(bool enabled) { enabled_ = enabled; }
    bool IsEnabled() const { return enabled_; }

    DirectorShotMode GetCurrentShot() const { return current_shot_; }
    const std::string& GetFocalTargetRole() const { return focal_role_; }

    const glm::vec3& GetCameraPosition() const { return cam_pos_; }
    const glm::vec3& GetLookTarget() const { return look_target_; }
    float GetFOV() const { return cam_fov_; }
    float GetRollDegrees() const { return cam_roll_deg_; }

    void Update(BGE::Scene& scene, const CinemaSceneAsset& asset, float dt) {
        if (!enabled_) {
            current_shot_ = DirectorShotMode::Disabled;
            return;
        }

        const auto& arch = asset.narrative_matrix.big_arch;
        if (arch.arch_signature != last_arch_sig_) {
            last_arch_sig_ = arch.arch_signature;
            elapsed_sec_ = 0.0f;
            focal_role_ = "protagonist";
        }
        elapsed_sec_ += dt;

        auto& reg = scene.Registry();

        entt::entity protag_ent = entt::null;
        entt::entity antag_ent = entt::null;
        entt::entity cam_ent = entt::null;

        auto tag_view = reg.view<BGE::TagComponent, BGE::TransformComponent>();
        for (auto [entity, tag_comp, tx] : tag_view.each()) {
            if (tag_comp.Tag == "MainCamera" || tag_comp.Tag == "Camera" || tag_comp.Tag == "DirectorCamera") {
                cam_ent = entity;
            } else if (tag_comp.Tag == "Protagonist" || tag_comp.Tag == "PlayerHero") {
                protag_ent = entity;
            } else if (tag_comp.Tag == "Antagonist" || tag_comp.Tag == "SeekerDrone") {
                antag_ent = entity;
            }

            if (reg.all_of<BGE::CinemaCharacterComponent>(entity)) {
                const auto& cc = reg.get<BGE::CinemaCharacterComponent>(entity);
                if (cc.Role == "protagonist") protag_ent = entity;
                else if (cc.Role == "antagonist") antag_ent = entity;
            }
        }

        if (protag_ent == entt::null && antag_ent == entt::null) return;

        bool protag_alive = (protag_ent != entt::null) &&
                            (reg.get<BGE::TransformComponent>(protag_ent).Scale.x > 0.01f);
        bool antag_alive = (antag_ent != entt::null) &&
                           (reg.get<BGE::TransformComponent>(antag_ent).Scale.x > 0.01f);

        if (!protag_alive && antag_alive) {
            current_shot_ = DirectorShotMode::Act3_VictorHeroFraming;
            focal_role_ = "antagonist";
        } else if (protag_alive && !antag_alive) {
            current_shot_ = DirectorShotMode::Act3_VictorHeroFraming;
            focal_role_ = "protagonist";
        } else if (elapsed_sec_ < 3.5f) {
            current_shot_ = DirectorShotMode::Act1_WideEstablishing;
            focal_role_ = "both";
        } else if (elapsed_sec_ < 7.5f) {
            current_shot_ = DirectorShotMode::Act2_TenseConfrontation;
            focal_role_ = (arch.protagonist_trajectory == "CORRUPTION_INVERSION") ? "protagonist" : "both";
        } else {
            current_shot_ = DirectorShotMode::Act3_VictorHeroFraming;
            focal_role_ = arch.protagonist_survives ? "protagonist" : "antagonist";
        }

        glm::vec3 p_pos = protag_alive ? reg.get<BGE::TransformComponent>(protag_ent).Position : glm::vec3(0.0f);
        glm::vec3 a_pos = antag_alive ? reg.get<BGE::TransformComponent>(antag_ent).Position : p_pos;
        if (!protag_alive && antag_alive) p_pos = a_pos;

        glm::vec3 desired_pos(0.0f, 4.0f, 12.0f);
        glm::vec3 desired_target = (p_pos + a_pos) * 0.5f + glm::vec3(0.0f, 1.0f, 0.0f);
        float desired_fov = 55.0f;
        float roll_deg = 0.0f;

        glm::vec3 axis = a_pos - p_pos;
        float dist = glm::length(axis);
        glm::vec3 forward = (dist > 0.001f) ? (axis / dist) : glm::vec3(0.0f, 0.0f, 1.0f);
        glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));

        if (current_shot_ == DirectorShotMode::Act1_WideEstablishing) {
            float orbit = std::sin(elapsed_sec_ * 0.45f) * 2.5f;
            float span = std::max(10.0f, dist * 1.15f);
            desired_pos = desired_target + right * span + glm::vec3(0.0f, 4.5f, orbit);
            desired_fov = 62.0f;
        } else if (current_shot_ == DirectorShotMode::Act2_TenseConfrontation) {
            desired_pos = p_pos - forward * 3.2f + right * 1.35f + glm::vec3(0.0f, 1.65f, 0.0f);
            desired_target = a_pos + glm::vec3(0.0f, 1.1f, 0.0f);
            desired_fov = 42.0f;
            roll_deg = asset.narrative_matrix.illogicality_index * 11.0f;
        } else {
            glm::vec3 victor_pos = (focal_role_ == "antagonist" && antag_alive) ? a_pos : p_pos;
            glm::vec3 victor_fwd = (focal_role_ == "antagonist") ? -forward : forward;
            desired_pos = victor_pos + victor_fwd * 3.4f + right * 0.9f + glm::vec3(0.0f, 0.85f, 0.0f);
            desired_target = victor_pos + glm::vec3(0.0f, 1.25f, 0.0f);
            desired_fov = 38.0f;
            roll_deg = (focal_role_ == "antagonist") ? -4.5f : 0.0f;
        }

        bool hard_cut = (current_shot_ != prev_shot_);
        prev_shot_ = current_shot_;

        float blend = hard_cut ? 1.0f : std::clamp(dt * 4.5f, 0.0f, 1.0f);
        cam_pos_ = glm::mix(cam_pos_, desired_pos, blend);
        look_target_ = glm::mix(look_target_, desired_target, blend);
        cam_fov_ = glm::mix(cam_fov_, desired_fov, blend);
        cam_roll_deg_ = roll_deg;

        if (cam_ent != entt::null) {
            auto& cam_tx = reg.get<BGE::TransformComponent>(cam_ent);
            cam_tx.Position = cam_pos_;
            glm::vec3 to_look = look_target_ - cam_pos_;
            if (glm::length(to_look) > 0.001f) {
                glm::vec3 dir = glm::normalize(to_look);
                float yaw = glm::degrees(std::atan2(dir.x, dir.z));
                float pitch = glm::degrees(std::asin(std::clamp(-dir.y, -1.0f, 1.0f)));
                cam_tx.Rotation = glm::vec3(pitch, yaw, cam_roll_deg_);
            }
        }
    }

private:
    bool enabled_ = true;
    std::string last_arch_sig_;
    float elapsed_sec_ = 0.0f;
    std::string focal_role_ = "protagonist";
    DirectorShotMode current_shot_ = DirectorShotMode::Act1_WideEstablishing;
    DirectorShotMode prev_shot_ = DirectorShotMode::Disabled;

    glm::vec3 cam_pos_{0.0f, 4.0f, 12.0f};
    glm::vec3 look_target_{0.0f, 1.0f, 0.0f};
    float cam_fov_ = 55.0f;
    float cam_roll_deg_ = 0.0f;
};

} // namespace bge::cinema
