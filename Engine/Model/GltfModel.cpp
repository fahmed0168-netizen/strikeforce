#include "Model/GltfModel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <filesystem>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "Core/FileSystem.h"

namespace sf::model {
namespace {

constexpr int kComponentByte = 5120;
constexpr int kComponentUByte = 5121;
constexpr int kComponentShort = 5122;
constexpr int kComponentUShort = 5123;
constexpr int kComponentUInt = 5125;
constexpr int kComponentFloat = 5126;

int componentSize(int componentType) {
    switch (componentType) {
    case kComponentByte:
    case kComponentUByte: return 1;
    case kComponentShort:
    case kComponentUShort: return 2;
    case kComponentUInt:
    case kComponentFloat: return 4;
    default: return 0;
    }
}

int componentCount(const std::string& type) {
    if (type == "SCALAR") return 1;
    if (type == "VEC2") return 2;
    if (type == "VEC3") return 3;
    if (type == "VEC4") return 4;
    if (type == "MAT2") return 4;
    if (type == "MAT3") return 9;
    if (type == "MAT4") return 16;
    return 0;
}

float readComponent(const unsigned char* base, int componentType, bool normalized) {
    switch (componentType) {
    case kComponentByte: {
        std::int8_t value = 0;
        std::memcpy(&value, base, 1);
        return normalized ? std::max(static_cast<float>(value) / 127.0f, -1.0f)
                          : static_cast<float>(value);
    }
    case kComponentUByte: {
        const float value = static_cast<float>(*base);
        return normalized ? value / 255.0f : value;
    }
    case kComponentShort: {
        std::int16_t value = 0;
        std::memcpy(&value, base, 2);
        return normalized ? std::max(static_cast<float>(value) / 32767.0f, -1.0f)
                          : static_cast<float>(value);
    }
    case kComponentUShort: {
        std::uint16_t value = 0;
        std::memcpy(&value, base, 2);
        return normalized ? static_cast<float>(value) / 65535.0f : static_cast<float>(value);
    }
    case kComponentUInt: {
        std::uint32_t value = 0;
        std::memcpy(&value, base, 4);
        return static_cast<float>(value);
    }
    case kComponentFloat: {
        float value = 0.0f;
        std::memcpy(&value, base, 4);
        return value;
    }
    default: return 0.0f;
    }
}

int checkedInt(const JsonValue* value, int fallback) {
    if (!value || !value->isNumber()) return fallback;
    const double v = value->number;
    if (v < std::numeric_limits<int>::min() || v > std::numeric_limits<int>::max() || std::floor(v) != v)
        return fallback;
    return static_cast<int>(v);
}

int integerOr(const JsonValue* object, const char* key, int fallback) {
    return checkedInt(object ? object->find(key) : nullptr, fallback);
}

std::size_t sizeOr(const JsonValue* object, const char* key, std::size_t fallback) {
    if (!object) return fallback;
    const JsonValue* value = object->find(key);
    if (!value) return fallback;
    if (!value->isNumber() || value->number < 0.0 || value->number > 67108864.0 ||
        std::floor(value->number) != value->number) return std::numeric_limits<std::size_t>::max();
    return static_cast<std::size_t>(value->number);
}

bool acceptableFile(const std::string& path) {
    std::error_code error;
    const auto length = std::filesystem::file_size(path, error);
    return !error && length > 0 && length <= 64u * 1024u * 1024u;
}

std::string stringOr(const JsonValue* object, const char* key, const std::string& fallback) {
    if (!object) return fallback;
    const JsonValue* value = object->find(key);
    return value && value->isString() ? value->text : fallback;
}

bool decodeBase64(const std::string& text, std::vector<unsigned char>* out) {
    static const char* alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int table[256];
    for (int i = 0; i < 256; ++i) table[i] = -1;
    for (int i = 0; i < 64; ++i) table[static_cast<unsigned char>(alphabet[i])] = i;
    out->clear();
    uint32_t accumulator = 0;
    int bits = 0;
    for (const char c : text) {
        if (c == '=' ) break;
        if (c == '\n' || c == '\r' || c == ' ' || c == '\t') continue;
        const int value = table[static_cast<unsigned char>(c)];
        if (value < 0) return false;
        accumulator = (accumulator << 6) | value;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out->push_back(static_cast<unsigned char>((accumulator >> bits) & 0xFF));
        }
    }
    return true;
}

std::string directoryOf(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    if (slash == std::string::npos) return std::string();
    return path.substr(0, slash + 1);
}

} // namespace

glm::mat4 GltfNode::localMatrix() const {
    if (hasMatrix) return matrix;
    glm::mat4 result = glm::translate(glm::mat4(1.0f), translation);
    result *= glm::mat4_cast(rotation);
    result = glm::scale(result, scale);
    return result;
}

bool GltfModel::loadFromFile(const std::string& path, std::string* error) {
    m_error.clear();
    std::vector<unsigned char> bytes;
    if (!acceptableFile(path) || !fsutil::readBinaryFile(path, bytes)) {
        const bool ok = fail("cannot read '" + path + "'");
        if (error) *error = m_error;
        return ok;
    }
    const std::string data(bytes.begin(), bytes.end());
    const bool ok = loadFromMemory(data, directoryOf(path), error);
    return ok;
}

