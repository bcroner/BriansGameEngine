#pragma once
#include "../ECS/Scene.hpp"
#include "../ECS/Components.hpp"
#include "../Renderer/ViewportRenderer.hpp"
#include <imgui.h>
#include <ImGuizmo.h>
#include <glm/glm.hpp>
#include <cmath>

namespace BGE {

inline bool ProjectWorldToScreen(
    const glm::vec3& worldPos,
    const glm::mat4& viewProj,
    const ImVec2& vpPos,
    const ImVec2& vpSize,
    ImVec2& outScreen
) {
    glm::vec4 clip = viewProj * glm::vec4(worldPos, 1.0f);
    if (clip.w <= 0.0001f) return false;
    glm::vec3 ndc = glm::vec3(clip) / clip.w;
    if (ndc.z < -1.0f || ndc.z > 1.0f) return false;
    outScreen.x = vpPos.x + (ndc.x * 0.5f + 0.5f) * vpSize.x;
    outScreen.y = vpPos.y + (1.0f - (ndc.y * 0.5f + 0.5f)) * vpSize.y;
    return true;
}

inline void RenderViewportOverlays(
    Scene& scene,
    ViewportRenderer& renderer,
    entt::entity selectedEntity,
    bool showSkeletonGizmo,
    bool clickToMoveMode,
    bool viewportHovered,
    const ImVec2& vpPos,
    const ImVec2& vpSize
) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    glm::mat4 view = renderer.GetViewMatrix();
    glm::mat4 proj = renderer.GetProjectionMatrix();
    glm::mat4 viewProj = proj * view;

    if (clickToMoveMode && viewportHovered &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGuizmo::IsOver() && !ImGuizmo::IsUsing()) {
        ImVec2 mp = ImGui::GetMousePos();
        float nx = ((mp.x - vpPos.x) / vpSize.x) * 2.0f - 1.0f;
        float ny = 1.0f - ((mp.y - vpPos.y) / vpSize.y) * 2.0f;
        glm::mat4 invVP = glm::inverse(viewProj);
        glm::vec4 nearW = invVP * glm::vec4(nx, ny, -1.0f, 1.0f);
        nearW /= nearW.w;
        glm::vec4 farW = invVP * glm::vec4(nx, ny, 1.0f, 1.0f);
        farW /= farW.w;
        glm::vec3 rd = glm::normalize(glm::vec3(farW - nearW));
        if (std::abs(rd.y) > 0.001f) {
            float tHit = (0.5f - nearW.y) / rd.y;
            if (tHit > 0.0f) {
                glm::vec3 hitPos = glm::vec3(nearW) + rd * tHit;
                std::lock_guard<std::mutex> lock(scene.Mutex());
                auto& reg = scene.Registry();
                if (selectedEntity != entt::null && reg.valid(selectedEntity) && reg.all_of<NavAgentComponent>(selectedEntity)) {
                    auto& nav = reg.get<NavAgentComponent>(selectedEntity);
                    nav.AutoPatrol = false;
                    nav.Target = {hitPos.x, 0.5f, hitPos.z};
                } else {
                    auto navView = reg.view<NavAgentComponent>();
                    for (auto e : navView) {
                        auto& nav = navView.get<NavAgentComponent>(e);
                        nav.AutoPatrol = false;
                        nav.Target = {hitPos.x, 0.5f, hitPos.z};
                    }
                }
            }
        }
    }

    std::lock_guard<std::mutex> lock(scene.Mutex());
    auto& reg = scene.Registry();

    auto navView = reg.view<TransformComponent, NavAgentComponent>();
    for (auto e : navView) {
        const auto& tc = navView.get<TransformComponent>(e);
        const auto& nav = navView.get<NavAgentComponent>(e);
        ImVec2 pStart, pGoal;
        if (ProjectWorldToScreen(tc.Position, viewProj, vpPos, vpSize, pStart) &&
            ProjectWorldToScreen(nav.Target, viewProj, vpPos, vpSize, pGoal)) {
            drawList->AddLine(pStart, pGoal, IM_COL32(80, 240, 140, 190), 2.0f);
            drawList->AddCircle(pGoal, 9.0f, IM_COL32(80, 255, 150, 240), 20, 2.5f);
            drawList->AddCircleFilled(pGoal, 3.5f, IM_COL32(120, 255, 170, 255));
        }
    }

    if (showSkeletonGizmo && selectedEntity != entt::null && reg.valid(selectedEntity) &&
        reg.all_of<TransformComponent>(selectedEntity)) {
        const SkeletonData* skel = renderer.GetEntitySkeleton(static_cast<uint32_t>(selectedEntity));
        if (skel != nullptr && !skel->JointNodes.empty()) {
            const auto& tc = reg.get<TransformComponent>(selectedEntity);
            glm::mat4 modelMat = tc.GetTransform();

            float curTime = 0.0f, prevTime = 0.0f, blendAlpha = 1.0f;
            int clipIdx = 0, prevClipIdx = -1;
            if (reg.all_of<AnimatorComponent>(selectedEntity)) {
                const auto& an = reg.get<AnimatorComponent>(selectedEntity);
                curTime = an.CurrentTime;
                prevTime = an.PreviousTime;
                clipIdx = an.ClipIndex;
                prevClipIdx = an.PreviousClipIndex;
                blendAlpha = (an.BlendDuration > 0.0001f) ? (an.BlendElapsed / an.BlendDuration) : 1.0f;
            }

            auto localJoints = skel->EvaluateBoneGlobalPositions(curTime, clipIdx, prevClipIdx, prevTime, blendAlpha);
            std::vector<ImVec2> screenJoints(localJoints.size());
            std::vector<bool> visibleJoints(localJoints.size(), false);

            for (size_t i = 0; i < localJoints.size(); ++i) {
                glm::vec3 worldJoint = glm::vec3(modelMat * glm::vec4(localJoints[i], 1.0f));
                visibleJoints[i] = ProjectWorldToScreen(worldJoint, viewProj, vpPos, vpSize, screenJoints[i]);
            }

            for (size_t i = 0; i < localJoints.size(); ++i) {
                int pIdx = skel->ParentJoints[i];
                if (pIdx >= 0 && pIdx < static_cast<int>(localJoints.size()) &&
                    visibleJoints[i] && visibleJoints[pIdx]) {
                    drawList->AddLine(screenJoints[pIdx], screenJoints[i], IM_COL32(60, 220, 255, 235), 2.5f);
                }
            }
            for (size_t i = 0; i < localJoints.size(); ++i) {
                if (visibleJoints[i]) {
                    drawList->AddCircleFilled(screenJoints[i], 4.5f, IM_COL32(255, 165, 40, 255));
                    drawList->AddCircle(screenJoints[i], 6.0f, IM_COL32(255, 255, 255, 210), 12, 1.5f);
                }
            }
        }
    }
}

} // namespace BGE
