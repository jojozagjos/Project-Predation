#pragma once

// What the files of PredationGame share

#include "Engine/Core/CVar.h"
#include "Engine/Net/LobbyClient.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Material.h"
#include "Game/Player/PlayerTypes.h"

#include <imgui.h>
#include <glm/vec3.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace pred
{
// A number from the clock, mixed
uint64_t ClockDraw();

struct TitleStyle
{
    TitleStyle()
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(6, 8, 10, 255));
        ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(90, 98, 104, 160));
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(16, 18, 22, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(64, 42, 18, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(110, 70, 26, 255));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(18, 20, 24, 255));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(30, 32, 36, 255));
        ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(64, 42, 18, 200));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(84, 54, 22, 220));
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, IM_COL32(230, 150, 60, 230));
        ImGui::PushStyleColor(ImGuiCol_CheckMark, IM_COL32(230, 150, 60, 255));
        ImGui::PushStyleColor(ImGuiCol_Separator, IM_COL32(60, 64, 70, 200));
        ImGui::PushStyleColor(ImGuiCol_Tab, IM_COL32(16, 18, 22, 255));
        ImGui::PushStyleColor(ImGuiCol_TabHovered, IM_COL32(84, 54, 22, 255));
        ImGui::PushStyleColor(ImGuiCol_TabActive, IM_COL32(64, 42, 18, 255));
    }
    ~TitleStyle()
    {
        ImGui::PopStyleColor(15);
        ImGui::PopStyleVar(4);
    }
    TitleStyle(const TitleStyle&) = delete;
    TitleStyle& operator=(const TitleStyle&) = delete;
};

struct WrapText
{
    WrapText() { ImGui::PushTextWrapPos(0.0f); }
    // Pops and closes the window together
    ~WrapText()
    {
        ImGui::PopTextWrapPos();
        ImGui::End();
    }
    WrapText(const WrapText&) = delete;
    WrapText& operator=(const WrapText&) = delete;
};

extern CVar<float> cv_fov;
extern CVar<float> cv_mouseSensitivity;
extern CVar<bool> cv_eyeLog;
extern CVar<bool> cv_invertY;
extern CVar<bool> cv_colourSafe;
extern CVar<bool> cv_aiMimic;
extern CVar<bool> cv_crouchToggle;
extern CVar<bool> cv_sprintToggle;
extern CVar<float> cv_flySpeed;
extern CVar<float> cv_exposure;
extern CVar<float> cv_contrast;
extern CVar<float> cv_torchRange;
extern CVar<float> cv_torchIntensity;
extern CVar<float> cv_torchInner;
extern CVar<float> cv_torchOuter;
extern CVar<float> cv_torchSourceRadius;
extern CVar<float> cv_torchReach;
extern CVar<float> cv_flashIntensity;
extern CVar<float> cv_flashRange;
extern CVar<bool> cv_sunShadows;
extern CVar<bool> cv_skyShadows;
extern CVar<float> cv_shadowDistance;
extern CVar<bool> cv_spotShadows;
extern CVar<bool> cv_lampShadows;
extern CVar<float> cv_grass;
extern CVar<float> cv_weatherDetail;
extern CVar<float> cv_ambientOcclusion;
extern CVar<float> cv_lensFlare;
extern CVar<float> cv_weatherAir;
extern CVar<bool> cv_clouds;
extern CVar<int> cv_occlusionDebug;
extern CVar<bool> cv_reflections;
extern CVar<float> cv_reflectionDistance;
extern CVar<float> cv_indoorLight;
extern CVar<float> cv_sunShadowBias;
extern CVar<float> cv_sunShadowOffset;
extern CVar<float> cv_skyShadowBias;
extern CVar<float> cv_skyShadowOffset;
extern CVar<float> cv_skyBrightness;
extern CVar<float> cv_thirdDistance;
extern CVar<float> cv_effectsVolume;
extern CVar<float> cv_cameraShake;
extern CVar<float> cv_headBob;
extern CVar<float> cv_aimSensitivity;
extern CVar<float> cv_lampScale;
extern CVar<bool> cv_post;
extern CVar<float> cv_bloom;
extern CVar<bool> cv_grain;
extern CVar<bool> cv_fxaa;
extern CVar<bool> cv_taa;
extern CVar<float> cv_vignette;
extern CVar<float> cv_eyeAdapt;
extern CVar<float> cv_eyeReference;
extern CVar<bool> cv_crosshair;
extern CVar<bool> cv_showFps;
extern CVar<bool> cv_voiceEnabled;
// How a body goes down from the blow that killed it
glm::vec3 DeathPush(const glm::vec3& direction);

