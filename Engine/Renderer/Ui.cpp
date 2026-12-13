#include "Renderer/Ui.h"

#include <algorithm>
#include <cmath>

namespace sf {

UiTheme UiTheme::fromHeight(int screenHeight) {
    UiTheme theme;
    const float height = static_cast<float>(std::max(screenHeight, 1));
    // 720p is the reference the layout numbers are written at.
    theme.scale = std::clamp(height / 720.0f, 0.62f, 2.2f);
    theme.unit = 8.0f * theme.scale;
    return theme;
}

void uiTitle(DebugOverlay& overlay, const UiTheme& theme, float x, float y,
             const std::string& text, const std::string& subtitle) {
    overlay.drawTextShadowed(x, y, theme.text, text, theme.px(1.75f));
    const float ruleY = y + overlay.lineHeight(theme.px(1.75f)) + theme.px(6.0f);
    overlay.drawRect(x, ruleY, theme.px(56.0f), theme.px(3.0f), theme.accent);
    if (!subtitle.empty()) {
        overlay.drawTextShadowed(x, ruleY + theme.px(9.0f), theme.accent, subtitle, theme.px(0.75f));
    }
}

void uiSectionLabel(DebugOverlay& overlay, const UiTheme& theme, float x, float y, float width,
                    const std::string& text) {
    overlay.drawTextShadowed(x, y, theme.textDim, text, theme.px(0.75f));
    overlay.drawRect(x, y + theme.px(15.0f), width, theme.px(1.0f),
                     glm::vec4(theme.border.r, theme.border.g, theme.border.b, 0.7f));
}

void uiText(DebugOverlay& overlay, const UiTheme& theme, float x, float y, const glm::vec4& colour,
            const std::string& text, float at720) {
    overlay.drawTextShadowed(x, y, colour, text, theme.px(at720));
}

void uiPanel(DebugOverlay& overlay, const UiTheme& theme, float x, float y, float width, float height,
             float bandHeight) {
    overlay.drawRect(x, y, width, height, theme.panel);
    overlay.drawBorder(x, y, width, height, theme.px(1.0f), theme.border);
    if (bandHeight > 0.0f) {
        overlay.drawRect(x + theme.px(1.0f), y + theme.px(1.0f), width - theme.px(2.0f),
                         bandHeight, theme.panelBand);
        overlay.drawRect(x + theme.px(1.0f), y + bandHeight, width - theme.px(2.0f),
                         theme.px(1.0f), theme.border);
    }
}

float uiRow(DebugOverlay& overlay, const UiTheme& theme, float x, float y, float width,
            const std::string& label, const std::string& value, UiState state, float rowHeight) {
    // A list longer than the screen has to fit on it, so the height is the
    // caller's when it says so. A row that cannot be seen is a control the player
    // cannot use.
    const float height = rowHeight > 0.0f ? rowHeight : theme.px(44.0f);
    const float textY = y + (height - theme.px(18.0f)) * 0.5f;
    const float barWidth = theme.px(3.0f);
    const bool active = state == UiState::Selected || state == UiState::Hovered;

    if (active) {
        overlay.drawRect(x, y, width, height,
                         state == UiState::Selected ? theme.accentSoft : theme.accentFaint);
    }
    if (state == UiState::Selected) {
        overlay.drawRect(x, y, barWidth, height, theme.accent);
    }
    if (state == UiState::Hovered) {
        overlay.drawRect(x, y, barWidth, height, glm::vec4(theme.accent.r, theme.accent.g,
                                                          theme.accent.b, 0.45f));
    }

    const glm::vec4 labelColour = state == UiState::Disabled ? theme.textFaint
                                  : active                    ? theme.text
                                                              : glm::vec4(theme.text.r, theme.text.g,
                                                                          theme.text.b, 0.86f);
    overlay.drawTextShadowed(x + theme.px(16.0f), textY, labelColour, label, theme.px(1.0f));
    if (!value.empty()) {
        const glm::vec4 valueColour = state == UiState::Disabled ? theme.textFaint
                                       : active                    ? theme.accent
                                                                   : theme.textDim;
        const float valueWidth = overlay.measureTextWidth(value, theme.px(0.75f));
        overlay.drawTextShadowed(x + width - valueWidth - theme.px(16.0f), y + theme.px(14.0f),
                                 valueColour, value, theme.px(0.75f));
    }
    return height;
}

void uiChip(DebugOverlay& overlay, const UiTheme& theme, float x, float y, const std::string& text,
            const glm::vec4& colour, bool filled) {
    const float padding = theme.px(7.0f);
    const float textScale = theme.px(0.75f);
    const float ink = overlay.inkHeight(textScale);
    const float height = ink + theme.px(9.0f);
    const float width = uiChipWidth(overlay, theme, text);
    if (filled) {
        overlay.drawRect(x, y, width, height, glm::vec4(colour.r, colour.g, colour.b, 0.20f));
    }
    overlay.drawBorder(x, y, width, height, theme.px(1.0f),
                       glm::vec4(colour.r, colour.g, colour.b, filled ? 0.85f : 0.55f));
    // Centre the ink, not the cell: the cell carries empty rows above the caps
    // and below the descenders, and centring on it drops the text through the
    // bottom border.
    overlay.drawTextShadowed(x + padding, y + (height - ink) * 0.5f - overlay.inkTop(textScale),
                             colour, text, textScale);
}

float uiChipWidth(DebugOverlay& overlay, const UiTheme& theme, const std::string& text) {
    return overlay.measureTextWidth(text, theme.px(0.75f)) + theme.px(14.0f);
}

void uiStatLine(DebugOverlay& overlay, const UiTheme& theme, float x, float y, float width,
                const std::string& label, const std::string& value) {
    overlay.drawTextShadowed(x, y, theme.textDim, label, theme.px(0.75f));
    const float valueWidth = overlay.measureTextWidth(value, theme.px(0.75f));
    overlay.drawTextShadowed(x + width - valueWidth, y, theme.text, value, theme.px(0.75f));
}

} // namespace sf
