#pragma once

#include <string>

#include <glm/glm.hpp>

#include "Renderer/DebugOverlay.h"

namespace sf {

/// How a row or card is being shown right now.
enum class UiState { Normal, Hovered, Selected, Disabled };

/// One visual language for every screen: the palette, the spacing scale and the
/// handful of shapes the menus are built from. Everything is sized from the
/// screen height so the same layout holds at 720p and above, and nothing here
/// costs more than a rectangle or a run of text.
struct UiTheme {
    float scale = 1.0f;
    float unit = 8.0f;

    glm::vec4 panel{0.055f, 0.065f, 0.085f, 0.94f};
    glm::vec4 panelBand{0.095f, 0.115f, 0.150f, 0.96f};
    glm::vec4 panelDeep{0.035f, 0.042f, 0.055f, 0.96f};
    glm::vec4 border{0.20f, 0.24f, 0.30f, 1.0f};
    glm::vec4 accent{0.98f, 0.72f, 0.32f, 1.0f};
    glm::vec4 accentSoft{0.98f, 0.72f, 0.32f, 0.16f};
    glm::vec4 accentFaint{0.98f, 0.72f, 0.32f, 0.07f};
    glm::vec4 text{0.91f, 0.94f, 0.97f, 1.0f};
    glm::vec4 textDim{0.58f, 0.65f, 0.73f, 1.0f};
    glm::vec4 textFaint{0.40f, 0.45f, 0.52f, 1.0f};
    glm::vec4 good{0.52f, 0.86f, 0.58f, 1.0f};
    glm::vec4 bad{0.95f, 0.44f, 0.40f, 1.0f};

    static UiTheme fromHeight(int screenHeight);
    float px(float at720) const { return at720 * scale; }
};

/// Text helpers. Titles and section labels are uppercase with a rule under them,
/// so every screen is read the same way.
void uiTitle(DebugOverlay& overlay, const UiTheme& theme, float x, float y,
             const std::string& text, const std::string& subtitle);
void uiSectionLabel(DebugOverlay& overlay, const UiTheme& theme, float x, float y, float width,
                    const std::string& text);
void uiText(DebugOverlay& overlay, const UiTheme& theme, float x, float y,
            const glm::vec4& colour, const std::string& text, float at720);

/// A framed panel. bandHeight above zero draws a header band of that height.
void uiPanel(DebugOverlay& overlay, const UiTheme& theme, float x, float y, float width, float height,
             float bandHeight = 0.0f);

/// A selectable row: label on the left, value on the right, accent bar when it
/// holds the selection. Returns its height so callers can stack them.
float uiRow(DebugOverlay& overlay, const UiTheme& theme, float x, float y, float width,
            const std::string& label, const std::string& value, UiState state,
            float rowHeight = 0.0f);

/// A small boxed label, for key names and item states.
void uiChip(DebugOverlay& overlay, const UiTheme& theme, float x, float y,
            const std::string& text, const glm::vec4& colour, bool filled);
float uiChipWidth(DebugOverlay& overlay, const UiTheme& theme, const std::string& text);

/// A short key/value line for the side panels.
void uiStatLine(DebugOverlay& overlay, const UiTheme& theme, float x, float y, float width,
                const std::string& label, const std::string& value);

} // namespace sf
