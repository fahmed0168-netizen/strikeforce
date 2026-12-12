#include "Game/ImportedCharacter.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include "Core/Log.h"

namespace sf {
namespace {
bool finiteVec(glm::vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

/// Appends a flat-shaded box to `mesh`, every vertex weighted fully to one joint.
/// The box is given in bind-pose model space, so it follows that bone exactly.
void appendBox(MeshData& mesh, glm::vec3 center, glm::vec3 size, uint32_t joint) {
    const glm::vec3 h = size * 0.5f;
    const glm::vec3 corners[8] = {
        {-h.x, -h.y, -h.z}, {h.x, -h.y, -h.z}, {h.x, h.y, -h.z}, {-h.x, h.y, -h.z},
        {-h.x, -h.y, h.z},  {h.x, -h.y, h.z},  {h.x, h.y, h.z},  {-h.x, h.y, h.z}};
    static const int faces[6][4] = {{0, 1, 2, 3}, {5, 4, 7, 6}, {4, 0, 3, 7},
                                    {1, 5, 6, 2}, {3, 2, 6, 7}, {4, 5, 1, 0}};
    for (const auto& face : faces) {
        const glm::vec3 a = corners[face[0]];
        const glm::vec3 b = corners[face[1]];
        const glm::vec3 c = corners[face[2]];
        const glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
        const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
        for (int corner = 0; corner < 4; ++corner) {
            Vertex vertex;
            vertex.position = center + corners[face[corner]];
            vertex.normal = normal;
            vertex.uv = {0.5f, 0.5f};
            vertex.joints = {joint, 0u, 0u, 0u};
            vertex.weights = {1.0f, 0.0f, 0.0f, 0.0f};
            mesh.vertices.push_back(vertex);
        }
        mesh.indices.push_back(base);
        mesh.indices.push_back(base + 1);
        mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base);
        mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base + 3);
    }
}
TextureData shrink(const TextureData& src) {
    if (!src.valid() || std::max(src.width, src.height) <= 512) return src;
    const int factor = (std::max(src.width, src.height) + 511) / 512;
    TextureData dst;
    dst.width = std::max(1, src.width / factor);
    dst.height = std::max(1, src.height / factor);
    dst.pixels.resize(std::size_t(dst.width) * dst.height * 4);
    for (int y = 0; y < dst.height; ++y) for (int x = 0; x < dst.width; ++x) {
        const int x0 = x * src.width / dst.width, x1 = (x+1) * src.width / dst.width;
        const int y0 = y * src.height / dst.height, y1 = (y+1) * src.height / dst.height;
        for (int c = 0; c < 4; ++c) {
            unsigned sum = 0;
            for (int v = y0; v < y1; ++v) for (int u = x0; u < x1; ++u)
                sum += src.pixels[(std::size_t(v) * src.width + u) * 4 + c];
            dst.pixels[(std::size_t(y) * dst.width + x) * 4 + c] = static_cast<unsigned char>(sum / ((x1-x0)*(y1-y0)));
        }
    }
    return dst;
}
}

