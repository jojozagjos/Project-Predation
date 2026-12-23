#pragma once

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pred
{
class DebugDraw;

// Where something of a given size can walk, and how to get from one place to another
struct NavSettings
{
    float agentHeight = 1.5f;
    float agentRadius = 0.35f;
    // Floor with at least this much room above it, but less than `agentHeight`, is a crawlspace
    float crawlHeight = 1.0f;
    // Floor that can be stood on but has a roof lower than this over it
    float roomyHeight = 2.5f;
    // The tallest step it can walk up without climbing, and the steepest slope it can walk
    float agentMaxClimb = 0.45f;
    float agentMaxSlopeDegrees = 46.0f;
    // How finely the level is sampled
    float cellSize = 0.12f;
    float cellHeight = 0.08f;
    // Where nothing crawls: middles, and how far round them in w
    std::vector<glm::vec4> noCrawl;
};

class NavMesh
{
public:
    // Jumps across a ledge, by how high
    static constexpr uint16_t kJumpLow = 0x02;
    static constexpr uint16_t kJumpMid = 0x04;  // up to nearly two metres
    static constexpr uint16_t kJumpHigh = 0x08; // up to two and three quarters
    static constexpr uint16_t kDrop = 0x10;     // down from somewhere too high to get back up
    static constexpr uint16_t kAllJumps = kJumpLow | kJumpMid | kJumpHigh | kDrop;
    // Floor too low to stand on, only to crawl along
    static constexpr uint16_t kCrawl = 0x20;
    // Up or down a ladder
    static constexpr uint16_t kLadder = 0x40;
    // A body too big for a door
    static constexpr uint16_t kTall = 0x80;
    // A lift between two of its stops
    static constexpr uint16_t kLift = 0x200;
    // Through a window, whole or already broken
    static constexpr uint16_t kWindow = 0x400;
    static constexpr uint16_t kWindowOpen = 0x800;
    // And a big one
    static constexpr uint16_t kWindowWide = 0x1000;
    static constexpr uint16_t kWindowWideOpen = 0x2000;

    // A way between two floors given to the mesh
    struct Link
    {
        glm::vec3 from{0.0f};
        glm::vec3 to{0.0f};
        uint16_t flag = kLadder;
    };

    NavMesh();
    ~NavMesh();
    NavMesh(const NavMesh&) = delete;
    NavMesh& operator=(const NavMesh&) = delete;

    // Builds from a triangle soup in world space, three corners per triangle
    bool Build(const std::vector<glm::vec3>& triangles, const NavSettings& settings,
               std::string* error = nullptr, const std::vector<Link>& links = {});
    bool Valid() const;
    const NavSettings& Settings() const { return m_settings; }
    size_t PolygonCount() const;

    bool NearestPoint(const glm::vec3& near, float reach, glm::vec3& out, uint16_t allowed = 0) const;

    // A route from `from` to `to`, as the corners to walk between
    bool FindPath(const glm::vec3& from, const glm::vec3& to, std::vector<glm::vec3>& corners,
                  bool* reached = nullptr, std::vector<uint8_t>* jumps = nullptr, uint16_t allowed = kAllJumps) const;

    // How many jumps were found across ledges when it was built, for the log and the tests
    size_t JumpCount() const;

    // Takes the other mesh's data, and gives it this one's
    void Swap(NavMesh& other);

    // Whether walking in a straight line from `from` to `to` stays on the mesh the whole way
    bool StraightWalk(const glm::vec3& from, const glm::vec3& to) const;

    // Where a body at `from` ends up trying to walk to `to` this tick
    bool MoveAlongSurface(const glm::vec3& from, const glm::vec3& to, glm::vec3& out, uint16_t allowed = 0) const;

    // A random point on the mesh within `radius` of `centre` that can be walked to from it
    bool RandomPointNear(const glm::vec3& centre, float radius, uint32_t& seed, glm::vec3& out,
                         uint16_t allowed = 0) const;

    // Whether a point is on crawlspace floor
    bool InCrawlspace(const glm::vec3& point) const;
    // Where the crawlspaces open onto floor that can be stood on
    const std::vector<glm::vec3>& CrawlMouths() const;

    // The mesh as lines, for the navigation debug view
    void Draw(DebugDraw& draw) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    NavSettings m_settings;
};

} // namespace pred
