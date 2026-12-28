#include "Engine/Assets/ModelAsset.h"
#include "Engine/Assets/GltfImport.h"
#include "Engine/Core/JsonText.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Render/Primitives.h"

#include <nlohmann/json.hpp>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <map>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <glm/gtx/quaternion.hpp>
#include <fstream>

namespace pred
{
namespace
{
glm::vec3 ReadVec3(const nlohmann::json& node, const glm::vec3& fallback)
{
    if (!node.is_array() || node.size() != 3)
    {
        return fallback;
    }
    return glm::vec3(node[0].get<float>(), node[1].get<float>(), node[2].get<float>());
}

nlohmann::json WriteVec3(const glm::vec3& value)
{
    return nlohmann::json::array({value.x, value.y, value.z});
}

template <typename T>
void ReadField(const nlohmann::json& node, const char* key, T& target)
{
    if (const auto it = node.find(key); it != node.end() && !it->is_null())
    {
        target = it->get<T>();
    }
}

glm::mat4 EulerMatrix(const glm::vec3& degrees)
{
    // X then Y then Z
    return glm::rotate(glm::mat4(1.0f), glm::radians(degrees.z), glm::vec3(0.0f, 0.0f, 1.0f)) *
           glm::rotate(glm::mat4(1.0f), glm::radians(degrees.y), glm::vec3(0.0f, 1.0f, 0.0f)) *
           glm::rotate(glm::mat4(1.0f), glm::radians(degrees.x), glm::vec3(1.0f, 0.0f, 0.0f));
}

} // namespace

glm::mat4 EulerDegreesMatrix(const glm::vec3& degrees)
{
    return EulerMatrix(degrees);
}

glm::vec3 EulerDegreesFromMatrix(const glm::mat4& matrix)
{
    float z = 0.0f;
    float y = 0.0f;
    float x = 0.0f;
    glm::extractEulerAngleZYX(matrix, z, y, x);
    return glm::degrees(glm::vec3(x, y, z));
}

const char* PartShapeName(PartShape shape)
{
    switch (shape)
    {
    case PartShape::Cylinder:
        return "cylinder";
    case PartShape::Sphere:
        return "sphere";
    case PartShape::Mesh:
        return "mesh";
    case PartShape::Box:
    default:
        return "box";
    }
}

PartShape PartShapeFromString(const std::string& name)
{
    if (name == "cylinder")
    {
        return PartShape::Cylinder;
    }
    if (name == "sphere")
    {
        return PartShape::Sphere;
    }
    if (name == "mesh")
    {
        return PartShape::Mesh;
    }
    return PartShape::Box;
}

glm::quat ModelSocket::Rotation() const
{
    return glm::quat_cast(EulerMatrix(rotation));
}

glm::mat4 ModelPart::LocalMatrix() const
{
    return glm::translate(glm::mat4(1.0f), position) * EulerMatrix(rotation);
}

MeshData ModelAsset::BuildPartMesh(const ModelPart& part) const
{
    switch (part.shape)
    {
    case PartShape::Cylinder:
        return Primitives::Cylinder(part.size.x * 0.5f, part.size.y, Primitives::Sides(part.size.x * 0.5f));
    case PartShape::Sphere:
        return Primitives::Sphere(part.size.x * 0.5f, 28, 18);
    case PartShape::Mesh:
    {
        // An imported mesh carries its own vertices
        MeshData scaled = part.mesh;
        for (MeshVertex& vertex : scaled.vertices)
        {
            vertex.position *= part.size;
        }
        return scaled;
    }
    case PartShape::Box:
    default:
        return Primitives::Box(part.size);
    }
}

const ModelSocket* ModelAsset::FindSocket(const std::string& socketName) const
{
    const auto it = std::find_if(sockets.begin(), sockets.end(),
                                 [&](const ModelSocket& socket) { return socket.name == socketName; });
    return it == sockets.end() ? nullptr : &*it;
}

const AnimationClip* ModelAsset::FindClip(const std::string& clipName) const
{
    const auto it = std::find_if(clips.begin(), clips.end(),
                                 [&](const AnimationClip& clip) { return clip.name == clipName; });
    return it == clips.end() ? nullptr : &*it;
}

ModelPart* ModelAsset::FindPart(const std::string& partName)
{
    const auto it = std::find_if(parts.begin(), parts.end(),
                                 [&](const ModelPart& part) { return part.name == partName; });
    return it == parts.end() ? nullptr : &*it;
}

const ModelPart* ModelAsset::FindPart(const std::string& partName) const
{
    const auto it = std::find_if(parts.begin(), parts.end(),
                                 [&](const ModelPart& part) { return part.name == partName; });
    return it == parts.end() ? nullptr : &*it;
}

TrackSample SampleTrack(const AnimationTrack& track, float time)
{
    TrackSample sample;
    if (track.keys.empty())
    {
        return sample;
    }
    const std::vector<AnimationKey>& keys = track.keys;
    const auto take = [&](const AnimationKey& key)
    {
        sample.position = key.position;
        sample.euler = key.rotation;
        sample.rotation = glm::quat(glm::radians(key.rotation));
        sample.visible = key.visible;
        sample.holder = key.holder;
    };
    if (time <= keys.front().time)
    {
        take(keys.front());
        return sample;
    }
    if (time >= keys.back().time)
    {
        take(keys.back());
        return sample;
    }
    for (size_t i = 1; i < keys.size(); ++i)
    {
        // The first key after `time`, strictly
        if (time >= keys[i].time)
        {
            continue;
        }
        const AnimationKey& a = keys[i - 1];
        const AnimationKey& b = keys[i];
        take(a);
        // A part that changes hands does so at the key, all at once
        if (a.holder != b.holder)
        {
            return sample;
        }
        const float span = std::max(b.time - a.time, 1e-5f);
        const float raw = std::clamp((time - a.time) / span, 0.0f, 1.0f);
        if (a.ease == KeyEase::Smooth)
        {
            // Straight on through the keys on its way, at rest only where it stops or turns back
            const auto passing = [&](size_t k)
            {
                return k > 0 && k + 1 < keys.size() && keys[k - 1].ease == KeyEase::Smooth && keys[k].ease == KeyEase::Smooth &&
                       keys[k - 1].holder == keys[k].holder && keys[k + 1].holder == keys[k].holder && keys[k - 1].visible == keys[k].visible;
            };
            const auto slope = [&](size_t k, const auto& step)
            {
                glm::vec3 out(0.0f);
                if (!passing(k))
                {
                    return out;
                }
                const float h0 = std::max(keys[k].time - keys[k - 1].time, 1e-4f);
                const float h1 = std::max(keys[k + 1].time - keys[k].time, 1e-4f);
                const glm::vec3 d0 = step(k - 1) / h0;
                const glm::vec3 d1 = step(k) / h1;
                for (int axis = 0; axis < 3; ++axis)
                {
                    if (d0[axis] * d1[axis] > 1e-12f)
                    {
                        const float w0 = 2.0f * h1 + h0;
                        const float w1 = h1 + 2.0f * h0;
                        out[axis] = (w0 + w1) / (w0 / d0[axis] + w1 / d1[axis]);
                    }
                }
                return out;
            };
            const auto moved = [&](size_t k) { return keys[k + 1].position - keys[k].position; };
            const float u2 = raw * raw;
            const float u3 = u2 * raw;
            sample.position = a.position * (2.0f * u3 - 3.0f * u2 + 1.0f) + slope(i - 1, moved) * (span * (u3 - 2.0f * u2 + raw)) + b.position * (3.0f * u2 - 2.0f * u3) +
                              slope(i, moved) * (span * (u3 - u2));
            const auto turned = [&](size_t k) { return glm::quat(glm::radians(keys[k].rotation)); };
            // As a turn about an axis, the short way
            const auto spun = [&](size_t k)
            {
                glm::quat by = glm::inverse(turned(k)) * turned(k + 1);
                by = by.w < 0.0f ? -by : by;
                const glm::vec3 axis{by.x, by.y, by.z};
                const float sine = glm::length(axis);
                return sine < 1e-6f ? glm::vec3(0.0f) : axis * (2.0f * std::atan2(sine, by.w) / sine);
            };
            const auto spin = [](const glm::vec3& by)
            {
                const float angle = glm::length(by);
                return angle < 1e-6f ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f) : glm::angleAxis(angle, by / angle);
            };
            const glm::quat q0 = turned(i - 1);
            const glm::quat q3 = turned(i);
            const glm::quat q1 = q0 * spin(slope(i - 1, spun) * (span / 3.0f));
            const glm::quat q2 = q3 * spin(slope(i, spun) * (-span / 3.0f));
            const glm::quat q12 = glm::slerp(q1, q2, raw);
            sample.rotation = glm::slerp(glm::slerp(glm::slerp(q0, q1, raw), q12, raw), glm::slerp(q12, glm::slerp(q2, q3, raw), raw), raw);
            sample.euler = glm::degrees(glm::eulerAngles(sample.rotation));
            sample.visible = a.visible;
            return sample;
        }
        // How the gap is crossed is a property of the key being left
        const float t = a.ease == KeyEase::Step ? 0.0f : raw;
        sample.position = glm::mix(a.position, b.position, t);

        const glm::quat from = glm::quat(glm::radians(a.rotation));
        const glm::quat to = glm::quat(glm::radians(b.rotation));
        sample.rotation = glm::slerp(from, to, t);
        sample.euler = glm::degrees(glm::eulerAngles(sample.rotation));

        // Visibility does not fade
        sample.visible = a.visible;
        return sample;
    }
    take(keys.back());
    return sample;
}

