// A site as the crew left it: what lives there and how it was hurt, and its broken windows

#include "Engine/Core/Log.h"
#include "Game/PredationGame.h"

#include <nlohmann/json.hpp>

#include <algorithm>

namespace pred
{
nlohmann::json PredationGame::KeptOfSite() const
{
    if (!m_siteKey.empty())
    {
        const auto area = m_campaign.regionChanges.find(m_siteKey);
        if (area == m_campaign.regionChanges.end() || !area->second.is_object())
        {
            return nullptr;
        }
        const auto kept = area->second.find("site");
        // Only of the same buildings
        const bool same = kept != area->second.end() && kept->is_object() && kept->value("seed", 0) == m_facility.Seed();
        return same ? *kept : nlohmann::json(nullptr);
    }
    const auto kept = m_sitesKept.find(m_facility.Seed());
    return kept != m_sitesKept.end() ? kept->second : nlohmann::json(nullptr);
}

void PredationGame::KeepSite()
{
    // Only once what lives there has been put there
    if (!IsAuthority() || !m_facility.Built() || m_faunaPending || !m_faunaPlaced)
    {
        return;
    }
    nlohmann::json kept = nlohmann::json::object();
    kept["seed"] = m_facility.Seed();
    const auto place = [](const glm::vec3& at) { return nlohmann::json::array({at.x, at.y, at.z}); };
    nlohmann::json creatures = nlohmann::json::array();
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        creatures.push_back({{"seed", creature->Brain().Traits().seed},
                             {"temperament", static_cast<int>(creature->Brain().Traits().temperament)},
                             {"tough", creature->Toughness()},
                             {"health", creature->Health() / std::max(creature->MaxHealth(), 1.0f)},
                             {"at", place(creature->Position())}});
    }
    kept["creatures"] = std::move(creatures);
    if (m_giant)
    {
        kept["giant"] = {{"seed", m_giant->Seed()},
                         {"swims", m_giant->Kind() == GiantKind::Swimmer},
                         {"health", m_giant->Dead() ? 0.0f : m_giant->Health() / std::max(m_giant->MaxHealth(), 1.0f)},
                         {"at", place(m_giant->Position())},
                         {"yaw", m_giant->Yaw()}};
    }
    nlohmann::json windows = nlohmann::json::array();
    for (int window = 0; window < m_facility.WindowCount(); ++window)
    {
        if (m_facility.Window(window)->broken)
        {
            windows.push_back(window);
        }
    }
    kept["windows"] = std::move(windows);
    nlohmann::json ice = nlohmann::json::array();
    nlohmann::json shot = nlohmann::json::array();
    nlohmann::json struck = nlohmann::json::array();
    for (const SiteMap::IcePlace& thin : m_facility.Ice())
    {
        if (thin.shot)
        {
            shot.push_back({thin.ice.at.x, thin.ice.at.y, thin.ice.reach, thin.ice.strain});
            continue;
        }
        ice.push_back(thin.ice.strain);
        struck.push_back({thin.ice.struck.x, thin.ice.struck.y});
    }
    kept["ice"] = std::move(ice);
    kept["iceStruck"] = std::move(struck);
    kept["iceShot"] = std::move(shot);
    if (!m_siteKey.empty())
    {
        nlohmann::json& area = m_campaign.regionChanges[m_siteKey];
        if (!area.is_object())
        {
            area = nlohmann::json::object();
        }
        area["site"] = std::move(kept);
        return;
    }
    m_sitesKept[m_facility.Seed()] = std::move(kept);
}

