#include "Game/Creature/Giant.h"

#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>

// A strider's strands: arms with a mind of their own, moved along their whole length

namespace pred
{
namespace
{
constexpr float kTau = glm::two_pi<float>();
constexpr float kSeated = 1.6f;       // how deep its root is in the skin, in its own thicknesses
constexpr float kMostStretch = 1.35f; // how far one draws out past its resting length
constexpr float kTorn = 1.2f;         // past that, whatever has caught a link of it lets go
constexpr size_t kCoil = 5;          // the links wound round what it holds

glm::quat Yawed(float yaw)
{
    return glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
}

glm::vec3 Unit(const glm::vec3& v, const glm::vec3& otherwise)
{
    const float length = glm::length(v);
    return length > 1.0e-4f ? v / length : otherwise;
}

float LengthOf(const std::vector<glm::vec3>& line)
{
    float length = 0.0f;
    for (size_t k = 0; k + 1 < line.size(); ++k)
    {
        length += glm::distance(line[k], line[k + 1]);
    }
    return length;
}

// So far along it
glm::vec3 Along(const std::vector<glm::vec3>& line, float far)
{
    for (size_t k = 0; k + 1 < line.size(); ++k)
    {
        const float length = glm::distance(line[k], line[k + 1]);
        if (far <= length)
        {
            return glm::mix(line[k], line[k + 1], std::max(far, 0.0f) / std::max(length, 1.0e-5f));
        }
        far -= length;
    }
    return line.back();
}

float FlatAway(const glm::vec3& a, const glm::vec3& b)
{
    return glm::length(glm::vec2(a.x - b.x, a.z - b.z));
}

// `from` turned towards `to` by at most `most` radians
glm::vec3 Towards(const glm::vec3& from, const glm::vec3& to, float most)
{
    const float angle = std::acos(std::clamp(glm::dot(from, to), -1.0f, 1.0f));
    if (angle <= most)
    {
        return to;
    }
    const glm::vec3 axis = Unit(glm::cross(from, to), glm::abs(from.y) < 0.9f ? glm::normalize(glm::cross(from, glm::vec3(0.0f, 1.0f, 0.0f))) : glm::vec3(1.0f, 0.0f, 0.0f));
    return glm::normalize(glm::angleAxis(most, axis) * from);
}
} // namespace

float Giant::StrandReach(size_t strand) const
{
    return strand < m_strands.size() ? m_strands[strand].length * static_cast<float>(m_strands[strand].points.size() - 1) : 0.0f;
}

void Giant::LayStrand(const Strand& strand, const glm::vec3& outward, const std::vector<glm::vec3>& through, const StrandLay& lay, std::vector<glm::vec3>& out) const
{
    const size_t links = strand.points.size() - 1;
    const float step = strand.length * strand.stretch;
    out.resize(links + 1);
    out[0] = strand.points[0];
    glm::vec3 at = out[0];
    glm::vec3 way = outward;
    size_t next = 0;
    size_t arrived = links;
    float left = glm::distance(at, through.front());
    for (size_t k = 0; k + 1 < through.size(); ++k)
    {
        left += glm::distance(through[k], through[k + 1]);
    }
    const glm::vec3 across = Unit(lay.side, glm::vec3(1.0f, 0.0f, 0.0f));
    for (size_t i = 1; i <= links; ++i)
    {
        const float u = static_cast<float>(i) / static_cast<float>(links);
        while (next + 1 < through.size() && glm::distance(at, through[next]) < step * 0.8f)
        {
            left -= glm::distance(through[next], through[next + 1]);
            ++next;
        }
        const glm::vec3 to = through[next] - at;
        const float near = glm::length(to);
        const bool last = next + 1 >= through.size();
        if (arrived < links || (last && near < step * 0.6f))
        {
            // Past where it is going, curled over
            arrived = std::min(arrived, i - 1);
            way = glm::normalize(glm::angleAxis(lay.curl, across) * way);
        }
        else
        {
            const float spare = static_cast<float>(links + 1 - i) * step - lay.kept * step;
            float beyond = near;
            for (size_t k = next; k + 1 < through.size(); ++k)
            {
                beyond += glm::distance(through[k], through[k + 1]);
            }
            // Its slack taken up in bends that run down it: this far off the straight way there, it uses up just what it has
            const float off = std::min(std::acos(std::clamp(beyond / std::max(spare, 1.0e-3f), 0.0f, 1.0f)) * 1.25f, lay.sway) + lay.ripple * u;
            const float wave = kTau * lay.waves * u - lay.clock + strand.phase;
            const glm::vec3 straight = Unit(to, way);
            const glm::vec3 one = Unit(glm::cross(straight, across), glm::vec3(0.0f, 0.0f, 1.0f));
            const glm::vec3 two = glm::cross(straight, one);
            const glm::vec3 bent = glm::angleAxis(off * std::sin(wave), one) * (glm::angleAxis(off * 0.45f * std::cos(wave * 0.7f + 1.3f), two) * straight);
            way = Towards(way, glm::normalize(bent), lay.bend);
        }
        at += way * step;
        out[i] = at;
    }
    // On the spot, whatever the bends left over
    const size_t end = std::min(arrived, links - std::min(static_cast<size_t>(lay.kept), links - 1));
    const glm::vec3 miss = through.back() - out[end];
    const float most = step * 2.5f;
    const glm::vec3 moved = glm::length(miss) > most ? miss * (most / glm::length(miss)) : miss;
    for (size_t i = 1; i <= links; ++i)
    {
        out[i] += moved * glm::smoothstep(0.0f, 1.0f, std::min(static_cast<float>(i) / static_cast<float>(std::max<size_t>(end, 1)), 1.0f));
    }
}

void Giant::FollowFeeler(const GiantWorld& world, const glm::vec3& tip)
{
    const glm::vec3 door = FeelDoor();
    if (m_feelTrail.empty())
    {
        // Straight out from the way in, on the side it stands
        const glm::vec3 stood = Unit(glm::vec3(m_position.x - door.x, 0.0f, m_position.z - door.z), glm::vec3(0.0f, 0.0f, 1.0f));
        m_feelOut = stood;
        float best = -2.0f;
        for (int k = 0; k < 4 && world.roofed; ++k)
        {
            const float a = kTau * static_cast<float>(k) / 4.0f;
            const glm::vec3 way{std::round(std::cos(a)), 0.0f, std::round(std::sin(a))};
            // Square to the wall it is in
            const float good = glm::dot(way, stood) + (world.roofed(door - way * 0.9f) ? 3.0f : 0.0f);
            if (!world.roofed(door + way * 1.6f) && good > best)
            {
                best = good;
                m_feelOut = way;
            }
        }
        m_feelTrail.push_back(door);
    }
    // Straight in past the wall before it turns anywhere
    const glm::vec3 past = door - m_feelOut * kFeelPast;
    if (m_feelTrail.size() == 2 && glm::distance(m_feelTrail[1], past) > 0.05f && glm::dot(door - tip, m_feelOut) > kFeelPast * 0.95f)
    {
        m_feelTrail.insert(m_feelTrail.begin() + 1, past);
    }
    const size_t kept = m_feelTrail.size() > 2 ? 2 : 1;
    // Its end goes with the tip, and wherever that turned a corner is kept
    const auto straight = [&](const glm::vec3& from) { return glm::distance(from, tip) < 0.9f || (world.clear && world.clear(from, tip)); };
    if (m_feelTrail.size() <= kept || !straight(m_feelTrail[m_feelTrail.size() - 2]))
    {
        m_feelTrail.push_back(tip);
    }
    m_feelTrail.back() = tip;
    while (m_feelTrail.size() > kept + 1 && glm::distance(m_feelTrail[m_feelTrail.size() - 2], tip) < 0.5f)
    {
        m_feelTrail.erase(m_feelTrail.end() - 2);
    }
    // Drawn taut round the corners it has gone round
    for (size_t k = kept; k + 1 < m_feelTrail.size();)
    {
        const bool open = glm::distance(m_feelTrail[k - 1], m_feelTrail[k + 1]) < 0.9f || (world.clear && world.clear(m_feelTrail[k - 1], m_feelTrail[k + 1]));
        if (open)
        {
            m_feelTrail.erase(m_feelTrail.begin() + static_cast<std::ptrdiff_t>(k));
        }
        else
        {
            ++k;
        }
    }
    if (m_feelTrail.size() > 24)
    {
        m_feelTrail.erase(m_feelTrail.begin() + static_cast<std::ptrdiff_t>(kept));
    }
}

std::vector<glm::vec3> Giant::WayToDoor(const GiantWorld& world, const glm::vec3& root) const
{
    const glm::vec3 door = FeelDoor();
    const glm::vec3 front = door + m_feelOut * 1.8f + glm::vec3(0.0f, 0.2f, 0.0f);
    bool blocked = false;
    for (int k = 1; k < 10 && world.outOf && !blocked; ++k)
    {
        const glm::vec3 p = glm::mix(root, front, static_cast<float>(k) / 10.0f);
        blocked = glm::distance(world.outOf(p, 0.5f, p), p) > 1.0e-3f;
    }
    std::vector<glm::vec3> way{root};
    if (blocked)
    {
        // Over its eave, and down in front of it
        const glm::vec3 in = door - m_feelOut * 1.2f;
        const float roof = world.roof ? world.roof(in.x, in.z) : -1.0e9f;
        glm::vec3 over = front + m_feelOut * 1.2f;
        over.y = std::max(roof > -1.0e8f ? roof + 1.0f : door.y + 3.0f, front.y + 1.0f);
        way.push_back(over);
    }
    way.push_back(front);
    return way;
}

Giant::Bulk Giant::BulkNow(const glm::vec3& body, const glm::quat& bodyTurn) const
{
    Bulk bulk;
    bulk.body = body;
    bulk.turn = bodyTurn;
    bulk.radii = m_bodyRadii * 1.12f;
    const auto rod = [&](const glm::vec3& a, const glm::vec3& b, float radius)
    {
        bulk.from.emplace_back(a, radius);
        bulk.to.push_back(b);
    };
    const glm::vec3 neck{m_skinning[1][3]};
    rod(body + bodyTurn * glm::vec3(0.0f, 0.0f, -m_bodyRadii.z * 0.6f), neck, m_bodyHeight * 0.035f);
    rod(neck, neck + m_headTurn * glm::vec3(0.0f, 0.0f, -m_bodyHeight * 0.11f), m_bodyHeight * 0.05f);
    for (size_t k = 0; k < m_legs.size() && 3 + 2 * k < m_skinning.size(); ++k)
    {
        rod(glm::vec3(m_skinning[2 + 2 * k][3]), glm::vec3(m_skinning[3 + 2 * k][3]), m_legThick * 1.25f);
    }
    return bulk;
}

glm::vec3 Giant::Bulk::Off(glm::vec3 p, float apart) const
{
    const glm::vec3 q = glm::conjugate(turn) * (p - body);
    const glm::vec3 wide = radii + apart;
    if (const float in = glm::length(q / wide); in < 1.0f)
    {
        p = body + turn * (in > 0.05f ? q / in : glm::vec3(0.0f, wide.y, 0.0f));
    }
    for (size_t k = 0; k < from.size(); ++k)
    {
        const glm::vec3 a{from[k]};
        const glm::vec3 along = to[k] - a;
        const glm::vec3 on = a + along * std::clamp(glm::dot(p - a, along) / std::max(glm::dot(along, along), 1.0e-4f), 0.0f, 1.0f);
        const float off = glm::distance(p, on);
        if (off < from[k].w + apart)
        {
            p = on + (off > 0.01f ? (p - on) / off : glm::vec3(0.0f, 1.0f, 0.0f)) * (from[k].w + apart);
        }
    }
    return p;
}

bool Giant::Bulk::Crossed(const glm::vec3& at, const glm::vec3& way, float reach) const
{
    // Its hull
    const glm::vec3 o = (glm::conjugate(turn) * (at - body)) / radii;
    const glm::vec3 d = (glm::conjugate(turn) * way) / radii;
    const float b = glm::dot(o, d);
    const float c = glm::dot(o, o) - 1.0f;
    if (c > 0.0f && b < 0.0f && b * b > glm::dot(d, d) * c)
    {
        return true;
    }
    // Its neck and its head, and not its legs, which are thin
    for (size_t k = 0; k < 2 && k < from.size(); ++k)
    {
        for (int i = 0; i <= 4; ++i)
        {
            const glm::vec3 to0 = glm::mix(glm::vec3(from[k]), to[k], static_cast<float>(i) * 0.25f) - at;
            const float along = glm::dot(to0, way);
            if (along > 0.0f && along < reach && glm::length(to0 - way * along) < from[k].w)
            {
                return true;
            }
        }
    }
    return false;
}

glm::vec3 Giant::Bulk::Past(const glm::vec3& at, const glm::vec3& way, float reach) const
{
    if (!Crossed(at, way, reach))
    {
        return way;
    }
    const glm::vec3 out = Unit(at - body, glm::vec3(0.0f, 1.0f, 0.0f));
    for (int k = 1; k <= 20; ++k)
    {
        const glm::vec3 turned = Towards(way, out, 0.1f * static_cast<float>(k));
        if (!Crossed(at, turned, reach))
        {
            return turned;
        }
    }
    return out;
}

glm::vec3 Giant::OffSkin(const glm::vec3& at, const glm::vec3& origin, float apart, size_t every) const
{
    const glm::vec3 local = at - origin;
    glm::vec3 push{0.0f};
    float most = 0.0f;
    for (size_t v = 0; v < m_skinned.size(); v += every)
    {
        const glm::vec3 off = local - m_skinned[v].position;
        if (glm::dot(off, off) >= apart * apart)
        {
            continue;
        }
        const float in = apart - glm::dot(off, m_skinned[v].normal);
        if (in > most)
        {
            most = in;
            push = m_skinned[v].normal * in;
        }
    }
    return at + push;
}

void Giant::DropStrand(Strand& strand, const GiantWorld& world, const glm::vec3& rootWas, float dt) const
{
    const size_t links = strand.points.size() - 1;
    const glm::vec3 root = strand.points[0];
    const bool rooted = glm::distance(root, rootWas) < 0.002f;
    if (dt < 1.0e-5f || (rooted && strand.still > 1.5f))
    {
        return;
    }
    strand.stretch += (1.0f - strand.stretch) * std::min(dt * 2.0f, 1.0f);
    const float step = strand.length * strand.stretch;
    const float least = step * 1.62f; // from one link to the next but one, as far as it bends
    const int steps = std::clamp(static_cast<int>(std::ceil(dt * 120.0f)), 1, 6);
    const float h = dt / static_cast<float>(steps);
    const auto thin = [&](size_t i) { return strand.thick * (1.0f - 0.75f * static_cast<float>(i) / static_cast<float>(links + 1)) + 0.05f; };
    std::vector<glm::vec3> was(links + 1);
    float quickest = 0.0f;
    for (int n = 1; n <= steps; ++n)
    {
        was = strand.points;
        was[0] = glm::mix(rootWas, root, static_cast<float>(n - 1) / static_cast<float>(steps));
        strand.points[0] = glm::mix(rootWas, root, static_cast<float>(n) / static_cast<float>(steps));
        for (size_t i = 1; i <= links; ++i)
        {
            glm::vec3& speed = strand.speed[i];
            const float quick = glm::length(speed);
            speed *= quick > 24.0f ? 24.0f / quick : 1.0f;
            speed = speed * std::exp(-0.7f * h) + glm::vec3(0.0f, -9.81f * h, 0.0f);
            strand.points[i] += speed * h;
        }
        for (int pass = 0; pass < 10; ++pass)
        {
            const auto apart = [&](size_t a, size_t b, float wanted)
            {
                const glm::vec3 d = strand.points[b] - strand.points[a];
                const float length = glm::length(d);
                if (length < 1.0e-4f)
                {
                    return;
                }
                const glm::vec3 off = d * ((length - wanted) / length);
                if (a == 0)
                {
                    strand.points[b] -= off;
                    return;
                }
                strand.points[a] += off * 0.5f;
                strand.points[b] -= off * 0.5f;
            };
            for (size_t i = 0; i < links; ++i)
            {
                apart(i, i + 1, step);
            }
            for (size_t i = 0; i + 2 <= links; ++i)
            {
                if (glm::distance(strand.points[i], strand.points[i + 2]) < least)
                {
                    apart(i, i + 2, least);
                }
            }
        }
        for (size_t i = 1; i <= links; ++i)
        {
            glm::vec3& at = strand.points[i];
            const glm::vec3 clear = i > 2 ? m_limp.Off(at, thin(i)) : at;
            const float floor = world.ground ? world.ground(clear.x, clear.z) + thin(i) : -1.0e9f;
            const bool lying = clear.y <= floor + 0.02f || glm::distance(clear, at) > 1.0e-3f;
            at = {clear.x, std::max(clear.y, floor), clear.z};
            glm::vec3 speed = (at - was[i]) / h;
            // It lies where it falls
            if (lying)
            {
                speed = {speed.x * 0.72f, std::min(speed.y, 0.0f), speed.z * 0.72f};
            }
            strand.speed[i] = speed;
            quickest = std::max(quickest, glm::length(speed));
        }
    }
    strand.still = rooted && quickest < 0.25f ? strand.still + dt : 0.0f;
}

void Giant::MoveStrands(const GiantWorld& world, float time, float dt, const glm::vec3& body, const glm::quat& bodyTurn, const glm::vec3& origin)
{
    if (m_strands.empty())
    {
        return;
    }
    const bool dead = m_mode == Mode::Dead;
    m_strandsStill = dead && std::all_of(m_strands.begin(), m_strands.end(), [](const Strand& strand) { return strand.still > 1.5f; }) ? m_strandsStill + dt : 0.0f;
    if (m_strandsStill > 0.7f && m_life <= 0.0f)
    {
        return;
    }
    const Bulk self = m_lamps.empty() ? Bulk{} : BulkNow(body, bodyTurn);
    const bool working = m_mode == Mode::Hunt || m_mode == Mode::Strike || m_mode == Mode::Hold || m_mode == Mode::Linger || m_mode == Mode::Feel;
    const bool drawingOut = m_mode == Mode::Hold && m_reachingIn && time < m_pullOutUntil + 0.6f;
    const bool inside = m_mode == Mode::Feel || drawingOut;
    if (!working)
    {
        m_holder = -1;
    }
    else if (m_holder < 0 || m_holder >= static_cast<int>(Arms()))
    {
        const glm::vec3 target = m_mode == Mode::Strike ? m_strikeAt : m_mode == Mode::Hold ? m_holdPoint : m_mode == Mode::Feel ? m_reachDoor : m_lookAt;
        float nearest = 1.0e9f;
        for (size_t s = 0; s < Arms(); ++s)
        {
            const float d = glm::distance(m_strands[s].points.front(), target);
            if (d < nearest)
            {
                nearest = d;
                m_holder = static_cast<int>(s);
            }
        }
    }
    if (inside)
    {
        m_threader = m_feelTrail.empty() ? m_holder : m_threader;
        FollowFeeler(world, m_mode == Mode::Hold ? m_holdPoint + glm::vec3(0.0f, kHeldUp, 0.0f) : m_strikeAt);
    }
    else if (dead || m_mode == Mode::Hold)
    {
        m_feelTrail.clear();
    }
    // Nothing more to do in there: drawn back out the way it went
    for (float back = 9.0f * dt; back > 0.0f && !inside && !m_feelTrail.empty();)
    {
        if (m_feelTrail.size() == 1)
        {
            m_feelTrail.clear();
            break;
        }
        const glm::vec3 to = m_feelTrail[m_feelTrail.size() - 2] - m_feelTrail.back();
        const float far = glm::length(to);
        if (far <= back)
        {
            m_feelTrail.pop_back();
        }
        else
        {
            m_feelTrail.back() += to * (back / far);
        }
        back -= std::max(far, 1.0e-3f);
    }
    // Gone too far from the way in for it to reach, it is pulled out as fast as that takes
    if (!inside && !m_feelTrail.empty() && m_threader >= 0 && m_threader < static_cast<int>(m_strands.size()))
    {
        const Strand& strand = m_strands[static_cast<size_t>(m_threader)];
        const float left = StrandReach(static_cast<size_t>(m_threader)) * kMostStretch - LengthOf(WayToDoor(world, body + bodyTurn * strand.root));
        if (left <= 0.0f)
        {
            m_feelTrail.clear();
        }
        else if (LengthOf(m_feelTrail) > left)
        {
            const glm::vec3 end = Along(m_feelTrail, left);
            float far = 0.0f;
            size_t keep = 1;
            while (keep < m_feelTrail.size() && far + glm::distance(m_feelTrail[keep - 1], m_feelTrail[keep]) < left)
            {
                far += glm::distance(m_feelTrail[keep - 1], m_feelTrail[keep]);
                ++keep;
            }
            m_feelTrail.resize(keep);
            m_feelTrail.push_back(end);
        }
    }
    if (m_feelTrail.empty())
    {
        m_threader = -1;
    }
    const float gone = LengthOf(m_feelTrail);
    const float urgent = m_mode == Mode::Strike ? 1.9f : m_mode == Mode::Hunt || m_mode == Mode::Feel ? 1.5f : m_mode == Mode::Hold ? 1.3f : 1.0f;
    m_strandPace += ((m_frozen ? 0.06f : urgent) - m_strandPace) * std::min(dt * 1.5f, 1.0f);
    m_strandClock = m_strandClock < 0.0f ? std::fmod(std::max(m_swayClock >= 0.0f ? m_swayClock : time, 0.0f), 600.0f) : m_strandClock + dt * m_strandPace;
    const float clock = m_strandClock;
    const size_t many = m_strands.size();
    const size_t arms = Arms();
    const size_t holder = m_holder < 0 ? many : static_cast<size_t>(m_holder);
    const glm::vec3 going{m_velocity.x, 0.0f, m_velocity.z};
    std::vector<glm::vec3> laid;
    std::vector<glm::vec3> through;
    for (size_t s = 0; s < many; ++s)
    {
        Strand& strand = m_strands[s];
        const size_t links = strand.points.size() - 1;
        const float reach = strand.length * static_cast<float>(links);
        std::vector<glm::vec3> before = strand.points;
        strand.points[0] = body + bodyTurn * strand.root;
        glm::vec3 outward{0.0f, -1.0f, 0.0f};
        glm::vec3 square = outward; // to the skin it grows from
        if (!m_skinned.empty())
        {
            if (strand.skin < 0 || strand.skin >= static_cast<int>(m_skinned.size()))
            {
                float nearest = 1.0e9f;
                for (size_t v = 0; v < m_skinned.size(); ++v)
                {
                    const glm::vec3 off = m_skinned[v].position + origin - strand.points[0];
                    const float d = glm::dot(off, off);
                    if (d < nearest && (strand.lamp ? m_skinned[v].normal.y > -0.1f : m_skinned[v].normal.y < 0.35f))
                    {
                        nearest = d;
                        strand.skin = static_cast<int>(v);
                    }
                }
            }
            if (strand.skin >= 0)
            {
                const MeshVertex& at = m_skinned[static_cast<size_t>(strand.skin)];
                const float n = glm::length(at.normal);
                outward = n > 1e-3f ? glm::normalize(glm::mix(at.normal / n, strand.lamp ? bodyTurn * glm::vec3(0.0f, 0.95f, -0.3f) : glm::vec3(0.0f, -1.0f, 0.0f), strand.lamp ? 0.5f : 0.2f)) : outward;
                square = n > 1e-3f ? at.normal / n : outward;
                strand.points[0] = at.position + origin - square * (strand.thick * kSeated);
            }
        }
        const glm::vec3 root = strand.points[0];
        // Carried along with what it grows from, less and less towards its tip
        const glm::vec3 carried = root - before[0];
        for (size_t i = 1; i <= links && !dead && glm::length(carried) < 4.0f; ++i)
        {
            const float held = 1.0f - static_cast<float>(i) / static_cast<float>(links);
            before[i] += carried * (held * std::sqrt(held));
        }
        const auto floorAt = [&](const glm::vec3& p) { return world.ground ? world.ground(p.x, p.z) : m_position.y; };
        const bool threading = !dead && static_cast<int>(s) == m_threader && !m_feelTrail.empty();
        // Inside, along the way it went, back from its tip
        const auto within = [&](size_t i, float& far)
        {
            far = gone - static_cast<float>(links - i) * strand.length * strand.stretch;
            return threading && gone > 0.05f && far > 0.0f;
        };
        const auto thinAt = [&](size_t i) { return strand.thick * (1.0f - 0.75f * static_cast<float>(i) / static_cast<float>(links + 1)) + 0.08f; };
        const auto keepOut = [&](glm::vec3& p, size_t i, const glm::vec3& from)
        {
            const float thin = thinAt(i);
            p.y = world.ground ? std::max(p.y, floorAt(p) + thin) : p.y;
            if (world.outOf)
            {
                p = world.outOf(p, strand.lamp ? thin + 1.2f : thin, from);
            }
            else if (world.roof)
            {
                const float roof = world.roof(p.x, p.z);
                p.y = roof > -1.0e8f ? std::max(p.y, roof + thin) : p.y;
            }
            if (strand.lamp && !dead && i > 2)
            {
                p = self.Off(p, thin * std::min(static_cast<float>(i - 2) * 0.4f, 1.0f));
            }
        };
        if (dead)
        {
            DropStrand(strand, world, before[0], dt);
        }
        else
        {
            // What each is about
            StrandLay lay;
            lay.clock = clock * 1.15f;
            lay.side = bodyTurn * glm::vec3(std::cos(strand.phase + clock * 0.13f), 0.0f, std::sin(strand.phase + clock * 0.13f));
            const float azimuth = std::atan2(strand.root.x, -strand.root.z);
            const glm::vec3 aside = Yawed(m_yaw) * glm::vec3(std::sin(azimuth), 0.0f, -std::cos(azimuth));
            const glm::vec3 drift{std::sin(clock * 0.31f + strand.phase), 0.35f * std::sin(clock * 0.43f + strand.phase * 2.0f), std::cos(clock * 0.27f + strand.phase * 1.7f)};
            // Hanging, trailing what it does, one after another put down to feel along the ground
            glm::vec3 goal = root + aside * (reach * 0.14f) + drift * (reach * 0.2f) - glm::vec3(0.0f, reach * 0.74f, 0.0f) - going * 0.8f;
            {
                const float turn = clock / (9.0f + strand.phase) + strand.phase;
                const float t = turn - std::floor(turn);
                const float down = glm::smoothstep(0.0f, 0.15f, t) * (1.0f - glm::smoothstep(0.42f, 0.56f, t));
                const float sweep = azimuth + 0.9f * std::sin(clock * 0.5f + strand.phase * 3.0f);
                glm::vec3 spot = m_position + Yawed(m_yaw) * glm::vec3(std::sin(sweep), 0.0f, -std::cos(sweep)) * (m_bodyHeight * (0.3f + 0.12f * std::sin(clock * 0.37f + strand.phase)));
                spot.y = floorAt(spot) + 0.35f + 0.3f * std::sin(clock * 1.9f + strand.phase);
                goal = glm::mix(goal, spot, down);
            }
            lay.curl = 0.42f + 0.22f * std::sin(clock * 0.6f + strand.phase);
            // Its place about the one doing the work
            const size_t rank = holder < arms && !strand.lamp ? (s + arms - holder) % arms : many;
            const float sideOf = rank % 2 == 0 ? 1.0f : -1.0f;
            float follow = 5.0f;
            through.clear();
            const glm::vec3 toLook = Unit(glm::vec3(m_lookAt.x - root.x, 0.0f, m_lookAt.z - root.z), aside);
            const glm::vec3 beside{-toLook.z, 0.0f, toLook.x};
            const auto hover = [&]
            {
                if (rank == 0)
                {
                    // Over them, following wherever they go, sniffing at them
                    return m_lookAt + glm::vec3(std::sin(clock * 0.8f) * 1.3f, 2.3f + 0.7f * std::sin(clock * 1.1f), std::cos(clock * 0.66f) * 1.3f);
                }
                if (rank <= 2)
                {
                    // Round either side of them
                    const float a = sideOf * (1.5f + 0.4f * std::sin(clock * 0.4f + strand.phase));
                    return m_lookAt + glm::angleAxis(a, glm::vec3(0.0f, 1.0f, 0.0f)) * -toLook * (4.2f + std::sin(clock * 0.7f + strand.phase)) +
                           glm::vec3(0.0f, 1.8f + 1.2f * std::sin(clock * 0.9f + strand.phase), 0.0f);
                }
                // The rest held up and out, cocked
                return root + beside * (sideOf * reach * 0.42f) + toLook * (reach * 0.2f) + drift * (reach * 0.1f) - glm::vec3(0.0f, reach * 0.12f, 0.0f);
            };
            if (strand.lamp)
            {
                // Up over its head and out ahead of it, looking where its light does
                const float aside2 = strand.which == 0 ? 0.0f : strand.which == 1 ? -0.5f : 0.5f;
                const Lamp& lit = m_lamps[strand.which];
                const glm::vec3 ahead = bodyTurn * glm::vec3(0.0f, 0.0f, -1.0f);
                // To the side its light is wanted on, whichever that is
                const glm::vec3 there = Unit(glm::vec3(lit.aim.x - root.x, 0.0f, lit.aim.z - root.z), ahead);
                const glm::vec3 wantedOut = lit.aimed ? Unit(there + ahead * 0.35f, there) : ahead;
                m_lamps[strand.which].out = Unit(glm::length(lit.out) > 0.5f ? Towards(lit.out, wantedOut, 0.7f * dt) : wantedOut, ahead);
                const glm::vec3 outTo = m_lamps[strand.which].out;
                const glm::vec3 sideways = Unit(glm::cross(outTo, glm::vec3(0.0f, 1.0f, 0.0f)), bodyTurn * glm::vec3(1.0f, 0.0f, 0.0f));
                goal = root + sideways * (aside2 * reach) + glm::vec3(0.0f, reach * (0.36f - 0.2f * std::abs(aside2)), 0.0f) + outTo * (reach * (0.76f - 0.36f * std::abs(aside2))) + drift * (reach * 0.06f) +
                       lit.way * (reach * 0.06f);
                if (strand.which == 0 && (m_mode == Mode::Linger || m_mode == Mode::Feel))
                {
                    // Let down to look in where they went
                    goal = m_lookAt - toLook * 8.0f + glm::vec3(0.0f, 3.0f, 0.0f) + drift * 1.2f;
                }
                lay.sway = 1.0f;
                lay.ripple = 0.05f;
                lay.curl = 0.1f;
                follow = 3.0f;
            }
            else if (m_mode == Mode::Approach || (m_mode == Mode::Notice && !m_frozen))
            {
                goal += toLook * (reach * 0.3f) + glm::vec3(0.0f, reach * 0.12f, 0.0f);
            }
            else if (m_mode == Mode::Hunt)
            {
                goal = hover();
                follow = 6.0f;
            }
            else if (m_mode == Mode::Strike)
            {
                goal = hover();
                follow = 7.0f;
                if (s == holder)
                {
                    const float wound = kStrikeWindup / kStrikeAll;
                    const glm::vec3 at = m_strikeAt + glm::vec3(0.0f, 0.9f, 0.0f);
                    if (m_strike < wound)
                    {
                        // Drawn back and up, cocked, then down at them
                        const float t = m_strike / wound;
                        const glm::vec3 cocked = root + (at - root) * 0.42f - toLook * (reach * 0.1f) + glm::vec3(0.0f, m_bodyHeight * 0.12f, 0.0f) + beside * (reach * 0.12f);
                        goal = glm::mix(goal, cocked, glm::smoothstep(0.0f, 0.4f, t));
                        goal = glm::mix(goal, at, glm::smoothstep(0.74f, 0.97f, t));
                        follow = glm::mix(7.0f, 17.0f, glm::smoothstep(0.7f, 0.85f, t));
                        lay.sway = glm::mix(1.35f, 0.7f, glm::smoothstep(0.7f, 1.0f, t));
                    }
                    else
                    {
                        // Missed: feeling about for them where it came down
                        const float t = (m_strike - wound) * kStrikeAll;
                        const float a = t * 3.6f + strand.phase;
                        const float wide = 1.9f * glm::smoothstep(0.1f, 0.7f, t);
                        goal = m_strikeAt + glm::vec3(std::cos(a) * wide, 0.0f, std::sin(a) * wide);
                        goal.y = floorAt(goal) + 0.45f;
                        follow = 13.0f;
                        lay.curl = 0.25f;
                    }
                }
            }
            else if (m_mode == Mode::Linger && rank <= 2)
            {
                // Along the wall where they went in, over it and back
                const glm::vec3 wall = m_lookAt - glm::vec3(0.0f, 2.0f, 0.0f);
                const float along = std::sin(clock * 0.33f + strand.phase) * 4.5f;
                goal = wall - toLook * (0.6f + 0.4f * std::sin(clock * 0.8f + strand.phase)) + beside * along;
                goal.y = floorAt(goal) + 1.5f + 1.2f * std::sin(clock * 0.51f + strand.phase * 1.3f);
                follow = 4.5f;
                lay.curl = 0.3f;
            }
            else if (m_mode == Mode::Hold && s == holder)
            {
                goal = m_holdPoint + glm::vec3(0.0f, 0.7f, 0.0f);
                lay.kept = static_cast<float>(std::min(kCoil, links - 2));
                follow = 15.0f;
            }
            else if (m_mode == Mode::Hold || m_mode == Mode::Feel)
            {
                goal = hover();
                goal = rank <= 2 && m_mode == Mode::Hold ? goal + toLook * -2.0f : goal;
            }
            if (threading)
            {
                // Round to the way in, and by the way it went since
                const std::vector<glm::vec3> way = WayToDoor(world, root);
                through.assign(way.begin() + 1, way.end());
                through.insert(through.end(), m_feelTrail.begin(), m_feelTrail.end());
                lay.ripple = 0.1f;
                lay.kept = 0.0f;
                follow = std::max(follow, 9.0f);
            }
            else
            {
                // Over whatever is built between here and there
                keepOut(goal, links, before[links]);
                if (world.over)
                {
                    world.over(root, goal, thinAt(1) + (strand.lamp ? 1.2f : 0.0f), through);
                }
                through.push_back(goal);
            }
            // As far as it can draw out and no further
            float needed = glm::distance(root, through.front());
            for (size_t k = 0; k + 1 < through.size(); ++k)
            {
                needed += glm::distance(through[k], through[k + 1]);
            }
            needed += lay.kept * strand.length;
            const float wanted = std::clamp(needed * 1.05f / reach, 1.0f, kMostStretch);
            strand.stretch += (wanted - strand.stretch) * std::min(dt * (threading ? 12.0f : s == holder ? 5.0f : 2.0f), 1.0f);
            if (through.size() == 1 && needed > reach * kMostStretch * 0.97f)
            {
                through.back() = root + Unit(goal - root, outward) * (reach * kMostStretch * 0.97f);
            }
            LayStrand(strand, outward, through, lay, laid);
            if (m_mode == Mode::Hold && s == holder && !threading)
            {
                // Wound round them
                const size_t coil = std::min(kCoil, links - 2);
                for (size_t i = links + 1 - coil; i <= links; ++i)
                {
                    const float k = static_cast<float>(i + coil - links) / static_cast<float>(coil);
                    const float a = k * kTau * 1.25f + clock * 0.35f;
                    laid[i] = m_holdPoint + glm::vec3(std::cos(a) * 0.48f, 0.35f + k * 0.65f, std::sin(a) * 0.48f);
                }
            }
            // Followed as muscle follows, the root first and the tip after it
            const float quick = m_mode == Mode::Strike && s == holder ? 30.0f : m_mode == Mode::Hold && s == holder ? 24.0f : 15.0f;
            const size_t held = m_mode == Mode::Hold && s == holder ? links - std::min(kCoil, links - 2) : links;
            for (size_t i = 1; i <= links; ++i)
            {
                const float u = static_cast<float>(i) / static_cast<float>(links);
                float far = 0.0f;
                if (!within(i, far))
                {
                    keepOut(laid[i], i, before[i]);
                }
                const float rate = i > held ? follow : follow * glm::mix(1.35f, 0.8f, u);
                glm::vec3 pull = (laid[i] - before[i]) * (rate * rate) - strand.speed[i] * (2.0f * rate);
                const float hardest = (m_mode == Mode::Strike || m_mode == Mode::Hold) && s == holder ? 700.0f : 150.0f;
                const float pulled = glm::length(pull);
                pull = pulled > hardest ? pull * (hardest / pulled) : pull;
                strand.speed[i] += pull * dt;
                const float fast = glm::length(strand.speed[i]);
                strand.speed[i] = fast > quick ? strand.speed[i] * (quick / fast) : strand.speed[i];
                strand.points[i] = before[i] + strand.speed[i] * dt;
            }
        }
        // Holding somebody, out of their face
        if (m_mode == Mode::Hold && m_holding >= 0)
        {
            const glm::vec3 eyes = m_holdPoint + glm::vec3(0.0f, 1.55f, 0.0f);
            for (size_t i = 1; i <= links; ++i)
            {
                const float clear = s == holder ? 1.1f : 2.4f;
                const glm::vec3 off = strand.points[i] - eyes;
                const float d = glm::length(off);
                if (d < clear && !(s == holder && i + kCoil + 1 > links))
                {
                    strand.points[i] = eyes + Unit(off, glm::vec3(0.0f, -1.0f, 0.0f)) * clear;
                }
            }
        }
        // Not bunched up together
        for (size_t other = 0; other < many && s != holder && !dead; ++other)
        {
            const Strand& them = m_strands[other];
            const float apartAtLeast = (strand.thick + them.thick) * 2.5f;
            for (size_t i = 2; other != s && i < strand.points.size() && i < them.points.size(); ++i)
            {
                const glm::vec3 d = strand.points[i] - them.points[i];
                const float length = glm::length(d);
                if (length < apartAtLeast && length > 1e-4f)
                {
                    strand.points[i] += d / length * ((apartAtLeast - length) * std::min(dt * 3.0f, 0.5f));
                }
            }
        }
        // As long as it is, link by link
        const float step = strand.length * strand.stretch;
        for (int pass = 0; pass < 2 && !dead; ++pass)
        {
            for (size_t i = 1; i <= links; ++i)
            {
                const glm::vec3 apart = strand.points[i] - strand.points[i - 1];
                const float length = glm::length(apart);
                if (length > 1e-4f)
                {
                    strand.points[i] = strand.points[i - 1] + apart * (glm::mix(length, step, 0.5f) / length);
                }
            }
        }
        bool met = false;
        for (size_t i = 1; i <= links && (!dead || strand.still < 1.5f); ++i)
        {
            const glm::vec3 was = strand.points[i];
            float far = 0.0f;
            if (within(i, far))
            {
                strand.points[i] = Along(m_feelTrail, far);
                strand.speed[i] = glm::vec3(0.0f);
                continue;
            }
            // From where it was, so that nothing is ever gone through
            if (world.slide)
            {
                strand.points[i] = world.slide(before[i], strand.points[i], thinAt(i));
            }
            keepOut(strand.points[i], i, before[i]);
            // Stopped by what it met
            const glm::vec3 pushed = strand.points[i] - was;
            const float much = glm::length(pushed);
            met = met || much > 0.02f;
            if (much > 1.0e-3f)
            {
                const float into = glm::dot(strand.speed[i], pushed / much);
                strand.speed[i] -= pushed / much * std::min(into, 0.0f);
            }
        }
        // Caught on something it has been pulled away from, it comes free, to the side it is pulled to
        for (size_t i = 1; i <= links && !dead; ++i)
        {
            const float most = strand.length * std::max(strand.stretch, 1.0f) * kTorn;
            float far = 0.0f;
            if (within(i, far) || glm::distance(strand.points[i], strand.points[i - 1]) <= most)
            {
                continue;
            }
            for (int pass = 0; pass < 2; ++pass)
            {
                const glm::vec3 off = strand.points[i] - strand.points[i - 1];
                const float length = glm::length(off);
                strand.points[i] = length > most ? strand.points[i - 1] + off * (most / length) : strand.points[i];
                if (pass == 0)
                {
                    keepOut(strand.points[i], i, strand.points[i - 1]);
                }
            }
            const float fast = glm::length(strand.speed[i]);
            strand.speed[i] *= fast > 6.0f ? 6.0f / fast : 1.0f;
        }
        if (strand.shown.size() != strand.points.size() || glm::distance(strand.shown[0], root) > 8.0f)
        {
            strand.shown = strand.points;
        }
        const float settle = 1.0f - std::exp(-dt * (s == holder && (m_mode == Mode::Strike || m_mode == Mode::Hold) ? 30.0f : dead ? 40.0f : 14.0f));
        for (size_t i = 0; i <= links; ++i)
        {
            const float held = 1.0f - static_cast<float>(i) / static_cast<float>(links);
            strand.shown[i] += i == 0 ? root - strand.shown[0] : carried * (held * std::sqrt(held));
            strand.shown[i] += (strand.points[i] - strand.shown[i]) * (i == 0 ? 1.0f : settle);
        }
        for (size_t i = 4; i <= links && strand.lamp && !dead; ++i)
        {
            strand.shown[i] = OffSkin(strand.shown[i], origin, thinAt(i) * 1.6f, 3);
        }
        // A curve through its links, each frame turned on from the last (carried along it)
        const int last = static_cast<int>(links);
        // Its sharpest bends rounded off, as something this thick bends
        std::vector<glm::vec3>& drawn = m_strandDrawn;
        drawn = strand.shown;
        for (int pass = 0; pass < 4 && !dead; ++pass)
        {
            for (size_t i = 1; i < links; ++i)
            {
                const glm::vec3 in = Unit(drawn[i] - drawn[i - 1], glm::vec3(0.0f, -1.0f, 0.0f));
                const glm::vec3 on = Unit(drawn[i + 1] - drawn[i], in);
                const float sharp = glm::smoothstep(0.45f, 1.3f, std::acos(std::clamp(glm::dot(in, on), -1.0f, 1.0f)));
                drawn[i] = glm::mix(drawn[i], (drawn[i - 1] + drawn[i + 1]) * 0.5f, sharp * 0.45f);
            }
        }
        const auto link = [&](int k) { return drawn[static_cast<size_t>(std::clamp(k, 0, last))]; };
        const auto curved = [&](int from, float u)
        {
            const glm::vec3 p0 = link(from - 1), p1 = link(from), p2 = link(from + 1), p3 = link(from + 2);
            return 0.5f * (2.0f * p1 + (p2 - p0) * u + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * u * u + (3.0f * p1 - p0 - 3.0f * p2 + p3) * u * u * u);
        };
        std::array<glm::mat4, 64 * kStrandFine + 1 + kLampFrames> frames;
        glm::vec3 side{0.0f};
        // Drawn out, it is thinner
        const float slim = 1.0f / std::sqrt(strand.stretch);
        const int fine = std::min(last, 64) * kStrandFine;
        std::vector<glm::vec3>& line = m_strandLine;
        line.clear();
        float doorAt = 1.0e9f; // how far down it the way in is
        for (int k = 0; k <= fine; ++k)
        {
            const int from = std::min(k / kStrandFine, last - 1);
            line.push_back(curved(from, static_cast<float>(k - from * kStrandFine) / kStrandFine));
        }
        const auto wide = [&](size_t k) { return strand.thick * (1.0f - 0.74f * static_cast<float>(k) / static_cast<float>(fine + 1)) + 0.05f; };
        // None of it in anything, between its links either
        const auto clearOf = [&](size_t end)
        {
            const auto beside = [&](size_t k) -> const glm::vec3& { return strand.points[std::min((k + kStrandFine / 2) / kStrandFine, links)]; };
            for (int pass = 0; pass < 2 && world.outOf && !dead; ++pass)
            {
                bool moved = false;
                for (size_t k = 1; k < end; ++k)
                {
                    const glm::vec3 out = world.outOf(line[k], strand.lamp ? wide(k) + 0.8f : wide(k), beside(k));
                    moved = moved || glm::distance(out, line[k]) > 0.02f;
                    line[k] = out;
                }
                if (!moved)
                {
                    break;
                }
                // Eased round the corner it was pushed out by
                for (size_t k = 2; k + 1 < end; ++k)
                {
                    line[k] = glm::mix(line[k], (line[k - 1] + line[k + 1]) * 0.5f, 0.5f);
                }
                for (size_t k = 1; k < end && pass == 1; ++k)
                {
                    line[k] = world.outOf(line[k], strand.lamp ? wide(k) + 0.8f : wide(k), beside(k));
                }
            }
            for (size_t k = 1; k < end && met && world.slide && !dead; ++k)
            {
                line[k] = world.slide(line[k - 1], line[k], wide(k) * 0.8f);
            }
        };
        if (threading && gone > 0.05f)
        {
            // Down to the way in, then exactly by the way it went
            size_t out = 0;
            for (size_t i = 1; i <= links; ++i)
            {
                float far = 0.0f;
                out = !within(i, far) && far < -1.6f ? i : out;
            }
            line.resize(out * kStrandFine + 1);
            clearOf(line.size());
            const glm::vec3 front = WayToDoor(world, root).back();
            const glm::vec3 door = m_feelTrail.front();
            // Swung round to come in square to it
            const glm::vec3 sill = door + m_feelOut * 0.6f;
            const glm::vec3 above = line[out * kStrandFine];
            for (int k = 1; k <= 12; ++k)
            {
                const float t = static_cast<float>(k) / 12.0f;
                line.push_back(glm::mix(glm::mix(above, front, t), glm::mix(front, sill, t), t));
            }
            for (int k = 1; k <= 4; ++k)
            {
                line.push_back(glm::mix(sill, door, static_cast<float>(k) / 4.0f));
            }
            for (size_t k = out * kStrandFine + 1; k + 1 < line.size() && world.outOf; ++k)
            {
                const bool near = glm::distance(line[k], door) < 0.9f;
                line[k] = near ? line[k] : world.outOf(line[k], std::min(wide(k), 0.35f), front);
            }
            doorAt = LengthOf(line);
            const int pieces = std::max(static_cast<int>(gone / 0.12f), 1);
            const size_t inFrom = line.size();
            for (int k = 1; k <= pieces; ++k)
            {
                line.push_back(Along(m_feelTrail, gone * static_cast<float>(k) / static_cast<float>(pieces)));
            }
            // Its corners taken as something this thick takes them
            const size_t bends = inFrom + static_cast<size_t>(std::min(kFeelPast * 0.5f / 0.12f, static_cast<float>(pieces)));
            if (m_mode == Mode::Hold)
            {
                // Wound round who it has, from the side it comes from
                const glm::vec3 waist = m_holdPoint + glm::vec3(0.0f, 0.75f, 0.0f);
                const auto off = [&](const glm::vec3& p) { return glm::length(glm::vec2(p.x - waist.x, p.z - waist.z)); };
                while (line.size() > bends + 1 && off(line.back()) < 0.95f)
                {
                    line.pop_back();
                }
                const glm::vec3 from = line.back() - waist;
                const float first = std::atan2(from.z, from.x) + 0.55f;
                for (int k = 0; k <= 44; ++k)
                {
                    const float t = static_cast<float>(k) / 44.0f;
                    const float a = first + t * kTau * 1.5f;
                    const float r = glm::mix(0.6f, 0.46f, glm::smoothstep(0.0f, 0.3f, t));
                    line.push_back(waist + glm::vec3(std::cos(a) * r, t * 0.55f, std::sin(a) * r));
                }
            }
            const auto ease = [&](int passes)
            {
                for (int pass = 0; pass < passes; ++pass)
                {
                    glm::vec3 last2 = line[bends - 1];
                    for (size_t k = bends; k + 1 < line.size(); ++k)
                    {
                        const glm::vec3 was = line[k];
                        line[k] = (last2 + was * 2.0f + line[k + 1]) * 0.25f;
                        last2 = was;
                    }
                }
            };
            ease(m_mode == Mode::Hold ? 7 : 26);
            // And none of it in the walls round them
            for (size_t k = bends; k < line.size() && world.slide && m_mode != Mode::Hold; ++k)
            {
                line[k] = world.slide(line[k - 1], line[k], std::min(wide(static_cast<size_t>(fine)), 0.26f));
            }
            ease(4);
            // Its own frames spaced down that, closer together inside, where it bends the most
            const float whole = LengthOf(line);
            const float inThere = std::max(whole - doorAt, 0.0f);
            const float even1 = static_cast<float>(fine) * inThere / std::max(whole, 1.0e-3f);
            const float inside2 = std::clamp(inThere / 0.1f, even1, std::max(static_cast<float>(fine) * 0.62f, even1));
            const float outside = static_cast<float>(fine) - inside2;
            std::vector<glm::vec3> even;
            for (int k = 0; k <= fine; ++k)
            {
                const float at = static_cast<float>(k);
                even.push_back(Along(line, at < outside ? doorAt * at / outside : doorAt + inThere * (at - outside) / std::max(inside2, 1.0e-3f)));
            }
            line = std::move(even);
            doorAt = outside;
        }
        else
        {
            clearOf(line.size());
        }
        // Never from one place to another at once, whatever it was pushed out of or put through
        if (strand.line.size() == line.size() && !dead)
        {
            const bool quickest = s == holder && (m_mode == Mode::Strike || m_mode == Mode::Hold);
            const float eased = 1.0f - std::exp(-dt * (quickest ? 45.0f : 20.0f));
            const float most = (quickest ? 45.0f : 20.0f) * dt;
            for (size_t k = 1; k < line.size(); ++k)
            {
                const float held = 1.0f - static_cast<float>(k) / static_cast<float>(line.size());
                const glm::vec3 was = strand.line[k] + carried * (held * std::sqrt(held));
                const glm::vec3 off = line[k] - was;
                const float far = glm::length(off);
                line[k] = far < 25.0f && far > 1.0e-5f ? was + off * std::min(eased, most / far) : line[k];
            }
        }
        // Whatever that eased it through, it is drawn on the outside of, but for what has gone in by the way in
        for (size_t k = 1; k < line.size() && world.outOf && !dead; ++k)
        {
            if (static_cast<float>(k) < doorAt - 0.5f && (doorAt > 1.0e8f || glm::distance(line[k], m_feelTrail.front()) > 1.0f))
            {
                line[k] = world.outOf(line[k], wide(k), strand.points[std::min((k + kStrandFine / 2) / kStrandFine, links)]);
            }
        }
        strand.line = line;
        // Out of its skin square to it, all round its root buried, before it bends away
        float gone2 = 0.0f;
        glm::vec3 last3 = line[0];
        const float straight = strand.thick * (kSeated + 3.2f);
        for (size_t k = 1; k < line.size() && gone2 < straight; ++k)
        {
            gone2 += glm::distance(line[k], last3);
            last3 = line[k];
            line[k] = glm::mix(line[0] + square * gone2, line[k], glm::smoothstep(strand.thick * kSeated * 0.7f, straight, gone2));
        }
        const float apartAtRest = strand.length / static_cast<float>(kStrandFine);
        for (int k = 0; k <= fine; ++k)
        {
            const glm::vec3 at = line[static_cast<size_t>(k)];
            const glm::vec3 before2 = line[static_cast<size_t>(std::max(k - 1, 0))];
            const glm::vec3 after = line[static_cast<size_t>(std::min(k + 1, fine))];
            const glm::vec3 along = glm::normalize(after - before2 + glm::vec3(0.0f, -1e-5f, 0.0f));
            const float drawnOut = std::clamp(glm::distance(before2, after) / (apartAtRest * static_cast<float>(std::min(k + 1, fine) - std::max(k - 1, 0))), 0.5f, 2.0f);
            // No thicker than goes through a door with room to spare
            const float byDoor = doorAt < 1.0e8f ? glm::distance(at, FeelDoor()) : 1.0e9f;
            const float inTo = std::clamp((static_cast<float>(k) - doorAt) / std::max(static_cast<float>(fine) - doorAt, 1.0f), 0.0f, 1.0f);
            const float through2 = std::min(1.0f, glm::mix(0.2f, 0.28f, glm::smoothstep(0.4f, 1.1f, byDoor)) * (1.0f - 0.5f * inTo) / wide(static_cast<size_t>(k)));
            const float narrow = glm::mix(slim, std::min(slim, through2), glm::smoothstep(-2.5f, -0.6f, (static_cast<float>(k) - doorAt) * apartAtRest));
            if (k == 0)
            {
                side = glm::cross(along, bodyTurn * glm::vec3(0.0f, 0.0f, 1.0f));
                if (glm::length(side) < 1e-3f)
                {
                    side = glm::cross(along, bodyTurn * glm::vec3(1.0f, 0.0f, 0.0f));
                }
            }
            side -= along * glm::dot(side, along);
            side = glm::length(side) > 1e-4f ? glm::normalize(side) : glm::normalize(glm::cross(along, glm::vec3(0.0f, 0.0f, 1.0f)) + glm::vec3(1e-3f, 0.0f, 0.0f));
            frames[static_cast<size_t>(k)] = glm::mat4(glm::vec4(along * drawnOut, 0.0f), glm::vec4(side * narrow, 0.0f), glm::vec4(glm::cross(along, side) * narrow, 0.0f), glm::vec4(at - origin, 1.0f));
        }
        if (strand.lamp)
        {
            // Its light turned on the end of the limb, on what it lights
            Lamp& lamp = m_lamps[strand.which];
            const glm::vec3 tip = line.back();
            const glm::vec3 hung = Unit(tip - line[line.size() - 2], glm::vec3(0.0f, -1.0f, 0.0f));
            const float size = m_bodyHeight * kLampSize;
            glm::vec3 above{0.0f, 1.0f, 0.0f};
            if (dead)
            {
                // Stiff on the end of its limb, carried by it
                const glm::quat carriedBy = glm::length(lamp.limb) > 0.5f ? glm::rotation(lamp.limb, hung) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
                lamp.way = Unit(carriedBy * lamp.way, hung);
                above = carriedBy * lamp.above;
            }
            else
            {
                const glm::vec3 meant = lamp.aimed ? Unit(lamp.aim - tip, HeadForward()) : HeadForward();
                const glm::vec3 wanted = self.Past(tip, meant, lamp.aimed ? glm::distance(lamp.aim, tip) : m_bodyHeight * 2.0f);
                lamp.way = Towards(hung, Unit(lamp.way + (wanted - lamp.way) * std::min(dt * 6.0f, 1.0f), wanted), 2.0f);
            }
            const glm::vec3 faces = lamp.way;
            above -= faces * glm::dot(above, faces);
            above = glm::length(above) > 0.05f ? glm::normalize(above) : Unit(side - faces * glm::dot(side, faces), glm::vec3(0.0f, 0.0f, 1.0f));
            lamp.limb = hung;
            lamp.above = above;
            glm::vec3 middle = tip + (hung + faces) * (size * 2.05f);
            // Never into anything
            if (world.slide)
            {
                middle = world.slide(tip, middle, size * 1.1f);
            }
            middle = dead ? middle : OffSkin(self.Off(middle, size * 1.2f), origin, size * 1.45f, 1);
            middle.y = std::max(middle.y, floorAt(middle) + size * 1.1f);
            frames[static_cast<size_t>(fine + 1)] = glm::mat4(glm::vec4(faces, 0.0f), glm::vec4(glm::cross(above, faces), 0.0f), glm::vec4(above, 0.0f), glm::vec4(middle - origin, 1.0f));
            lamp.at = middle + lamp.way * (size * 0.6f);
            // The limb bent round into it
            {
                const glm::vec3 end = middle - faces * (size * 0.7f);
                const glm::vec3 one = tip + hung * (size * 1.4f);
                const glm::vec3 two = end - faces * (size * 1.4f);
                glm::vec3 up = above;
                for (int k = kNeckRings - 1; k >= 0; --k)
                {
                    const float u = static_cast<float>(k) / 5.0f;
                    const float t = std::max(u - 1.0f, 0.0f) / 4.0f;
                    const float r = 1.0f - t;
                    // From a little way back down the limb
                    const glm::vec3 back = hung * (size * (0.55f * r * r * r + 0.1f * std::max(1.0f - u, 0.0f)));
                    const glm::vec3 at = tip * (r * r * r) + one * (3.0f * r * r * t) + two * (3.0f * r * t * t) + end * (t * t * t) - back;
                    const glm::vec3 on = Unit((one - tip) * (r * r) + (two - one) * (2.0f * r * t) + (end - two) * (t * t), faces);
                    up = Unit(up - on * glm::dot(up, on), above);
                    frames[static_cast<size_t>(fine + 3) + kLids * kLidRings + static_cast<size_t>(k)] = glm::mat4(glm::vec4(on, 0.0f), glm::vec4(glm::cross(up, on), 0.0f), glm::vec4(up, 0.0f), glm::vec4(at - origin, 1.0f));
                }
            }
            const glm::mat4 head = frames[static_cast<size_t>(fine + 1)];
            // The organ swells out between its flaps, beating
            float shown = 0.0f;
            for (const float lid : lamp.lid)
            {
                shown += std::clamp(lid, 0.0f, 1.0f) / static_cast<float>(kLids);
            }
            const float beat = dead ? 0.0f : std::pow(0.5f + 0.5f * std::sin(clock * 3.4f + static_cast<float>(strand.which)), 6.0f);
            const float swell = glm::mix(0.86f, 1.12f, shown) * (1.0f + 0.05f * beat);
            const glm::vec3 organ = glm::vec3(glm::mix(-0.3f, 0.02f, shown), 0.0f, 0.0f) * size;
            frames[static_cast<size_t>(fine + 2)] = head * glm::translate(glm::mat4(1.0f), organ) * glm::scale(glm::mat4(1.0f), glm::vec3(swell * 0.7f, swell, swell));
            const auto placed = [&](glm::mat4 ring)
            {
                ring[3] = glm::vec4(glm::vec3(ring[3]) * size, 1.0f);
                return head * ring;
            };
            for (size_t i = 0; i < kLids; ++i)
            {
                for (int k = 0; k < kLidRings; ++k)
                {
                    frames[static_cast<size_t>(fine + 3) + i * kLidRings + static_cast<size_t>(k)] = placed(LidRing(i, k, lamp.lid[i]));
                }
            }
            if (Transform* sac = lamp.entity.IsValid() ? m_scene.GetTransform(lamp.entity) : nullptr)
            {
                sac->position = middle + faces * organ.x;
                sac->rotation = glm::rotation(glm::vec3(0.0f, 0.0f, 1.0f), faces);
                sac->scale = glm::vec3(swell, swell, swell * 0.7f);
            }
            if (MeshRenderer* renderer = lamp.entity.IsValid() ? m_scene.GetMeshRenderer(lamp.entity) : nullptr)
            {
                // Never quite out while it lives
                renderer->material.emissive = m_beamColour * (m_life * (0.015f + 5.0f * lamp.on * lamp.flicker));
            }
        }
        for (uint32_t k = m_strandFirst[s]; k < m_strandFirst[s + 1]; ++k)
        {
            const StrandVertex& rest = m_strandRest[k];
            const glm::mat4& frame = frames[rest.frame];
            MeshVertex& v = m_strandShape.vertices[k];
            v.position = glm::vec3(frame * glm::vec4(rest.at, 1.0f));
            v.normal = glm::normalize(glm::mat3(frame) * rest.normal);
        }
    }
    AABB bounds;
    for (const MeshVertex& v : m_strandShape.vertices)
    {
        bounds.min = glm::min(bounds.min, v.position);
        bounds.max = glm::max(bounds.max, v.position);
    }
    m_meshes.UpdateDynamic(m_strandMesh, m_strandShape.vertices, bounds);
    if (Transform* transform = m_scene.GetTransform(m_strandEntity))
    {
        transform->position = origin;
    }
}

bool Giant::FeelAbout(const GiantWorld& world, const GiantSensed* target, float time, float dt)
{
    const float since = time - m_modeSince;
    const size_t which = m_holder >= 0 ? static_cast<size_t>(m_holder) : 0;
    const glm::vec3 door = m_reachDoor + glm::vec3(0.0f, 1.25f, 0.0f);
    // Only once it is there
    if (since < 1.5f || (m_feelTrail.size() < 2 && glm::distance(StrandTip(), door) > 1.6f && since < 6.0f))
    {
        // To the way in first
        m_strikeAt = door;
        return true;
    }
    if (m_atWindow)
    {
        m_atWindow = false;
        m_windowSmashed = true;
    }
    if (since > kFeelFor)
    {
        // Drawn back out the way it came
        const glm::vec3 back = m_feelTrail.size() > 2 ? m_feelTrail[m_feelTrail.size() - 2] : door;
        const glm::vec3 to = back - m_strikeAt;
        m_strikeAt += Unit(to, glm::vec3(0.0f)) * std::min(dt * 5.0f, glm::length(to));
        return since < kFeelFor + 3.0f && glm::distance(m_strikeAt, door) > 0.5f;
    }
    // How much of it there is to put inside
    const float deep = LengthOf(m_feelTrail);
    const float used = LengthOf(WayToDoor(world, m_strands[which].points.front())) + 1.4f + deep;
    const float left = std::min(StrandReach(which) * kMostStretch * 0.92f - used, kFeelDeep - deep);
    const auto open = [&](const glm::vec3& at) { return (!world.roofed || world.roofed(at)) && (!world.clear || world.clear(m_strikeAt, at)); };
    // In past the wall before it feels anywhere
    if (deep < kFeelPast && time < m_modeSince + 5.0f && open(m_strikeAt - m_feelOut * 0.2f))
    {
        m_feelTo = door - m_feelOut * (kFeelPast + 0.15f);
        m_feelNext = time + 0.3f;
        m_feelQuick = false;
    }
    // Somebody moving about in there is heard
    else if (target != nullptr && target->alive)
    {
        const float quick = glm::length(target->velocity);
        const glm::vec3 chest = target->feet + glm::vec3(0.0f, target->height * 0.55f, 0.0f);
        const float away = glm::distance(chest, m_strikeAt);
        if (quick > 1.8f && away < 4.0f + 2.0f * quick && away < left && (!world.clear || world.clear(m_strikeAt, chest)))
        {
            m_feelTo = chest;
            m_feelNext = time + 0.5f;
            m_feelQuick = true;
        }
    }
    if (time >= m_feelNext || glm::distance(m_strikeAt, m_feelTo) < 0.25f)
    {
        const auto roll = [this]
        {
            m_feelRolls = m_feelRolls * 1664525u + 1013904223u;
            return static_cast<float>(m_feelRolls >> 8) / static_cast<float>(1u << 24);
        };
        m_feelQuick = false;
        m_feelTo = m_strikeAt;
        for (int k = 0; k < 10; ++k)
        {
            // Along the floor, over what stands on it, up the walls
            const float a = roll() * kTau;
            const float high = k % 3 == 0 ? 0.25f : 0.3f + 1.6f * roll();
            glm::vec3 at = m_strikeAt + glm::vec3(std::cos(a), 0.0f, std::sin(a)) * (1.1f + 2.6f * roll());
            // Towards where they were, more often than not, but not at them
            if (target != nullptr && k < 5 && roll() < 0.6f)
            {
                const glm::vec3 to = Unit(glm::vec3(target->feet.x - m_strikeAt.x, 0.0f, target->feet.z - m_strikeAt.z), glm::vec3(1.0f, 0.0f, 0.0f));
                at = m_strikeAt + glm::angleAxis((roll() - 0.5f) * 1.9f, glm::vec3(0.0f, 1.0f, 0.0f)) * to * (1.1f + 1.8f * roll());
            }
            at.y = m_reachDoor.y + high;
            // Or no further from the way in than it is
            const bool back = glm::distance(at, door) < glm::distance(m_strikeAt, door) - 0.3f;
            if ((back || glm::distance(at, m_strikeAt) < left) && open(at))
            {
                m_feelTo = at;
                break;
            }
        }
        if (glm::distance(m_feelTo, m_strikeAt) < 0.1f && m_feelTrail.size() > 2)
        {
            m_feelTo = m_feelTrail[m_feelTrail.size() - 2];
        }
        m_feelNext = time + 0.7f + 1.1f * roll();
    }
    const glm::vec3 to = m_feelTo - m_strikeAt;
    const float pace = m_feelQuick ? 5.2f : 2.3f;
    m_feelSpeed += (pace * std::min(glm::length(to) / 0.6f, 1.0f) - m_feelSpeed) * std::min(dt * 5.0f, 1.0f);
    m_strikeAt += Unit(to, glm::vec3(0.0f)) * std::min(m_feelSpeed * dt, glm::length(to));
    return true;
}

glm::vec3 Giant::StrandTip() const
{
    return m_holder >= 0 && m_holder < static_cast<int>(Arms()) ? m_strands[static_cast<size_t>(m_holder)].points.back() : glm::vec3(0.0f, -1.0e6f, 0.0f);
}

const GiantSensed* Giant::Touched(const GiantWorld& world, const std::vector<GiantSensed>& people, const glm::vec3& tip, float reach) const
{
    const GiantSensed* found = nullptr;
    float nearest = reach;
    for (const GiantSensed& who : people)
    {
        const float up = std::clamp(tip.y, who.feet.y + 0.15f, who.feet.y + std::max(who.height, 0.3f));
        const glm::vec3 on{who.feet.x, up, who.feet.z};
        const float off = glm::distance(tip, on);
        if (who.alive && off < nearest && (FlatAway(tip, on) < 0.4f || !world.clear || world.clear(tip, on)))
        {
            nearest = off;
            found = &who;
        }
    }
    return found;
}

} // namespace pred