glm::vec3 ModelAsset::HandRest(int side) const
{
    const ModelSocket* socket = FindSocket(side == 0 ? "support" : "grip");
    return socket != nullptr ? socket->position : glm::vec3(0.0f);
}

bool ModelAsset::HandAt(const AnimationClip* clip, int side, float time, glm::vec3& offset, glm::quat& turn) const
{
    offset = glm::vec3(0.0f);
    turn = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    if (clip == nullptr)
    {
        return false;
    }
    const std::string trackName = side == 0 ? kLeftHandTrack : kRightHandTrack;
    for (const AnimationTrack& track : clip->tracks)
    {
        if (track.part == trackName && !track.keys.empty())
        {
            const TrackSample sample = SampleTrack(track, time);
            offset = sample.position;
            // The same order of turns the editor's fields and the parts use
            turn = glm::quat_cast(EulerMatrix(sample.euler));
            return true;
        }
    }
    return false;
}

glm::mat4 ModelAsset::HandFrameAt(const AnimationClip* clip, int side, float time, const glm::vec3& rest) const
{
    glm::vec3 offset{0.0f};
    glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    HandAt(clip, side, time, offset, turn);
    return glm::translate(glm::mat4(1.0f), rest + offset) * glm::mat4_cast(turn);
}

glm::mat4 ModelAsset::PartMatrixAt(const ModelPart& part, const AnimationClip* clip, float time,
                                   float* visibility, const glm::vec3* handRest, int depth) const
{
    if (visibility != nullptr)
    {
        *visibility = part.visible ? 1.0f : 0.0f;
    }

    // Its own movement first
    glm::mat4 own = part.LocalMatrix();
    bool ownHand = false;
    if (clip != nullptr && !clip->tracks.empty())
    {
        const auto track = std::find_if(clip->tracks.begin(), clip->tracks.end(),
                                        [&](const AnimationTrack& candidate) { return candidate.part == part.name; });
        if (track != clip->tracks.end() && !track->keys.empty())
        {
            const TrackSample sample = SampleTrack(*track, time);
            if (visibility != nullptr)
            {
                *visibility = part.visible ? sample.visible : 0.0f;
            }
            if (sample.holder != PartHolder::Weapon)
            {
                // In a hand: wherever the hand is, and where the part sits in it
                const int side = sample.holder == PartHolder::LeftHand ? 0 : 1;
                const glm::vec3 rest = handRest != nullptr ? handRest[side] : HandRest(side);
                own = HandFrameAt(clip, side, time, rest) * glm::translate(glm::mat4(1.0f), sample.position) *
                      EulerMatrix(sample.euler);
                ownHand = true;
            }
            else
            {
                // In the weapon
                own = glm::translate(glm::mat4(1.0f), part.position + sample.position) *
                      EulerMatrix(part.rotation + sample.euler);
            }
        }
    }

    // The part it moves with, if any
    if (!part.parent.empty() && !ownHand && depth < 8)
    {
        if (const ModelPart* parent = FindPart(part.parent); parent != nullptr && parent != &part)
        {
            float parentVisible = 1.0f;
            const glm::mat4 moved = PartMatrixAt(*parent, clip, time, &parentVisible, handRest, depth + 1);
            own = moved * glm::inverse(parent->LocalMatrix()) * own;
            // A magazine gone into a pouch takes its pieces with it
            if (visibility != nullptr)
            {
                *visibility = std::min(*visibility, parentVisible);
            }
        }
    }
    return own;
}