void PredationGame::RestoreWindows()
{
    if (!IsAuthority())
    {
        return;
    }
    const nlohmann::json kept = KeptOfSite();
    if (!kept.is_object())
    {
        return;
    }
    if (const auto ice = kept.find("ice"); ice != kept.end() && ice->is_array())
    {
        std::vector<SiteMap::IcePlace>& places = m_facility.Ice();
        const auto struck = kept.find("iceStruck");
        for (size_t k = 0; k < places.size() && k < ice->size(); ++k)
        {
            if (struck != kept.end() && struck->is_array() && k < struck->size() && (*struck)[k].is_array() && (*struck)[k].size() == 2 && (*struck)[k][0].is_number() &&
                (*struck)[k][1].is_number())
            {
                places[k].ice.Strike(places[k].ice.at + glm::vec2((*struck)[k][0].get<float>(), (*struck)[k][1].get<float>()));
            }
            const float strain = (*ice)[k].is_number() ? (*ice)[k].get<float>() : 0.0f;
            places[k].ice.strain = std::clamp(strain, 0.0f, 1.0f);
            ShowIce(static_cast<int>(k), places[k].ice.strain, true);
        }
    }
    if (const auto shot = kept.find("iceShot"); shot != kept.end() && shot->is_array())
    {
        for (const nlohmann::json& hole : *shot)
        {
            if (!hole.is_array() || hole.size() != 4 || !std::all_of(hole.begin(), hole.end(), [](const nlohmann::json& value) { return value.is_number(); }))
            {
                continue;
            }
            if (const int k = AddShotIce({hole[0].get<float>(), hole[1].get<float>()}, std::clamp(hole[2].get<float>(), 0.2f, 2.0f)); k >= 0)
            {
                std::vector<SiteMap::IcePlace>& places = m_facility.Ice();
                places[static_cast<size_t>(k)].ice.strain = std::clamp(hole[3].get<float>(), 0.0f, 1.0f);
                ShowIce(k, places[static_cast<size_t>(k)].ice.strain, true);
            }
        }
    }
    if (!kept.contains("windows") || !kept["windows"].is_array())
    {
        return;
    }
    int broken = 0;
    for (const nlohmann::json& window : kept["windows"])
    {
        const int index = window.is_number_integer() ? window.get<int>() : -1;
        if (const FacilityMap::Glass* glass = m_facility.Window(index))
        {
            broken += ShowWindowBroken(index, glass->centre, glass->Through(), true) ? 1 : 0;
        }
    }
    if (broken > 0)
    {
        PRED_LOG_INFO(Gameplay, "{} window(s) still broken here", broken);
    }
}

bool PredationGame::PlaceKeptFauna(const nlohmann::json& kept)
{
    const auto place = [](const nlohmann::json& one)
    {
        const auto at = one.find("at");
        return at != one.end() && at->is_array() && at->size() == 3 ? glm::vec3((*at)[0].get<float>(), (*at)[1].get<float>(), (*at)[2].get<float>())
                                                                     : glm::vec3(0.0f);
    };
    if (const auto giant = kept.find("giant"); giant != kept.end() && giant->is_object())
    {
        SpawnGiant(giant->value("swims", false) ? GiantKind::Swimmer : GiantKind::Walker, giant->value("seed", 1u), place(*giant), giant->value("yaw", 0.0f));
        if (m_giant)
        {
            const float health = giant->value("health", 1.0f);
            if (health <= 0.0f)
            {
                m_giant->TakeDamage(1.0e9f, -1, 0.0f);
            }
            else
            {
                m_giant->SetHealth(health * m_giant->MaxHealth());
            }
        }
        return true;
    }
    const auto creatures = kept.find("creatures");
    const int count = creatures != kept.end() && creatures->is_array() ? static_cast<int>(creatures->size()) : 0;
    // One of them a tick
    const int k = m_faunaNext++;
    if (k >= count)
    {
        m_faunaAsLeft = false;
        return true;
    }
    const nlohmann::json& one = (*creatures)[static_cast<size_t>(k)];
    const uint32_t seed = one.value("seed", 1u);
    const float health = one.value("health", 1.0f);
    glm::vec3 at = place(one);
    // The living have moved about since
    if (health > 0.0f && !m_faunaAsLeft)
    {
        glm::vec3 elsewhere;
        if (FindUnseenPoint(seed ^ static_cast<uint32_t>(m_campaign.clock), elsewhere))
        {
            at = elsewhere;
        }
    }
    const int temperament = std::clamp(one.value("temperament", 0), 0, static_cast<int>(Temperament::Count) - 1);
    if (!SpawnCreature(seed, m_player.State().position, &at, static_cast<Temperament>(temperament), one.value("tough", 1.0f)))
    {
        PRED_LOG_WARN(AI, "One of what was here before found nowhere to be");
        return false;
    }
    Creature& creature = *m_creatures.back();
    if (health <= 0.0f)
    {
        creature.TakeDamage(1.0e9f, -1, creature.Position() + glm::vec3(0.0f, 1.0f, 0.0f), m_creatureClock);
    }
    else
    {
        creature.SetHealth(health * creature.MaxHealth());
    }
    PRED_LOG_INFO(AI, "The same one as before, seed {}: {}", seed, health <= 0.0f ? std::string("dead where it fell") : std::to_string(static_cast<int>(health * 100.0f)) + "% health");
    return false;
}

} // namespace pred
