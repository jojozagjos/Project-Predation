#include "Game/World/ShipPanels.h"

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace pred
{
namespace ShipPanels
{
namespace
{
constexpr float kBay = 1.5f;        // from one frame to the next, about
constexpr float kFrameWide = 0.1f;
constexpr float kFrameDeep = 0.06f;
constexpr float kPanelDeep = 0.022f;
constexpr float kStripDeep = 0.036f;
constexpr float kSlopeHigh = 0.28f;
constexpr float kSlopeOut = 0.26f;
constexpr float kBeamDeep = 0.1f;
constexpr float kBeamWide = 0.14f;
constexpr float kThin = 0.1f; // what stands no further out than this hangs on the wall

struct Triangle
{
    std::array<glm::vec3, 3> at;
    glm::vec3 normal{0.0f};
};

// A stretch of a wall as a room sees it
struct Run
{
    glm::vec3 origin{0.0f}; // on its face, at the floor
    glm::vec3 along{0.0f};
    glm::vec3 out{0.0f};
    float from = 0.0f;
    float to = 0.0f;
    float high = 0.0f; // from the floor to the ceiling
    size_t room = 0;
};

// On a wall: along it, up it
struct Taken
{
    glm::vec2 min{0.0f};
    glm::vec2 max{0.0f};
};

void Quad(MeshData& mesh, std::array<glm::vec3, 4> at, const glm::vec3& towards)
{
    glm::vec3 normal = glm::cross(at[1] - at[0], at[2] - at[0]);
    const float length = glm::length(normal);
    if (length < 1.0e-7f)
    {
        return;
    }
    normal /= length;
    if (glm::dot(normal, towards) < 0.0f)
    {
        std::swap(at[1], at[3]);
        normal = -normal;
    }
    const glm::vec3 side = std::abs(normal.y) > 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), normal));
    const glm::vec3 up = glm::cross(normal, side);
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (const glm::vec3& corner : at)
    {
        MeshVertex vertex;
        vertex.position = corner;
        vertex.normal = normal;
        vertex.uv = {glm::dot(corner, side), -glm::dot(corner, up)};
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

// A panel standing out of a face, its edges sloped back to it
void Raised(MeshData& mesh, const glm::vec3& corner, const glm::vec3& u, const glm::vec3& v, const glm::vec3& out, float u0, float u1, float v0, float v1, float deep, float edge)
{
    const auto at = [&](float a, float b, float d) { return corner + u * a + v * b + out * d; };
    const std::array<glm::vec3, 4> foot{at(u0, v0, 0.0f), at(u1, v0, 0.0f), at(u1, v1, 0.0f), at(u0, v1, 0.0f)};
    const std::array<glm::vec3, 4> face{at(u0 + edge, v0 + edge, deep), at(u1 - edge, v0 + edge, deep), at(u1 - edge, v1 - edge, deep), at(u0 + edge, v1 - edge, deep)};
    Quad(mesh, face, out);
    const std::array<glm::vec3, 4> ways{-v, u, v, -u};
    for (size_t k = 0; k < 4; ++k)
    {
        const size_t next = (k + 1) % 4;
        Quad(mesh, {foot[k], foot[next], face[next], face[k]}, ways[k] * deep + out * edge);
    }
}

bool In(const Box& box, const glm::vec3& at)
{
    return glm::all(glm::greaterThan(at, box.min)) && glm::all(glm::lessThan(at, box.max));
}

int RoomAt(const std::vector<Box>& rooms, const glm::vec3& at)
{
    for (size_t i = 0; i < rooms.size(); ++i)
    {
        if (In(rooms[i], at))
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::vector<Run> Runs(const Plan& plan)
{
    std::vector<Run> runs;
    constexpr float kStep = 0.05f;
    for (const Box& wall : plan.walls)
    {
        for (int side = 0; side < 4; ++side)
        {
            const int thin = side < 2 ? 0 : 2;
            const int wide = 2 - thin;
            const bool high = side % 2 == 1;
            glm::vec3 out{0.0f};
            out[thin] = high ? 1.0f : -1.0f;
            const float face = high ? wall.max[thin] : wall.min[thin];
            glm::vec3 at{0.0f};
            at[thin] = face + out[thin] * 0.04f;
            // A wall's foot is under its floor
            at.y = wall.min.y < -0.01f ? 1.3f : wall.min.y + 1.3f;
            int room = -1;
            float from = 0.0f;
            const auto end = [&](float to)
            {
                if (room >= 0 && to - from > 0.02f)
                {
                    const Box& of = plan.rooms[static_cast<size_t>(room)];
                    if (wall.min.y <= of.min.y + 0.02f && wall.max.y >= of.max.y - 0.02f)
                    {
                        Run run;
                        run.origin[thin] = face;
                        run.origin.y = of.min.y;
                        run.along[wide] = 1.0f;
                        run.out = out;
                        run.from = from;
                        run.to = to;
                        run.high = of.max.y - of.min.y;
                        run.room = static_cast<size_t>(room);
                        runs.push_back(run);
                    }
                }
                room = -1;
            };
            const int steps = std::max(1, static_cast<int>(std::ceil((wall.max[wide] - wall.min[wide]) / kStep - 0.01f)));
            const float step = (wall.max[wide] - wall.min[wide]) / static_cast<float>(steps);
            for (int i = 0; i < steps; ++i)
            {
                at[wide] = wall.min[wide] + (static_cast<float>(i) + 0.5f) * step;
                const int here = RoomAt(plan.rooms, at);
                if (here != room)
                {
                    end(wall.min[wide] + static_cast<float>(i) * step);
                    room = here;
                    from = wall.min[wide] + static_cast<float>(i) * step;
                }
            }
            end(wall.max[wide]);
        }
    }
    // Those a wall was made of in pieces, as one
    for (size_t i = 0; i < runs.size(); ++i)
    {
        for (size_t j = i + 1; j < runs.size();)
        {
            Run& a = runs[i];
            const Run& b = runs[j];
            if (a.room == b.room && a.out == b.out && glm::distance(a.origin, b.origin) < 0.003f && a.from <= b.to + 0.01f && b.from <= a.to + 0.01f)
            {
                a.from = std::min(a.from, b.from);
                a.to = std::max(a.to, b.to);
                runs.erase(runs.begin() + static_cast<ptrdiff_t>(j));
                j = i + 1;
                continue;
            }
            ++j;
        }
    }
    return runs;
}

std::vector<Triangle> Triangles(const ModelAsset& model)
{
    std::vector<Triangle> made;
    for (const ModelPart& part : model.parts)
    {
        const auto starts = [&](const char* with) { return part.name.rfind(with, 0) == 0; };
        if (!part.visible || starts("solid_") || starts("room_") || starts("door_") || starts("window_") || starts("well_") || starts("stairs_") || starts("shaft_") || starts("ladder_"))
        {
            continue;
        }
        const MeshData mesh = model.BuildPartMesh(part);
        const glm::mat4 place = model.PartMatrixAt(part, nullptr, 0.0f);
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            Triangle triangle;
            glm::vec3 normal{0.0f};
            for (size_t k = 0; k < 3; ++k)
            {
                const MeshVertex& vertex = mesh.vertices[mesh.indices[i + k]];
                triangle.at[k] = glm::vec3(place * glm::vec4(vertex.position, 1.0f));
                normal += glm::vec3(place * glm::vec4(vertex.normal, 0.0f));
            }
            const float length = glm::length(normal);
            triangle.normal = length > 1.0e-6f ? normal / length : glm::vec3(0.0f);
            made.push_back(triangle);
        }
    }
    return made;
}

bool Free(const std::vector<Taken>& taken, float u0, float u1, float v0, float v1)
{
    return std::none_of(taken.begin(), taken.end(), [&](const Taken& t) { return t.min.x < u1 && t.max.x > u0 && t.min.y < v1 && t.max.y > v0; });
}

// The stretches of from..to that nothing is in, v0..v1 up the wall
std::vector<glm::vec2> Stretches(const std::vector<Taken>& taken, float from, float to, float v0, float v1)
{
    std::vector<glm::vec2> left{{from, to}};
    for (const Taken& t : taken)
    {
        if (t.min.y >= v1 || t.max.y <= v0)
        {
            continue;
        }
        std::vector<glm::vec2> next;
        for (const glm::vec2& span : left)
        {
            if (t.max.x <= span.x || t.min.x >= span.y)
            {
                next.push_back(span);
                continue;
            }
            if (t.min.x > span.x)
            {
                next.push_back({span.x, t.min.x});
            }
            if (t.max.x < span.y)
            {
                next.push_back({t.max.x, span.y});
            }
        }
        left = std::move(next);
    }
    return left;
}
} // namespace

std::vector<Piece> Lay(const Plan& plan, const ModelAsset* fittings)
{
    const std::vector<Run> runs = Runs(plan);
    const std::vector<Triangle> triangles = fittings != nullptr ? Triangles(*fittings) : std::vector<Triangle>{};
    std::vector<std::array<MeshData, kKinds>> rooms(plan.rooms.size());
    const auto bare = [&](size_t room)
    { return std::any_of(plan.bare.begin(), plan.bare.end(), [&](const Box& box) { return In(box, (plan.rooms[room].min + plan.rooms[room].max) * 0.5f); }); };

    for (const Run& run : runs)
    {
        const glm::vec3 up{0.0f, 1.0f, 0.0f};
        const float face = glm::dot(run.origin, run.out);
        std::vector<Taken> hung;  // on the wall
        std::vector<Taken> above; // where the slope goes
        const float slope = run.high - kSlopeHigh;
        const auto note = [&](const glm::vec3& lo, const glm::vec3& hi, float near, float far, float around)
        {
            const float a = std::min(glm::dot(lo, run.along), glm::dot(hi, run.along)) - around;
            const float b = std::max(glm::dot(lo, run.along), glm::dot(hi, run.along)) + around;
            const float y0 = lo.y - run.origin.y - around;
            const float y1 = hi.y - run.origin.y + around;
            if (b < run.from || a > run.to || far < -0.02f || y1 < 0.0f || y0 > run.high)
            {
                return;
            }
            if (far < kThin)
            {
                hung.push_back({{a, y0}, {b, y1}});
            }
            if (near < kSlopeOut && y1 > slope)
            {
                above.push_back({{a, y0}, {b, y1}});
            }
        };
        for (const Triangle& triangle : triangles)
        {
            const float d0 = glm::dot(triangle.at[0], run.out) - face;
            const float d1 = glm::dot(triangle.at[1], run.out) - face;
            const float d2 = glm::dot(triangle.at[2], run.out) - face;
            const float near = std::min(d0, std::min(d1, d2));
            const float far = std::max(d0, std::max(d1, d2));
            // The back of something is behind it
            if (near > kSlopeOut || far < -0.02f || (far < 0.02f && glm::dot(triangle.normal, run.out) < 0.3f))
            {
                continue;
            }
            note(glm::min(triangle.at[0], glm::min(triangle.at[1], triangle.at[2])), glm::max(triangle.at[0], glm::max(triangle.at[1], triangle.at[2])), near, far, 0.03f);
        }
        if (fittings != nullptr)
        {
            // What the game hangs there itself: screens, controls
            for (const ModelSocket& socket : fittings->sockets)
            {
                const float off = glm::dot(socket.position, run.out) - face;
                if (std::abs(off) < 0.16f && socket.name.rfind("lamp_ceiling", 0) != 0)
                {
                    const glm::vec3 around = glm::abs(run.along) * 0.42f + glm::vec3(0.0f, 0.42f, 0.0f);
                    note(socket.position - around, socket.position + around, 0.0f, 0.0f, 0.0f);
                }
            }
        }
        for (const Box& box : plan.clear)
        {
            const float a = glm::dot(box.min, run.out) - face;
            const float b = glm::dot(box.max, run.out) - face;
            if (std::max(a, b) > -0.05f && std::min(a, b) < kSlopeOut)
            {
                note(box.min, box.max, 0.0f, 0.0f, 0.0f);
            }
        }

        // The slope, from one end of the wall to the other
        const auto place = [&](float u, float v, float d) { return glm::vec3(run.origin + run.along * u + up * v + run.out * d); };
        std::array<MeshData, kKinds>& into = rooms[run.room];
        MeshData& sloped = into[static_cast<size_t>(Kind::Slope)];
        for (const glm::vec2& span : Stretches(above, run.from, run.to, slope, run.high))
        {
            if (span.y - span.x < 0.3f)
            {
                continue;
            }
            Quad(sloped, {place(span.x, slope, 0.0f), place(span.y, slope, 0.0f), place(span.y, run.high, kSlopeOut), place(span.x, run.high, kSlopeOut)}, run.out - up);
            for (const float end : {span.x, span.y})
            {
                const std::array<glm::vec3, 3> cap{place(end, slope, 0.0f), place(end, run.high, kSlopeOut), place(end, run.high, 0.0f)};
                Quad(sloped, {cap[0], cap[1], cap[2], cap[2]}, end == span.x ? -run.along : run.along);
            }
        }
        if (bare(run.room))
        {
            continue;
        }

        // In from a corner by a little, and from a doorway by its frame
        const auto inset = [&](float end, float way)
        {
            const glm::vec3 beyond = run.origin + run.along * (end + way * 0.03f) + up * 1.3f + run.out * 0.04f;
            return RoomAt(plan.rooms, beyond) < 0 ? 0.035f : 0.17f;
        };
        const float from = run.from + inset(run.from, -1.0f);
        const float to = run.to - inset(run.to, 1.0f);
        if (to - from < 0.3f)
        {
            continue;
        }
        const float half = kFrameWide * 0.5f;
        const float top = slope + kSlopeHigh * (kFrameDeep + 0.01f) / kSlopeOut;
        std::vector<float> frames;
        const int bays = std::max(1, static_cast<int>(std::lround((to - from) / kBay)));
        for (int i = 1; i < bays; ++i)
        {
            const float wants = from + (to - from) * static_cast<float>(i) / static_cast<float>(bays);
            for (const float off : {0.0f, 0.1f, -0.1f, 0.2f, -0.2f, 0.3f, -0.3f, 0.4f, -0.4f})
            {
                if (Free(hung, wants + off - half, wants + off + half, 0.0f, top) && Free(above, wants + off - half, wants + off + half, slope, run.high))
                {
                    frames.push_back(wants + off);
                    break;
                }
            }
        }
        for (const float at : frames)
        {
            Raised(into[static_cast<size_t>(Kind::Frame)], run.origin, run.along, up, run.out, at - half, at + half, 0.0f, top, kFrameDeep, 0.014f);
        }
        for (size_t i = 0; i <= frames.size(); ++i)
        {
            const float a = i == 0 ? from : frames[i - 1] + half + 0.012f;
            const float b = i == frames.size() ? to : frames[i] - half - 0.012f;
            const auto panel = [&](Kind kind, float v0, float v1, float deep, float edge, bool split)
            {
                const std::vector<glm::vec2> spans = split ? Stretches(hung, a, b, v0, v1) : Free(hung, a, b, v0, v1) ? std::vector<glm::vec2>{{a, b}} : std::vector<glm::vec2>{};
                for (const glm::vec2& span : spans)
                {
                    if (span.y - span.x > 0.16f)
                    {
                        Raised(into[static_cast<size_t>(kind)], run.origin, run.along, up, run.out, span.x, span.y, v0, v1, deep, edge);
                    }
                }
            };
            panel(Kind::Lower, 0.13f, 1.02f, kPanelDeep, 0.018f, true);
            panel(Kind::Strip, 1.045f, 1.145f, kStripDeep, 0.012f, true);
            if (plan.uppers)
            {
                panel(Kind::Upper, 1.17f, slope - 0.02f, kPanelDeep, 0.018f, false);
            }
        }
    }

    // Beams across the shorter way of each room
    for (size_t i = 0; i < plan.rooms.size(); ++i)
    {
        const Box& room = plan.rooms[i];
        const glm::vec3 size = room.max - room.min;
        const int over = size.x <= size.z ? 0 : 2;
        const int down = 2 - over;
        if (size[over] > 8.0f || size[down] < 2.4f || bare(i))
        {
            continue;
        }
        const int count = static_cast<int>(std::lround(size[down] / 1.9f)) - 1;
        for (int k = 1; k <= count; ++k)
        {
            const float wants = room.min[down] + size[down] * static_cast<float>(k) / static_cast<float>(count + 1);
            for (const float off : {0.0f, 0.15f, -0.15f, 0.3f, -0.3f, 0.45f, -0.45f, 0.6f, -0.6f})
            {
                Box beam{room.min, room.max};
                beam.min.y = room.max.y - kBeamDeep - 0.04f;
                beam.min[down] = wants + off - kBeamWide * 0.5f - 0.06f;
                beam.max[down] = wants + off + kBeamWide * 0.5f + 0.06f;
                const auto meets = [&](const glm::vec3& lo, const glm::vec3& hi) { return glm::all(glm::lessThan(lo, beam.max)) && glm::all(glm::greaterThan(hi, beam.min)); };
                bool clear = std::none_of(plan.clear.begin(), plan.clear.end(), [&](const Box& box) { return meets(box.min, box.max); });
                clear = clear && std::none_of(triangles.begin(), triangles.end(), [&](const Triangle& t)
                                              { return meets(glm::min(t.at[0], glm::min(t.at[1], t.at[2])), glm::max(t.at[0], glm::max(t.at[1], t.at[2]))); });
                if (fittings != nullptr)
                {
                    clear = clear && std::none_of(fittings->sockets.begin(), fittings->sockets.end(), [&](const ModelSocket& socket)
                                                  { return socket.name.rfind("lamp_", 0) == 0 && meets(socket.position - glm::vec3(0.55f, 0.2f, 0.55f), socket.position + glm::vec3(0.55f, 0.05f, 0.55f)); });
                }
                if (!clear)
                {
                    continue;
                }
                glm::vec3 along{0.0f};
                along[over] = 1.0f;
                glm::vec3 across{0.0f};
                across[down] = 1.0f;
                glm::vec3 corner{0.0f, room.max.y, 0.0f};
                Raised(rooms[i][static_cast<size_t>(Kind::Beam)], corner, along, across, {0.0f, -1.0f, 0.0f}, room.min[over], room.max[over], wants + off - kBeamWide * 0.5f,
                       wants + off + kBeamWide * 0.5f, kBeamDeep, 0.014f);
                break;
            }
        }
    }

    std::vector<Piece> pieces;
    for (std::array<MeshData, kKinds>& room : rooms)
    {
        for (size_t kind = 0; kind < room.size(); ++kind)
        {
            if (!room[kind].indices.empty())
            {
                pieces.push_back({static_cast<Kind>(kind), std::move(room[kind])});
            }
        }
    }
    return pieces;
}
} // namespace ShipPanels
} // namespace pred