bool ModelAsset::LoadFromFile(const std::filesystem::path& file)
{
    // A model made for the game in Blender is read straight from its .glb
    if (IsGltfFile(file))
    {
        GltfImportOptions options;
        options.asAuthored = true;
        ModelAsset read;
        if (!LoadGlbModel(file, options, read))
        {
            return false;
        }
        *this = std::move(read);
        name = file.stem().string();
        return true;
    }
    std::ifstream stream(file);
    if (!stream.is_open())
    {
        return false;
    }

    nlohmann::json json;
    try
    {
        stream >> json;
    }
    catch (const std::exception& error)
    {
        PRED_LOG_ERROR(Asset, "Model {} is not valid JSON: {}", file.string(), error.what());
        return false;
    }

    parts.clear();
    sockets.clear();
    clips.clear();
    name = file.stem().string();
    ReadField(json, "name", name);
    kind.clear();
    ReadField(json, "kind", kind);

    if (const auto it = json.find("parts"); it != json.end() && it->is_array())
    {
        for (const auto& node : *it)
        {
            ModelPart part;
            ReadField(node, "name", part.name);
            std::string shape = PartShapeName(part.shape);
            ReadField(node, "shape", shape);
            part.shape = PartShapeFromString(shape);

            if (const auto field = node.find("position"); field != node.end())
            {
                part.position = ReadVec3(*field, part.position);
            }
            if (const auto field = node.find("rotation"); field != node.end())
            {
                part.rotation = ReadVec3(*field, part.rotation);
            }
            if (const auto field = node.find("size"); field != node.end())
            {
                part.size = ReadVec3(*field, part.size);
            }
            if (const auto field = node.find("color"); field != node.end())
            {
                part.color = ReadVec3(*field, part.color);
            }
            ReadField(node, "roughness", part.roughness);
            ReadField(node, "metallic", part.metallic);
            ReadField(node, "emissive", part.emissive);
            ReadField(node, "visible", part.visible);
            ReadField(node, "source", part.sourceFile);
            ReadField(node, "texture", part.texture);
            ReadField(node, "surface", part.surface);
            ReadField(node, "surfaceScale", part.surfaceScale);
            ReadField(node, "surfaceKeep", part.surfaceKeep);
            ReadField(node, "surfaceOnThing", part.surfaceOnThing);
            ReadField(node, "surfaceWear", part.surfaceWear);
            ReadField(node, "glass", part.glass);
            ReadField(node, "parent", part.parent);

            // An imported mesh is stored inline, as flat arrays
            if (const auto field = node.find("mesh"); field != node.end() && field->is_object())
            {
                const auto positions = field->find("positions");
                const auto normals = field->find("normals");
                const auto uvs = field->find("uvs");
                const auto indices = field->find("indices");
                if (positions != field->end() && indices != field->end())
                {
                    const auto& p = *positions;
                    for (size_t i = 0; i + 2 < p.size(); i += 3)
                    {
                        MeshVertex vertex;
                        vertex.position = {p[i].get<float>(), p[i + 1].get<float>(), p[i + 2].get<float>()};
                        if (normals != field->end() && i + 2 < normals->size())
                        {
                            vertex.normal = {(*normals)[i].get<float>(), (*normals)[i + 1].get<float>(),
                                             (*normals)[i + 2].get<float>()};
                        }
                        if (uvs != field->end() && (i / 3) * 2 + 1 < uvs->size())
                        {
                            vertex.uv = {(*uvs)[(i / 3) * 2].get<float>(), (*uvs)[(i / 3) * 2 + 1].get<float>()};
                        }
                        part.mesh.vertices.push_back(vertex);
                    }
                    for (const auto& index : *indices)
                    {
                        part.mesh.indices.push_back(index.get<uint32_t>());
                    }
                }
            }
            parts.push_back(std::move(part));
        }
    }

    if (const auto it = json.find("sockets"); it != json.end() && it->is_array())
    {
        for (const auto& node : *it)
        {
            ModelSocket socket;
            ReadField(node, "name", socket.name);
            if (const auto field = node.find("position"); field != node.end())
            {
                socket.position = ReadVec3(*field, socket.position);
            }
            if (const auto field = node.find("rotation"); field != node.end())
            {
                socket.rotation = ReadVec3(*field, socket.rotation);
            }
            sockets.push_back(std::move(socket));
        }
    }

    if (const auto it = json.find("clips"); it != json.end() && it->is_array())
    {
        for (const auto& node : *it)
        {
            AnimationClip clip;
            ReadField(node, "name", clip.name);
            ReadField(node, "duration", clip.duration);
            ReadField(node, "loop", clip.loop);
            if (const auto tracks = node.find("tracks"); tracks != node.end() && tracks->is_array())
            {
                for (const auto& trackNode : *tracks)
                {
                    AnimationTrack track;
                    ReadField(trackNode, "part", track.part);
                    if (const auto keys = trackNode.find("keys"); keys != trackNode.end() && keys->is_array())
                    {
                        for (const auto& keyNode : *keys)
                        {
                            AnimationKey key;
                            ReadField(keyNode, "time", key.time);
                            if (const auto field = keyNode.find("position"); field != keyNode.end())
                            {
                                key.position = ReadVec3(*field, key.position);
                            }
                            if (const auto field = keyNode.find("rotation"); field != keyNode.end())
                            {
                                key.rotation = ReadVec3(*field, key.rotation);
                            }
                            ReadField(keyNode, "visible", key.visible);
                            // Absent in anything authored before easing existed
                            std::string ease = "linear";
                            ReadField(keyNode, "ease", ease);
                            key.ease = ease == "step"     ? KeyEase::Step
                                       : ease == "smooth" ? KeyEase::Smooth
                                                          : KeyEase::Linear;
                            std::string held = "weapon";
                            ReadField(keyNode, "held", held);
                            key.holder = held == "left"    ? PartHolder::LeftHand
                                         : held == "right" ? PartHolder::RightHand
                                                           : PartHolder::Weapon;
                            track.keys.push_back(key);
                        }
                        std::sort(track.keys.begin(), track.keys.end(),
                                  [](const AnimationKey& a, const AnimationKey& b)
                                  { return a.time < b.time; });
                    }
                    clip.tracks.push_back(std::move(track));
                }
            }
            clips.push_back(std::move(clip));
        }
    }

    PRED_LOG_INFO(Asset, "Loaded model '{}': {} parts, {} sockets, {} clips", name, parts.size(),
                  sockets.size(), clips.size());
    return true;
}