bool GltfModel::loadFromMemory(const std::string& bytes, const std::string& baseDirectory,
                               std::string* error) {
    m_error.clear();
    m_buffers.clear();
    m_views.clear();
    m_accessors.clear();
    m_nodes.clear();
    m_primitives.clear();
    m_skins.clear();
    m_animations.clear();
    m_materials.clear();
    m_images.clear();
    m_rootNode = -1;

    std::string json;
    std::string binaryChunk;
    if (bytes.size() >= 12 && bytes.compare(0, 4, "glTF") == 0) {
        unsigned int version = 0;
        unsigned int totalLength = 0;
        std::memcpy(&version, bytes.data() + 4, 4);
        std::memcpy(&totalLength, bytes.data() + 8, 4);
        if (version != 2) {
            const bool ok = fail("GLB version " + std::to_string(version) + " is not supported");
            if (error) *error = m_error;
            return ok;
        }
        if (totalLength != bytes.size()) {
            const bool ok = fail("GLB length does not match its header");
            if (error) *error = m_error;
            return ok;
        }
        std::size_t offset = 12;
        while (offset + 8 <= bytes.size()) {
            unsigned int chunkLength = 0;
            unsigned int chunkType = 0;
            std::memcpy(&chunkLength, bytes.data() + offset, 4);
            std::memcpy(&chunkType, bytes.data() + offset + 4, 4);
            offset += 8;
            if (offset + chunkLength > bytes.size()) {
                const bool ok = fail("GLB chunk runs past the end of the file");
                if (error) *error = m_error;
                return ok;
            }
            if (chunkType == 0x4E4F534Au) {
                json.assign(bytes.data() + offset, chunkLength);
            } else if (chunkType == 0x004E4942u) {
                binaryChunk.assign(bytes.data() + offset, chunkLength);
            }
            offset += chunkLength;
        }
        if (json.empty() || offset != bytes.size()) {
            const bool ok = fail("GLB holds no JSON chunk");
            if (error) *error = m_error;
            return ok;
        }
    } else {
        json = bytes;
    }

    const bool ok = parseDocument(json, binaryChunk, baseDirectory);
    if (error) *error = m_error;
    return ok;
}

