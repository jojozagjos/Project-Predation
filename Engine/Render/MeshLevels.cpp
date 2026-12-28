#include "Engine/Render/MeshLevels.h"

#include "Engine/Core/Background.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>

namespace pred
{
MeshLevels MakeMeshLevels(const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices)
{
    // How far out each may be, in metres
    static constexpr std::array<float, MeshLevels::kMost> kErrors{0.012f, 0.04f, 0.13f, 0.4f};
    // One that saves less than this is left out
    constexpr float kWorth = 0.75f;
    MeshLevels made;
    if (vertices.empty())
    {
        return made;
    }
    made.indices = indices;
    // How it is lit and painted counts too, or both would jump where one level gives way to the next
    constexpr size_t kAttributes = 7;
    constexpr float kLit = 0.25f; // metres out that a whole unit of it counts as
    constexpr float kPainted = 0.5f;
    std::vector<float> attributes(vertices.size() * kAttributes);
    glm::vec3 low = vertices[0].position;
    glm::vec3 high = low;
    for (size_t v = 0; v < vertices.size(); ++v)
    {
        const MeshVertex& vertex = vertices[v];
        low = glm::min(low, vertex.position);
        high = glm::max(high, vertex.position);
        float* out = &attributes[v * kAttributes];
        for (int axis = 0; axis < 3; ++axis)
        {
            out[axis] = vertex.normal[axis];
        }
        for (int channel = 0; channel < 4; ++channel)
        {
            out[3 + channel] = static_cast<float>((vertex.color >> (8 * channel)) & 0xFFu) / 255.0f;
        }
    }
    // Weighed against positions as a share of its size
    const float size = std::max({high.x - low.x, high.y - low.y, high.z - low.z, 1.0e-4f});
    const float lit = kLit / size;
    const float painted = kPainted / size;
    const float weights[kAttributes] = {lit, lit, lit, painted, painted, painted, painted};
    std::vector<uint32_t> last = indices;
    std::vector<uint32_t> next;
    for (const float error : kErrors)
    {
        if (last.size() / 3 < MeshLevels::kFewestTriangles)
        {
            break;
        }
        next.resize(last.size());
        const size_t kept = meshopt_simplifyWithAttributes(next.data(), last.data(), last.size(), &vertices[0].position.x, vertices.size(), sizeof(MeshVertex),
                                                           attributes.data(), kAttributes * sizeof(float), weights, kAttributes, nullptr, 0, error,
                                                           meshopt_SimplifyErrorAbsolute | meshopt_SimplifyLockBorder | meshopt_SimplifyPrune, nullptr);
        if (kept == 0 || static_cast<float>(kept) > static_cast<float>(last.size()) * kWorth)
        {
            continue;
        }
        next.resize(kept);
        meshopt_optimizeVertexCache(next.data(), next.data(), kept, vertices.size());
        // Made from the one before it, so out by as much as both
        const float before = made.count > 0 ? made.level[static_cast<size_t>(made.count - 1)].error : 0.0f;
        made.level[static_cast<size_t>(made.count++)] = {static_cast<uint32_t>(made.indices.size()), static_cast<uint32_t>(kept), before + error};
        made.indices.insert(made.indices.end(), next.begin(), next.end());
        last = next;
    }
    return made;
}

MeshLevels MakeCardLevels(const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices)
{
    // One card in so many, how much bigger, and how far out that counts as
    struct Thinner
    {
        uint32_t of;
        float bigger;
        float error;
    };
    static constexpr std::array<Thinner, 3> kThinner{{{2, 1.32f, 0.075f}, {4, 1.75f, 0.16f}, {8, 2.3f, 0.32f}}};
    MeshLevels made;
    made.indices = indices;
    for (const Thinner& thinner : kThinner)
    {
        const auto first = static_cast<uint32_t>(made.indices.size());
        for (size_t i = 0; i + 6 <= indices.size(); i += 6)
        {
            uint32_t low = indices[i];
            uint32_t high = indices[i];
            for (size_t k = 1; k < 6; ++k)
            {
                low = std::min(low, indices[i + k]);
                high = std::max(high, indices[i + k]);
            }
            if (high - low != 3)
            {
                return {}; // not all cards
            }
            uint32_t roll = static_cast<uint32_t>(i / 6) * 2654435761u;
            roll ^= roll >> 15;
            // The finer level has every card of the coarser
            if (roll % thinner.of != 0)
            {
                continue;
            }
            glm::vec3 middle{0.0f};
            for (uint32_t v = low; v <= high; ++v)
            {
                middle += vertices[v].position * 0.25f;
            }
            const auto base = static_cast<uint32_t>(made.vertices.size());
            for (uint32_t v = low; v <= high; ++v)
            {
                MeshVertex bigger = vertices[v];
                bigger.position = middle + (bigger.position - middle) * thinner.bigger;
                made.vertices.push_back(bigger);
            }
            for (size_t k = 0; k < 6; ++k)
            {
                made.indices.push_back(base + indices[i + k] - low);
            }
        }
        const auto count = static_cast<uint32_t>(made.indices.size()) - first;
        if (count == 0)
        {
            break;
        }
        made.level[static_cast<size_t>(made.count++)] = {first, count, thinner.error};
    }
    return made;
}

void MeshLevelMaker::Want(uint64_t serial, std::vector<MeshVertex> vertices, std::vector<uint32_t> indices)
{
    Queue({serial, std::move(vertices), std::move(indices), false});
}

void MeshLevelMaker::WantCards(uint64_t serial, std::vector<MeshVertex> vertices, std::vector<uint32_t> indices)
{
    Queue({serial, std::move(vertices), std::move(indices), true});
}

void MeshLevelMaker::Queue(Job job)
{
    {
        const std::lock_guard lock(m_mutex);
        m_jobs.insert_or_assign(job.serial, std::move(job));
        if (m_threads.empty())
        {
            m_stop = false;
            const unsigned count = std::clamp(std::thread::hardware_concurrency() / 5u, 1u, 3u);
            for (unsigned i = 0; i < count; ++i)
            {
                m_threads.emplace_back([this] { Run(); });
            }
        }
    }
    m_wake.notify_one();
}

void MeshLevelMaker::Drop(uint64_t serial)
{
    std::map<uint64_t, Job>::node_type gone;
    const std::lock_guard lock(m_mutex);
    gone = m_jobs.extract(serial);
}

size_t MeshLevelMaker::Waiting() const
{
    const std::lock_guard lock(m_mutex);
    return m_jobs.size();
}

bool MeshLevelMaker::Take(Made& made)
{
    const std::lock_guard lock(m_mutex);
    if (m_made.empty())
    {
        return false;
    }
    made = std::move(m_made.front());
    m_made.pop_front();
    return true;
}

void MeshLevelMaker::Stop()
{
    {
        const std::lock_guard lock(m_mutex);
        m_stop = true;
        m_jobs.clear();
    }
    m_wake.notify_all();
    for (std::thread& thread : m_threads)
    {
        thread.join();
    }
    m_threads.clear();
    m_made.clear();
}

void MeshLevelMaker::Run()
{
    const Background background;
    for (;;)
    {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [this] { return m_stop || !m_jobs.empty(); });
            if (m_stop)
            {
                return;
            }
            job = std::move(m_jobs.begin()->second);
            m_jobs.erase(m_jobs.begin());
        }
        MeshLevels levels = job.cards ? MakeCardLevels(job.vertices, job.indices) : MakeMeshLevels(job.vertices, job.indices);
        if (levels.count > 0)
        {
            const std::lock_guard lock(m_mutex);
            m_made.push_back({job.serial, std::move(levels)});
        }
    }
}

} // namespace pred