bool ImportedCharacter::load(Scene& scene, GpuResources& resources, const std::string& path,
                             std::string* error) {
    m_parts.clear();
    const auto fail = [&](const char* msg) { if (error) *error = msg; m_parts.clear(); return false; };
    if (!m_model.loadFromFile(path, error)) return false;
    if (m_model.skins().size() != 1 || m_model.skins()[0].joints.empty() ||
        m_model.skins()[0].joints.size() > 24 || m_model.primitives().empty() ||
        m_model.primitives().size() > 12 || m_model.triangleCount() > 20000) return fail("unsupported character budget or skin");
    const char* names[] = {"Idle", "Walk", "Run"};
    for (std::size_t i = 0; i < m_clips.size(); ++i) {
        const auto& clips = m_model.animations();
        auto found = std::find_if(clips.begin(), clips.end(), [&](auto& c) { return c.name == names[i] && c.duration > 0; });
        if (found == clips.end()) return fail("missing locomotion clip");
        m_clips[i] = std::size_t(found - clips.begin());
    }
    const char* bones[] = {"Hips", "Chest", "UpperArm_L", "LowerArm_L", "UpperArm_R", "LowerArm_R", "UpperLeg_L", "UpperLeg_R", "Head"};
    for (std::size_t i = 0; i < m_bones.size(); ++i) {
        const auto& nodes = m_model.nodes();
        const auto n = std::find_if(nodes.begin(), nodes.end(), [&](auto& b) { return b.name == bones[i]; });
        if (n == nodes.end()) return fail("missing expected humanoid joint");
        m_bones[i] = int(n - nodes.begin());
    }
    std::vector<glm::mat4> rest, world, palette;
    if (!m_model.restPose(&rest) || !m_model.nodeTransforms(rest, &world) ||
        !m_model.skinMatrices(0, world, &palette)) return fail("invalid skeleton hierarchy");
    // Each limb bone swings in a plane. The axis for that swing is perpendicular
    // to both the bone's rest direction and the character's front, so a rotation
    // about it moves the limb forwards instead of out to the side, whatever
    // orientation the file's bones happen to use.
    for (std::size_t i = 0; i < m_bones.size(); ++i) {
        m_swingAxis[i] = glm::vec3(1.0f, 0.0f, 0.0f);
        const int bone = m_bones[i];
        if (bone < 0) continue;
        const glm::mat4& boneWorld = world[static_cast<std::size_t>(bone)];
        const glm::vec3 front =
            glm::normalize(glm::vec3(glm::inverse(glm::mat3(boneWorld)) * glm::vec3(0.0f, 0.0f, 1.0f)));
        glm::vec3 along(0.0f, -1.0f, 0.0f);
        for (int child : m_model.nodes()[static_cast<std::size_t>(bone)].children) {
            const glm::vec3 offset = m_model.nodes()[static_cast<std::size_t>(child)].translation;
            if (glm::length(offset) > 0.01f) { along = glm::normalize(offset); break; }
        }
        const glm::vec3 axis = glm::cross(along, front);
        if (glm::length(axis) > 0.01f) m_swingAxis[i] = glm::normalize(axis);
    }
    std::vector<uint32_t> images(m_model.imageCount(), 0);
    const auto white = resources.addTexture(textures::emissive(4, glm::vec3(1.0f)), false);
    for (const auto& p : m_model.primitives()) {
        if (p.material < 0 || std::size_t(p.material) >= m_model.materials().size()) return fail("missing character material");
        const auto& appearance = m_model.materials()[std::size_t(p.material)];
        Material mat;
        mat.albedoTexture = white;
        mat.tint = glm::vec3(appearance.baseColor);
        mat.roughness = appearance.roughness;
        mat.specular = 0.08f;
        if (appearance.baseColorImage >= 0) {
            const auto image = std::size_t(appearance.baseColorImage);
            if (image >= images.size()) return fail("invalid image index");
            if (!images[image]) {
                std::vector<unsigned char> bytes;
                if (!m_model.imageBytes(image, &bytes) || bytes.size() > 4000000) return fail("invalid character image");
                const auto tex = shrink(loadTextureFromMemory(bytes.data(), int(bytes.size())));
                if (!tex.valid()) return fail("could not decode character image");
                images[image] = resources.addTexture(tex, false);
            }
            mat.albedoTexture = images[image];
        }
        MeshData mesh;
        mesh.indices = p.indices;
        mesh.boundsCenter = {0, 0.9f, 0};
        mesh.boundsRadius = 1.3f;
        const bool helmet = appearance.name == "Helmet_Olive";
        for (const auto& src : p.vertices) {
            const float weight = src.weights.x + src.weights.y + src.weights.z + src.weights.w;
            if (!finiteVec(src.position) || glm::length(src.position) > 4.0f || !std::isfinite(weight) || weight < 0.99f ||
                glm::any(glm::lessThan(src.weights, glm::vec4(0))) ||
                glm::any(glm::greaterThanEqual(src.joints, glm::uvec4(m_model.skins()[0].joints.size()))))
                return fail("invalid skinned vertex");
            mesh.vertices.push_back({src.position, src.normal, src.uv, src.joints, src.weights});
        }
        auto ally = scene.addMaterial(mat);
        if (appearance.name == "Camo" || appearance.name == "Olive_Drab" || helmet)
            mat.tint *= glm::vec3(0.67f, 0.78f, 1.25f);
        auto defender = scene.addMaterial(mat);
        auto handle = resources.addMesh(mesh);
        if (!resources.mesh(handle).valid()) return fail("could not upload character");
        // Defender helmets are wider and sit lower, a shape change rather than a
        // colour change, so the two sides read apart in silhouette.
        if (helmet) {
            for (auto& v : mesh.vertices) { v.position.x *= 1.26f; v.position.z = v.position.z * 1.18f + 0.012f; }
            auto defenderMesh = resources.addMesh(mesh);
            if (!resources.mesh(defenderMesh).valid()) return fail("could not upload defender helmet");
            m_parts.push_back({handle, ally, defender});
            m_parts.back().defenderMesh = defenderMesh;
        } else m_parts.push_back({handle, ally, defender});
    }
    // Defenders carry a radio pack on the back. It is a separate draw so it can
    // use a flat material, and it changes the outline at any distance where the
    // colour of the uniform stops mattering.
    {
        const auto& skin = m_model.skins()[0];
        int chestJoint = -1;
        for (std::size_t j = 0; j < skin.joints.size(); ++j) {
            if (skin.joints[j] == m_bones[1]) chestJoint = static_cast<int>(j);
        }
        if (chestJoint < 0) return fail("missing chest joint for the defender kit");
        MeshData gear;
        appendBox(gear, glm::vec3(0.0f, 1.30f, -0.17f), glm::vec3(0.34f, 0.44f, 0.19f),
                  static_cast<uint32_t>(chestJoint));
        appendBox(gear, glm::vec3(0.0f, 1.30f, -0.29f), glm::vec3(0.06f, 0.30f, 0.06f),
                  static_cast<uint32_t>(chestJoint));
        gear.boundsCenter = {0.0f, 1.3f, -0.2f};
        gear.boundsRadius = 0.4f;
        Material gearMaterial;
        gearMaterial.albedoTexture = white;
        gearMaterial.tint = glm::vec3(0.11f, 0.13f, 0.09f);
        gearMaterial.roughness = 0.92f;
        gearMaterial.specular = 0.05f;
        m_defenderKit = resources.addMesh(gear);
        m_defenderKitMaterial = scene.addMaterial(gearMaterial);
        if (!resources.mesh(m_defenderKit).valid()) return fail("could not upload the defender kit");
    }
    SF_INFO("Imported Soldier: %zu triangles, %zu joints, %zu materials", m_model.triangleCount(),
            m_model.skins()[0].joints.size(), m_parts.size());
    return true;
}