bool GltfModel::parseDocument(const std::string& json, const std::string& binaryChunk,
                              const std::string& baseDirectory) {
    JsonValue document;
    std::string parseError;
    if (!parseJson(json, &document, &parseError)) return fail("invalid glTF JSON: " + parseError);
    if (!document.isObject()) return fail("glTF root is not an object");

    const JsonValue* asset = document.find("asset");
    const std::string version = stringOr(asset, "version", std::string());
    if (version.empty()) return fail("glTF has no asset.version");
    if (version[0] != '2') return fail("glTF version " + version + " is not 2.x");

    // --- buffers -----------------------------------------------------------
    if (const JsonValue* buffers = document.find("buffers")) {
        if (!buffers->isArray()) return fail("buffers is not an array");
        for (std::size_t i = 0; i < buffers->size(); ++i) {
            const JsonValue* buffer = buffers->at(i);
            const std::string uri = stringOr(buffer, "uri", std::string());
            std::vector<unsigned char> data;
            if (uri.empty()) {
                if (i != 0 || binaryChunk.empty()) {
                    return fail("buffer " + std::to_string(i) + " has no uri and no GLB chunk");
                }
                data.assign(binaryChunk.begin(), binaryChunk.end());
            } else if (uri.rfind("data:", 0) == 0) {
                const std::size_t comma = uri.find(',');
                if (comma == std::string::npos) {
                    return fail("buffer " + std::to_string(i) + " has a malformed data uri");
                }
                if (!decodeBase64(uri.substr(comma + 1), &data)) {
                    return fail("buffer " + std::to_string(i) + " has invalid base64");
                }
            } else {
                std::string path = uri;
                if (!baseDirectory.empty() && path.find("://") == std::string::npos &&
                    path.size() > 1 && path[1] != ':') {
                    path = baseDirectory + uri;
                }
                if (!acceptableFile(path) || !fsutil::readBinaryFile(path, data)) {
                    return fail("cannot read buffer file '" + path + "'");
                }
            }
            const std::size_t declared = sizeOr(buffer, "byteLength", 0);
            if (declared > data.size()) {
                return fail("buffer " + std::to_string(i) + " declares " +
                            std::to_string(declared) + " bytes but " +
                            std::to_string(data.size()) + " were provided");
            }
            data.resize(declared);
            m_buffers.push_back(std::move(data));
        }
    }

    // --- buffer views ------------------------------------------------------
    if (const JsonValue* views = document.find("bufferViews")) {
        if (!views->isArray()) return fail("bufferViews is not an array");
        for (std::size_t i = 0; i < views->size(); ++i) {
            const JsonValue* view = views->at(i);
            BufferView entry;
            entry.buffer = integerOr(view, "buffer", -1);
            entry.byteOffset = sizeOr(view, "byteOffset", 0);
            entry.byteLength = sizeOr(view, "byteLength", 0);
            entry.byteStride = sizeOr(view, "byteStride", 0);
            if (entry.buffer < 0 || static_cast<std::size_t>(entry.buffer) >= m_buffers.size()) {
                return fail("bufferView " + std::to_string(i) + " points at a missing buffer");
            }
            const std::size_t bufferSize = m_buffers[static_cast<std::size_t>(entry.buffer)].size();
            if (entry.byteOffset > bufferSize || entry.byteLength > bufferSize - entry.byteOffset || entry.byteStride > 252) {
                return fail("bufferView " + std::to_string(i) + " runs past the end of its buffer");
            }
            m_views.push_back(entry);
        }
    }

    // --- accessors ---------------------------------------------------------
    if (const JsonValue* accessors = document.find("accessors")) {
        if (!accessors->isArray()) return fail("accessors is not an array");
        for (std::size_t i = 0; i < accessors->size(); ++i) {
            const JsonValue* accessor = accessors->at(i);
            if (accessor->find("sparse")) {
                return fail("accessor " + std::to_string(i) +
                            " is sparse, which this importer does not support");
            }
            Accessor entry;
            entry.bufferView = integerOr(accessor, "bufferView", -1);
            entry.byteOffset = sizeOr(accessor, "byteOffset", 0);
            entry.componentType = integerOr(accessor, "componentType", 0);
            entry.count = sizeOr(accessor, "count", 0);
            entry.components = componentCount(stringOr(accessor, "type", std::string()));
            const JsonValue* normalized = accessor->find("normalized");
            entry.normalized = normalized && normalized->isBool() && normalized->boolean;
            if (entry.components == 0) {
                return fail("accessor " + std::to_string(i) + " has an unknown type");
            }
            if (componentSize(entry.componentType) == 0) {
                return fail("accessor " + std::to_string(i) + " has an unknown componentType");
            }
            m_accessors.push_back(entry);
        }
    }

    // --- textures ----------------------------------------------------------
    std::vector<int> textureSources;
    if (const JsonValue* textures = document.find("textures")) {
        if (textures->isArray()) {
            for (std::size_t i = 0; i < textures->size(); ++i) {
                textureSources.push_back(integerOr(textures->at(i), "source", -1));
            }
        }
    }

    const auto textureImage = [&](const JsonValue* texture) {
        const int index = integerOr(texture, "index", -1);
        return index >= 0 && static_cast<std::size_t>(index) < textureSources.size()
            ? textureSources[static_cast<std::size_t>(index)] : -1;
    };

    // --- materials ---------------------------------------------------------
    if (const JsonValue* materials = document.find("materials")) {
        for (std::size_t i = 0; i < materials->size(); ++i) {
            const JsonValue* material = materials->at(i);
            GltfMaterialInfo info;
            if (!material || !material->isObject()) return fail("invalid material");
            info.name = stringOr(material, "name", "material");
            info.normalImage = textureImage(material->find("normalTexture"));
            if (const JsonValue* pbr = material->find("pbrMetallicRoughness")) {
                if (const JsonValue* colour = pbr->find("baseColorFactor")) {
                    if (colour->isArray() && colour->size() >= 4) {
                        for (int c = 0; c < 4; ++c) {
                            const JsonValue* value = colour->at(static_cast<std::size_t>(c));
                            info.baseColor[c] = static_cast<float>(value->numOr(1.0));
                        }
                    }
                }
                info.roughness = static_cast<float>(
                    pbr->find("roughnessFactor") ? pbr->find("roughnessFactor")->numOr(0.7) : 0.7);
                info.metallic = static_cast<float>(
                    pbr->find("metallicFactor") ? pbr->find("metallicFactor")->numOr(0.0) : 0.0);
                info.packedRoughnessImage = textureImage(pbr->find("metallicRoughnessTexture"));
                if (const JsonValue* texture = pbr->find("baseColorTexture")) {
                    info.baseColorTexture = integerOr(texture, "index", -1);
                }
            }
            if (info.baseColorTexture >= 0 &&
                static_cast<std::size_t>(info.baseColorTexture) < textureSources.size()) {
                info.baseColorImage = textureSources[static_cast<std::size_t>(info.baseColorTexture)];
            }
            m_materials.push_back(info);
        }
    }

    // --- images ------------------------------------------------------------
    if (const JsonValue* images = document.find("images")) {
        if (images->isArray()) {
            for (std::size_t i = 0; i < images->size(); ++i) {
                const JsonValue* image = images->at(i);
                ImageRef entry;
                entry.bufferView = integerOr(image, "bufferView", -1);
                entry.mimeType = stringOr(image, "mimeType", std::string());
                m_images.push_back(entry);
            }
        }
    }

    // --- nodes -------------------------------------------------------------
    if (const JsonValue* nodes = document.find("nodes")) {
        if (!nodes->isArray()) return fail("nodes is not an array");
        for (std::size_t i = 0; i < nodes->size(); ++i) {
            const JsonValue* node = nodes->at(i);
            GltfNode entry;
            entry.name = stringOr(node, "name", "node" + std::to_string(i));
            entry.mesh = integerOr(node, "mesh", -1);
            entry.skin = integerOr(node, "skin", -1);
            if (const JsonValue* matrix = node->find("matrix")) {
                if (matrix->isArray() && matrix->size() == 16) {
                    float values[16];
                    for (std::size_t v = 0; v < 16; ++v) {
                        values[v] = static_cast<float>(matrix->at(v)->numOr(0.0));
                    }
                    entry.matrix = glm::make_mat4(values);
                    entry.hasMatrix = true;
                }
            } else {
                if (const JsonValue* t = node->find("translation")) {
                    if (t->isArray() && t->size() >= 3) {
                        entry.translation = glm::vec3(static_cast<float>(t->at(0)->numOr(0.0)),
                                                      static_cast<float>(t->at(1)->numOr(0.0)),
                                                      static_cast<float>(t->at(2)->numOr(0.0)));
                    }
                }
                if (const JsonValue* r = node->find("rotation")) {
                    if (r->isArray() && r->size() >= 4) {
                        entry.rotation = glm::quat(static_cast<float>(r->at(3)->numOr(1.0)),
                                                   static_cast<float>(r->at(0)->numOr(0.0)),
                                                   static_cast<float>(r->at(1)->numOr(0.0)),
                                                   static_cast<float>(r->at(2)->numOr(0.0)));
                    }
                }
                if (const JsonValue* s = node->find("scale")) {
                    if (s->isArray() && s->size() >= 3) {
                        entry.scale = glm::vec3(static_cast<float>(s->at(0)->numOr(1.0)),
                                                static_cast<float>(s->at(1)->numOr(1.0)),
                                                static_cast<float>(s->at(2)->numOr(1.0)));
                    }
                }
            }
            if (const JsonValue* children = node->find("children")) {
                for (std::size_t c = 0; c < children->size(); ++c) {
                    entry.children.push_back(checkedInt(children->at(c), -1));
                }
            }
            m_nodes.push_back(std::move(entry));
        }
        for (std::size_t i = 0; i < m_nodes.size(); ++i) {
            for (const int child : m_nodes[i].children) {
                if (child < 0 || static_cast<std::size_t>(child) >= m_nodes.size()) {
                    return fail("node " + std::to_string(i) + " names a child that does not exist");
                }
                m_nodes[static_cast<std::size_t>(child)].parent = static_cast<int>(i);
            }
        }
    }

    // --- skins -------------------------------------------------------------
    if (const JsonValue* skins = document.find("skins")) {
        if (!skins->isArray()) return fail("skins is not an array");
        for (std::size_t i = 0; i < skins->size(); ++i) {
            const JsonValue* skin = skins->at(i);
            GltfSkin entry;
            entry.name = stringOr(skin, "name", "skin" + std::to_string(i));
            const JsonValue* joints = skin->find("joints");
            if (!joints || !joints->isArray() || joints->size() == 0) {
                return fail("skin " + std::to_string(i) + " has no joints");
            }
            for (std::size_t j = 0; j < joints->size(); ++j) {
                const int joint = checkedInt(joints->at(j), -1);
                if (joint < 0 || static_cast<std::size_t>(joint) >= m_nodes.size()) {
                    return fail("skin " + std::to_string(i) + " names a joint that does not exist");
                }
                entry.joints.push_back(joint);
            }
            const int inverseBind = integerOr(skin, "inverseBindMatrices", -1);
            if (inverseBind >= 0) {
                std::vector<float> values;
                if (!readAccessor(static_cast<std::size_t>(inverseBind), &values)) return false;
                if (values.size() < entry.joints.size() * 16) {
                    return fail("skin " + std::to_string(i) +
                                " has fewer inverse bind matrices than joints");
                }
                entry.inverseBind.resize(entry.joints.size(), glm::mat4(1.0f));
                for (std::size_t j = 0; j < entry.joints.size(); ++j) {
                    float matrix[16];
                    for (int v = 0; v < 16; ++v) matrix[v] = values[j * 16 + static_cast<std::size_t>(v)];
                    entry.inverseBind[j] = glm::make_mat4(matrix);
                }
            } else {
                entry.inverseBind.resize(entry.joints.size(), glm::mat4(1.0f));
            }
            m_skins.push_back(std::move(entry));
        }
    }

    // --- meshes ------------------------------------------------------------
    if (const JsonValue* meshes = document.find("meshes")) {
        if (!meshes->isArray()) return fail("meshes is not an array");
        for (std::size_t i = 0; i < meshes->size(); ++i) {
            const JsonValue* mesh = meshes->at(i);
            const JsonValue* primitives = mesh->find("primitives");
            if (!primitives || !primitives->isArray()) {
                return fail("mesh " + std::to_string(i) + " has no primitives");
            }
            for (std::size_t p = 0; p < primitives->size(); ++p) {
                GltfPrimitive primitive;
                if (!buildPrimitive(*primitives->at(p), &primitive)) return false;
                m_primitives.push_back(std::move(primitive));
            }
        }
    }

    // --- animations --------------------------------------------------------
    if (const JsonValue* animations = document.find("animations")) {
        if (!animations->isArray()) return fail("animations is not an array");
        for (std::size_t i = 0; i < animations->size(); ++i) {
            const JsonValue* animation = animations->at(i);
            GltfAnimation entry;
            entry.name = stringOr(animation, "name", "clip" + std::to_string(i));
            const JsonValue* samplers = animation->find("samplers");
            if (!samplers || !samplers->isArray()) {
                return fail("animation " + std::to_string(i) + " has no samplers");
            }
            for (std::size_t s = 0; s < samplers->size(); ++s) {
                const JsonValue* sampler = samplers->at(s);
                GltfAnimationSampler out;
                const int input = integerOr(sampler, "input", -1);
                const int output = integerOr(sampler, "output", -1);
                if (input < 0 || output < 0) {
                    return fail("animation " + std::to_string(i) + " sampler " +
                                std::to_string(s) + " is missing input or output");
                }
                if (!readAccessor(static_cast<std::size_t>(input), &out.times)) return false;
                if (!readAccessor(static_cast<std::size_t>(output), &out.values)) return false;
                const Accessor& outputAccessor = m_accessors[static_cast<std::size_t>(output)];
                out.components = outputAccessor.components;
                const std::string interpolation =
                    stringOr(sampler, "interpolation", "LINEAR");
                if (interpolation == "STEP") {
                    out.interpolation = AnimationInterpolation::Step;
                } else if (interpolation == "CUBICSPLINE") {
                    out.interpolation = AnimationInterpolation::CubicSpline;
                } else {
                    out.interpolation = AnimationInterpolation::Linear;
                }
                if (out.times.empty()) {
                    return fail("animation " + std::to_string(i) + " sampler " +
                                std::to_string(s) + " has no key times");
                }
                for (std::size_t k = 1; k < out.times.size(); ++k) {
                    if (out.times[k] < out.times[k - 1]) {
                        return fail("animation " + std::to_string(i) + " sampler " +
                                    std::to_string(s) + " has key times out of order");
                    }
                }
                entry.duration = std::max(entry.duration, out.times.back());
                entry.samplers.push_back(std::move(out));
            }
            const JsonValue* channels = animation->find("channels");
            if (!channels || !channels->isArray()) {
                return fail("animation " + std::to_string(i) + " has no channels");
            }
            for (std::size_t c = 0; c < channels->size(); ++c) {
                const JsonValue* channel = channels->at(c);
                GltfAnimationChannel out;
                out.sampler = integerOr(channel, "sampler", -1);
                if (out.sampler < 0 ||
                    static_cast<std::size_t>(out.sampler) >= entry.samplers.size()) {
                    return fail("animation " + std::to_string(i) + " channel " +
                                std::to_string(c) + " names a missing sampler");
                }
                const JsonValue* target = channel->find("target");
                out.node = integerOr(target, "node", -1);
                const std::string path = stringOr(target, "path", std::string());
                if (path == "translation") {
                    out.path = AnimationPath::Translation;
                } else if (path == "rotation") {
                    out.path = AnimationPath::Rotation;
                } else if (path == "scale") {
                    out.path = AnimationPath::Scale;
                } else if (path == "weights") {
                    out.path = AnimationPath::Weights;
                } else {
                    return fail("animation " + std::to_string(i) + " channel " +
                                std::to_string(c) + " has an unknown path");
                }
                if (out.node >= 0 &&
                    static_cast<std::size_t>(out.node) >= m_nodes.size()) {
                    return fail("animation " + std::to_string(i) + " channel " +
                                std::to_string(c) + " targets a node that does not exist");
                }
                if (out.path != AnimationPath::Weights) {
                    const GltfAnimationSampler& sampler = entry.samplers[static_cast<std::size_t>(out.sampler)];
                    const int components = out.path == AnimationPath::Rotation ? 4 : 3;
                    const std::size_t factor = sampler.interpolation == AnimationInterpolation::CubicSpline ? 3u : 1u;
                    if (sampler.components != components || sampler.values.size() != sampler.times.size() * components * factor)
                        return fail("animation keys do not match channel format");
                }
                entry.channels.push_back(out);
            }
            m_animations.push_back(std::move(entry));
        }
    }

    // --- scene root --------------------------------------------------------
    if (const JsonValue* scenes = document.find("scenes")) {
        const int sceneIndex = integerOr(&document, "scene", 0);
        const JsonValue* scene = scenes->at(static_cast<std::size_t>(std::max(sceneIndex, 0)));
        if (scene) {
            const JsonValue* nodes = scene->find("nodes");
            if (nodes && nodes->isArray() && nodes->size() > 0) {
                m_rootNode = checkedInt(nodes->at(0), -1);
            }
        }
    }
    if (m_rootNode < 0) {
        for (std::size_t i = 0; i < m_nodes.size(); ++i) {
            if (m_nodes[i].parent < 0) {
                m_rootNode = static_cast<int>(i);
                break;
            }
        }
    }
    return true;
}

