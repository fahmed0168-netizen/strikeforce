#include "Graphics/Shader.h"

#include <vector>

#include "Core/FileSystem.h"
#include "Core/Log.h"
#include "Graphics/BuiltinShaders.h"

namespace sf {
namespace {

GLuint compileStage(GLenum stage, const std::string& source, const std::string& name,
                    std::string* error) {
    const GLuint shader = glCreateShader(stage);
    const char* sourcePtr = source.c_str();
    glShaderSource(shader, 1, &sourcePtr, nullptr);
    glCompileShader(shader);

    GLint status = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status != GL_TRUE) {
        GLint logLength = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLength);
        std::vector<char> log(static_cast<size_t>(logLength > 1 ? logLength : 1), '\0');
        glGetShaderInfoLog(shader, logLength, nullptr, log.data());
        const char* stageName = stage == GL_VERTEX_SHADER ? "vertex" : "fragment";
        if (error) {
            *error = std::string("Shader '") + name + "' " + stageName +
                     " stage failed to compile:\n" + log.data();
        }
        SF_ERROR("Shader '%s' %s stage failed to compile: %s", name.c_str(), stageName, log.data());
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

} // namespace

ShaderProgram::~ShaderProgram() { destroy(); }

bool ShaderProgram::build(const std::string& name, const std::string& vertexSource,
                          const std::string& fragmentSource, std::string* error) {
    destroy();
    m_name = name;

    const GLuint vertex = compileStage(GL_VERTEX_SHADER, vertexSource, name, error);
    if (vertex == 0) return false;
    const GLuint fragment = compileStage(GL_FRAGMENT_SHADER, fragmentSource, name, error);
    if (fragment == 0) {
        glDeleteShader(vertex);
        return false;
    }

    const GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    GLint status = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &status);
    if (status != GL_TRUE) {
        GLint logLength = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &logLength);
        std::vector<char> log(static_cast<size_t>(logLength > 1 ? logLength : 1), '\0');
        glGetProgramInfoLog(program, logLength, nullptr, log.data());
        if (error) *error = std::string("Shader program '") + name + "' failed to link:\n" + log.data();
        SF_ERROR("Shader program '%s' failed to link: %s", name.c_str(), log.data());
        glDeleteProgram(program);
        return false;
    }

    m_program = program;
    return true;
}

void ShaderProgram::destroy() {
    if (m_program != 0) {
        glDeleteProgram(m_program);
        m_program = 0;
    }
    m_uniforms.clear();
}

void ShaderProgram::use() const {
    if (m_program != 0) glUseProgram(m_program);
}

GLint ShaderProgram::location(const char* uniform) {
    if (m_program == 0) return -1;
    const auto found = m_uniforms.find(uniform);
    if (found != m_uniforms.end()) return found->second;
    const GLint value = glGetUniformLocation(m_program, uniform);
    m_uniforms.emplace(uniform, value);
    return value;
}

void ShaderProgram::setMat4(const char* uniform, const glm::mat4& value) {
    const GLint loc = location(uniform);
    if (loc >= 0) glUniformMatrix4fv(loc, 1, GL_FALSE, &value[0][0]);
}

void ShaderProgram::setMat3(const char* uniform, const glm::mat3& value) {
    const GLint loc = location(uniform);
    if (loc >= 0) glUniformMatrix3fv(loc, 1, GL_FALSE, &value[0][0]);
}

void ShaderProgram::setVec4(const char* uniform, const glm::vec4& value) {
    const GLint loc = location(uniform);
    if (loc >= 0) glUniform4fv(loc, 1, &value[0]);
}

void ShaderProgram::setVec3(const char* uniform, const glm::vec3& value) {
    const GLint loc = location(uniform);
    if (loc >= 0) glUniform3fv(loc, 1, &value[0]);
}

void ShaderProgram::setVec2(const char* uniform, const glm::vec2& value) {
    const GLint loc = location(uniform);
    if (loc >= 0) glUniform2fv(loc, 1, &value[0]);
}

void ShaderProgram::setFloat(const char* uniform, float value) {
    const GLint loc = location(uniform);
    if (loc >= 0) glUniform1f(loc, value);
}

void ShaderProgram::setInt(const char* uniform, int value) {
    const GLint loc = location(uniform);
    if (loc >= 0) glUniform1i(loc, value);
}

bool ShaderLibrary::load(const std::string& name, ShaderProgram& program, std::string* error) {
    const BuiltinShaderSource* builtin = builtinShaderSource(name.c_str());
    if (!builtin) {
        if (error) *error = "Unknown shader '" + name + "'";
        return false;
    }

    std::string vertexSource;
    std::string fragmentSource;
    const std::string vertexPath = fsutil::assetPath("Shaders/" + name + ".vert");
    const std::string fragmentPath = fsutil::assetPath("Shaders/" + name + ".frag");
    const bool haveVertex = fsutil::readTextFile(vertexPath, vertexSource);
    const bool haveFragment = fsutil::readTextFile(fragmentPath, fragmentSource);
    if (haveVertex && haveFragment) {
        SF_INFO("Loaded shader '%s' from %s", name.c_str(), vertexPath.c_str());
    } else {
        SF_WARN("Shader files for '%s' not found on disk; using the embedded copy", name.c_str());
        vertexSource = builtin->vertexSource;
        fragmentSource = builtin->fragmentSource;
    }
    return program.build(name, vertexSource, fragmentSource, error);
}

} // namespace sf
