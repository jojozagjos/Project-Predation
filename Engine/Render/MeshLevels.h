#pragma once

#include "Engine/Render/MeshVertex.h"

#include <glm/vec3.hpp>

#include <array>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace pred
{
// A mesh with fewer triangles, for further off: a run of its indices, over the same vertices
struct MeshLevel
{
    uint32_t first = 0;
    uint32_t count = 0;
    float error = 0.0f; // the most any of it is out by, in the mesh's own units
};

struct MeshLevels
{
    static constexpr size_t kMost = 4;
    static constexpr size_t kFewestTriangles = 300; // not worth it for less
    std::vector<uint32_t> indices;                  // the mesh's own and then every level's, one after another
    std::vector<MeshVertex> vertices;               // their own, or empty for the mesh's
    std::array<MeshLevel, kMost> level;
    int count = 0;
};

MeshLevels MakeMeshLevels(const std::vector<glm::vec3>& positions, const std::vector<uint32_t>& indices);
// Of flat cards: fewer of them, and bigger
MeshLevels MakeCardLevels(const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices);

// Makes them on a thread of its own
class MeshLevelMaker
{
public:
    struct Made
    {
        uint64_t serial = 0; // whose
        MeshLevels levels;
    };

    ~MeshLevelMaker() { Stop(); }
    void Want(uint64_t serial, std::vector<glm::vec3> positions, std::vector<uint32_t> indices);
    void WantCards(uint64_t serial, std::vector<MeshVertex> vertices, std::vector<uint32_t> indices);
    // One that is done, if there is one
    bool Take(Made& made);
    void Stop();

private:
    struct Job
    {
        uint64_t serial = 0;
        std::vector<glm::vec3> positions;
        std::vector<uint32_t> indices;
        std::vector<MeshVertex> cards;
    };
    void Queue(Job job);
    void Run();

    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Job> m_jobs;
    std::deque<Made> m_made;
    bool m_stop = false;
};

} // namespace pred
