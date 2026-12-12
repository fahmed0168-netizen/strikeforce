#pragma once

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "Renderer/DebugOverlay.h"
#include "Platform/Input.h"

namespace sf {

/// In-game developer console. Commands are resolved by a handler supplied by
/// the game so the console stays independent of gameplay code.
class Console {
public:
    using CommandHandler = std::function<bool(const std::string& command,
                                              const std::string& arguments, std::string* output)>;

    void setCommandHandler(CommandHandler handler) { m_handler = std::move(handler); }

    void toggle() { m_open = !m_open; m_input.clear(); }
    void open() { m_open = true; m_input.clear(); }
    void close() { m_open = false; m_input.clear(); }
    bool isOpen() const { return m_open; }

    void addLine(const std::string& line) {
        m_lines.push_back(line);
        if (m_lines.size() > kMaxLines) m_lines.erase(m_lines.begin());
    }

    void clearLines() { m_lines.clear(); }

    /// Feeds a typed character (already filtered by the platform layer).
    void handleCharacter(unsigned int codepoint) {
        if (!m_open) return;
        if (codepoint >= 32 && codepoint < 127 && m_input.size() < 120) {
            m_input.push_back(static_cast<char>(codepoint));
        }
    }

    /// Handles editing keys. Returns true when the console consumed the key.
    bool handleKey(Key key) {
        if (!m_open) return false;
        if (key == Key::Backspace && !m_input.empty()) {
            m_input.pop_back();
            return true;
        }
        if (key == Key::Enter) {
            submit();
            return true;
        }
        return false;
    }

    void draw(DebugOverlay& overlay, int screenWidth, int screenHeight) {
        if (!m_open) return;
        const float margin = 12.0f;
        const float panelHeight = screenHeight * 0.42f;
        const float y = static_cast<float>(screenHeight) - panelHeight - margin;
        const float width = static_cast<float>(screenWidth) - margin * 2.0f;

        overlay.drawRect(margin, y, width, panelHeight, glm::vec4(0.03f, 0.05f, 0.07f, 0.82f));
        overlay.drawBorder(margin, y, width, panelHeight, 1.0f, glm::vec4(0.35f, 0.62f, 0.85f, 0.9f));

        const float lineHeight = overlay.lineHeight(0.62f);
        float cursorY = y + 8.0f;
        const int visibleLines = static_cast<int>((panelHeight - 34.0f) / lineHeight);
        const int firstLine = std::max(0, static_cast<int>(m_lines.size()) - visibleLines);
        for (size_t i = static_cast<size_t>(firstLine); i < m_lines.size(); ++i) {
            overlay.drawText(margin + 8.0f, cursorY, glm::vec4(0.82f, 0.88f, 0.92f, 1.0f),
                             m_lines[i], 0.62f);
            cursorY += lineHeight;
        }

        const float inputY = y + panelHeight - 26.0f;
        overlay.drawText(margin + 8.0f, inputY, glm::vec4(0.55f, 0.95f, 0.65f, 1.0f),
                         "> " + m_input + "_", 0.68f);
    }

private:
    void submit() {
        const std::string command = m_input;
        m_input.clear();
        if (command.empty()) return;
        addLine("> " + command);
        std::string name = command;
        std::string arguments;
        const size_t space = command.find(' ');
        if (space != std::string::npos) {
            name = command.substr(0, space);
            arguments = command.substr(space + 1);
        }
        if (m_handler) {
            std::string output;
            if (!m_handler(name, arguments, &output) && !output.empty()) {
                addLine(output);
            }
        }
    }

    static constexpr size_t kMaxLines = 200;
    std::vector<std::string> m_lines;
    std::string m_input;
    bool m_open = false;
    CommandHandler m_handler;
};

} // namespace sf
