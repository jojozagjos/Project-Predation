#include "Game/PredationGame.h"
#include "Game/OverlayLayer.h"
#include "Game/PredationGameShared.h"

#include "Engine/Render/DepthConvention.h"
#include "Game/Creature/CreatureTuning.h"

#include "Engine/Core/BuildInfo.h"
#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Debug/DebugCategories.h"
#include "Engine/Assets/GltfImport.h"
#include "Engine/Debug/ImGuiLayer.h"
#include "Engine/Render/DebugDraw.h"
#include "Engine/Render/Primitives.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/World/TestMap.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/Surfaces.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Platform/Window.h"
#include "Engine/Audio/SoundDesign.h"

#include <SDL3/SDL_events.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/quaternion.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdlib>
#include <limits>
#include <string>

// What is drawn over the game

namespace pred
{
void PredationGame::DrawDebugOverlays()
{
    DebugDraw& draw = m_app->GetDebugDraw();
    DrawCinematicPaths(draw);

    if (m_editor.IsOpen())
    {
        m_editor.DrawOverlays(draw);
        return;
    }

    DrawCreatureOverlays(draw);

    for (const Tracer& tracer : m_tracers)
    {
        const glm::vec3 travel = tracer.to - tracer.from;
        const float distance = glm::length(travel);
        if (distance < 1e-3f)
        {
            continue;
        }
        if (tracer.age * kTracerSpeed >= distance && tracer.hit && tracer.surface && !tracer.marked)
        {
            // Arrived
            const_cast<Tracer&>(tracer).marked = true;
            // Where the round struck is taken from the body it struck
            glm::vec3 at = tracer.to;
            glm::vec3 facing = tracer.normal;
            const PhysicsWorld& physics = m_app->GetPhysics();
            if (tracer.anchored && physics.IsValid(tracer.body))
            {
                const Transform body = physics.GetTransform(tracer.body);
                at = body.position + body.rotation * tracer.localTo;
                facing = body.rotation * tracer.localNormal;
            }
            PlaceBulletHole(at, facing, tracer.body);
        }
    }

    if (DebugCategories::IsEnabled(DebugCategory::Combat))
    {
        for (const Tracer& tracer : m_tracers)
        {
            draw.Line(tracer.origin, tracer.to, Color::kMagenta);
            draw.Line(tracer.from, tracer.to, tracer.hit ? Color::kYellow : Color::kGrey);
            if (tracer.hit)
            {
                draw.Sphere(tracer.to, 0.045f, Color::kRed, 8);
            }
        }
    }

    // The sockets on the weapon as it is actually held
    if (m_screen == Screen::Editor && m_benchSockets && m_editorBodyBuilt && m_editorBody.HasWeapon())
    {
        const glm::quat hold = m_editorBody.WeaponRotation();
        const glm::vec3 origin = m_editorBody.WeaponOrigin();
        const auto mark = [&](const glm::vec3& socket, BoneIndex bone, uint32_t colour)
        {
            const glm::vec3 world = origin + hold * socket;
            draw.Sphere(world, 0.018f, colour, 8);
            draw.Line(world, m_editorBody.GetPose().GlobalPosition(bone), colour);
        };
        mark(m_editorBody.Weapon().triggerGrip, m_editorBody.Rig().hand[1], Color::kGreen);
        mark(m_editorBody.Weapon().supportGrip, m_editorBody.Rig().hand[0], Color::kCyan);
        draw.Sphere(origin + hold * m_editorBody.Weapon().muzzle, 0.014f, Color::kYellow, 8);
        draw.Axes(glm::translate(glm::mat4(1.0f), origin) * glm::mat4_cast(hold), 0.12f);
    }

    if (cv_showGrid.Get())
    {
        draw.Grid(24.0f, 1.0f, 0.02f);
        draw.Axes(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.02f, 0.0f)), 1.5f);
    }

    if (DebugCategories::IsEnabled(DebugCategory::Physics))
    {
        m_app->GetPhysics().DebugDraw(draw);
    }

    if (DebugCategories::IsEnabled(DebugCategory::Player) && m_cameraMode != CameraMode::FirstPerson)
    {
        // Only worth drawing the capsule when it is not wrapped around the camera
        m_player.DebugDraw(draw);
    }

    if (DebugCategories::IsEnabled(DebugCategory::Animation))
    {
        m_body.DebugDraw(draw);
    }

    if (DebugCategories::IsEnabled(DebugCategory::Rendering))
    {
        const MeshLibrary& meshes = m_app->GetMeshes();
        m_scene.ForEachMeshRenderer(
            [&](Entity, const Transform& transform, const MeshRenderer& renderer)
            {
                const Mesh* mesh = meshes.Get(renderer.mesh);
                if (mesh == nullptr || !mesh->bounds.IsValid())
                {
                    return;
                }
                // Drawn in the entity's own frame
                const glm::mat4 model =
                    transform.Matrix() * glm::translate(glm::mat4(1.0f), mesh->bounds.Center());
                draw.BoxOriented(model, mesh->bounds.HalfExtents(), Color::kCyan);
            });
    }
}

