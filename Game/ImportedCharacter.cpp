#include "Game/ImportedCharacter.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include "Core/Math.h"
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
    for (const int fore : {m_bones[3], m_bones[5]})
        if (m_model.nodes()[fore].children.empty()) return fail("forearm is missing a hand joint");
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
    // One skinned draw per bot. The soldier arrives as nine primitives, each with
    // its own map, so the maps go into one texture array - a layer per part, the
    // part's tint baked in - and the primitives are merged into one skinned mesh
    // per side. The vertex carries its layer index, which keeps the model's tiling
    // UVs working exactly as they did, at full resolution.
    constexpr int kLayerSize = 512;
    const glm::vec3 kitColor(0.11f, 0.13f, 0.09f);

    const auto& primitives = m_model.primitives();
    const std::size_t layerCount = primitives.size() + 1;  // the last layer is the defender kit

    std::vector<glm::vec3> tints(primitives.size()), defenderTints(primitives.size());
    std::vector<bool> helmet(primitives.size(), false);
    std::vector<int> imageOf(primitives.size(), -1);
    std::vector<int> decoded(m_model.imageCount(), -1);
    std::vector<TextureData> images;
    for (std::size_t i = 0; i < primitives.size(); ++i) {
        const auto& p = primitives[i];
        if (p.material < 0 || std::size_t(p.material) >= m_model.materials().size()) return fail("missing character material");
        const auto& appearance = m_model.materials()[std::size_t(p.material)];
        tints[i] = glm::vec3(appearance.baseColor);
        defenderTints[i] = tints[i];
        helmet[i] = appearance.name == "Helmet_Olive";
        if (appearance.name == "Camo" || appearance.name == "Olive_Drab" || helmet[i])
            defenderTints[i] *= glm::vec3(0.67f, 0.78f, 1.25f);
        if (appearance.baseColorImage >= 0) {
            const auto image = std::size_t(appearance.baseColorImage);
            if (image >= decoded.size()) return fail("invalid image index");
            if (decoded[image] < 0) {
                std::vector<unsigned char> bytes;
                if (!m_model.imageBytes(image, &bytes) || bytes.size() > 4000000) return fail("invalid character image");
                TextureData tex = loadTextureFromMemory(bytes.data(), int(bytes.size()));
                if (!tex.valid()) return fail("could not decode character image");
                decoded[image] = int(images.size());
                images.push_back(std::move(tex));
            }
            imageOf[i] = decoded[image];
        }
    }

    // Box filter each part's map into a square layer, multiplied by that part's
    // tint, so the merged material needs no per-part tint of its own. Normalised
    // UVs are unchanged by the resample, so the mapping is the same as before.
    const auto bakeLayer = [&](const TextureData* src, glm::vec3 tint) {
        TextureData layer;
        layer.width = kLayerSize;
        layer.height = kLayerSize;
        layer.pixels.assign(std::size_t(kLayerSize) * kLayerSize * 4u, 0);
        for (int y = 0; y < kLayerSize; ++y) {
            for (int x = 0; x < kLayerSize; ++x) {
                float rgb[3] = {tint.x, tint.y, tint.z};
                if (src != nullptr && src->valid()) {
                    const int sx0 = x * src->width / kLayerSize;
                    const int sx1 = std::max(sx0 + 1, (x + 1) * src->width / kLayerSize);
                    const int sy0 = y * src->height / kLayerSize;
                    const int sy1 = std::max(sy0 + 1, (y + 1) * src->height / kLayerSize);
                    for (int c = 0; c < 3; ++c) {
                        unsigned sum = 0;
                        for (int v = sy0; v < sy1; ++v)
                            for (int u = sx0; u < sx1; ++u)
                                sum += src->pixels[(std::size_t(v) * src->width + u) * 4 + c];
                        rgb[c] = float(sum) / float((sx1 - sx0) * (sy1 - sy0)) / 255.0f * tint[c];
                    }
                }
                unsigned char* pixel = &layer.pixels[(std::size_t(y) * kLayerSize + x) * 4];
                pixel[0] = static_cast<unsigned char>(std::clamp(rgb[0], 0.0f, 1.0f) * 255.0f);
                pixel[1] = static_cast<unsigned char>(std::clamp(rgb[1], 0.0f, 1.0f) * 255.0f);
                pixel[2] = static_cast<unsigned char>(std::clamp(rgb[2], 0.0f, 1.0f) * 255.0f);
                pixel[3] = 255;
            }
        }
        return layer;
    };
    const auto makeLayers = [&](const std::vector<glm::vec3>& layerTints) {
        std::vector<TextureData> layers;
        layers.reserve(layerCount);
        for (std::size_t i = 0; i < layerTints.size(); ++i)
            layers.push_back(bakeLayer(imageOf[i] >= 0 ? &images[std::size_t(imageOf[i])] : nullptr, layerTints[i]));
        layers.push_back(bakeLayer(nullptr, kitColor));
        return layers;
    };

    MeshData allyMesh, defenderMesh;
    for (std::size_t i = 0; i < primitives.size(); ++i) {
        const auto& p = primitives[i];
        const auto baseAlly = static_cast<uint32_t>(allyMesh.vertices.size());
        const auto baseDefender = static_cast<uint32_t>(defenderMesh.vertices.size());
        for (const auto& src : p.vertices) {
            const float weight = src.weights.x + src.weights.y + src.weights.z + src.weights.w;
            if (!finiteVec(src.position) || glm::length(src.position) > 4.0f || !std::isfinite(weight) || weight < 0.99f ||
                glm::any(glm::lessThan(src.weights, glm::vec4(0))) ||
                glm::any(glm::greaterThanEqual(src.joints, glm::uvec4(m_model.skins()[0].joints.size()))))
                return fail("invalid skinned vertex");
            Vertex vertex;
            vertex.position = src.position;
            vertex.normal = src.normal;
            vertex.uv = src.uv;
            vertex.joints = src.joints;
            vertex.weights = src.weights;
            vertex.layer = static_cast<uint32_t>(i);
            allyMesh.vertices.push_back(vertex);
            // Defender helmets are wider and sit lower, a shape change rather
            // than a colour change, so the two sides read apart in silhouette.
            if (helmet[i]) {
                vertex.position.x *= 1.26f;
                vertex.position.z = vertex.position.z * 1.18f + 0.012f;
            }
            defenderMesh.vertices.push_back(vertex);
        }
        for (uint32_t index : p.indices) {
            allyMesh.indices.push_back(baseAlly + index);
            defenderMesh.indices.push_back(baseDefender + index);
        }
    }
    // Defenders carry a radio pack on the back, welded into the same mesh: it is
    // a flat colour, so it gets a solid layer and costs nothing extra per frame.
    {
        const auto& skin = m_model.skins()[0];
        int chestJoint = -1;
        for (std::size_t j = 0; j < skin.joints.size(); ++j) {
            if (skin.joints[j] == m_bones[1]) chestJoint = static_cast<int>(j);
        }
        if (chestJoint < 0) return fail("missing chest joint for the defender kit");
        const auto kitBase = static_cast<uint32_t>(defenderMesh.vertices.size());
        appendBox(defenderMesh, glm::vec3(0.0f, 1.30f, -0.17f), glm::vec3(0.34f, 0.44f, 0.19f),
                  static_cast<uint32_t>(chestJoint));
        appendBox(defenderMesh, glm::vec3(0.0f, 1.30f, -0.29f), glm::vec3(0.06f, 0.30f, 0.06f),
                  static_cast<uint32_t>(chestJoint));
        for (std::size_t v = kitBase; v < defenderMesh.vertices.size(); ++v)
            defenderMesh.vertices[v].layer = static_cast<uint32_t>(primitives.size());
    }
    allyMesh.boundsCenter = defenderMesh.boundsCenter = {0, 0.9f, 0};
    allyMesh.boundsRadius = defenderMesh.boundsRadius = 1.3f;

    Material mat;
    mat.albedoArray = resources.addTextureArray(makeLayers(tints), false);
    mat.roughness = 0.78f;  // the uniform and the webbing dominate the area
    mat.specular = 0.08f;
    const auto allyMaterial = scene.addMaterial(mat);
    mat.albedoArray = resources.addTextureArray(makeLayers(defenderTints), false);
    const auto defenderMaterial = scene.addMaterial(mat);
    const auto allyHandle = resources.addMesh(allyMesh);
    const auto defenderHandle = resources.addMesh(defenderMesh);
    if (!resources.mesh(allyHandle).valid() || !resources.mesh(defenderHandle).valid())
        return fail("could not upload character");
    m_parts.push_back({allyHandle, allyMaterial, defenderMaterial});
    m_parts.back().defenderMesh = defenderHandle;
    m_defenderKit = 0;  // folded into the defender mesh
    m_defenderKitMaterial = 0;

    SF_INFO("Imported Soldier: %zu triangles, %zu joints, %zu materials", m_model.triangleCount(),
            m_model.skins()[0].joints.size(), m_parts.size());
    return true;
}