bool GltfModel::imageBytes(std::size_t index, std::vector<unsigned char>* out) const {
    if (!out) return fail("no output for the image bytes");
    if (index >= m_images.size()) return fail("image index out of range");
    const ImageRef& image = m_images[index];
    if (image.bufferView < 0) return fail("image is stored in an external file, which is not read");
    if (static_cast<std::size_t>(image.bufferView) >= m_views.size()) {
        return fail("image points at a bufferView that does not exist");
    }
    const BufferView& view = m_views[static_cast<std::size_t>(image.bufferView)];
    const std::vector<unsigned char>& buffer = m_buffers[static_cast<std::size_t>(view.buffer)];
    if (view.byteOffset + view.byteLength > buffer.size()) {
        return fail("image data runs past the end of its buffer");
    }
    out->assign(buffer.begin() + static_cast<std::ptrdiff_t>(view.byteOffset),
                buffer.begin() + static_cast<std::ptrdiff_t>(view.byteOffset + view.byteLength));
    return true;
}

bool GltfModel::readAccessor(std::size_t index, std::vector<float>* out) const {
    if (index >= m_accessors.size()) return fail("accessor index out of range");
    const Accessor& accessor = m_accessors[index];
    if (accessor.bufferView < 0) return fail("accessor has no bufferView");
    if (static_cast<std::size_t>(accessor.bufferView) >= m_views.size()) {
        return fail("accessor points at a bufferView that does not exist");
    }
    const BufferView& view = m_views[static_cast<std::size_t>(accessor.bufferView)];
    const std::vector<unsigned char>& buffer =
        m_buffers[static_cast<std::size_t>(view.buffer)];
    const int size = componentSize(accessor.componentType);
    const std::size_t elementSize = static_cast<std::size_t>(size) *
                                    static_cast<std::size_t>(accessor.components);
    const std::size_t stride = view.byteStride > 0 ? view.byteStride : elementSize;
    if (stride < elementSize || accessor.count == 0 || accessor.count > 2000000 ||
        accessor.byteOffset > view.byteLength || elementSize > view.byteLength - accessor.byteOffset ||
        accessor.count - 1 > (view.byteLength - accessor.byteOffset - elementSize) / stride) {
        return fail("accessor exceeds its buffer view or element budget");
    }
    out->assign(accessor.count * static_cast<std::size_t>(accessor.components), 0.0f);
    for (std::size_t element = 0; element < accessor.count; ++element) {
        const std::size_t offset = view.byteOffset + accessor.byteOffset + element * stride;
        if (offset + elementSize > buffer.size()) {
            return fail("accessor reads past the end of its buffer");
        }
        for (int component = 0; component < accessor.components; ++component) {
            const unsigned char* base =
                buffer.data() + offset + static_cast<std::size_t>(component) *
                                            static_cast<std::size_t>(size);
            (*out)[element * static_cast<std::size_t>(accessor.components) +
                   static_cast<std::size_t>(component)] =
                readComponent(base, accessor.componentType, accessor.normalized);
            if (!std::isfinite((*out)[element * static_cast<std::size_t>(accessor.components) +
                                      static_cast<std::size_t>(component)])) return fail("non-finite accessor value");
        }
    }
    return true;
}

