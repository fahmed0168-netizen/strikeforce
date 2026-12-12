#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include <glm/glm.hpp>

namespace sf {

class GpuResources;
class Scene;

struct ImportedWeapon {
    uint32_t mesh = 0;
    uint32_t material = 0;
    std::size_t triangles = 0;
    /// Longest axis of the source model before scaling, in its own units.
    float sourceLength = 0.0f;
    std::string sourceAxis;
    /// End points and bore direction after the fit, in the mesh's own space.
    /// The view-model transform is applied on top of these at draw time.
    glm::vec3 muzzlePoint{0.0f};
    glm::vec3 stockPoint{0.0f};
    glm::vec3 boreDirection{0.0f, 0.0f, -1.0f};
};

/// Loads a glTF weapon and fits it to the held-weapon slot: centred on the
/// origin, longest axis along -Z, scaled to `targetLength` metres. Returns false
/// with the reason in `error` when the file is missing, malformed or has no
/// triangles, so a bad asset never takes the game down.
bool loadImportedWeapon(GpuResources& resources, Scene& scene, const std::string& path,
                        float targetLength, bool useAnisotropy, ImportedWeapon* out,
                        std::string* error, const glm::vec3* authoredMuzzle = nullptr);

} // namespace sf
