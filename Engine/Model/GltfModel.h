#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "Model/Json.h"

namespace sf::model {

/// One skinned vertex as the importer hands it to the renderer.
struct GltfVertex {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    glm::vec2 uv{0.0f};
    glm::uvec4 joints{0u, 0u, 0u, 0u};
    glm::vec4 weights{0.0f, 0.0f, 0.0f, 0.0f};
};

struct GltfPrimitive {
    std::vector<GltfVertex> vertices;
    std::vector<uint32_t> indices;
    int material = -1;
};

struct GltfNode {
    std::string name;
    int parent = -1;
    std::vector<int> children;
    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};
    /// True when the node carried a matrix instead of translation/rotation/scale.
    /// Such a node cannot be animated per component, so animation channels that
    /// target it are ignored rather than producing a wrong pose.
    bool hasMatrix = false;
    glm::mat4 matrix{1.0f};
    int mesh = -1;
    int skin = -1;

    glm::mat4 localMatrix() const;
};

struct GltfSkin {
    std::string name;
    std::vector<int> joints;
    std::vector<glm::mat4> inverseBind;
};

enum class AnimationPath { Translation = 0, Rotation = 1, Scale = 2, Weights = 3 };
enum class AnimationInterpolation { Step, Linear, CubicSpline };

struct GltfAnimationSampler {
    std::vector<float> times;
    /// Flat: `components` values per key. Cubic spline keys store the in
    /// tangent, the value and the out tangent, so they are three times longer.
    std::vector<float> values;
    int components = 3;
    AnimationInterpolation interpolation = AnimationInterpolation::Linear;
};

struct GltfAnimationChannel {
    int node = -1;
    AnimationPath path = AnimationPath::Translation;
    int sampler = -1;
};

struct GltfAnimation {
    std::string name;
    float duration = 0.0f;
    std::vector<GltfAnimationSampler> samplers;
    std::vector<GltfAnimationChannel> channels;
};

struct GltfMaterialInfo {
    std::string name;
    glm::vec4 baseColor{1.0f};
    int baseColorTexture = -1;
    /// Image index of the base colour texture, or -1 when the material has none.
    int baseColorImage = -1;
    int normalImage = -1;
    int packedRoughnessImage = -1;
    float roughness = 0.7f;
    float metallic = 0.0f;
};

/// glTF 2.0 importer for a single file: skeleton, skinned mesh and every
/// animation clip in the file. Nothing here throws: a missing file, a truncated
/// GLB, a bad accessor range or an unsupported feature returns false and leaves
/// a readable message in error().
class GltfModel {
public:
    bool loadFromFile(const std::string& path, std::string* error);
    /// `bytes` is either a .glb container or JSON text. `baseDirectory` resolves
    /// external .bin and image files next to the .gltf.
    bool loadFromMemory(const std::string& bytes, const std::string& baseDirectory,
                        std::string* error);

    const std::string& error() const { return m_error; }
    const std::vector<GltfNode>& nodes() const { return m_nodes; }
    const std::vector<GltfPrimitive>& primitives() const { return m_primitives; }
    const std::vector<GltfSkin>& skins() const { return m_skins; }
    const std::vector<GltfAnimation>& animations() const { return m_animations; }
    const std::vector<GltfMaterialInfo>& materials() const { return m_materials; }

    int rootNode() const { return m_rootNode; }
    std::size_t triangleCount() const;
    std::size_t animationClipCount() const { return m_animations.size(); }
    float animationDuration(std::size_t index) const;

    /// Default pose, then one clip sampled at `time` seconds. Times outside the
    /// clip clamp to its first or last key.
    bool sampleAnimation(std::size_t animationIndex, float time,
                         std::vector<glm::mat4>* localTransforms) const;
    /// The default pose with no animation applied.
    bool restPose(std::vector<glm::mat4>* localTransforms) const;
    bool nodeTransforms(const std::vector<glm::mat4>& local,
                        std::vector<glm::mat4>* world) const;
    /// Recomputes `node` and everything under it after its local transform changed,
    /// leaving the rest of the world array alone. The arm solve rotates two joints
    /// per arm per frame; rebuilding all the node transforms for each of those was
    /// the bulk of the animation cost.
    void updateSubtree(const std::vector<glm::mat4>& local, int node,
                       std::vector<glm::mat4>* world) const;
    /// jointMatrix = worldTransform(joint) * inverseBind, ready for the skinning
    /// shader.
    bool skinMatrices(int skinIndex, const std::vector<glm::mat4>& world,
                      std::vector<glm::mat4>* out) const;
    /// Raw bytes of an image stored inside the file, ready for an image decoder.
    std::size_t imageCount() const { return m_images.size(); }
    bool imageBytes(std::size_t index, std::vector<unsigned char>* out) const;

private:
    struct BufferView {
        int buffer = -1;
        std::size_t byteOffset = 0;
        std::size_t byteLength = 0;
        std::size_t byteStride = 0;
    };

    struct Accessor {
        int bufferView = -1;
        std::size_t byteOffset = 0;
        int componentType = 0;
        std::size_t count = 0;
        int components = 0;
        bool normalized = false;
    };

    bool parseDocument(const std::string& json, const std::string& binaryChunk,
                       const std::string& baseDirectory);
    bool readAccessor(std::size_t index, std::vector<float>* out) const;
    bool readIndices(std::size_t index, std::vector<uint32_t>* out) const;
    bool buildPrimitive(const JsonValue& meshPrimitive, GltfPrimitive* out);

    mutable std::string m_error;
    std::vector<std::vector<unsigned char>> m_buffers;
    std::vector<BufferView> m_views;
    std::vector<Accessor> m_accessors;
    std::vector<GltfNode> m_nodes;
    /// Scratch buffers for the per-frame animation path. Nine bots are posed every
    /// frame, so the node copy and the parent chain are reused instead of being
    /// allocated again for each of them.
    /// A node's transform without its name, so sampling a clip copies numbers
    /// instead of strings. Only the animated nodes are ever rewritten, and they
    /// are restored from the file's nodes at the start of the next sample.
    struct PoseNode {
        glm::vec3 translation{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 scale{1.0f};
        bool hasMatrix = false;
        glm::mat4 matrix{1.0f};
        glm::mat4 localMatrix() const;
    };
    void restorePoseNodes() const;
    mutable std::vector<PoseNode> m_poseNodes;
    mutable std::vector<std::size_t> m_poseTouched;
    mutable std::vector<unsigned char> m_poseTouchedFlag;
    mutable std::vector<std::size_t> m_chainScratch;
    mutable std::vector<std::size_t> m_subtreeScratch;
    std::vector<GltfPrimitive> m_primitives;
    std::vector<GltfSkin> m_skins;
    std::vector<GltfAnimation> m_animations;
    std::vector<GltfMaterialInfo> m_materials;
    struct ImageRef {
        int bufferView = -1;
        std::string mimeType;
    };
    std::vector<ImageRef> m_images;
    int m_rootNode = -1;

    bool fail(const std::string& message) const {
        m_error = message;
        return false;
    }
};

} // namespace sf::model
