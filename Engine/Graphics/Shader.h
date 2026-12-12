#pragma once

#include <string>
#include <unordered_map>

#include <glad/gl.h>
#include <glm/glm.hpp>

namespace sf {

/// A linked vertex/fragment program with cached uniform locations.
class ShaderProgram {
public:
    ShaderProgram() = default;
    ~ShaderProgram();

    ShaderProgram(const ShaderProgram&) = delete;
    ShaderProgram& operator=(const ShaderProgram&) = delete;

    /// Compiles and links the program. On failure the error string holds the
    /// driver's compile or link log and the program stays unusable.
    bool build(const std::string& name, const std::string& vertexSource,
               const std::string& fragmentSource, std::string* error);
    void destroy();

    bool valid() const { return m_program != 0; }
    GLuint id() const { return m_program; }
    const std::string& name() const { return m_name; }
    void use() const;

    void setMat4(const char* uniform, const glm::mat4& value);
    void setMat4Array(const char* uniform, const glm::mat4* values, int count);
    void setMat3(const char* uniform, const glm::mat3& value);
    void setVec4(const char* uniform, const glm::vec4& value);
    void setVec3(const char* uniform, const glm::vec3& value);
    void setVec2(const char* uniform, const glm::vec2& value);
    void setFloat(const char* uniform, float value);
    void setInt(const char* uniform, int value);

private:
    GLint location(const char* uniform);

    GLuint m_program = 0;
    std::string m_name;
    std::unordered_map<std::string, GLint> m_uniforms;
};

/// Loads a shader pair from Assets/Shaders. If the files are missing the
/// embedded copies are used, so a build always has working shaders.
class ShaderLibrary {
public:
    static bool load(const std::string& name, ShaderProgram& program, std::string* error);
};

} // namespace sf