bool ModelAsset::SaveToFile(const std::filesystem::path& file) const
{
    nlohmann::json json;
    json["name"] = name;
    if (!kind.empty())
    {
        json["kind"] = kind;
    }

    nlohmann::json partArray = nlohmann::json::array();
    for (const ModelPart& part : parts)
    {
        nlohmann::json node;
        node["name"] = part.name;
        node["shape"] = PartShapeName(part.shape);
        node["position"] = WriteVec3(part.position);
        node["rotation"] = WriteVec3(part.rotation);
        node["size"] = WriteVec3(part.size);
        node["color"] = WriteVec3(part.color);
        node["roughness"] = part.roughness;
        node["metallic"] = part.metallic;
        node["emissive"] = part.emissive;
        node["visible"] = part.visible;
        if (!part.parent.empty())
        {
            node["parent"] = part.parent;
        }
        // Any part can wear an image
        if (!part.texture.empty())
        {
            node["texture"] = part.texture;
        }
        if (!part.surface.empty())
        {
            node["surface"] = part.surface;
            node["surfaceScale"] = part.surfaceScale;
            node["surfaceKeep"] = part.surfaceKeep;
            node["surfaceOnThing"] = part.surfaceOnThing;
            node["surfaceWear"] = part.surfaceWear;
        }
        if (part.glass > 0.0f)
        {
            node["glass"] = part.glass;
        }
        if (part.shape == PartShape::Mesh && !part.mesh.vertices.empty())
        {
            node["source"] = part.sourceFile;
            nlohmann::json positions = nlohmann::json::array();
            nlohmann::json normals = nlohmann::json::array();
            nlohmann::json uvs = nlohmann::json::array();
            // Only a textured part needs where on the picture each corner is
            const bool textured = !part.texture.empty();
            for (const MeshVertex& vertex : part.mesh.vertices)
            {
                if (textured)
                {
                    uvs.push_back(vertex.uv.x);
                    uvs.push_back(vertex.uv.y);
                }
                positions.push_back(vertex.position.x);
                positions.push_back(vertex.position.y);
                positions.push_back(vertex.position.z);
                normals.push_back(vertex.normal.x);
                normals.push_back(vertex.normal.y);
                normals.push_back(vertex.normal.z);
            }
            node["mesh"] = {{"positions", positions}, {"normals", normals}, {"indices", part.mesh.indices}};
            if (textured)
            {
                node["mesh"]["uvs"] = std::move(uvs);
            }
        }
        partArray.push_back(std::move(node));
    }
    json["parts"] = std::move(partArray);

    nlohmann::json socketArray = nlohmann::json::array();
    for (const ModelSocket& socket : sockets)
    {
        socketArray.push_back({{"name", socket.name},
                               {"position", WriteVec3(socket.position)},
                               {"rotation", WriteVec3(socket.rotation)}});
    }
    json["sockets"] = std::move(socketArray);

    nlohmann::json clipArray = nlohmann::json::array();
    for (const AnimationClip& clip : clips)
    {
        nlohmann::json tracks = nlohmann::json::array();
        for (const AnimationTrack& track : clip.tracks)
        {
            nlohmann::json keys = nlohmann::json::array();
            for (const AnimationKey& key : track.keys)
            {
                const char* ease = key.ease == KeyEase::Step     ? "step"
                                   : key.ease == KeyEase::Smooth ? "smooth"
                                                                 : "linear";
                keys.push_back({{"time", key.time},
                                {"position", WriteVec3(key.position)},
                                {"rotation", WriteVec3(key.rotation)},
                                {"visible", key.visible},
                                {"ease", ease}});
                if (key.holder != PartHolder::Weapon)
                {
                    keys.back()["held"] = key.holder == PartHolder::LeftHand ? "left" : "right";
                }
            }
            tracks.push_back({{"part", track.part}, {"keys", std::move(keys)}});
        }
        clipArray.push_back({{"name", clip.name},
                             {"duration", clip.duration},
                             {"loop", clip.loop},
                             {"tracks", std::move(tracks)}});
    }
    json["clips"] = std::move(clipArray);

    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream stream(file);
    if (!stream.is_open())
    {
        PRED_LOG_ERROR(Asset, "Could not write model to {}", file.string());
        return false;
    }
    stream << JsonText(json);
    PRED_LOG_INFO(Asset, "Saved model '{}' to {}", name, file.string());
    // The name-to-file index is now out of date by exactly this one file
    RescanModels();
    return true;
}