void ImportedCharacter::spawn(Scene& scene, CharacterInstance& instance, bool defender,
                              uint32_t weaponMesh, uint32_t weaponMaterial) const {
    if (weaponMesh != 0) {
        instance.weapon = scene.createEntity("bot held rifle");
        scene.setMesh(instance.weapon, weaponMesh, weaponMaterial, false);
        scene.entity(instance.weapon).renderer.visible = false;
    }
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
    if (instance.weapon != kInvalidEntity) scene.entity(instance.weapon).renderer.visible = false;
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
    std::vector<glm::mat4>& local = m_localScratch;
    std::vector<glm::mat4>& world = m_worldScratch;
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
    if (!m_model.nodeTransforms(local, &world)) return false;
    const bool holding = instance.weapon != kInvalidEntity && motion != CharacterMotion::Death &&
                         motion != CharacterMotion::Crouch;
    const float recoil = motion == CharacterMotion::Shoot ? .032f * std::exp(-21.0f * seconds) : 0.0f;
    const float dip = motion == CharacterMotion::Reload ? std::sin(std::min(seconds / 2.2f, 1.0f) * 3.14159f) : 0;
    const float carry = (motion == CharacterMotion::Run || motion == CharacterMotion::Walk) ? 1.0f : 0.0f;
    const glm::vec3 rifleBase{-.098f, 1.34f - .19f * dip - .08f * carry, .08f - recoil};
    const auto aim = glm::rotate(glm::rotate(glm::mat4(1), glm::radians(180.0f), glm::vec3(0,1,0)),
                                 glm::radians(-4.0f + 35.0f * dip + 12.0f * carry), glm::vec3(1,0,0));
    if (holding) {
        const auto setArm = [&](int boneIndex, glm::vec3 target, glm::vec3 elbowHint) {
            const int upper = m_bones[boneIndex], fore = m_bones[boneIndex + 1];
            const int hand = m_model.nodes()[fore].children.front();
            const int parent = m_model.nodes()[upper].parent;
            const glm::vec3 origin(world[upper][3]);
            glm::vec3 line = target-origin;
            const float upperLen = glm::length(glm::vec3(local[fore][3]));
            const float foreLen = glm::length(glm::vec3(local[hand][3]));
            if (glm::length(line)<.01f || upperLen<.01f || foreLen<.01f) return;
            const float length = std::clamp(glm::length(line), std::abs(upperLen-foreLen)+.002f, upperLen+foreLen-.002f);
            line = glm::normalize(line);
            const float axial = (upperLen*upperLen-foreLen*foreLen+length*length)/(2*length);
            glm::vec3 plane = elbowHint - line*glm::dot(elbowHint,line);
            if (glm::length(plane) < .001f) plane = glm::cross(line, glm::vec3(0, 0, 1));
            if (glm::length(plane) < .001f) return;
            plane = glm::normalize(plane);
            const glm::vec3 elbow = origin+line*axial+plane*std::sqrt(std::max(0.0f,upperLen*upperLen-axial*axial));
            const auto rotateToward = [&](int joint, int p, int child, glm::vec3 end) {
                const glm::vec3 start(world[joint][3]);
                const glm::vec3 from = glm::normalize(glm::vec3(world[child][3])-start);
                const glm::vec3 to = glm::normalize(end-start);
                auto moved = glm::mat4_cast(glm::quat(from,to))*world[joint];
                moved[3] = glm::vec4(start,1);
                local[joint] = p < 0 ? moved : glm::inverse(world[p])*moved;
                // Only this joint's own subtree moved, so the rest of the world
                // array is still correct and does not need rebuilding.
                m_model.updateSubtree(local,joint,&world);
            };
            rotateToward(upper,parent,fore,elbow);
            rotateToward(fore,upper,hand,origin+line*length);
        };
        // The support hand goes where the weapon actually is: a pistol brings the
        // hands together, a rifle reaches out to the fore-end.
        const float support = std::clamp(instance.weaponReach * .75f, .10f, .45f);
        const glm::vec3 gripRight = rifleBase + glm::vec3(aim * glm::vec4(.012f,-.028f,-.115f,0)) * .75f;
        glm::vec3 gripLeft = rifleBase + glm::vec3(aim * glm::vec4(-.005f,.004f,-support,0)) * .75f;
        gripLeft += glm::vec3(.035f, -.16f, -.12f) * dip;
        setArm(4,gripRight,{-.7f,-.8f,-.1f});
        setArm(2,gripLeft,{.6f,-.9f,.1f});
    }
    if (!m_model.skinMatrices(0, world, &instance.palette)) return false;
    if (instance.weapon != kInvalidEntity) {
        auto& prop = scene.entity(instance.weapon);
        prop.renderer.visible = holding;
        if (holding) {
            const auto body = composeTransform(feet,{0,90-yaw,0},glm::vec3(1));
            prop.transform.position = glm::vec3(body*glm::vec4(rifleBase,1));
            prop.transform.rotationDegrees = {-4.0f + 35.0f*dip + 12.0f*carry,270.0f-yaw,0};
            prop.transform.scale = glm::vec3(.75f);
            prop.worldBoundsCenter = prop.transform.position;
            prop.worldBoundsRadius = 1.0f;
        }
    }
    for (const auto id : instance.parts) {
        auto& e = scene.entity(id);
        // Re-bound every frame: the instance can move when its vector grows.
        e.jointPalette = &instance.palette;
        e.transform.position = feet;
        e.transform.rotationDegrees = {motion == CharacterMotion::Death ? 88 * std::min(1.0f, seconds * 1.6f) : 0, 90-yaw, 0};
        e.worldBoundsCenter = feet + glm::vec3(0,0.75f,0);
        e.worldBoundsRadius = 2.1f;
        e.renderer.visible = true;
    }
    return true;
}
} // namespace sf