// Brought up to a strong speaking level whatever the microphone
void LevelVoice(std::vector<float>& samples, float& level);
extern CVar<float> cv_voiceVolume;
extern CVar<bool> cv_voiceOpenMic;
extern CVar<bool> cv_voiceAlone;
extern CVar<float> cv_voiceThreshold;
// How long the meter goes on saying "sending" after the last packet
inline constexpr float kVoiceSendingHold = 0.20f;
// How far the view goes from straight out of a locker
inline constexpr float kLockerLookYawDegrees = 28.0f;
inline constexpr float kLockerLookDownDegrees = 22.0f;
inline constexpr float kLockerLookUpDegrees = 12.0f;
extern CVar<bool> cv_micMeter;
extern CVar<int> cv_voiceDevice;
// The lobby server
inline constexpr const char* kDefaultLobbyServer = "https://project-predation.josephgslade.workers.dev";
extern CVar<std::string> cv_lobbyServer;
std::string LobbyServerAddress();
extern std::string g_lobbyOverride;
extern std::string g_stunOverride;
extern CVar<std::string> cv_lastAddress;
extern CVar<int> cv_lastPort;
extern CVar<std::string> cv_playerName;
extern CVar<std::string> cv_playerKey;
extern CVar<std::string> cv_suit;
extern CVar<bool> cv_visor;
extern CVar<bool> cv_friendlyFire;
extern CVar<float> cv_respawnSeconds;
extern CVar<bool> cv_showGrid;
extern CVar<bool> cv_wireframe;
extern CVar<float> cv_fogStart;
extern CVar<float> cv_fogEnd;
extern CVar<float> cv_siteFogScale;
extern CVar<float> cv_siteFog;
extern CVar<float> cv_sunScale;
extern CVar<float> cv_skyLightScale;
extern CVar<float> cv_sunIntensity;
extern CVar<bool> cv_fullbright;
extern CVar<bool> cv_occlusion;
extern CVar<bool> cv_clusteredLights;

// How a round is drawn
inline constexpr float kTracerSpeed = 260.0f;   // metres a second
inline constexpr float kTracerLength = 2.2f;    // how much of it is lit at any moment
// Long enough for the longest shot to arrive and its impact to fade
inline constexpr float kTracerSeconds = 0.75f;

// The wire carries "no particular state" as a sentinel
int LoadFromWire(uint16_t value);

uint16_t LoadToWire(int value);
int SideFromWire(uint8_t value);
uint8_t SideToWire(int value);

inline constexpr float kPropRadius = 0.3f;
inline constexpr float kPropSize = 0.5f;
extern const Material kPropMaterial;

std::filesystem::path PlayerConfigPath();

// Which way the surface a round landed on faces
glm::vec3 SurfaceNormalAt(PhysicsWorld& physics, const glm::vec3& from, const glm::vec3& at,
                          BodyHandle* hitBody = nullptr);

// A setting that lives in another translation unit, reached by name
bool SettingBool(const char* name, bool fallback);

// Reads a cvar this file does not own
bool GetSettingBool(const char* name, bool fallback);

float GetSettingFloat(const char* name, float fallback);

void SetSetting(const char* name, const std::string& value);

LobbyClient::Settings LobbySettings();

// Whether an address is one that only exists behind a router
bool IsInsideAddress(const std::string& address);

// Somewhere from 0 to 1
float Random01();

inline const ImVec4 kWarning{0.90f, 0.55f, 0.35f, 1.0f};
inline const ImVec4 kCodeColour{0.70f, 0.95f, 0.75f, 1.0f};

// How tall somebody is, standing, crouched or lying
inline float BodyHeight(PlayerStance stance)
{
    switch (stance)
    {
    case PlayerStance::Crouching:
        return 1.15f;
    case PlayerStance::Prone:
        return 0.45f;
    case PlayerStance::Standing:
    default:
        return 1.8f;
    }
}

// A shake that never repeats in any way the eye can find
inline glm::vec3 Shaking(float time, float speed)
{
    const float t = time * speed;
    return {std::sin(t * 1.00f + 0.3f) * 0.55f + std::sin(t * 2.31f + 1.7f) * 0.30f + std::sin(t * 5.13f) * 0.15f,
            std::sin(t * 0.87f + 2.1f) * 0.55f + std::sin(t * 2.07f + 0.4f) * 0.30f + std::sin(t * 4.71f + 2.9f) * 0.15f,
            std::sin(t * 0.63f + 4.2f) * 0.60f + std::sin(t * 1.91f + 3.3f) * 0.40f};
}

} // namespace pred