void ImportedCharacter::spawn(Scene& scene, CharacterInstance& instance, bool defender) const {
    for (const auto& p : m_parts) {
        auto id = scene.createEntity("imported-soldier");
        scene.setMesh(id, defender && p.defenderMesh ? p.defenderMesh : p.mesh, defender ? p.defender : p.ally, true);
        auto& entity = scene.entity(id);
        entity.renderer.visible = false;
        instance.parts.push_back(id);
    }
    if (defender && m_defenderKit != 0) {
        auto id = scene.createEntity("imported-soldier-kit");
        scene.setMesh(id, m_defenderKit, m_defenderKitMaterial, true);
        scene.entity(id).renderer.visible = false;
        instance.parts.push_back(id);
    }
}

void ImportedCharacter::hide(Scene& scene, CharacterInstance& instance) const {
    for (const auto id : instance.parts) {
        auto& e = scene.entity(id);
        e.renderer.visible = false;
        e.jointPalette = nullptr;
    }
}

bool ImportedCharacter::pose(Scene& scene, CharacterInstance& instance, const glm::vec3& feet,
                             float yaw, CharacterMotion motion, float seconds) const {
    if (!ready() || instance.parts.empty()) return false;
    int clip = motion == CharacterMotion::Walk ? 1 : motion == CharacterMotion::Run ? 2 : 0;
    float time = std::fmod(std::max(0.0f, seconds), m_model.animationDuration(m_clips[clip]));
    std::vector<glm::mat4> local, world;
    if (!m_model.sampleAnimation(m_clips[clip], time, &local)) return false;
    const auto swing = [&](int i, float degrees) {
        auto& m = local[m_bones[i]];
        m = glm::rotate(m, glm::radians(degrees), m_swingAxis[i]);
    };
    if (motion == CharacterMotion::Crouch) {
        // Knees bend forward and back under the body, chest tips over them.
        local[m_bones[0]][3].y -= 0.36f;
        swing(6, 58.0f); swing(7, 58.0f);
        swing(1, 20.0f);
    } else if (motion == CharacterMotion::Shoot) {
        const float recoil = 10.0f * std::exp(-12.0f * seconds);
        swing(2, 72.0f - recoil); swing(4, 66.0f - recoil);
        swing(3, 34.0f); swing(5, 40.0f);
    } else if (motion == CharacterMotion::Reload) {
        const float dip = 8.0f * std::sin(seconds * 5.0f);
        swing(2, 46.0f); swing(4, 58.0f);
        swing(3, 52.0f); swing(5, 74.0f + dip);
        swing(1, 6.0f);
    } else if (motion == CharacterMotion::Death) {
        swing(1, -14.0f); swing(6, -8.0f);
    }
    if (!m_model.nodeTransforms(local, &world) || !m_model.skinMatrices(0, world, &instance.palette)) return false;
    for (const auto id : instance.parts) {
        auto& e = scene.entity(id);
        // Re-bound every frame: the instance can move when its vector grows.
        e.jointPalette = &instance.palette;
        e.transform.position = feet;
        e.transform.rotationDegrees = {motion == CharacterMotion::Death ? 88 * std::min(1.0f, seconds * 1.6f) : 0, -yaw, 0};
        e.worldBoundsCenter = feet + glm::vec3(0,0.75f,0);
        e.worldBoundsRadius = 2.1f;
        e.renderer.visible = true;
    }
    return true;
}
} // namespace sf
