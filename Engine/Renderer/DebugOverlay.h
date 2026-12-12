#pragma once

#include <string>
#include <vector>

#include <glad/gl.h>
#include <glm/glm.hpp>

#include "Graphics/Shader.h"
#include "Graphics/Texture.h"

namespace sf {

/// Immediate-mode 2D overlay for HUD text, panels and the crosshair. Text uses
/// an embedded bitmap font atlas so it stays crisp at any HUD scale.
class DebugOverlay {
public:
    bool init(std::string* error);
    void shutdown();

    void beginFrame();
    void drawText(float x, float y, const glm::vec4& color, const std::string& text,
                  float scale = 1.0f);
    void drawTextShadowed(float x, float y, const glm::vec4& color, const std::string& text,
                          float scale = 1.0f);
    void drawRect(float x, float y, float width, float height, const glm::vec4& color);
    void drawBorder(float x, float y, float width, float height, float thickness,
                    const glm::vec4& color);

    /// Uploads and draws everything accumulated this frame in pixel space.
    void render(int screenWidth, int screenHeight);

    float measureTextWidth(const std::string& text, float scale = 1.0f) const;
    /// Height of the inked part of a line, without the cell's dead rows.
    float inkHeight(float scale = 1.0f) const;
    /// How far below the draw origin the ink starts, so a box can centre text
    /// on its ink instead of on the cell.
    float inkTop(float scale = 1.0f) const;
    float lineHeight(float scale = 1.0f) const;

private:
    struct ColorVertex {
        glm::vec2 position;
        glm::vec4 color;
    };

    struct TextVertex {
        glm::vec2 position;
        glm::vec2 uv;
        glm::vec4 color;
    };

    void addQuad(float x, float y, float width, float height, const glm::vec4& color);

    ShaderProgram m_colorProgram;
    ShaderProgram m_textProgram;
    Texture m_fontTexture;

    GLuint m_colorVao = 0;
    GLuint m_colorVbo = 0;
    GLuint m_textVao = 0;
    GLuint m_textVbo = 0;

    std::vector<ColorVertex> m_colorVertices;
    std::vector<TextVertex> m_textVertices;
    size_t m_colorCapacity = 0;
    size_t m_textCapacity = 0;
};

} // namespace sf