void PredationGame::DrawPlayerPanel()
{
    PlayerConfig& config = m_player.Config();
    const PlayerState& state = m_player.State();
    const PlayerController::Debug& diagnostics = m_player.Diagnostics();

    ImGui::Text("Stance %-9s %s", PlayerStanceName(state.stance),
                state.stanceBlocked ? "(blocked overhead)" : "");
    ImGui::Text("Speed %5.2f / %5.2f m/s   %s", diagnostics.horizontalSpeed, diagnostics.targetSpeed,
                state.grounded ? "grounded" : (state.onSteepSlope ? "on steep slope" : "airborne"));
    ImGui::Text("Position %.2f %.2f %.2f", state.position.x, state.position.y, state.position.z);
    ImGui::Text("Vertical %6.2f m/s   slope %4.1f deg   step %+.3f m", state.velocity.y,
                diagnostics.slopeAngleDegrees, diagnostics.lastStepUp);
    ImGui::Text("Health %.0f %s", state.health, state.alive ? "" : "(dead)");
    if (state.landingImpactSpeed > 0.0f)
    {
        ImGui::Text("Last landing impact %.1f m/s", state.landingImpactSpeed);
    }

    ImGui::Separator();
    if (ImGui::Button("Save to player.json"))
    {
        config.SaveToFile(PlayerConfigPath());
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload"))
    {
        ReloadPlayerConfig();
    }
    ImGui::PushItemWidth(-ImGui::GetFontSize() * 10.0f);

    bool capsuleChanged = false;

    if (ImGui::CollapsingHeader("Speeds", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::SliderFloat("Move", &config.moveSpeed, 0.5f, 10.0f, "%.2f m/s");
        ImGui::SliderFloat("Sprint", &config.sprintSpeed, 0.5f, 14.0f, "%.2f m/s");
        ImGui::SliderFloat("Slow walk", &config.walkSpeed, 0.2f, 6.0f, "%.2f m/s");
        ImGui::SliderFloat("Crouch", &config.crouchSpeed, 0.2f, 6.0f, "%.2f m/s");
        ImGui::SliderFloat("Prone", &config.proneSpeed, 0.1f, 3.0f, "%.2f m/s");
        ImGui::SliderFloat("Backward scale", &config.backwardScale, 0.3f, 1.0f, "%.2f");
        ImGui::SliderFloat("Strafe scale", &config.strafeScale, 0.3f, 1.0f, "%.2f");
    }

    if (ImGui::CollapsingHeader("Swimming"))
    {
        ImGui::SliderFloat("Swim", &config.swimSpeed, 0.3f, 5.0f, "%.2f m/s");
        ImGui::SliderFloat("Swim pushed", &config.swimSprintSpeed, 0.3f, 6.0f, "%.2f m/s");
        ImGui::SliderFloat("Up and down", &config.swimVerticalSpeed, 0.2f, 4.0f, "%.2f m/s");
        ImGui::SliderFloat("Swim deeper than", &config.swimDepth, 0.6f, 2.5f, "%.2f m");
        ImGui::SliderFloat("Eye over surface", &config.swimEyeAbove, 0.0f, 0.8f, "%.2f m");
        ImGui::SliderFloat("Swimming eye", &config.swimEyeHeight, 0.2f, 1.2f, "%.2f m");
    }

    if (ImGui::CollapsingHeader("Acceleration", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::SliderFloat("Ground accel", &config.groundAcceleration, 5.0f, 200.0f, "%.0f m/s2");
        ImGui::SliderFloat("Ground decel", &config.groundDeceleration, 5.0f, 200.0f, "%.0f m/s2");
        ImGui::SliderFloat("Air accel", &config.airAcceleration, 0.0f, 60.0f, "%.1f m/s2");
    }

    if (ImGui::CollapsingHeader("Jump and gravity", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::SliderFloat("Jump height", &config.jumpHeight, 0.1f, 2.5f, "%.2f m");
        ImGui::SliderFloat("Gravity scale", &config.gravityScale, 0.5f, 4.0f, "%.2f");
        ImGui::SliderFloat("Fall gravity scale", &config.fallGravityScale, 0.5f, 5.0f, "%.2f");
        ImGui::SliderFloat("Coyote time", &config.coyoteTime, 0.0f, 0.4f, "%.3f s");
        ImGui::SliderFloat("Jump buffer", &config.jumpBufferTime, 0.0f, 0.4f, "%.3f s");
    }

    if (ImGui::CollapsingHeader("Capsule"))
    {
        capsuleChanged |= ImGui::SliderFloat("Stand height", &config.standHeight, 1.0f, 2.4f, "%.2f m");
        capsuleChanged |= ImGui::SliderFloat("Crouch height", &config.crouchHeight, 0.6f, 1.6f, "%.2f m");
        capsuleChanged |= ImGui::SliderFloat("Prone height", &config.proneHeight, 0.3f, 1.0f, "%.2f m");
        capsuleChanged |= ImGui::SliderFloat("Radius", &config.radius, 0.15f, 0.6f, "%.2f m");
        ImGui::SliderFloat("Step up", &config.stepHeight, 0.05f, 0.8f, "%.2f m");
        ImGui::SliderFloat("Max slope", &config.maxSlopeAngle, 20.0f, 70.0f, "%.0f deg");
        ImGui::TextUnformatted("Step up and slope apply on respawn.");
    }

    if (ImGui::CollapsingHeader("Camera feel", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::SliderFloat("Stand eye", &config.standEyeHeight, 1.0f, 2.0f, "%.2f m");
        ImGui::SliderFloat("Crouch eye", &config.crouchEyeHeight, 0.5f, 1.5f, "%.2f m");
        ImGui::SliderFloat("Prone eye", &config.proneEyeHeight, 0.1f, 1.0f, "%.2f m");
        ImGui::SliderFloat("Eye transition", &config.eyeTransitionSpeed, 1.0f, 30.0f, "%.1f");
        ImGui::SliderFloat("Step smoothing", &config.stepSmoothSpeed, 1.0f, 40.0f, "%.1f");
        ImGui::SliderFloat("Landing dip", &config.landingDipPerSpeed, 0.0f, 0.05f, "%.4f m per m/s");
        ImGui::SliderFloat("Landing dip max", &config.landingDipMax, 0.0f, 0.6f, "%.2f m");
        ImGui::SliderFloat("Landing recovery", &config.landingRecoverSpeed, 1.0f, 25.0f, "%.1f");
        ImGui::SliderFloat("Footfall dip", &config.bobAmount, 0.0f, 0.16f, "%.3f m");
        ImGui::SliderFloat("Walk lower", &config.bobWalkLower, 0.0f, 0.16f, "%.3f m");
        ImGui::SliderFloat("Dip at speed", &config.bobSprintScale, 1.0f, 3.0f, "%.2f x");
        ImGui::SliderFloat("Max pitch", &config.maxPitchDegrees, 45.0f, 89.9f, "%.1f deg");
    }

    if (ImGui::CollapsingHeader("Fall damage"))
    {
        ImGui::Checkbox("Enabled", &config.fallDamageEnabled);
        ImGui::SliderFloat("Free below", &config.fallDamageMinSpeed, 1.0f, 25.0f, "%.1f m/s");
        ImGui::SliderFloat("Lethal at", &config.fallDamageLethalSpeed, 5.0f, 60.0f, "%.1f m/s");
    }

    if (ImGui::CollapsingHeader("Body and gait", ImGuiTreeNodeFlags_DefaultOpen))
    {
        PlayerBody::Config& body = m_body.Tuning();
        bool visible = body.visible;
        if (ImGui::Checkbox("Show body", &visible))
        {
            body.visible = visible;
            m_body.RefreshVisible(m_scene);
        }
        ImGui::SliderFloat("Stride base", &config.strideLengthBase, 0.4f, 2.0f, "%.2f m");
        ImGui::SliderFloat("Stride per m/s", &config.strideLengthPerSpeed, 0.0f, 0.6f, "%.3f m");
        ImGui::SliderFloat("Stance walk", &config.stanceFractionWalk, 0.4f, 0.85f, "%.2f");
        ImGui::SliderFloat("Stance run", &config.stanceFractionRun, 0.3f, 0.7f, "%.2f");
        ImGui::SliderFloat("Foot lift", &body.stepHeight, 0.0f, 0.4f, "%.3f m");
        ImGui::SliderFloat("Step reach", &body.stepReachMargin, 0.7f, 0.99f, "%.2f");
        ImGui::SliderFloat("Hip sway", &body.hipSwayAmount, 0.0f, 0.12f, "%.3f m");
        ImGui::SliderFloat("Hip bob", &body.hipBobAmount, 0.0f, 0.12f, "%.3f m");
        ImGui::SliderFloat("Lean per m/s", &body.leanPerSpeed, 0.0f, 6.0f, "%.2f deg");
        ImGui::SliderFloat("Max lean", &body.maxLean, 0.0f, 40.0f, "%.0f deg");
        ImGui::SliderFloat("Arm swing", &body.armSwingDegrees, 0.0f, 60.0f, "%.0f deg");
        ImGui::SliderFloat("Foot smoothing", &body.footPlantSmoothing, 2.0f, 60.0f, "%.0f");
        ImGui::TextUnformatted("Its skeleton: Animation, in the Show tab.");
    }

    ImGui::PopItemWidth();

    if (capsuleChanged)
    {
        m_player.ApplyConfigToCharacter();
    }
}

void PredationGame::DrawHud()
{
    // At the suit locker, only its own screen
    if (m_suitLockerOpen)
    {
        DrawSuitLockerPanel();
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 centre{viewport->Pos.x + viewport->Size.x * 0.5f,
                        viewport->Pos.y + viewport->Size.y * 0.5f};
    constexpr ImGuiWindowFlags kHudFlags = ImGuiWindowFlags_NoDecoration |
                                           ImGuiWindowFlags_AlwaysAutoResize |
                                           ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground;

    // Reticle
    ImDrawList* draw = ImGui::GetBackgroundDrawList();

    // The microphone, top left, whenever voice could be sending
    if (cv_micMeter.Get() && m_screen == Screen::Playing && (m_sessionMode != SessionMode::Offline || ListenedToAlone()))
    {
        const bool open = m_microphone.Running();
        const float level = std::clamp(m_voiceLevel, 0.0f, 1.0f);

        const bool openMic = cv_voiceOpenMic.Get() || ListenedToAlone();
        const bool talks = open && m_voiceSending;
        const float opacity = talks ? 0.95f : open ? 0.55f : 0.35f;
        const ImU32 plain = ImGui::GetColorU32(ImVec4(0.86f, 0.88f, 0.9f, opacity));
        const ImU32 lit = ImGui::GetColorU32(talks ? ImVec4(0.93f, 0.61f, 0.25f, 0.95f) : ImVec4(0.86f, 0.88f, 0.9f, 0.6f));
        const ImU32 dark = ImGui::GetColorU32(ImVec4(0.86f, 0.88f, 0.9f, 0.14f));
        // A microphone
        const float x = std::floor(viewport->Pos.x + 25.0f);
        const float y = std::floor(viewport->Pos.y + 15.0f);
        draw->AddRectFilled({x - 2.5f, y}, {x + 2.5f, y + 8.0f}, plain, 2.5f);
        draw->PathArcTo({x, y + 5.0f}, 5.0f, 0.0f, 3.14159f, 10);
        draw->PathStroke(plain, 0, 1.2f);
        draw->AddLine({x, y + 10.0f}, {x, y + 13.0f}, plain, 1.2f);
        draw->AddLine({x - 3.0f, y + 13.0f}, {x + 3.0f, y + 13.0f}, plain, 1.2f);
        if (!open)
        {
            draw->AddLine({x - 7.0f, y + 13.0f}, {x + 7.0f, y - 1.0f}, plain, 1.2f);
        }
        // How loud, in ticks as the health is, taller where it starts to be sent
        constexpr int kTicks = 14;
        const float heard = open ? level : 0.0f;
        const int from = openMic ? static_cast<int>(std::ceil(std::clamp(cv_voiceThreshold.Get(), 0.0f, 1.0f) * kTicks)) : -1;
        for (int i = 0; i < kTicks; ++i)
        {
            const float left = x + 13.0f + 5.0f * static_cast<float>(i);
            const float tall = i == from ? 5.5f : 3.5f;
            const float middle = y + 6.5f;
            draw->AddRectFilled({left, middle - tall}, {left + 3.0f, middle + tall}, heard * kTicks > static_cast<float>(i) + 0.25f ? lit : dark);
        }
        const std::string what = !cv_voiceEnabled.Get() ? std::string("voice off")
                                 : !open                ? (openMic ? std::string("no microphone") : KeyFor(m_app->GetInput(), "voice"))
                                                        : std::string();
        if (!what.empty())
        {
            draw->AddText({x + 13.0f + 5.0f * kTicks + 6.0f, y + 6.5f - ImGui::GetTextLineHeight() * 0.5f}, plain, what.c_str());
        }
    }

    // The version, bottom left, quietly
    {
        const char* version = BuildInfo::Label();
        const ImVec2 size = ImGui::CalcTextSize(version);
        draw->AddText({viewport->Pos.x + 10.0f, viewport->Pos.y + viewport->Size.y - size.y - 8.0f},
                      IM_COL32(180, 190, 200, 90), version);
    }
    // Held by a creature
    if (m_screen == Screen::Playing && m_player.State().alive)
    {
        bool held = false;
        float struggle = -1.0f;
        if (IsAuthority())
        {
            if (const auto grip = m_grips.find(LocalPlayerId()); grip != m_grips.end())
            {
                held = true;
                struggle = grip->second.struggle;
            }
            else if (m_giantHeld == static_cast<int>(LocalPlayerId()))
            {
                held = true;
                struggle = m_giantStruggle;
            }
        }
        else if (m_sessionMode == SessionMode::Client)
        {
            held = m_client.HeldByHost();
            struggle = held ? m_client.StruggleFromHost() : -1.0f;
        }
        if (held)
        {
            const float t = static_cast<float>(m_time);
            const ImVec2 middle{centre.x, viewport->Pos.y + viewport->Size.y * 0.74f};
            {
                // Struggling
                const float progress = std::clamp(struggle, 0.0f, 1.0f);
                const float jolt = m_struggleKick;
                const ImVec2 at{middle.x + m_struggleSide * jolt * 10.0f, middle.y - jolt * 6.0f};
                const float radius = 44.0f + 6.0f * jolt;
                const float beat = 0.5f + 0.5f * std::sin(t * 9.0f);
                draw->AddCircleFilled(at, radius + 10.0f, IM_COL32(10, 4, 4, 170), 48);
                draw->AddCircle(at, radius, IM_COL32(90, 30, 28, 220), 48, 7.0f);
                if (progress > 0.001f)
                {
                    draw->PathArcTo(at, radius, -glm::half_pi<float>(), -glm::half_pi<float>() + glm::two_pi<float>() * progress, 48);
                    const int green = static_cast<int>(120 + 120 * progress);
                    draw->PathStroke(IM_COL32(255, green, static_cast<int>(80 * progress), 255), 0, 7.0f);
                }
                const std::string key = KeyFor(m_app->GetInput(), "jump");
                const float keyScale = 1.8f + 0.25f * jolt + 0.1f * beat;
                const ImVec2 keySize = ImGui::CalcTextSize(key.c_str());
                draw->AddText(ImGui::GetFont(), ImGui::GetFontSize() * keyScale,
                              {at.x - keySize.x * keyScale * 0.5f, at.y - keySize.y * keyScale * 0.5f},
                              IM_COL32(255, 235, 225, 255), key.c_str());
                const char* line = "BREAK FREE";
                const ImVec2 lineSize = ImGui::CalcTextSize(line);
                draw->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 1.3f, {middle.x - lineSize.x * 0.65f, at.y - radius - 42.0f},
                              IM_COL32(235, 80, 70, static_cast<int>(180 + 75 * beat)), line);
            }
        }
    }

    DrawScope();
    // Looking down the sights, the sights are the reticle
    const float sighted = m_cameraMode == CameraMode::FirstPerson && EquippedWeapon() != nullptr ? glm::smoothstep(0.4f, 0.85f, m_weapon.aim) : 0.0f;
    const ImU32 reticleColor = IM_COL32(230, 230, 235, static_cast<int>(150.0f * (1.0f - sighted)));
    float gap = 2.0f;
    if (const WeaponDefinition* weapon = EquippedWeapon())
    {
        // Half the vertical field of view maps to half the screen height
        const float halfFov = glm::radians(cv_fov.Get()) * 0.5f;
        const float aspect = viewport->Size.x / std::max(viewport->Size.y, 1.0f);
        const float verticalHalfFov = std::atan(std::tan(halfFov) / std::max(aspect, 0.01f));
        const float spread = glm::radians(WeaponSim::CurrentSpread(*weapon, m_weapon));
        gap = 2.0f + std::tan(spread) / std::max(std::tan(verticalHalfFov), 1e-3f) * viewport->Size.y * 0.5f;
        gap = std::min(gap, viewport->Size.y * 0.25f);
    }
    const float tick = 5.0f;
    // Dead, there is nothing in anybody's hands to aim
    if (cv_crosshair.Get() && Hands() && m_cameraMode != CameraMode::Fly && !DeviceOpen() && ScopeView() <= 0.0f && sighted < 1.0f)
    {
        draw->AddLine({centre.x - gap - tick, centre.y}, {centre.x - gap, centre.y}, reticleColor, 1.5f);
        draw->AddLine({centre.x + gap, centre.y}, {centre.x + gap + tick, centre.y}, reticleColor, 1.5f);
        draw->AddLine({centre.x, centre.y - gap - tick}, {centre.x, centre.y - gap}, reticleColor, 1.5f);
        draw->AddLine({centre.x, centre.y + gap}, {centre.x, centre.y + gap + tick}, reticleColor, 1.5f);
    }
    if (cv_showFps.Get())
    {
        // Averaged, so it can be read
        const float ms = FrameStats::Instance().AverageFrameMs();
        char fps[32];
        std::snprintf(fps, sizeof(fps), "%.0f fps", ms > 0.0f ? 1000.0f / ms : 0.0f);
        const ImVec2 size = ImGui::CalcTextSize(fps);
        draw->AddText({viewport->Pos.x + viewport->Size.x - size.x - 12.0f, viewport->Pos.y + 10.0f},
                      IM_COL32(220, 220, 225, 170), fps);
    }
    // Interaction prompt, just below the reticle
    const InteractionSystem::Focus& focus = m_interactions.CurrentFocus();
    // Nothing in the middle of the view from inside a locker
    const std::string prompt = m_hidingSpot >= 0 || LockerOpen() || m_mapOpen || m_inventoryOpen || m_paused || m_settingsOpen || CinematicFilmed() || DeviceOpen()
                                   ? std::string()
                                   : focus.prompt;
    if (!prompt.empty())
    {
        // Marking the thing itself
        ImVec2 at{centre.x, centre.y};
        if (m_hidingSpot < 0)
        {
            const Interactable* target = m_interactions.Find(focus.entity);
            const Transform* where = m_scene.GetTransform(focus.entity);
            if (target != nullptr && where != nullptr)
            {
                const glm::vec4 clip = m_viewProjection * glm::vec4(m_interactions.FocusPoint(m_scene, *target), 1.0f);
                if (clip.w > 0.05f)
                {
                    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
                    const ImVec2 screen{viewport->Pos.x + (ndc.x * 0.5f + 0.5f) * viewport->Size.x,
                                        viewport->Pos.y + (0.5f - ndc.y * 0.5f) * viewport->Size.y};
                    const float margin = 80.0f;
                    if (screen.x > viewport->Pos.x + margin && screen.x < viewport->Pos.x + viewport->Size.x - margin &&
                        screen.y > viewport->Pos.y + margin && screen.y < viewport->Pos.y + viewport->Size.y - margin)
                    {
                        at = screen;
                    }
                }
            }
        }
        // The thing itself marked
        const bool swipe = m_hidingSpot < 0 && focus.kind == InteractionKind::Door && m_heldItem != kInvalidItem &&
                           m_heldItem == m_items.IdOf("keycard") && m_world.GetDoor(focus.payload) != nullptr &&
                           m_world.GetDoor(focus.payload)->locked;
        const std::string key = KeyFor(m_app->GetInput(), swipe ? "fire" : "interact");
        const Interactable* target = m_interactions.Find(focus.entity);
        std::string verb = target != nullptr && !target->verb.empty() ? target->verb : prompt;
        std::string name = target != nullptr && !target->verb.empty() ? target->name : std::string();
        if (focus.kind == InteractionKind::AmmoCrate)
        {
            std::tie(verb, name) = AmmunitionPrompt(focus.payload);
        }
        if (swipe)
        {
            verb = "Swipe keycard";
            name = "door";
        }
        if (!(m_promptEntity == focus.entity))
        {
            m_promptEntity = focus.entity;
            m_promptShown = 0.0f;
        }
        m_promptShown = std::min(m_promptShown + ImGui::GetIO().DeltaTime / 0.12f, 1.0f);
        const float alpha = m_promptShown * m_promptShown * (3.0f - 2.0f * m_promptShown);
        const auto fade = [alpha](int r, int g, int b, int a) { return IM_COL32(r, g, b, static_cast<int>(static_cast<float>(a) * alpha)); };
        ImFont* font = ImGui::GetFont();
        const float fontSize = ImGui::GetFontSize() * 1.2f;
        const float nameSize = ImGui::GetFontSize() * 1.0f;
        const ImVec2 keySize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, key.c_str());
        const ImVec2 verbSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, verb.c_str());
        const ImVec2 nameText = font->CalcTextSizeA(nameSize, FLT_MAX, 0.0f, name.c_str());
        const OverlayLayer layer("##prompt");
        ImDrawList* list = layer.Draw();
        // The brackets, a little in as it eases in
        const float ring = 16.0f + 6.0f * (1.0f - alpha);
        const float arm = 6.0f;
        const ImU32 bracket = fade(255, 184, 84, 230);
        for (const ImVec2 sign : {ImVec2{-1.0f, -1.0f}, ImVec2{1.0f, -1.0f}, ImVec2{-1.0f, 1.0f}, ImVec2{1.0f, 1.0f}})
        {
            const ImVec2 c{at.x + sign.x * ring, at.y + sign.y * ring};
            list->AddLine(c, {c.x - sign.x * arm, c.y}, bracket, 2.0f);
            list->AddLine(c, {c.x, c.y - sign.y * arm}, bracket, 2.0f);
        }
        // The label: its key cap, the verb, the name
        const float capH = std::max(keySize.y, verbSize.y) + 8.0f;
        const float capW = std::max(keySize.x + 14.0f, capH);
        const float space = 8.0f;
        const float width = capW + space + verbSize.x + (name.empty() ? 0.0f : space + nameText.x) + 16.0f;
        const bool left = at.x + ring + 14.0f + width > viewport->Pos.x + viewport->Size.x - 24.0f;
        const float x0 = left ? at.x - ring - 14.0f - width : at.x + ring + 14.0f;
        const float y0 = at.y - capH * 0.5f;
        // Its backing
        const ImU32 dark = fade(6, 8, 11, 215);
        const ImU32 clear = fade(6, 8, 11, 0);
        constexpr float kTail = 28.0f;
        const float solidFrom = left ? x0 - 6.0f + kTail : x0 - 6.0f;
        const float solidTo = left ? x0 + width + 6.0f : x0 + width + 6.0f - kTail;
        list->AddRectFilled({solidFrom, y0 - 4.0f}, {solidTo, y0 + capH + 4.0f}, dark, left ? 0.0f : 5.0f, left ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersLeft);
        if (left)
        {
            list->AddRectFilledMultiColor({x0 - 6.0f, y0 - 4.0f}, {solidFrom, y0 + capH + 4.0f}, clear, dark, dark, clear);
        }
        else
        {
            list->AddRectFilledMultiColor({solidTo, y0 - 4.0f}, {x0 + width + 6.0f, y0 + capH + 4.0f}, dark, clear, clear, dark);
        }
        const float cx = left ? x0 + width - capW : x0;
        list->AddRectFilled({cx, y0}, {cx + capW, y0 + capH}, fade(16, 18, 22, 235), 4.0f);
        list->AddRect({cx, y0}, {cx + capW, y0 + capH}, fade(255, 184, 84, 235), 4.0f, 0, 1.5f);
        list->AddText(font, fontSize, {cx + (capW - keySize.x) * 0.5f, y0 + (capH - keySize.y) * 0.5f}, fade(255, 196, 110, 255), key.c_str());
        float tx = left ? cx - space - verbSize.x : cx + capW + space;
        if (left && !name.empty())
        {
            tx -= space + nameText.x;
        }
        // Outlined, so it holds against anything behind it
        const float ty = y0 + (capH - verbSize.y) * 0.5f;
        for (const ImVec2 off : {ImVec2{1.0f, 1.0f}, ImVec2{-1.0f, 1.0f}, ImVec2{1.0f, -1.0f}, ImVec2{-1.0f, -1.0f}})
        {
            list->AddText(font, fontSize, {tx + off.x, ty + off.y}, fade(0, 0, 0, 200), verb.c_str());
        }
        list->AddText(font, fontSize, {tx, ty}, fade(248, 248, 250, 255), verb.c_str());
        if (!name.empty())
        {
            const float nx = tx + verbSize.x + space;
            list->AddText(font, nameSize, {nx + 1.0f, y0 + (capH - nameText.y) * 0.5f + 2.0f}, fade(0, 0, 0, 150), name.c_str());
            list->AddText(font, nameSize, {nx, y0 + (capH - nameText.y) * 0.5f + 1.0f}, fade(170, 178, 190, 255), name.c_str());
        }
    }
    else
    {
        m_promptEntity = Entity{};
    }

    // The belt (PredationGameSuitHud.cpp)
    const bool showHands = m_player.State().alive;
    if (showHands)
    {
        DrawBelt();
    }

    {
        const Inventory::Slot& chosen = m_inventory.Selected();
        const ItemId chosenItem = chosen.IsEmpty() ? kInvalidItem : chosen.item;
        const int chosenSlot = m_inventory.SelectedSlot();
        if (chosenSlot != m_namedSlot || chosenItem != m_namedItem)
        {
            m_namedSlot = chosenSlot;
            m_namedItem = chosenItem;
            m_namedFor = chosenItem != kInvalidItem ? 2.2f : 0.0f;
        }
        m_namedFor = std::max(m_namedFor - m_lastFrameSeconds, 0.0f);
        const ItemDefinition* named = m_items.Get(m_namedItem);
        if (showHands && named != nullptr && m_namedFor > 0.0f)
        {
            const float fade = std::clamp(m_namedFor / 0.6f, 0.0f, 1.0f);
            ImFont* font = ImGui::GetFont();
            const float size = ImGui::GetFontSize() * 1.15f;
            const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, named->name.c_str());
            const ImVec2 at{centre.x - extent.x * 0.5f, BeltTop() - extent.y};
            const OverlayLayer layer("##named");
            ImDrawList* nameList = layer.Draw();
            const Drifting drifting(nameList, VisorDrift());
            nameList->AddText(font, size, {at.x + 1.5f, at.y + 1.5f}, IM_COL32(0, 0, 0, static_cast<int>(200 * fade)), named->name.c_str());
            nameList->AddText(font, size, at, IM_COL32(236, 238, 242, static_cast<int>(255 * fade)), named->name.c_str());
        }
    }

    // How the player is doing
    if (m_player.State().alive)
    {
        DrawCondition();
    }

    // What is in the weapon in hand, bottom right
    if (const WeaponDefinition* weapon = EquippedWeapon())
    {
        DrawRounds(*weapon);
    }

    DrawDroneHud();
    DrawMissionHud();
    // What there is to do now, top left, under the microphone meter; the inventory has the whole of it
    if (!m_inventoryOpen)
    {
        if (const std::vector<ObjectiveNote> notes = ObjectiveNotes(false); !notes.empty())
        {
            ImGui::SetNextWindowPos({viewport->Pos.x + 16.0f, viewport->Pos.y + 44.0f}, ImGuiCond_Always);
            if (ImGui::Begin("##ObjectiveNow", nullptr, kHudFlags))
            {
                const Drifting drifting(ImGui::GetWindowDrawList(), VisorDrift());
                ImGui::TextColored({0.62f, 0.66f, 0.7f, 1.0f}, "OBJECTIVE");
                DrawObjectiveNotes(notes);
            }
            ImGui::End();
        }
    }
    DrawCampaignNotice();
    DrawSubtitle();
    DrawPlayerList();

    // Whose eyes these are, and how to move to somebody else's
    if (!m_player.State().alive && (m_respawnTimer > 0.0f || m_deadForGood) && !m_supportDrone.Active())
    {
        ImGui::SetNextWindowPos({centre.x, viewport->Pos.y + viewport->Size.y * 0.32f}, ImGuiCond_Always,
                                {0.5f, 0.5f});
        if (ImGui::Begin("##Respawning", nullptr, kHudFlags))
        {
            ImGui::SetWindowFontScale(1.4f);
            ImGui::TextColored({0.88f, 0.42f, 0.36f, 1.0f}, "You died");
            ImGui::SetWindowFontScale(1.0f);
            if (!m_deadForGood)
            {
                ImGui::TextDisabled("Back in %d", static_cast<int>(std::ceil(m_respawnTimer)));
            }
            else if (m_everybodyDownFor > 0.0f)
            {
                // On a job, it is over with them
                const bool job = m_mission.stage != MissionState::Stage::None && m_mission.stage != MissionState::Stage::Over;
                ImGui::TextDisabled(job ? "Everybody is down." : "Everybody is down. Back in %d", static_cast<int>(std::ceil(m_everybodyDownFor)));
            }
        }
        ImGui::End();
    }

    if (!m_player.State().alive && m_spectating >= 0)
    {
        std::string name = "a teammate";
        for (const RemotePlayerView& other : RemotePlayers())
        {
            if (static_cast<int>(other.id) == m_spectating && !other.name.empty())
            {
                name = other.name;
                break;
            }
        }
        ImGui::SetNextWindowPos({centre.x, viewport->Pos.y + viewport->Size.y - 110.0f},
                                ImGuiCond_Always, {0.5f, 1.0f});
        if (ImGui::Begin("##Spectating", nullptr, kHudFlags))
        {
            ImGui::TextColored({0.82f, 0.84f, 0.88f, 1.0f}, "Watching %s", name.c_str());
            ImGui::TextDisabled("[%s]  next", KeyFor(m_app->GetInput(), "interact").c_str());
        }
        ImGui::End();
    }

    if (m_inventoryOpen)
    {
        DrawInventoryPanel();
    }
    if (m_loadoutOpen)
    {
        DrawLoadoutPanel();
    }
}

void PredationGame::DrawPlayerList()
{
    // Only in a game with other people in it
    if (m_sessionMode == SessionMode::Offline)
    {
        return;
    }
    const std::vector<RemotePlayerView>& others = RemotePlayers();
    if (others.empty())
    {
        return;
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    // Under the frame counter when there is one
    const float below = cv_showFps.Get() ? 34.0f : 16.0f;
    ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x - 16.0f, viewport->Pos.y + below},
                            ImGuiCond_Always, {1.0f, 0.0f});
    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 3.0f});
    const bool shown = ImGui::Begin("##Players", nullptr, kFlags);
    ImGui::PopStyleVar();
    if (!shown)
    {
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    const Drifting drifting(ImGui::GetWindowDrawList(), VisorDrift());
    // One plate per player: name, whether they are talking and how good their line is. Never who is dead
    const auto row = [](const std::string& name, int pingMs, bool self, bool spectated, bool talking)
    {
        constexpr float kWide = 214.0f;
        constexpr float kTall = 27.0f;
        ImDrawList* list = ImGui::GetWindowDrawList();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 end{at.x + kWide, at.y + kTall};
        ImGui::Dummy({kWide, kTall});
        ImFont* font = ImGui::GetFont();
        const float size = ImGui::GetFontSize();
        list->AddRectFilledMultiColor(at, end, IM_COL32(10, 12, 16, 60), IM_COL32(10, 12, 16, 170), IM_COL32(10, 12, 16, 170), IM_COL32(10, 12, 16, 60));
        list->AddRectFilled(at, {at.x + 2.0f, end.y}, spectated ? IM_COL32(236, 214, 140, 230) : self ? IM_COL32(255, 176, 64, 230) : IM_COL32(130, 140, 154, 150));

        const float text = at.y + (kTall - size) * 0.5f;
        const ImU32 ink = self ? IM_COL32(236, 238, 242, 255) : IM_COL32(200, 206, 216, 255);
        const float right = end.x - 9.0f;
        list->PushClipRect(at, {right - 86.0f, end.y}, true);
        list->AddText(font, size, {at.x + 11.0f, text}, ink, name.c_str());
        list->PopClipRect();

        // Their line, in three bars, and what it measures
        if (pingMs < 0)
        {
            const ImVec2 wide = font->CalcTextSizeA(size * 0.85f, 1.0e6f, 0.0f, "HOST");
            list->AddText(font, size * 0.85f, {right - wide.x, text + size * 0.08f}, IM_COL32(255, 176, 64, 220), "HOST");
        }
        else
        {
            const int bars = pingMs == 0 ? 0 : pingMs < 80 ? 3 : pingMs < 180 ? 2 : 1;
            const ImU32 lit = bars == 3 ? IM_COL32(132, 196, 142, 235) : bars == 2 ? IM_COL32(214, 194, 122, 235) : IM_COL32(216, 116, 100, 240);
            const float foot = at.y + kTall * 0.5f + 4.0f;
            for (int bar = 0; bar < 3; ++bar)
            {
                const float x = right - 13.0f + 5.0f * static_cast<float>(bar);
                list->AddRectFilled({x, foot - 4.0f - 3.0f * static_cast<float>(bar)}, {x + 3.0f, foot}, bar < bars ? lit : IM_COL32(90, 96, 106, 130));
            }
            if (pingMs > 0)
            {
                char line[16];
                std::snprintf(line, sizeof(line), "%d", pingMs);
                const ImVec2 wide = font->CalcTextSizeA(size * 0.85f, 1.0e6f, 0.0f, line);
                list->AddText(font, size * 0.85f, {right - 19.0f - wide.x, text + size * 0.08f}, IM_COL32(150, 158, 170, 220), line);
            }
        }
        if (talking)
        {
            const float middle = at.y + kTall * 0.5f;
            for (int wave = 0; wave < 3; ++wave)
            {
                const float tall = 2.0f + 4.5f * std::abs(std::sin(static_cast<float>(ImGui::GetTime()) * 9.0f + 1.3f * static_cast<float>(wave)));
                const float x = right - 72.0f + 5.0f * static_cast<float>(wave);
                list->AddRectFilled({x, middle - tall}, {x + 2.5f, middle + tall}, IM_COL32(120, 210, 130, 230));
            }
        }
    };

    // The host on top, then this machine, then everybody else
    const bool hosting = m_sessionMode == SessionMode::Host;
    const auto mine = [&] { row(PlayerName(), hosting ? -1 : static_cast<int>(m_client.PingMs()), true, false, m_voiceSending); };
    const auto theirs = [&](const RemotePlayerView& other)
    {
        const bool talking = std::any_of(m_speakers.begin(), m_speakers.end(), [&](const std::unique_ptr<Speaker>& speaker) { return speaker->id == other.id && speaker->silentFor < 0.25f; });
        row(other.name, other.id == 0 ? -1 : static_cast<int>(other.pingMs), false, m_spectating >= 0 && static_cast<int>(other.id) == m_spectating, talking);
    };
    for (const RemotePlayerView& other : others)
    {
        if (other.id == 0)
        {
            theirs(other);
        }
    }
    mine();
    for (const RemotePlayerView& other : others)
    {
        if (other.id != 0)
        {
            theirs(other);
        }
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

void PredationGame::MoveInventorySlot(int from, int to)
{
    if (m_ammoSlot != Inventory::kNoSlot && m_weapon.HasWeapon())
    {
        m_inventory.SetSlotAmmo(m_ammoSlot, m_weapon.rounds, m_weapon.reserve, m_weapon.side);
    }
    if (!m_inventory.Move(m_items, from, to))
    {
        return;
    }
    if (m_ammoSlot == from)
    {
        m_ammoSlot = to;
    }
    else if (m_ammoSlot == to)
    {
        m_ammoSlot = from;
    }
}

void PredationGame::DrawItemIconAt(ImDrawList* list, ItemId item, glm::vec2 min, float size, float alpha) const
{
    const ItemIcons::Icon* icon = m_itemIcons.Find(item);
    if (icon == nullptr || !m_itemIcons.IsReady())
    {
        return;
    }
    const float inset = size * 0.08f;
    const ImU32 tint = IM_COL32(255, 255, 255, static_cast<int>(255.0f * std::clamp(alpha, 0.0f, 1.0f)));
    list->AddImage(static_cast<ImTextureID>(ImGuiLayer::TextureId(m_itemIcons.Texture())), {min.x + inset, min.y + inset},
                   {min.x + size - inset, min.y + size - inset}, {icon->uv0.x, icon->uv0.y}, {icon->uv1.x, icon->uv1.y}, tint);
}

PredationGame::ItemKindLook PredationGame::KindLookOf(ItemId id) const
{
    // What a thing is, for the inventory's and the loadout's eye
    const ItemDefinition* item = m_items.Get(id);
    if (item == nullptr)
    {
        return {"", IM_COL32(70, 78, 90, 200)};
    }
    if (m_weaponData.Get(m_weaponData.ForItem(item->key)) != nullptr)
    {
        return {"WEAPON", IM_COL32(230, 92, 70, 255)};
    }
    if (item->use.kind == ItemUseKind::Heal)
    {
        return {"MEDICAL", IM_COL32(96, 214, 128, 255)};
    }
    if (m_armouryRules.FindPart(item->key) != nullptr)
    {
        return {"SHIP PART", IM_COL32(90, 200, 230, 255)};
    }
    if (IsSample(id))
    {
        return {"SAMPLE", IM_COL32(176, 128, 236, 255)};
    }
    if (item->loadoutMax > 0 && (item->use.kind == ItemUseKind::Recharge || item->use.kind == ItemUseKind::Flare))
    {
        return {"SUPPLY", IM_COL32(236, 206, 92, 255)};
    }
    if (item->loadoutMax > 0)
    {
        return {"TOOL", IM_COL32(110, 160, 240, 255)};
    }
    return {"MISSION KIT", IM_COL32(255, 176, 64, 255)};
}

std::vector<PredationGame::ObjectiveNote> PredationGame::ObjectiveNotes(bool all)
{
    std::vector<ObjectiveNote> notes;
    if (m_screen != Screen::Playing)
    {
        return notes;
    }
    if (MissionNotesShown())
    {
        MissionNotes(notes, all);
        return notes;
    }
    return ShipNotes();
}

void PredationGame::DrawObjectiveNotes(const std::vector<ObjectiveNote>& notes) const
{
    using Look = ObjectiveNote::Look;
    const ImVec4 ink{0.86f, 0.88f, 0.9f, 1.0f};
    const ImVec4 heading{0.62f, 0.66f, 0.7f, 1.0f};
    const ImVec4 dim{0.5f, 0.53f, 0.57f, 1.0f};
    const float box = std::floor(ImGui::GetFontSize() * 0.62f);
    const float indent = box + 9.0f;
    for (const ObjectiveNote& note : notes)
    {
        if (note.look == Look::Heading)
        {
            ImGui::Spacing();
            ImGui::TextColored(heading, "%s", note.text.c_str());
            continue;
        }
        const bool step = note.look == Look::Done || note.look == Look::Now || note.look == Look::Later;
        if (step)
        {
            // A box by each step: full once it is done
            ImDrawList* list = ImGui::GetWindowDrawList();
            ImVec2 at = ImGui::GetCursorScreenPos();
            at = {std::floor(at.x), std::floor(at.y + (ImGui::GetFontSize() - box) * 0.5f)};
            const ImVec2 end{at.x + box, at.y + box};
            const ImU32 colour = note.look == Look::Later ? IM_COL32(110, 116, 126, 255) : note.look == Look::Done ? IM_COL32(120, 128, 138, 255) : IM_COL32(255, 176, 64, 255);
            list->AddRect(at, end, colour, 0.0f, 0, 1.0f);
            if (note.look == Look::Done)
            {
                list->AddRectFilled({at.x + 2.0f, at.y + 2.0f}, {end.x - 2.0f, end.y - 2.0f}, colour);
            }
        }
        ImGui::Indent(indent);
        ImGui::TextColored(note.look == Look::Now       ? ink
                           : note.look == Look::Warning ? ImVec4{0.92f, 0.52f, 0.36f, 1.0f}
                           : note.look == Look::Small   ? heading
                                                        : dim,
                           "%s", note.text.c_str());
        ImGui::Unindent(indent);
    }
}

void PredationGame::DrawObjectivePanel(const std::vector<ObjectiveNote>& notes, float left, float top, float wide, float high)
{
    // Beside the inventory, made the same way
    ImGui::SetNextWindowPos({left, top}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({wide, high}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const bool shown = ImGui::Begin("##Objective", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar(2);
    if (shown)
    {
        ImDrawList* list = ImGui::GetWindowDrawList();
        const ImVec2 end{left + wide, top + high};
        list->AddRectFilledMultiColor({left, top}, end, IM_COL32(18, 22, 28, 244), IM_COL32(18, 22, 28, 244), IM_COL32(10, 12, 16, 250), IM_COL32(10, 12, 16, 250));
        list->AddRect({left, top}, end, IM_COL32(70, 78, 90, 200), 0.0f, 0, 1.0f);
        list->AddRectFilled({left + 1.0f, top + 1.0f}, {end.x - 1.0f, top + 54.0f}, IM_COL32(30, 22, 10, 200));
        list->AddLine({left, top + 54.0f}, {end.x, top + 54.0f}, IM_COL32(255, 176, 64, 120), 1.0f);
        list->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 1.7f, {left + 18.0f, top + 14.0f}, IM_COL32(255, 176, 64, 255), "OBJECTIVE");
        ImGui::SetCursorPos({18.0f, 68.0f});
        ImGui::BeginChild("##Steps", {wide - 36.0f, high - 84.0f}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8.0f, 7.0f});
        ImGui::PushTextWrapPos(0.0f);
        DrawObjectiveNotes(notes);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleVar();
        ImGui::EndChild();
    }
    ImGui::End();
}

void PredationGame::DrawInventoryPanel()
{
    // The inventory
    const ImGuiViewport* viewport = ImGui::GetMainViewport();

    constexpr float kSlot = 104.0f;
    constexpr float kGap = 12.0f;
    constexpr int kColumns = 4;
    constexpr float kDetailWide = 330.0f;
    constexpr float kPad = 22.0f;
    const int slots = m_inventory.SlotCount();
    const int rows = (slots + kColumns - 1) / kColumns;
    const float gridWide = kColumns * kSlot + (kColumns - 1) * kGap;
    const float gridHigh = static_cast<float>(rows) * (kSlot + 28.0f) + static_cast<float>(rows - 1) * kGap;
    const float wide = kPad * 3.0f + gridWide + kDetailWide;
    const float high = std::max(gridHigh + 150.0f, 470.0f);
    // What there is to do beside it, to its left, the two of them in the middle of the screen
    const std::vector<ObjectiveNote> notes = ObjectiveNotes(true);
    constexpr float kBetween = 12.0f;
    const float room = viewport->Size.x - wide - kBetween - 24.0f;
    const float beside = notes.empty() || room < 200.0f ? 0.0f : std::min(330.0f, room);
    const float all = wide + (beside > 0.0f ? beside + kBetween : 0.0f);
    const ImVec2 at{viewport->Pos.x + (viewport->Size.x + all) * 0.5f - wide, viewport->Pos.y + (viewport->Size.y - high) * 0.5f};
    if (beside > 0.0f)
    {
        DrawObjectivePanel(notes, at.x - kBetween - beside, at.y, beside, high);
    }
    ImGui::SetNextWindowPos(at, ImGuiCond_Always);
    ImGui::SetNextWindowSize({wide, high}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (!ImGui::Begin("##Inventory", nullptr,
                      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                          ImGuiWindowFlags_NoScrollWithMouse))
    {
        ImGui::End();
        ImGui::PopStyleVar(2);
        return;
    }
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 end{at.x + wide, at.y + high};
    // The world dimmed behind it
    ImGui::GetBackgroundDrawList()->AddRectFilled(viewport->Pos, {viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y}, IM_COL32(4, 6, 9, 175));
    const ImU32 kAmber = IM_COL32(255, 176, 64, 255);
    const ImU32 kAmberSoft = IM_COL32(255, 176, 64, 60);
    const ImU32 kInk = IM_COL32(226, 230, 236, 255);
    const ImU32 kMuted = IM_COL32(128, 136, 148, 255);
    const ImU32 kLine = IM_COL32(70, 78, 90, 200);

    // The panel: a deep gradient, a fine frame, cut corners' accents
    list->AddRectFilledMultiColor(at, end, IM_COL32(18, 22, 28, 244), IM_COL32(18, 22, 28, 244), IM_COL32(10, 12, 16, 250), IM_COL32(10, 12, 16, 250));
    list->AddRect(at, end, kLine, 0.0f, 0, 1.0f);
    for (const ImVec2 corner : {at, ImVec2{end.x, at.y}, ImVec2{at.x, end.y}, end})
    {
        const float sx = corner.x == at.x ? 1.0f : -1.0f;
        const float sy = corner.y == at.y ? 1.0f : -1.0f;
        list->AddLine(corner, {corner.x + sx * 22.0f, corner.y}, kAmber, 2.0f);
        list->AddLine(corner, {corner.x, corner.y + sy * 22.0f}, kAmber, 2.0f);
    }
    list->AddRectFilled({at.x + 1.0f, at.y + 1.0f}, {end.x - 1.0f, at.y + 54.0f}, IM_COL32(30, 22, 10, 200));
    list->AddLine({at.x, at.y + 54.0f}, {end.x, at.y + 54.0f}, IM_COL32(255, 176, 64, 120), 1.0f);
    ImFont* font = ImGui::GetFont();
    const float base = ImGui::GetFontSize();
    list->AddText(font, base * 1.7f, {at.x + kPad, at.y + 14.0f}, kAmber, "INVENTORY");
    // The weight carried, and the belt's slots in use
    float carried = 0.0f;
    int used = 0;
    for (int i = 0; i < slots; ++i)
    {
        const Inventory::Slot& slot = m_inventory.At(i);
        if (const ItemDefinition* item = m_items.Get(slot.item); item != nullptr && !slot.IsEmpty())
        {
            carried += item->mass * static_cast<float>(slot.count);
            ++used;
        }
    }
    char summary[96];
    std::snprintf(summary, sizeof(summary), "%d / %d SLOTS     %.1f KG CARRIED", used, slots, carried);
    const ImVec2 summarySize = font->CalcTextSizeA(base * 1.05f, FLT_MAX, 0.0f, summary);
    list->AddText(font, base * 1.05f, {end.x - kPad - summarySize.x, at.y + 20.0f}, kMuted, summary);

    const auto kindOf = [this](ItemId id) { return KindLookOf(id); };

    // The belt
    const ImVec2 grid{at.x + kPad, at.y + 80.0f};
    list->AddText({grid.x, grid.y - 20.0f}, kMuted, m_inventory.SlotCount() > kBeltSlots ? "BELT  (WEBBING FITTED)" : "BELT");
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const int big = m_inventory.TwoHandedSlot(m_items);
    int hovered = -1;
    ImVec2 slotMin[16];
    for (int i = 0; i < slots && i < 16; ++i)
    {
        const ImVec2 min{grid.x + static_cast<float>(i % kColumns) * (kSlot + kGap), grid.y + static_cast<float>(i / kColumns) * (kSlot + 28.0f + kGap)};
        slotMin[i] = min;
        const ImVec2 max{min.x + kSlot, min.y + kSlot};
        if (mouse.x >= min.x && mouse.x < max.x && mouse.y >= min.y && mouse.y < max.y)
        {
            hovered = i;
        }
    }
    const bool overPanel = mouse.x >= at.x && mouse.x < end.x && mouse.y >= at.y && mouse.y < end.y;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hovered >= 0 && !m_inventory.At(hovered).IsEmpty())
    {
        m_invPressed = hovered;
        m_invPressAt = {mouse.x, mouse.y};
        m_invDragging = false;
    }
    if (m_invPressed >= 0 && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        (std::abs(mouse.x - m_invPressAt.x) > 6.0f || std::abs(mouse.y - m_invPressAt.y) > 6.0f))
    {
        m_invDragging = true;
    }
    if (m_invPressed >= 0 && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        const int from = m_invPressed;
        if (m_invDragging)
        {
            if (hovered >= 0 && hovered != from)
            {
                MoveInventorySlot(from, hovered);
                PlayNamed("UI/confirm", m_renderEye, 0.25f, 1.4f, false);
            }
            else if (!overPanel)
            {
                // Let go off the panel
                m_inventory.SelectSlot(from);
                DropSelected();
            }
        }
        else if (hovered == from && HandsAreFree() && (big == Inventory::kNoSlot || big == from))
        {
            // A click: out into the hands, or put away again
            m_inventory.SelectSlot(m_inventory.SelectedSlot() == from ? Inventory::kNoSlot : from);
        }
        m_invPressed = -1;
        m_invDragging = false;
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hovered >= 0 && !m_inventory.At(hovered).IsEmpty())
    {
        m_inventory.SelectSlot(hovered);
        DropSelected();
    }
    for (int i = 0; i < slots && i < 16; ++i)
    {
        const Inventory::Slot& slot = m_inventory.At(i);
        const ItemDefinition* item = slot.IsEmpty() ? nullptr : m_items.Get(slot.item);
        const ImVec2 min = slotMin[i];
        const ImVec2 max{min.x + kSlot, min.y + kSlot};
        const bool inHands = i == m_inventory.SelectedSlot() && item != nullptr;
        const bool lifted = m_invDragging && i == m_invPressed;
        const bool target = m_invDragging && i == hovered && i != m_invPressed;
        const ItemKindLook kind = kindOf(slot.item);
        const bool lit = i == hovered && !m_invDragging;
        list->AddRectFilledMultiColor(min, max, IM_COL32(40, 46, 56, lit ? 255 : 230), IM_COL32(40, 46, 56, lit ? 255 : 230),
                                      IM_COL32(20, 23, 29, 240), IM_COL32(20, 23, 29, 240));
        if (target)
        {
            list->AddRectFilled(min, max, kAmberSoft);
        }
        list->AddRect(min, max, inHands || target ? kAmber : lit ? IM_COL32(150, 160, 176, 255) : kLine, 2.0f, 0, inHands || target ? 2.0f : 1.0f);
        // Its number, as on the keys
        const std::string number = std::to_string(i + 1);
        list->AddText({min.x + 6.0f, min.y + 4.0f}, IM_COL32(150, 156, 168, 200), number.c_str());
        if (item != nullptr && !lifted)
        {
            DrawItemIconAt(list, slot.item, glm::vec2(min.x + 8.0f, min.y + 6.0f), kSlot - 16.0f, 1.0f);
            // Its kind, a bar along its foot
            list->AddRectFilled({min.x + 1.0f, max.y - 4.0f}, {max.x - 1.0f, max.y - 1.0f}, kind.colour);
            if (slot.count > 1)
            {
                const std::string count = "x" + std::to_string(slot.count);
                const ImVec2 size = ImGui::CalcTextSize(count.c_str());
                list->AddText({max.x - size.x - 6.0f, max.y - size.y - 7.0f}, kInk, count.c_str());
            }
            if (item->twoHanded)
            {
                list->AddText({max.x - ImGui::CalcTextSize("2H").x - 6.0f, min.y + 4.0f}, kAmber, "2H");
            }
        }
        // Its name under it, shortened to fit
        std::string name = item != nullptr ? item->name : std::string("Empty");
        while (name.size() > 2 && ImGui::CalcTextSize(name.c_str()).x > kSlot)
        {
            name.pop_back();
        }
        list->AddText({min.x, max.y + 5.0f}, item != nullptr ? (inHands ? kAmber : kInk) : IM_COL32(80, 86, 96, 255), name.c_str());
        if (inHands)
        {
            // A tag on the tile's top edge
            const ImVec2 tag = ImGui::CalcTextSize("IN HAND");
            list->AddRectFilled({min.x + (kSlot - tag.x) * 0.5f - 5.0f, min.y - tag.y * 0.5f - 1.0f},
                                {min.x + (kSlot + tag.x) * 0.5f + 5.0f, min.y + tag.y * 0.5f + 1.0f}, kAmber, 2.0f);
            list->AddText({min.x + (kSlot - tag.x) * 0.5f, min.y - tag.y * 0.5f}, IM_COL32(20, 14, 4, 255), "IN HAND");
        }
    }

    // In detail: what is under the pointer, or else what is in the hands
    const ImVec2 detail{at.x + kPad * 2.0f + gridWide, at.y + 66.0f};
    const ImVec2 detailEnd{end.x - kPad, end.y - 56.0f};
    list->AddRectFilled(detail, detailEnd, IM_COL32(14, 17, 22, 230));
    list->AddRect(detail, detailEnd, kLine);
    const int shown = m_invDragging ? m_invPressed : hovered >= 0 && !m_inventory.At(hovered).IsEmpty() ? hovered : m_inventory.SelectedSlot();
    const ItemDefinition* item = shown >= 0 && shown < slots && !m_inventory.At(shown).IsEmpty() ? m_items.Get(m_inventory.At(shown).item) : nullptr;
    if (item == nullptr)
    {
        list->AddText({detail.x + 16.0f, detail.y + 16.0f}, kMuted, "Nothing picked.");
        list->AddText({detail.x + 16.0f, detail.y + 36.0f}, kMuted, "Point at something on your belt.");
    }
    else
    {
        const Inventory::Slot& slot = m_inventory.At(shown);
        const ItemKindLook kind = kindOf(slot.item);
        const float icon = 150.0f;
        const ImVec2 iconMin{detail.x + (kDetailWide - 2.0f - icon) * 0.5f, detail.y + 14.0f};
        list->AddRectFilledMultiColor(iconMin, {iconMin.x + icon, iconMin.y + icon}, IM_COL32(120, 128, 140, 120), IM_COL32(120, 128, 140, 120),
                                      IM_COL32(50, 56, 66, 120), IM_COL32(50, 56, 66, 120));
        DrawItemIconAt(list, slot.item, glm::vec2(iconMin.x, iconMin.y), icon, 1.0f);
        float y = iconMin.y + icon + 12.0f;
        list->AddText(font, base * 1.35f, {detail.x + 16.0f, y}, kInk, item->name.c_str());
        y += base * 1.35f + 4.0f;
        list->AddRectFilled({detail.x + 16.0f, y + 3.0f}, {detail.x + 22.0f, y + 13.0f}, kind.colour);
        list->AddText({detail.x + 28.0f, y}, kind.colour, kind.name);
        y += base + 10.0f;
        if (!item->blurb.empty())
        {
            const float wrap = kDetailWide - 34.0f;
            list->AddText(font, base, {detail.x + 16.0f, y}, IM_COL32(186, 192, 202, 255), item->blurb.c_str(), nullptr, wrap);
            y += font->CalcTextSizeA(base, FLT_MAX, wrap, item->blurb.c_str()).y + 10.0f;
        }
        // Its numbers
        const auto row = [&](const char* name, const std::string& value, ImU32 colour)
        {
            list->AddText({detail.x + 16.0f, y}, kMuted, name);
            list->AddText({detailEnd.x - 16.0f - ImGui::CalcTextSize(value.c_str()).x, y}, colour, value.c_str());
            list->AddLine({detail.x + 16.0f, y + base + 4.0f}, {detailEnd.x - 16.0f, y + base + 4.0f}, IM_COL32(60, 66, 76, 140));
            y += base + 9.0f;
        };
        char text[64];
        std::snprintf(text, sizeof(text), "%.1f kg", item->mass * static_cast<float>(slot.count));
        row("WEIGHT", text, kInk);
        if (slot.count > 1 || item->maxStack > 1)
        {
            row("HELD", std::to_string(slot.count) + " of " + std::to_string(item->maxStack), kInk);
        }
        if (const WeaponDefinition* weapon = m_weaponData.Get(m_weaponData.ForItem(item->key)))
        {
            const bool live = shown == m_ammoSlot && m_weapon.HasWeapon();
            const int rounds = live ? m_weapon.rounds : slot.rounds < 0 ? weapon->magazineSize : slot.rounds;
            const int reserve = live ? m_weapon.reserve : slot.reserve < 0 ? weapon->reserveOnPickup : slot.reserve;
            row("MAGAZINE", std::to_string(rounds) + " / " + std::to_string(weapon->magazineSize), rounds > 0 ? kInk : IM_COL32(240, 92, 72, 255));
            row("SPARE ROUNDS", std::to_string(reserve), kInk);
        }
        row("FROM", item->loadoutMax > 0 ? "The ship's armory" : "Found", kInk);
        if (item->twoHanded)
        {
            row("CARRIED", "In both hands", kAmber);
        }
    }

    // Along the foot
    const char* help = "CLICK take out / put away    DRAG move    DRAG OFF or RIGHT CLICK put down    TAB close";
    list->AddLine({at.x + kPad, end.y - 40.0f}, {end.x - kPad, end.y - 40.0f}, kLine);
    list->AddText({at.x + kPad, end.y - 30.0f}, kMuted, help);

    // The thing lifted, under the pointer, over everything
    if (m_invDragging && m_invPressed >= 0 && m_invPressed < slots)
    {
        ImDrawList* front = ImGui::GetForegroundDrawList();
        const float size = kSlot * 0.9f;
        const ImVec2 min{mouse.x - size * 0.5f, mouse.y - size * 0.5f};
        front->AddRectFilled(min, {min.x + size, min.y + size}, IM_COL32(30, 34, 42, 200), 3.0f);
        front->AddRect(min, {min.x + size, min.y + size}, kAmber, 3.0f, 0, 1.5f);
        DrawItemIconAt(front, m_inventory.At(m_invPressed).item, glm::vec2(min.x, min.y), size, 0.95f);
        if (!overPanel)
        {
            front->AddText({min.x, min.y + size + 4.0f}, kAmber, "PUT DOWN");
        }
    }
    // A drag let go of with the panel closing, or nothing under it
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        m_invPressed = -1;
        m_invDragging = false;
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void PredationGame::OnImGui()
{
    // The editor is a tool
    if (m_editor.IsOpen())
    {
        m_editor.DrawUi(m_editorScene, m_app->GetMeshes());
        // Beside it, because it answers the one question the editor cannot
        if (m_editor.IsWeapon())
        {
            DrawWeaponBench();
            DrawEditorFirstPerson();
        }
        return;
    }

    // The boot screen first, once, over everything
    if (!m_bootDone && DrawBootScreen())
    {
        return;
    }
    MenuSounds();
    if (m_screen == Screen::Title)
    {
        DrawTitleScreen();
        return;
    }

    // The HUD is part of the game, and that is still behind the loading picture
    const bool loading = m_settling > 0.0f || m_joinVeil < 0.0f || m_loadingPreview >= 0.0f;
    if (!loading && m_cameraMode != CameraMode::Fly && !CinematicFilmed() && !m_mapOpen)
    {
        DrawHud();
    }
    else if (!loading && CinematicFilmed())
    {
        DrawSubtitle();
    }
    DrawCinematicOverlay();
    DrawCinematicDebug();
    DrawCinematicEditor();

    TypeSearch();
    DrawSystemMap();
    if (m_paused)
    {
        DrawPauseMenu();
    }

    DrawBrainInspector();

    if (!m_app->IsOverlayVisible())
    {
        KeepDebugOnTop();
        return;
    }

#if !PRED_DEV_TOOLS
    // A player's F3
    DrawConnectionReadout();
#else
    DrawToolsWindow();
#endif
    KeepDebugOnTop();
}

void PredationGame::KeepDebugOnTop()
{
    // The developer's windows
#if PRED_DEV_TOOLS
    FitToolWindows();
#endif
    for (const char* name : {"##DebugOverlay", "Tools", "Hold it", "First person", "Cinematic",
                             "Creature brain", "##PredationConsole", "##PredationConsoleSuggestions"})
    {
        if (ImGuiWindow* window = ImGui::FindWindowByName(name); window != nullptr && window->Active)
        {
            ImGui::BringWindowToDisplayFront(window);
        }
    }
}

} // namespace pred