bool GltfModel::readIndices(std::size_t index, std::vector<uint32_t>* out) const {
    if (index >= m_accessors.size()) return fail("missing index accessor");
    const Accessor& accessor = m_accessors[index];
    if (accessor.components != 1 || accessor.normalized ||
        (accessor.componentType != kComponentUByte && accessor.componentType != kComponentUShort &&
         accessor.componentType != kComponentUInt)) return fail("invalid index accessor format");
    std::vector<float> values;
    if (!readAccessor(index, &values)) return false;
    out->resize(values.size());
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (values[i] < 0.0f || values[i] >= 2000000.0f) return fail("index is out of range");
        (*out)[i] = static_cast<uint32_t>(values[i]);
    }
    return true;
}

bool GltfModel::buildPrimitive(const JsonValue& meshPrimitive, GltfPrimitive* out) {
    const JsonValue* attributes = meshPrimitive.find("attributes");
    if (!attributes || !attributes->isObject()) return fail("a primitive has no attributes");
    const int positionAccessor = integerOr(attributes, "POSITION", -1);
    if (positionAccessor < 0) return fail("a primitive has no POSITION attribute");

    if (integerOr(&meshPrimitive, "mode", 4) != 4) return fail("expected triangles");
    std::vector<float> positions;
    if (!readAccessor(static_cast<std::size_t>(positionAccessor), &positions)) return false;
    if (m_accessors[static_cast<std::size_t>(positionAccessor)].components != 3) return fail("POSITION accessor is not a vec3 array");
    const std::size_t vertexCount = positions.size() / 3;
    if (vertexCount == 0) return fail("a primitive has no vertices");

    out->vertices.assign(vertexCount, GltfVertex{});
    for (std::size_t v = 0; v < vertexCount; ++v) {
        out->vertices[v].position = glm::vec3(positions[v * 3], positions[v * 3 + 1],
                                              positions[v * 3 + 2]);
    }

    const int normalAccessor = integerOr(attributes, "NORMAL", -1);
    if (normalAccessor >= 0) {
        std::vector<float> normals;
        if (!readAccessor(static_cast<std::size_t>(normalAccessor), &normals)) return false;
        if (normals.size() < vertexCount * 3) return fail("NORMAL accessor is too short");
        for (std::size_t v = 0; v < vertexCount; ++v) {
            out->vertices[v].normal = glm::vec3(normals[v * 3], normals[v * 3 + 1],
                                                normals[v * 3 + 2]);
        }
    }

    const int uvAccessor = integerOr(attributes, "TEXCOORD_0", -1);
    if (uvAccessor >= 0) {
        std::vector<float> uvs;
        if (!readAccessor(static_cast<std::size_t>(uvAccessor), &uvs)) return false;
        if (uvs.size() >= vertexCount * 2) {
            for (std::size_t v = 0; v < vertexCount; ++v) {
                out->vertices[v].uv = glm::vec2(uvs[v * 2], uvs[v * 2 + 1]);
            }
        }
    }

    const int jointsAccessor = integerOr(attributes, "JOINTS_0", -1);
    if (jointsAccessor >= 0) {
        std::vector<float> joints;
        if (!readAccessor(static_cast<std::size_t>(jointsAccessor), &joints)) return false;
        if (joints.size() >= vertexCount * 4) {
            for (std::size_t v = 0; v < vertexCount; ++v) {
                for (int c = 0; c < 4; ++c) {
                    const float joint = joints[v * 4 + static_cast<std::size_t>(c)];
                    if (joint < 0 || joint > 65535 || std::floor(joint) != joint) return fail("invalid joint index");
                    out->vertices[v].joints[static_cast<glm::length_t>(c)] = static_cast<uint32_t>(joint);
                }
            }
        }
    }

    const int weightsAccessor = integerOr(attributes, "WEIGHTS_0", -1);
    if (weightsAccessor >= 0) {
        std::vector<float> weights;
        if (!readAccessor(static_cast<std::size_t>(weightsAccessor), &weights)) return false;
        if (weights.size() >= vertexCount * 4) {
            for (std::size_t v = 0; v < vertexCount; ++v) {
                float sum = 0.0f;
                for (int c = 0; c < 4; ++c) {
                    out->vertices[v].weights[static_cast<glm::length_t>(c)] =
                        weights[v * 4 + static_cast<std::size_t>(c)];
                    sum += out->vertices[v].weights[static_cast<glm::length_t>(c)];
                }
                if (sum > 0.0001f) {
                    out->vertices[v].weights /= sum;
                } else {
                    out->vertices[v].weights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
                }
            }
        }
    }

    const int indicesAccessor = integerOr(&meshPrimitive, "indices", -1);
    if (indicesAccessor >= 0) {
        if (!readIndices(static_cast<std::size_t>(indicesAccessor), &out->indices)) return false;
        for (const uint32_t index : out->indices) {
            if (index >= vertexCount) return fail("an index points past the vertex list");
        }
        if (out->indices.size() % 3 != 0) return fail("index count is not a multiple of three");
    } else {
        if (vertexCount % 3 != 0) return fail("a primitive without indices is not triangles");
        out->indices.resize(vertexCount);
        for (std::size_t v = 0; v < vertexCount; ++v) out->indices[v] = static_cast<uint32_t>(v);
    }
    out->material = integerOr(&meshPrimitive, "material", -1);
    return true;
}