std::filesystem::path ModelDirectory()
{
    return Paths::AssetsRoot() / "Models";
}

namespace
{
struct Index
{
    std::map<std::string, std::filesystem::path> byName;
    bool built = false;
    std::filesystem::path root;
};

Index& ModelIndex()
{
    static Index index;
    const std::filesystem::path root = ModelDirectory();
    if (index.built && index.root == root)
    {
        return index;
    }
    index.built = true;
    index.root = root;
    index.byName.clear();

    std::error_code ec;
    for (auto entry = std::filesystem::recursive_directory_iterator(root, ec);
         entry != std::filesystem::recursive_directory_iterator(); entry.increment(ec))
    {
        if (ec)
        {
            break;
        }
        const bool glb = entry->path().extension() == ".glb";
        if (!entry->is_regular_file(ec) || (entry->path().extension() != ".json" && !glb))
        {
            continue;
        }
        // Source art and textures are not models
        const std::filesystem::path relative = std::filesystem::relative(entry->path(), root, ec);
        if (!relative.empty())
        {
            const std::string top = relative.begin()->string();
            if (top == "Source" || top == "Textures")
            {
                continue;
            }
        }

        const std::string name = entry->path().stem().string();
        const auto [existing, added] = index.byName.emplace(name, entry->path());
        // A .glb (made in Blender) and a .json of the same name beside it
        if (!added && existing->second.parent_path() == entry->path().parent_path() &&
            (glb || existing->second.extension() == ".glb"))
        {
            if (!glb)
            {
                existing->second = entry->path();
            }
            continue;
        }
        if (!added)
        {
            PRED_LOG_ERROR(Asset, "Two models are called '{}': {} and {}. Using the first.", name,
                           existing->second.string(), entry->path().string());
        }
    }
    return index;
}

} // namespace

void RescanModels()
{
    ModelIndex().built = false;
}

std::filesystem::path ModelPath(const std::string& name)
{
    const Index& index = ModelIndex();
    const auto found = index.byName.find(name);
    return found == index.byName.end() ? std::filesystem::path{} : found->second;
}

std::filesystem::path ModelPathFor(const std::string& name, const std::string& folder)
{
    if (const std::filesystem::path existing = ModelPath(name); !existing.empty())
    {
        // Never over a .glb
        if (existing.extension() == ".glb")
        {
            return std::filesystem::path(existing).replace_extension(".json");
        }
        return existing;
    }
    std::filesystem::path directory = ModelDirectory();
    if (!folder.empty())
    {
        directory /= folder;
    }
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    return directory / (name + ".json");
}

std::vector<std::string> ListModels()
{
    std::vector<std::string> names;
    for (const auto& [name, file] : ModelIndex().byName)
    {
        names.push_back(name);
    }
    // Already in order
    std::sort(names.begin(), names.end());
    return names;
}

} // namespace pred
