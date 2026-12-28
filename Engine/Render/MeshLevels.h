#pragma once

#include "Engine/Render/MeshVertex.h"

#include <glm/vec3.hpp>

#include <array>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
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

MeshLevels MakeMeshLevels(const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices);
// Of flat cards: fewer of them, and bigger
MeshLevels MakeCardLevels(const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices);

// Makes them on threads of its own, one or as many as three with cores to spare
class MeshLevelMaker
{
public:
    struct Made
    {
        uint64_t serial = 0; // whose
        MeshLevels levels;
    };

    ~MeshLevelMaker() { Stop(); }
    void Want(uint64_t serial, std::vector<MeshVertex> vertices, std::vector<uint32_t> indices);
    void WantCards(uint64_t serial, std::vector<MeshVertex> vertices, std::vector<uint32_t> indices);
    // No longer wanted: its mesh is gone
    void Drop(uint64_t serial);
    size_t Waiting() const;
    // One that is done, if there is one
    bool Take(Made& made);
    void Stop();

private:
    struct Job
    {
        uint64_t serial = 0;
        std::vector<MeshVertex> vertices;
        std::vector<uint32_t> indices;
        bool cards = false;
    };
    void Queue(Job job);
    void Run();

    std::vector<std::thread> m_threads;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::map<uint64_t, Job> m_jobs; // the first asked for first
    std::deque<Made> m_made;
    bool m_stop = false;
};

} // namespace pred
