#include "Game/ImportedWeapon.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include "Graphics/Mesh.h"
#include "Graphics/Texture.h"
#include "Model/GltfModel.h"
#include "Resources/GpuResources.h"
#include "Scene/Scene.h"

namespace sf {
namespace {

glm::mat4 fitTransform(const glm::vec3& minimum, const glm::vec3& maximum, float targetLength,
                       std::string* axisOut) {
    const glm::vec3 size = maximum - minimum;
    glm::vec3 axis(0.0f, 0.0f, 1.0f);
    float longest = size.z;
    *axisOut = "z";
    if (size.x > longest) {
        longest = size.x;
        axis = glm::vec3(1.0f, 0.0f, 0.0f);
        *axisOut = "x";
    }
    if (size.y > longest) {
        longest = size.y;
        axis = glm::vec3(0.0f, 1.0f, 0.0f);
        *axisOut = "y";
    }
    const float scale = longest > 0.00001f ? targetLength / longest : 1.0f;

    // Point the model's long axis down -Z, which is forward for the view model.
    glm::mat4 orient = glm::scale(glm::mat4(1.0f), glm::vec3(scale));
    if (axis.x > 0.5f) {
        // +X to -Z
        orient = glm::rotate(orient, glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    } else if (axis.z > 0.5f) {
        // Models are authored muzzle towards +Z; the view model looks down -Z.
        orient = glm::rotate(orient, glm::radians(180.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    } else if (axis.y > 0.5f) {
        orient = glm::rotate(orient, glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    }

    // Measure where the oriented model actually sits, then put its back end at
    // the origin: the stock sits at the shoulder, the muzzle reaches forward.
    // Centring the whole model on the origin instead would bury half of a rifle
    // behind the near plane, which is what makes a long weapon look enormous.
    glm::vec3 low(std::numeric_limits<float>::max());
    glm::vec3 high(-std::numeric_limits<float>::max());
    for (int corner = 0; corner < 8; ++corner) {
        const glm::vec3 point((corner & 1) ? maximum.x : minimum.x,
                              (corner & 2) ? maximum.y : minimum.y,
                              (corner & 4) ? maximum.z : minimum.z);
        const glm::vec3 moved = glm::vec3(orient * glm::vec4(point, 1.0f));
        low = glm::min(low, moved);
        high = glm::max(high, moved);
    }
    const glm::vec3 shift(-(low.x + high.x) * 0.5f, -(low.y + high.y) * 0.5f, -high.z);
    return glm::translate(glm::mat4(1.0f), shift) * orient;
}

} // namespace

bool loadImportedWeapon(GpuResources& resources, Scene& scene, const std::string& path,
                        float targetLength, bool useAnisotropy, ImportedWeapon* out,
                        std::string* error, const glm::vec3* authoredMuzzle) {
    if (!out) return false;
    *out = ImportedWeapon{};
    std::string message;
    model::GltfModel gltf;
    if (!gltf.loadFromFile(path, &message)) {
        if (error) *error = message;
        return false;
    }
    if (gltf.primitives().empty()) {
        if (error) *error = "the model has no primitives";
        return false;
    }

    // Every primitive of the file goes into one mesh so the weapon is still a
    // single draw call, which is what the frame budget depends on.
    glm::vec3 minimum(std::numeric_limits<float>::max());
    glm::vec3 maximum(-std::numeric_limits<float>::max());
    std::size_t totalVertices = 0;
    std::size_t totalIndices = 0;
    for (const model::GltfPrimitive& primitive : gltf.primitives()) {
        totalVertices += primitive.vertices.size();
        totalIndices += primitive.indices.size();
        if (totalVertices > 200000 || totalIndices > 600000 || primitive.indices.empty() ||
            std::any_of(primitive.indices.begin(), primitive.indices.end(), [&](uint32_t index) {
                return index >= primitive.vertices.size();
            })) {
            if (error) *error = "model exceeds the held-mesh budget or has invalid indices";
            return false;
        }
        for (const model::GltfVertex& vertex : primitive.vertices) {
            minimum = glm::min(minimum, vertex.position);
            maximum = glm::max(maximum, vertex.position);
        }
    }
    const glm::vec3 extents = maximum - minimum;
    const float longest = std::max({extents.x, extents.y, extents.z});
    if (!std::isfinite(longest) || longest < 0.00001f || longest > 10000.0f ||
        glm::length(minimum) > 10000.0f || glm::length(maximum) > 10000.0f ||
        !std::isfinite(targetLength) || targetLength <= 0.0f) {
        if (error) *error = "the model has invalid spatial bounds";
        return false;
    }

    std::string axis;
    const glm::vec3 size = maximum - minimum;
    const glm::mat4 fit = authoredMuzzle ? glm::mat4(1.0f) : fitTransform(minimum, maximum, targetLength, &axis);
    if (authoredMuzzle && (minimum.z > 0.01f || maximum.z < -0.01f || longest > 1.6f ||
                           !std::isfinite(authoredMuzzle->z) || std::abs(minimum.z - authoredMuzzle->z) > 0.045f)) {
        if (error) *error = "the authored grip or muzzle does not fit the mesh";
        return false;
    }
    if (authoredMuzzle) axis = "authored -z";
    const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(fit)));

    MeshData mesh;
    for (const model::GltfPrimitive& primitive : gltf.primitives()) {
        const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
        for (const model::GltfVertex& vertex : primitive.vertices) {
            Vertex out_vertex;
            out_vertex.position = glm::vec3(fit * glm::vec4(vertex.position, 1.0f));
            const glm::vec3 transformedNormal = normalMatrix * vertex.normal;
            const float normalLength = glm::length(transformedNormal);
            out_vertex.normal = std::isfinite(normalLength) && normalLength > 1e-5f
                ? transformedNormal / normalLength : glm::vec3(0, 1, 0);
            out_vertex.uv = vertex.uv;
            mesh.vertices.push_back(out_vertex);
        }
        for (const uint32_t index : primitive.indices) {
            mesh.indices.push_back(base + index);
        }
    }
    mesh.boundsCenter = glm::vec3(0.0f);
    mesh.boundsRadius = targetLength;

    // Report where the two ends landed so the pose can be checked by numbers
    // instead of by eye: the bore must be close to (0, 0, -1) here.
    out->muzzlePoint = glm::vec3(fit * glm::vec4(minimum + glm::vec3(0.0f, 0.0f, size.z), 1.0f));
    out->stockPoint = glm::vec3(fit * glm::vec4(minimum, 1.0f));
    out->boreDirection = glm::normalize(out->muzzlePoint - out->stockPoint);
    if (authoredMuzzle) {
        out->muzzlePoint = *authoredMuzzle;
        out->stockPoint = {0.0f, authoredMuzzle->y, maximum.z};
        out->boreDirection = {0.0f, 0.0f, -1.0f};
    }
    out->mesh = resources.addMesh(mesh);
    if (!resources.mesh(out->mesh).valid()) {
        if (error) *error = "the model could not be uploaded";
        return false;
    }
    out->triangles = mesh.indices.size() / 3;
    out->sourceLength = std::max(maximum.x - minimum.x,
                                 std::max(maximum.y - minimum.y, maximum.z - minimum.z));
    out->sourceAxis = axis;

    Material material;
    material.tint = glm::vec3(1.0f);
    material.roughness = 0.55f;
    material.specular = 0.30f;
    material.uvScale = 1.0f;
    int imageIndex = gltf.imageCount() > 0 ? 0 : -1;
    if (!gltf.materials().empty() && gltf.materials()[0].baseColorImage >= 0) {
        imageIndex = gltf.materials()[0].baseColorImage;
    }
    if (imageIndex >= 0) {
        std::vector<unsigned char> bytes;
        if (gltf.imageBytes(static_cast<std::size_t>(imageIndex), &bytes)) {
            const TextureData texture = loadTextureFromMemory(bytes.data(),
                                                             static_cast<int>(bytes.size()));
            if (texture.valid()) {
                material.albedoTexture = resources.addTexture(texture, useAnisotropy);
            }
        }
    }
    if (authoredMuzzle && !material.albedoTexture) {
        if (error) *error = "authored material is missing a valid color image";
        return false;
    }
    if (authoredMuzzle && !gltf.materials().empty()) {
        const auto texture = [&](int index, bool packedRoughness) {
            std::vector<unsigned char> bytes;
            if (index < 0 || !gltf.imageBytes(static_cast<std::size_t>(index), &bytes)) return 0u;
            auto data = loadTextureFromMemory(bytes.data(), static_cast<int>(bytes.size()));
            if (!data.valid()) return 0u;
            if (packedRoughness) {
                for (std::size_t i = 0; i + 3 < data.pixels.size(); i += 4)
                    data.pixels[i] = data.pixels[i + 1]; // glTF stores roughness in green.
            }
            return resources.addTexture(data, useAnisotropy);
        };
        const auto& info = gltf.materials()[0];
        material.normalTexture = texture(info.normalImage, false);
        material.roughnessTexture = texture(info.packedRoughnessImage, true);
        material.normalStrength = 0.8f;
    }
    if (!gltf.materials().empty()) {
        material.roughness = std::clamp(gltf.materials()[0].roughness, 0.15f, 1.0f);
    }
    out->material = scene.addMaterial(material);
    return true;
}

} // namespace sf
