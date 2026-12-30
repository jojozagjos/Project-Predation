#include "Game/World/Exhaust.h"

#include "Engine/Scene/Scene.h"
#include "Game/World/Vehicles.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <tuple>
#include <string>

namespace pred::Exhaust
{
namespace
{
float Hash(float n)
{
    return glm::fract(std::sin(n * 12.9898f + 4.1414f) * 43758.5453f);
}
} // namespace

void Light(Scene& scene, const VehicleProp& prop, const char* glow, float burn)
{
    if (!prop.Built())
    {
        return;
    }
    for (size_t i = 0; i < prop.Model()->parts.size(); ++i)
    {
        const ModelPart& part = prop.Model()->parts[i];
        if (part.name.find(glow) != std::string::npos)
        {
            if (MeshRenderer* renderer = scene.GetMeshRenderer(prop.PartAt(i)))
            {
                // Dark and cold until it burns
                renderer->material.baseColor = part.color * 0.04f;
                renderer->material.emissive = part.color * (part.emissive * 0.1f + burn * 7.0f);
            }
        }
    }
}

std::vector<Jet> Jets(const Scene& scene, const VehicleProp& prop, const char* glow, const glm::vec3& out)
{
    std::vector<Jet> jets;
    if (!prop.Built())
    {
        return jets;
    }
    for (size_t i = 0; i < prop.Model()->parts.size(); ++i)
    {
        const ModelPart& part = prop.Model()->parts[i];
        if (part.name.find(glow) == std::string::npos || part.mesh.vertices.empty())
        {
            continue;
        }
        const Entity entity = prop.PartAt(i);
        const MeshRenderer* renderer = scene.GetMeshRenderer(entity);
        const Transform* stands = scene.GetTransform(entity);
        if (renderer == nullptr || !renderer->visible || stands == nullptr)
        {
            continue;
        }
        glm::vec3 middle{0.0f};
        for (const MeshVertex& vertex : part.mesh.vertices)
        {
            middle += vertex.position / static_cast<float>(part.mesh.vertices.size());
        }
        Jet jet;
        jet.radius = 0.05f;
        for (const MeshVertex& vertex : part.mesh.vertices)
        {
            jet.radius = std::max(jet.radius, glm::distance(vertex.position, middle));
        }
        jet.at = stands->position + stands->rotation * middle;
        jet.out = prop.Shown().rotation * out;
        jets.push_back(jet);
    }
    return jets;
}

void Plume(const Jet& jet, const Look& look, float burn, double seconds, std::vector<Sprite>& sprites)
{
    if (burn < 0.02f)
    {
        return;
    }
    const float r = jet.radius;
    const float hard = std::sqrt(std::min(burn, 1.0f));
    const glm::vec3 side = glm::normalize(glm::cross(jet.out, std::abs(jet.out.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
    const glm::vec3 up = glm::cross(side, jet.out);
    const float seed = Hash(jet.at.x * 0.013f + jet.at.y * 0.37f) * 50.0f;
    const float beat = static_cast<float>(std::fmod(seconds, 600.0));
    const float flicker = 0.92f + 0.08f * std::sin(beat * 61.0f + seed) * std::sin(beat * 37.0f + seed * 2.0f);
    // No longer than there is room for over the ground
    const float room = jet.out.y < -0.5f ? std::max((jet.at.y - look.ground) / -jet.out.y, 0.05f) : 1.0e9f;
    const float full = r * look.reach * (0.35f + 0.65f * hard) * flicker;
    const float reach = std::min(full, room * 0.88f);
    const auto blot = [&](const glm::vec3& at, float wide, float length, const glm::vec3& colour, float alpha)
    {
        Sprite sprite;
        sprite.at = at;
        sprite.look = Sprite::Look::Soft;
        sprite.glow = 1.0f;
        sprite.size = wide;
        sprite.length = length;
        sprite.along = jet.out;
        sprite.colour = colour;
        sprite.alpha = alpha;
        sprites.push_back(sprite);
    };
    // The flame itself, one inside another, none of it back through the plate it comes out of
    blot(jet.at + jet.out * (reach * 0.52f), r * 2.6f, reach * 1.05f, look.edge, 0.3f * hard);
    blot(jet.at + jet.out * (reach * 0.35f), r * 1.7f, reach * 0.7f, glm::mix(look.edge, look.core, 0.5f), 0.45f * hard);
    blot(jet.at + jet.out * (reach * 0.21f), r * 1.05f, reach * 0.42f, look.core, 0.8f * hard);
    // The throat alight, seen up the bell
    Sprite throat;
    throat.at = jet.at + jet.out * (r * 0.06f + 0.25f); // clear of the plate, or it fades into it
    throat.look = Sprite::Look::Soft;
    throat.glow = 1.0f;
    throat.size = r * 1.5f;
    throat.length = r * 1.6f;
    throat.along = jet.out;
    throat.colour = look.core;
    throat.alpha = 0.6f * hard * flicker;
    sprites.push_back(throat);
    // In air the flame is squeezed and swells again, brighter where it is narrow
    for (int k = 0; k < 4 && look.air > 0.2f; ++k)
    {
        const float n = static_cast<float>(k);
        const float along = r * (1.1f + 1.45f * n) * (0.75f + 0.35f * hard);
        if (along > reach * 0.75f)
        {
            break;
        }
        const float wink = 0.8f + 0.2f * std::sin(beat * (43.0f + 7.0f * n) + seed);
        blot(jet.at + jet.out * along, r * (0.62f - 0.08f * n), r * 2.1f, look.core, 0.16f * look.air * hard * wink * (1.0f - 0.2f * n));
    }
    // Gas torn off it and thrown back
    constexpr int kWisps = 26;
    for (int k = 0; k < kWisps; ++k)
    {
        const float n = static_cast<float>(k);
        const float run = beat * (2.6f + 1.4f * Hash(n + seed)) + Hash(n * 3.7f + seed);
        const float age = glm::fract(run);
        const float turn = std::floor(run) * 2.4f + n * 2.399963f;
        const float off = r * (0.25f + 0.55f * Hash(turn)) * (0.6f + 1.1f * age);
        const float along = reach * 1.25f * age + r * (0.8f + 0.9f * age);
        const float length = std::min(r * (1.6f + 1.8f * age), room);
        // What would go into the ground goes out over it
        const float most = std::max(room - length * 0.5f, 0.0f);
        const glm::vec3 at = jet.at + jet.out * std::min(along, most) + (side * std::cos(turn) + up * std::sin(turn)) * (off + std::max(along - most, 0.0f));
        blot(at, r * (0.45f + 0.75f * age), length, glm::mix(look.core, look.edge, glm::smoothstep(0.0f, 0.45f, age)),
             0.26f * hard * (1.0f - age) * (1.0f - age) * glm::smoothstep(0.0f, 0.06f, age));
    }
    // Past the flame, what the air makes of it
    if (look.air > 0.01f)
    {
        constexpr int kPuffs = 18;
        for (int k = 0; k < kPuffs; ++k)
        {
            const float n = static_cast<float>(k);
            const float run = beat * 0.95f + n / kPuffs + 0.03f * Hash(n + seed);
            const float age = glm::fract(run);
            const float turn = std::floor(run) * 1.7f + n * 2.399963f;
            Sprite puff;
            const float along = full * (0.65f + 2.6f * age);
            const float most = std::max(room - r * (0.8f + 2.5f * age), 0.0f);
            puff.at = jet.at + jet.out * std::min(along, most) + (side * std::cos(turn) + up * std::sin(turn)) * (r * 1.3f * age + std::max(along - most, 0.0f));
            puff.look = Sprite::Look::Puff;
            puff.frame = 0.25f + 0.7f * age;
            puff.turn = turn;
            puff.size = r * (1.6f + 5.0f * age);
            puff.colour = look.smoke;
            puff.alpha = 0.16f * look.air * hard * glm::smoothstep(0.0f, 0.15f, age) * (1.0f - age);
            sprites.push_back(puff);
        }
    }
}

} // namespace pred::Exhaust
