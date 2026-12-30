#include "Game/Player/DroneRig.h"

#include "Game/World/PropKit.h"
#include "Game/World/Surfaces.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace pred
{
namespace
{
constexpr float kThigh = 0.15f;
constexpr float kShin = 0.13f;
constexpr float kFork = 0.066f;
constexpr float kWheel = DroneRig::kWheelRadius;
constexpr float kFootThick = 0.013f;
// The body's middle over what it stands on: on its wheels, and holding on
constexpr float kDriveHeight = 0.09f;
constexpr float kCrawlHeight = 0.17f;
// A step, how far a foot drifts before it takes one, and how high it is lifted
constexpr float kStepSeconds = 0.13f;
constexpr float kStepAfter = 0.085f;
constexpr float kStepLift = 0.05f;
const glm::vec3 kUp{0.0f, 1.0f, 0.0f};

struct LegPose
{
    glm::vec3 ankle{0.0f}; // from the body's middle
    float fork = 0.0f;     // 0 its wheel down, 1 folded up behind the shin
    float toes = 0.0f;     // 0 folded, 1 spread
    float pole = 1.0f;     // how far up its knee is held, rather than out
};

glm::vec3 HipAt(int leg)
{
    return {(leg & 1) ? 0.106f : -0.106f, 0.0f, (leg & 2) ? 0.135f : -0.135f};
}

// Each leg in each form, on the right and at the back; the rest mirrored
LegPose Rest(DroneForm form, int leg)
{
    const float side = (leg & 1) ? 1.0f : -1.0f;
    const bool back = (leg & 2) != 0;
    const float end = back ? 1.0f : -1.0f;
    LegPose pose;
    switch (form)
    {
    case DroneForm::Drive: pose = {{side * 0.175f, -kDriveHeight + kWheel + kFork, end * 0.2f}, 0.0f, 0.0f, 1.0f}; break;
    case DroneForm::Crawl: pose = {{side * 0.24f, -kCrawlHeight + kFootThick, end * 0.225f}, 1.0f, 1.0f, 1.0f}; break;
    case DroneForm::Swim: pose = {{side * 0.142f, -0.035f, end * 0.012f + 0.02f}, 1.0f, 0.0f, 0.4f}; break;
    case DroneForm::Leap: pose = {{side * 0.18f, -0.115f, end * 0.2f}, 0.0f, 0.0f, 1.0f}; break;
    case DroneForm::Folded: pose = {{side * 0.142f, -0.03f, end * 0.012f}, 1.0f, 0.0f, 0.9f}; break;
    }
    return pose;
}

// Standing on a tray narrower than it stands on the ground
glm::vec3 Perched(int leg)
{
    return {(leg & 1) ? 0.145f : -0.145f, -kDriveHeight + kWheel + kFork, (leg & 2) ? 0.12f : -0.12f};
}

float NeckOf(DroneForm form)
{
    switch (form)
    {
    case DroneForm::Drive: return 0.27f;
    case DroneForm::Crawl: return 0.25f;
    case DroneForm::Swim: return 0.25f;
    case DroneForm::Leap: return 0.22f;
    case DroneForm::Folded: return 0.112f;
    }
    return 0.27f;
}

glm::mat4 Frame(const glm::vec3& at, const glm::quat& turn)
{
    return glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(turn);
}

// Hung from a place towards another, its x as near a hint as it goes
glm::quat Hung(const glm::vec3& from, const glm::vec3& to, const glm::vec3& across)
{
    const glm::vec3 y = glm::normalize(from - to);
    glm::vec3 x = across - y * glm::dot(across, y);
    x = glm::dot(x, x) > 1.0e-8f ? glm::normalize(x) : glm::normalize(glm::cross(y, glm::vec3(0.0f, 0.0f, 1.0f)));
    return glm::quat_cast(glm::mat3(x, y, glm::cross(x, y)));
}

float Ease(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

const char* DroneRig::ModelOf(int piece)
{
    static constexpr const char* kBody[] = {"drone_hull", "drone_lid_l", "drone_lid_r", "drone_fan", "drone_fan", "drone_screw", "drone_screw", "drone_neck"};
    static constexpr const char* kLeg[] = {"drone_hip", "drone_thigh", "drone_shin", "drone_fork", "drone_wheel", "drone_toe", "drone_toe", "drone_toe"};
    return piece < FirstLeg ? kBody[piece] : kLeg[(piece - FirstLeg) % kPerLeg];
}

MeshData DroneRig::MeshOf(const char* model)
{
    MeshData all;
    for (const PropKit::Part& part : PropKit::Find(model))
    {
        MeshData mesh = part.mesh;
        for (MeshVertex& vertex : mesh.vertices)
        {
            vertex.color = 0xffffffffu;
        }
        all.Append(mesh, glm::mat4(1.0f));
    }
    return all;
}

std::vector<glm::vec3> DroneRig::Outline(const char* model)
{
    // The farthest out each way
    const MeshData mesh = MeshOf(model);
    std::vector<glm::vec3> points;
    constexpr int kWays = 96;
    for (int i = 0; i < kWays && !mesh.vertices.empty(); ++i)
    {
        const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(kWays);
        const float a = static_cast<float>(i) * 2.39996323f;
        const float r = std::sqrt(1.0f - y * y);
        const glm::vec3 way{std::cos(a) * r, y, std::sin(a) * r};
        const auto far = std::max_element(mesh.vertices.begin(), mesh.vertices.end(),
                                          [&](const MeshVertex& p, const MeshVertex& q) { return glm::dot(p.position, way) < glm::dot(q.position, way); });
        if (std::none_of(points.begin(), points.end(), [&](const glm::vec3& p) { return glm::distance(p, far->position) < 1.0e-4f; }))
        {
            points.push_back(far->position);
        }
    }
    return points;
}

Material DroneRig::Paint()
{
    Material paint = Surfaces::Skin("drone");
    paint.weathering = 0.0f;
    // What settles on it goes with it as it moves
    paint.surfaceOnThing = true;
    paint.surfaceOnRest = true;
    return paint;
}

int DroneRig::TakeSteps()
{
    const int steps = m_steps;
    m_steps = 0;
    return steps;
}

void DroneRig::Reset(const Doing& doing)
{
    *this = DroneRig{};
    m_share[static_cast<size_t>(doing.form)] = 1.0f;
    m_neck = NeckOf(doing.form);
    m_lids = doing.form == DroneForm::Swim ? 1.0f : 0.0f;
    m_perch = doing.perched ? 1.0f : 0.0f;
    m_last = doing.position;
    m_lastRotation = doing.rotation;
    Pose(nullptr, doing, 0.0f);
}

void DroneRig::Update(const PhysicsWorld* physics, const Doing& doing, float dt)
{
    if (dt <= 0.0f)
    {
        Pose(physics, doing, 0.0f);
        return;
    }
    // How it is moving, from where it has been
    const glm::vec3 moved = doing.position - m_last;
    const bool jumped = glm::length(moved) > 2.0f;
    const glm::vec3 speed = jumped ? glm::vec3(0.0f) : moved / dt;
    const glm::vec3 up = doing.rotation * kUp;
    const float ease = 1.0f - std::exp(-18.0f * dt);
    const glm::vec3 before = m_velocity;
    m_velocity += (speed - m_velocity) * ease;
    glm::quat turned = doing.rotation * glm::inverse(m_lastRotation);
    if (turned.w < 0.0f)
    {
        turned = -turned;
    }
    m_turning += (2.0f * glm::dot(glm::vec3(turned.x, turned.y, turned.z), up) / dt - m_turning) * ease;
    m_last = doing.position;
    m_lastRotation = doing.rotation;
    if (jumped)
    {
        m_holding = false;
    }

    // From one form into another
    float all = 0.0f;
    for (int i = 0; i < kDroneForms; ++i)
    {
        float& share = m_share[static_cast<size_t>(i)];
        const bool wanted = i == static_cast<int>(doing.form);
        const float rate = doing.form == DroneForm::Leap ? 9.0f : m_share[static_cast<size_t>(DroneForm::Folded)] > 0.02f ? 1.6f : 3.6f;
        share = std::clamp(share + (wanted ? rate : -rate) * dt, 0.0f, 1.0f);
        all += share;
    }
    for (float& share : m_share)
    {
        share /= std::max(all, 1.0e-4f);
    }
    m_lids = std::clamp(m_lids + (doing.form == DroneForm::Swim ? 1.7f : -1.7f) * dt, 0.0f, 1.0f);

    m_perch = doing.perched ? 1.0f : std::max(m_perch - 7.0f * dt, 0.0f);

    const glm::vec3 forward = doing.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    const float along = glm::dot(m_velocity, forward);
    for (int side = 0; side < 2; ++side)
    {
        const float rim = along + m_turning * (side == 0 ? -0.175f : 0.175f);
        m_wheelSpin[static_cast<size_t>(side)] = std::fmod(m_wheelSpin[static_cast<size_t>(side)] - rim / kWheel * dt, glm::two_pi<float>());
    }
    const float swimming = Share(DroneForm::Swim);
    const glm::vec3 going = glm::inverse(doing.rotation) * m_velocity;
    m_steer += (glm::clamp(going / 2.0f, -1.0f, 1.0f) * swimming - m_steer) * (1.0f - std::exp(-7.0f * dt));
    // Backwards, its screws turn the other way
    m_screwSpin = std::fmod(m_screwSpin + (doing.dead ? 0.0f : going.z > 0.3f ? -1.0f : 1.0f) * swimming * (14.0f + glm::length(m_velocity) * 26.0f) * dt, glm::two_pi<float>());
    m_kick = std::fmod(m_kick + dt * (1.6f + glm::length(m_velocity) * 2.0f), glm::two_pi<float>());

    // Its body sinking on its legs as it lands, and swinging back up
    const float shove = std::clamp(glm::dot(m_velocity - before, up), -1.2f, 1.2f);
    const float grips = Share(DroneForm::Drive) + Share(DroneForm::Leap) + Share(DroneForm::Crawl);
    m_rideSpeed -= shove * 0.42f * grips;
    SpringTo(m_ride, m_rideSpeed, 0.0f, 420.0f, 24.0f, dt);
    m_ride = std::clamp(m_ride, -0.026f, 0.02f);

    Step(physics, doing, dt);
    Pose(physics, doing, dt);
}

void DroneRig::Step(const PhysicsWorld* physics, const Doing& doing, float dt)
{
    if (Share(DroneForm::Crawl) < 0.02f || physics == nullptr)
    {
        m_holding = false;
        return;
    }
    const glm::vec3 up = doing.rotation * kUp;
    // Where each foot would stand, on what is under it
    std::array<glm::vec3, kLegs> home;
    for (int leg = 0; leg < kLegs; ++leg)
    {
        const glm::vec3 rest = Rest(DroneForm::Crawl, leg).ankle;
        const glm::vec3 over = doing.position + doing.rotation * glm::vec3(rest.x, 0.0f, rest.z) + m_velocity * 0.07f;
        const RayHit under = physics->RayCastStatic(over + up * 0.06f, -up, 0.06f + kCrawlHeight + 0.12f);
        home[static_cast<size_t>(leg)] = under.hit ? under.position + under.normal * kFootThick : over - up * (kCrawlHeight - kFootThick);
    }
    if (!m_holding)
    {
        for (int leg = 0; leg < kLegs; ++leg)
        {
            m_feet[static_cast<size_t>(leg)] = {home[static_cast<size_t>(leg)], home[static_cast<size_t>(leg)], home[static_cast<size_t>(leg)], -1.0f};
        }
        m_holding = true;
        return;
    }
    // Two at a time, corner to corner
    const auto stepping = [this](int leg) { return m_feet[static_cast<size_t>(leg)].going >= 0.0f; };
    for (int leg = 0; leg < kLegs; ++leg)
    {
        Foot& foot = m_feet[static_cast<size_t>(leg)];
        const glm::vec3& at = home[static_cast<size_t>(leg)];
        if (foot.going >= 0.0f)
        {
            foot.to = at;
            foot.going += dt / kStepSeconds;
            if (foot.going >= 1.0f)
            {
                foot.going = -1.0f;
                foot.held = foot.to;
                ++m_steps;
                continue;
            }
            foot.held = glm::mix(foot.from, foot.to, Ease(foot.going)) + up * (std::sin(foot.going * glm::pi<float>()) * kStepLift);
            continue;
        }
        const float off = glm::distance(foot.held, at);
        const bool turn = !stepping(leg ^ 1) && !stepping(leg ^ 2);
        if ((off > kStepAfter && turn) || off > 0.24f)
        {
            foot.from = foot.held;
            foot.to = at;
            foot.going = 0.0f;
        }
    }
}

void DroneRig::Pose(const PhysicsWorld* physics, const Doing& doing, float dt)
{
    const glm::vec3 up = doing.rotation * kUp;
    const glm::mat4 body = Frame(doing.position + up * m_ride, doing.rotation);
    const float still = doing.dead ? 0.0f : 1.0f;

    m_neck = 0.0f;
    for (int i = 0; i < kDroneForms; ++i)
    {
        m_neck += NeckOf(static_cast<DroneForm>(i)) * m_share[static_cast<size_t>(i)];
    }
    m_pieces[Hull] = body;
    m_pieces[Neck] = body * glm::translate(glm::mat4(1.0f), {0.0f, m_neck, kHeadForward});

    // The covers opening, and then the fans standing up out of the well
    const float open = Ease(m_lids / 0.45f);
    const float risen = Ease((m_lids - 0.4f) / 0.6f);
    for (int side = 0; side < 2; ++side)
    {
        const float s = side == 0 ? -1.0f : 1.0f;
        m_pieces[static_cast<size_t>(LidLeft + side)] = body * glm::translate(glm::mat4(1.0f), {s * 0.0945f, 0.0625f, 0.0685f}) *
                                                        glm::rotate(glm::mat4(1.0f), -s * open * glm::radians(118.0f), glm::vec3(0.0f, 0.0f, 1.0f));
        // Turned to push it the way it goes
        const glm::mat4 fan = body * glm::translate(glm::mat4(1.0f), {s * 0.0445f, 0.037f + risen * 0.02f, 0.03f}) *
                              glm::rotate(glm::mat4(1.0f), -m_steer.x * risen * 0.5f, kUp) * glm::rotate(glm::mat4(1.0f), m_steer.y * risen * 0.45f, glm::vec3(1.0f, 0.0f, 0.0f)) *
                              glm::rotate(glm::mat4(1.0f), (1.0f - risen) * glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
        m_pieces[static_cast<size_t>(FanLeft + side)] = fan;
        m_pieces[static_cast<size_t>(ScrewLeft + side)] = fan * glm::translate(glm::mat4(1.0f), {0.0f, 0.047f, -0.004f}) *
                                                          glm::rotate(glm::mat4(1.0f), s * m_screwSpin, glm::vec3(0.0f, 0.0f, 1.0f));
    }

    const glm::quat back = glm::inverse(doing.rotation);
    const float crawling = Share(DroneForm::Crawl);
    const float rolling = Share(DroneForm::Drive) + Share(DroneForm::Leap);
    for (int leg = 0; leg < kLegs; ++leg)
    {
        const size_t l = static_cast<size_t>(leg);
        LegPose pose{glm::vec3(0.0f), 0.0f, 0.0f, 0.0f};
        for (int i = 0; i < kDroneForms; ++i)
        {
            const float share = m_share[static_cast<size_t>(i)];
            const LegPose rest = Rest(static_cast<DroneForm>(i), leg);
            glm::vec3 ankle = rest.ankle;
            if (i == static_cast<int>(DroneForm::Drive) || i == static_cast<int>(DroneForm::Leap))
            {
                ankle = glm::mix(ankle, Perched(leg), m_perch);
            }
            if (i == static_cast<int>(DroneForm::Crawl) && m_holding)
            {
                ankle = back * (m_feet[l].held - doing.position);
            }
            if (i == static_cast<int>(DroneForm::Swim))
            {
                const float phase = m_kick + ((leg & 1) ? glm::pi<float>() : 0.0f) + ((leg & 2) ? 0.9f : 0.0f);
                ankle.y += std::sin(phase) * 0.006f * still;
                ankle -= m_steer * glm::vec3(0.012f, 0.014f, 0.02f);
            }
            pose.ankle += ankle * share;
            pose.fork += rest.fork * share;
            pose.toes += rest.toes * share;
            pose.pole += rest.pole * share;
        }
        // On its wheels, each down on what is under it
        float hang = 0.0f;
        if (physics != nullptr && !doing.perched && rolling > 0.05f && up.y > 0.4f)
        {
            const glm::vec3 wheel = doing.position + doing.rotation * glm::vec3(pose.ankle.x, 0.0f, pose.ankle.z);
            const float flat = -(pose.ankle.y - kFork - kWheel);
            const RayHit under = physics->RayCastStatic(wheel + up * 0.08f, -up, 0.08f + flat + 0.06f);
            const float ground = under.hit ? under.distance - 0.08f : flat + (doing.form == DroneForm::Leap ? 0.0f : 0.04f);
            hang = std::clamp(flat - ground, -0.045f, 0.13f) * rolling;
        }
        m_hang[l] += (hang - m_hang[l]) * (dt > 0.0f ? 1.0f - std::exp(-30.0f * dt) : 1.0f);
        pose.ankle.y += m_hang[l];
        // Feet where they are, whatever the body does on them
        pose.ankle.y -= m_ride * std::clamp(rolling + crawling, 0.0f, 1.0f);

        const float side = (leg & 1) ? 1.0f : -1.0f;
        const glm::vec3 hip = HipAt(leg);
        const glm::vec3 out = glm::normalize(glm::vec3(side, 0.0f, (leg & 2) ? 0.35f : -0.35f));
        const glm::quat upright{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 to{0.0f};
        glm::vec3 ankle{0.0f};
        glm::vec3 knee{0.0f};
        glm::vec3 across{0.0f};
        glm::quat thigh = upright;
        glm::quat shin = upright;
        glm::quat fork = upright;
        for (int pass = 0; pass < (m_perch > 0.5f ? 4 : 1); ++pass)
        {
            if (pass > 0)
            {
                // Its foot lifted by what of it would be through the tray
                const float low = std::min(ankle.y + (fork * glm::vec3(0.0f, -kFork, 0.0f)).y - kWheel, ankle.y - kFootThick);
                pose.ankle.y = ankle.y + std::max(-kDriveHeight - low, 0.0f);
            }
            to = pose.ankle - hip;
            float far = glm::length(to);
            to = far > 1.0e-4f ? to / far : glm::vec3(0.0f, -1.0f, 0.0f);
            far = std::clamp(far, kThigh - kShin + 0.004f, kThigh + kShin - 0.003f);
            ankle = hip + to * far;
            glm::vec3 pole = glm::normalize(kUp * pose.pole + out * 0.55f);
            pole -= to * glm::dot(pole, to);
            pole = glm::dot(pole, pole) > 1.0e-6f ? glm::normalize(pole) : out;
            const float reach = (kThigh * kThigh - kShin * kShin + far * far) / (2.0f * far);
            const float lift = std::sqrt(std::max(kThigh * kThigh - reach * reach, 0.0f));
            knee = hip + to * reach + pole * lift;

            // Every joint of a leg turns about the one way across it
            across = glm::cross(pole, to);
            // Told apart from its opposite by the way each leg goes out, so it never swaps ends as the leg moves
            const glm::vec3 crosswise = glm::normalize(glm::vec3(std::abs(out.z), 0.0f, -out.x * glm::sign(out.z)));
            const glm::vec3 usual = glm::mix(glm::vec3(1.0f, 0.0f, 0.0f), crosswise, crawling);
            across = glm::normalize(glm::dot(across, usual) < 0.0f ? -across : across);
            thigh = Hung(hip, knee, across);
            shin = Hung(knee, ankle, across);
            const glm::quat tucked = shin * glm::angleAxis(glm::radians((leg & 2) ? 118.0f : -118.0f), glm::vec3(1.0f, 0.0f, 0.0f));
            fork = glm::normalize(glm::slerp(upright, tucked, pose.fork));
        }

        const size_t first = static_cast<size_t>(FirstLeg + leg * kPerLeg);
        const glm::vec3 upwards = glm::normalize(kUp - across * across.y);
        m_pieces[first + Hip] = body * Frame(hip, glm::quat_cast(glm::mat3(across, upwards, glm::cross(across, upwards))));
        m_pieces[first + Thigh] = body * Frame(hip, thigh);
        m_pieces[first + Shin] = body * Frame(knee, shin);
        m_pieces[first + Fork] = body * Frame(ankle, fork);
        m_pieces[first + Wheel] = body * Frame(ankle + fork * glm::vec3(0.0f, -kFork, 0.0f), fork) *
                                  glm::rotate(glm::mat4(1.0f), m_wheelSpin[static_cast<size_t>(leg & 1)] * rolling, glm::vec3(1.0f, 0.0f, 0.0f));
        for (int toe = 0; toe < kToes; ++toe)
        {
            // Outwards, and either side of it
            const float round = std::atan2(-out.x, -out.z) + static_cast<float>(toe) * glm::two_pi<float>() / 3.0f;
            const glm::quat spread = glm::angleAxis(round, kUp);
            const glm::quat folded = shin * glm::angleAxis(static_cast<float>(toe) * glm::two_pi<float>() / 3.0f, kUp) * glm::angleAxis(glm::radians(82.0f), glm::vec3(1.0f, 0.0f, 0.0f));
            m_pieces[first + static_cast<size_t>(Toe + toe)] = body * Frame(ankle, glm::normalize(glm::slerp(folded, spread, Ease(pose.toes))));
        }
    }
}

} // namespace pred