std::size_t GltfModel::triangleCount() const {
    std::size_t total = 0;
    for (const GltfPrimitive& primitive : m_primitives) total += primitive.indices.size() / 3;
    return total;
}

float GltfModel::animationDuration(std::size_t index) const {
    if (index >= m_animations.size()) return 0.0f;
    return m_animations[index].duration;
}

glm::mat4 GltfModel::PoseNode::localMatrix() const {
    if (hasMatrix) return matrix;
    glm::mat4 result = glm::translate(glm::mat4(1.0f), translation);
    result *= glm::mat4_cast(rotation);
    result = glm::scale(result, scale);
    return result;
}

void GltfModel::restorePoseNodes() const {
    if (m_poseNodes.size() != m_nodes.size()) {
        m_poseNodes.resize(m_nodes.size());
        m_poseTouchedFlag.assign(m_nodes.size(), 0);
        m_poseTouched.clear();
        for (std::size_t i = 0; i < m_nodes.size(); ++i) {
            m_poseNodes[i].translation = m_nodes[i].translation;
            m_poseNodes[i].rotation = m_nodes[i].rotation;
            m_poseNodes[i].scale = m_nodes[i].scale;
            m_poseNodes[i].hasMatrix = m_nodes[i].hasMatrix;
            m_poseNodes[i].matrix = m_nodes[i].matrix;
        }
        return;
    }
    // Only the nodes the last sample animated need putting back.
    for (const std::size_t index : m_poseTouched) {
        m_poseNodes[index].translation = m_nodes[index].translation;
        m_poseNodes[index].rotation = m_nodes[index].rotation;
        m_poseNodes[index].scale = m_nodes[index].scale;
        m_poseTouchedFlag[index] = 0;
    }
    m_poseTouched.clear();
}

