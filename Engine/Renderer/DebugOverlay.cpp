#include "Renderer/DebugOverlay.h"

#include <cmath>

#include <cstdio>
#include <cstring>

#include "Core/Log.h"
#include "Renderer/HudFontData.h"
#include "stb_image.h"

namespace sf {
namespace {

const HudGlyph* findGlyph(char character) {
    const int index = static_cast<int>(static_cast<unsigned char>(character)) - hudfont::kFirstCharacter;
    const int count = hudfont::kLastCharacter - hudfont::kFirstCharacter + 1;
    if (index < 0 || index >= count) return nullptr;
    return &hudfont::kGlyphs[index];
}

} // namespace

bool DebugOverlay::init(std::string* error) {
    if (!ShaderLibrary::load("hud", m_colorProgram, error)) return false;
    if (!ShaderLibrary::load("hudtext", m_textProgram, error)) return false;

    // Decode the embedded font atlas and expand it to RGBA with the coverage in
    // alpha, which is what the text shader samples.
    int width = 0, height = 0, channels = 0;
    unsigned char* grayscale = stbi_load_from_memory(hudfont::kAtlasPng, hudfont::kAtlasPngSize,
                                                     &width, &height, &channels, 1);
    if (!grayscale) {
        if (error) *error = "Could not decode the embedded HUD font atlas";
        return false;
    }
    TextureData atlasData;
    atlasData.width = width;
    atlasData.height = height;
    atlasData.pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    for (size_t i = 0; i < static_cast<size_t>(width) * static_cast<size_t>(height); ++i) {
        atlasData.pixels[i * 4 + 0] = 255;
        atlasData.pixels[i * 4 + 1] = 255;
        atlasData.pixels[i * 4 + 2] = 255;
        atlasData.pixels[i * 4 + 3] = grayscale[i];
    }
    stbi_image_free(grayscale);
    if (!m_fontTexture.upload(atlasData, false, false)) {
        if (error) *error = "Could not upload the HUD font atlas";
        return false;
    }

    glGenVertexArrays(1, &m_colorVao);
    glGenBuffers(1, &m_colorVbo);
    glBindVertexArray(m_colorVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_colorVbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(ColorVertex),
                          reinterpret_cast<void*>(offsetof(ColorVertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(ColorVertex),
                          reinterpret_cast<void*>(offsetof(ColorVertex, color)));

    glGenVertexArrays(1, &m_textVao);
    glGenBuffers(1, &m_textVbo);
    glBindVertexArray(m_textVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_textVbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(TextVertex),
                          reinterpret_cast<void*>(offsetof(TextVertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(TextVertex),
                          reinterpret_cast<void*>(offsetof(TextVertex, uv)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(TextVertex),
                          reinterpret_cast<void*>(offsetof(TextVertex, color)));
    glBindVertexArray(0);

    m_colorVertices.reserve(8192);
    m_textVertices.reserve(16384);
    return true;
}

void DebugOverlay::shutdown() {
    m_colorProgram.destroy();
    m_textProgram.destroy();
    m_fontTexture.destroy();
    if (m_colorVbo) glDeleteBuffers(1, &m_colorVbo);
    if (m_colorVao) glDeleteVertexArrays(1, &m_colorVao);
    if (m_textVbo) glDeleteBuffers(1, &m_textVbo);
    if (m_textVao) glDeleteVertexArrays(1, &m_textVao);
    m_colorVao = m_colorVbo = m_textVao = m_textVbo = 0;
}

void DebugOverlay::beginFrame() {
    m_colorVertices.clear();
    m_textVertices.clear();
}

void DebugOverlay::addQuad(float x, float y, float width, float height, const glm::vec4& color) {
    m_colorVertices.push_back({{x, y}, color});
    m_colorVertices.push_back({{x + width, y}, color});
    m_colorVertices.push_back({{x + width, y + height}, color});
    m_colorVertices.push_back({{x, y}, color});
    m_colorVertices.push_back({{x + width, y + height}, color});
    m_colorVertices.push_back({{x, y + height}, color});
}

void DebugOverlay::drawRect(float x, float y, float width, float height, const glm::vec4& color) {
    addQuad(x, y, width, height, color);
}

void DebugOverlay::drawBorder(float x, float y, float width, float height, float thickness,
                              const glm::vec4& color) {
    addQuad(x, y, width, thickness, color);
    addQuad(x, y + height - thickness, width, thickness, color);
    addQuad(x, y, thickness, height, color);
    addQuad(x + width - thickness, y, thickness, height, color);
}

void DebugOverlay::drawText(float x, float y, const glm::vec4& color, const std::string& text,
                            float scale) {
    if (text.empty()) return;
    const float cellWidth = static_cast<float>(hudfont::kCellWidth) * scale;
    const float cellHeight = static_cast<float>(hudfont::kCellHeight) * scale;
    const float atlasWidth = static_cast<float>(hudfont::kAtlasWidth);
    const float atlasHeight = static_cast<float>(hudfont::kAtlasHeight);

    // Snap to whole pixels: a fractional pen makes glyph quads land between
    // texels, and with linear filtering that pulls a sliver of the neighbouring
    // atlas cell in as a stray dot.
    float penX = std::floor(x + 0.5f);
    const float snappedY = std::floor(y + 0.5f);
    for (char character : text) {
        const HudGlyph* glyph = findGlyph(character);
        if (!glyph) {
            penX += cellWidth * 0.5f;
            continue;
        }
        if (character != ' ') {
            const int index = static_cast<int>(static_cast<unsigned char>(character)) -
                              hudfont::kFirstCharacter;
            const int column = index % hudfont::kColumns;
            const int row = index / hudfont::kColumns;
            const float halfU = 0.5f / atlasWidth;
            const float halfV = 0.5f / atlasHeight;
            const float u0 = (static_cast<float>(column) * static_cast<float>(hudfont::kCellWidth)) / atlasWidth + halfU;
            const float v0 = (static_cast<float>(row) * static_cast<float>(hudfont::kCellHeight)) / atlasHeight + halfV;
            const float u1 = u0 + static_cast<float>(hudfont::kCellWidth) / atlasWidth - 2.0f * halfU;
            const float v1 = v0 + static_cast<float>(hudfont::kCellHeight) / atlasHeight - 2.0f * halfV;

            // Most glyphs have no ink below the baseline, and the few stray
            // pixels that live down there show up as specks at the end of a
            // word. Only the characters that really descend keep those rows.
            const bool descends = character == 'g' || character == 'j' || character == 'p' ||
                                  character == 'q' || character == 'y' || character == ',' ||
                                  character == ';' || character == '(' || character == ')' ||
                                  character == '[' || character == ']' || character == '{' ||
                                  character == '}' || character == '/' || character == '@' ||
                                  character == '_' || character == '%' || character == 'Q';
            const float vBottom = descends
                                      ? v1
                                      : v0 + static_cast<float>(hudfont::kCellHeight - 3) / atlasHeight;
            // Snap every glyph, not just the first: the advances accumulate in
            // fractions, and a glyph that starts between texels picks up a
            // sliver of the neighbouring atlas cell.
            const float glyphX = std::floor(penX + 0.5f);
            const float right = glyphX + std::floor(cellWidth + 0.5f);
            const float bottom = snappedY + std::floor(cellHeight + 0.5f);
            m_textVertices.push_back({{glyphX, snappedY}, {u0, v0}, color});
            m_textVertices.push_back({{right, snappedY}, {u1, v0}, color});
            m_textVertices.push_back({{right, bottom}, {u1, vBottom}, color});
            m_textVertices.push_back({{glyphX, snappedY}, {u0, v0}, color});
            m_textVertices.push_back({{right, bottom}, {u1, vBottom}, color});
            m_textVertices.push_back({{glyphX, bottom}, {u0, vBottom}, color});
        }
        penX += glyph->advance * scale;
    }
}

void DebugOverlay::drawTextShadowed(float x, float y, const glm::vec4& color,
                                    const std::string& text, float scale) {
    const glm::vec4 shadow(0.0f, 0.0f, 0.0f, color.a * 0.7f);
    drawText(x + 1.0f, y + 1.5f, shadow, text, scale);
    drawText(x, y, color, text, scale);
}

float DebugOverlay::measureTextWidth(const std::string& text, float scale) const {
    float width = 0.0f;
    for (char character : text) {
        const HudGlyph* glyph = findGlyph(character);
        width += glyph ? glyph->advance * scale : static_cast<float>(hudfont::kCellWidth) * scale * 0.5f;
    }
    return width;
}

float DebugOverlay::inkHeight(float scale) const {
    return static_cast<float>(hudfont::kInkBottom - hudfont::kInkTop) * scale;
}

float DebugOverlay::inkTop(float scale) const {
    return static_cast<float>(hudfont::kInkTop) * scale;
}

float DebugOverlay::lineHeight(float scale) const {
    return (hudfont::kPixelHeight + 6.0f) * scale;
}

void DebugOverlay::render(int screenWidth, int screenHeight) {
    if (screenWidth <= 0 || screenHeight <= 0) return;

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const glm::vec2 screenSize(static_cast<float>(screenWidth), static_cast<float>(screenHeight));

    if (!m_colorVertices.empty()) {
        m_colorProgram.use();
        m_colorProgram.setVec2("u_screenSize", screenSize);
        glBindVertexArray(m_colorVao);
        glBindBuffer(GL_ARRAY_BUFFER, m_colorVbo);
        const size_t bytes = m_colorVertices.size() * sizeof(ColorVertex);
        if (bytes > m_colorCapacity) {
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(bytes), m_colorVertices.data(),
                         GL_STREAM_DRAW);
            m_colorCapacity = bytes;
        } else {
            glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes),
                            m_colorVertices.data());
        }
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_colorVertices.size()));
    }

    if (!m_textVertices.empty()) {
        m_textProgram.use();
        m_textProgram.setVec2("u_screenSize", screenSize);
        m_textProgram.setInt("u_fontAtlas", 0);
        m_fontTexture.bind(0);
        glBindVertexArray(m_textVao);
        glBindBuffer(GL_ARRAY_BUFFER, m_textVbo);
        const size_t bytes = m_textVertices.size() * sizeof(TextVertex);
        if (bytes > m_textCapacity) {
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(bytes), m_textVertices.data(),
                         GL_STREAM_DRAW);
            m_textCapacity = bytes;
        } else {
            glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes),
                            m_textVertices.data());
        }
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_textVertices.size()));
    }
    glBindVertexArray(0);

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
}

} // namespace sf
