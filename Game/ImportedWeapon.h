#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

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
};

/// Loads a glTF weapon and fits it to the held-weapon slot: centred on the
/// origin, longest axis along -Z, scaled to `targetLength` metres. Returns false
/// with the reason in `error` when the file is missing, malformed or has no
/// triangles, so a bad asset never takes the game down.
bool loadImportedWeapon(GpuResources& resources, Scene& scene, const std::string& path,
                        float targetLength, bool useAnisotropy, ImportedWeapon* out,
                        std::string* error);

} // namespace sf