bool GltfModel::restPose(std::vector<glm::mat4>* localTransforms) const {
    if (!localTransforms) return fail("no output for the rest pose");
    localTransforms->resize(m_nodes.size());
    for (std::size_t i = 0; i < m_nodes.size(); ++i) {
        (*localTransforms)[i] = m_nodes[i].localMatrix();
    }
    return true;
}

namespace {

/// Value of one sampler key. Cubic spline keys hold in tangent, value and out
/// tangent; the importer uses the value and ignores the tangents, which is the
/// same pose at every key and a straight interpolation between them.
const float* keyPointer(const GltfAnimationSampler& sampler, std::size_t key) {
    const std::size_t stride = static_cast<std::size_t>(sampler.components) *
                               (sampler.interpolation == AnimationInterpolation::CubicSpline ? 3u : 1u);
    const std::size_t base = key * stride;
    if (sampler.interpolation == AnimationInterpolation::CubicSpline) {
        return sampler.values.data() + base + static_cast<std::size_t>(sampler.components);
    }
    return sampler.values.data() + base;
}

} // namespace

bool GltfModel::sampleAnimation(std::size_t animationIndex, float time,
                                std::vector<glm::mat4>* localTransforms) const {
    if (!localTransforms) return fail("no output for the animation sample");
    if (animationIndex >= m_animations.size()) return fail("animation index out of range");
    if (!restPose(localTransforms)) return false;

    const GltfAnimation& animation = m_animations[animationIndex];
    // Restore the nodes the previous sample touched, then animate into the scratch
    // buffer. Nothing here allocates once the buffers have grown once, and no node
    // name is copied on the per-frame path.
    restorePoseNodes();
    std::vector<PoseNode>& posed = m_poseNodes;
    for (const GltfAnimationChannel& channel : animation.channels) {
        if (channel.node < 0) continue; // channel on the whole scene: nothing to pose
        const auto nodeIndex = static_cast<std::size_t>(channel.node);
        PoseNode& node = posed[nodeIndex];
        if (node.hasMatrix) continue; // a matrix node cannot be posed per component
        if (!m_poseTouchedFlag[nodeIndex]) {
            m_poseTouchedFlag[nodeIndex] = 1;
            m_poseTouched.push_back(nodeIndex);
        }
        const GltfAnimationSampler& sampler =
            animation.samplers[static_cast<std::size_t>(channel.sampler)];
        if (sampler.times.empty() || sampler.values.empty()) continue;

        float clamped = time;
        if (clamped < sampler.times.front()) clamped = sampler.times.front();
        if (clamped > sampler.times.back()) clamped = sampler.times.back();

        std::size_t first = 0;
        while (first + 1 < sampler.times.size() && sampler.times[first + 1] < clamped) ++first;
        const std::size_t second =
            std::min(first + 1, sampler.times.size() - 1);
        float blend = 0.0f;
        const float span = sampler.times[second] - sampler.times[first];
        if (span > 0.0f && sampler.interpolation != AnimationInterpolation::Step) {
            blend = (clamped - sampler.times[first]) / span;
            blend = std::clamp(blend, 0.0f, 1.0f);
        }
        const float* a = keyPointer(sampler, first);
        const float* b = keyPointer(sampler, second);

        if (channel.path == AnimationPath::Translation && sampler.components >= 3) {
            const glm::vec3 from(a[0], a[1], a[2]);
            const glm::vec3 to(b[0], b[1], b[2]);
            node.translation = glm::mix(from, to, blend);
        } else if (channel.path == AnimationPath::Scale && sampler.components >= 3) {
            const glm::vec3 from(a[0], a[1], a[2]);
            const glm::vec3 to(b[0], b[1], b[2]);
            node.scale = glm::mix(from, to, blend);
        } else if (channel.path == AnimationPath::Rotation && sampler.components >= 4) {
            const glm::quat from(a[3], a[0], a[1], a[2]);
            const glm::quat to(b[3], b[0], b[1], b[2]);
            node.rotation = glm::normalize(glm::slerp(from, to, blend));
        }
    }

    for (std::size_t i = 0; i < posed.size(); ++i) {
        (*localTransforms)[i] = posed[i].localMatrix();
    }
    return true;
}

bool GltfModel::nodeTransforms(const std::vector<glm::mat4>& local,
                               std::vector<glm::mat4>* world) const {
    if (!world) return fail("no output for the node transforms");
    if (local.size() != m_nodes.size()) return fail("local transform count does not match nodes");
    world->assign(m_nodes.size(), glm::mat4(1.0f));
    // Nodes are visited parents first: the file order is not guaranteed to be
    // hierarchical, so walk up from each node and fill the chain. The chain is one
    // reused buffer, cleared per node, so this loop allocates nothing.
    std::vector<std::size_t>& chain = m_chainScratch;
    for (std::size_t i = 0; i < m_nodes.size(); ++i) {
        chain.clear();
        int current = static_cast<int>(i);
        int guard = 0;
        while (current >= 0 && guard <= static_cast<int>(m_nodes.size())) {
            chain.push_back(static_cast<std::size_t>(current));
            current = m_nodes[static_cast<std::size_t>(current)].parent;
            ++guard;
        }
        if (guard > static_cast<int>(m_nodes.size())) return fail("node hierarchy has a cycle");
        glm::mat4 accumulated(1.0f);
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            accumulated = accumulated * local[*it];
        }
        (*world)[i] = accumulated;
    }
    return true;
}

void GltfModel::updateSubtree(const std::vector<glm::mat4>& local, int node,
                              std::vector<glm::mat4>* world) const {
    if (world == nullptr || node < 0 || static_cast<std::size_t>(node) >= m_nodes.size()) return;
    if (local.size() != m_nodes.size() || world->size() != m_nodes.size()) return;
    // Iterative so a deep chain cannot recurse far, and so the order is explicit:
    // a node is only ever visited after its parent.
    m_subtreeScratch.clear();
    m_subtreeScratch.push_back(static_cast<std::size_t>(node));
    for (std::size_t head = 0; head < m_subtreeScratch.size(); ++head) {
        const std::size_t index = m_subtreeScratch[head];
        const int parent = m_nodes[index].parent;
        (*world)[index] = parent >= 0 ? (*world)[static_cast<std::size_t>(parent)] * local[index]
                                      : local[index];
        for (const int child : m_nodes[index].children) {
            if (child >= 0) m_subtreeScratch.push_back(static_cast<std::size_t>(child));
        }
    }
}

bool GltfModel::skinMatrices(int skinIndex, const std::vector<glm::mat4>& world,
                             std::vector<glm::mat4>* out) const {
    if (!out) return fail("no output for the skin matrices");
    if (skinIndex < 0 || static_cast<std::size_t>(skinIndex) >= m_skins.size()) {
        return fail("skin index out of range");
    }
    const GltfSkin& skin = m_skins[static_cast<std::size_t>(skinIndex)];
    if (world.size() != m_nodes.size()) return fail("world transform count does not match nodes");
    out->resize(skin.joints.size(), glm::mat4(1.0f));
    for (std::size_t j = 0; j < skin.joints.size(); ++j) {
        const std::size_t joint = static_cast<std::size_t>(skin.joints[j]);
        (*out)[j] = world[joint] * skin.inverseBind[j];
    }
    return true;
}

} // namespace sf::model
