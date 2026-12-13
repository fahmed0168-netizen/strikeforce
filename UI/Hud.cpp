#include "Game/GameApp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <limits>
#include <thread>

#include <glad/gl.h>
#include <glm/gtc/matrix_transform.hpp>

#include "Core/FileSystem.h"
#include "Core/Version.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "Game/GameConstants.h"
#include "Game/MapBuilder.h"
#include "Game/ImportedWeapon.h"
#include "Game/BotLoadout.h"
#include "Game/BombPlan.h"
#include "Graphics/Texture.h"

namespace sf {

// The menus and the heads-up display: what the player reads and clicks, kept
// away from the simulation and the round loop.

void GameApp::drawBuyMenu() {
    const int width = m_renderer.viewportWidth();
    const int height = m_renderer.viewportHeight();
    if (width <= 0 || height <= 0) return;

    const UiTheme theme = UiTheme::fromHeight(height);
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);
    const std::size_t count = m_buyMenu.itemCount();
    if (count == 0) return;

    const int columns = 4;
    const int rows = static_cast<int>((count + columns - 1) / columns);
    const float bandHeight = theme.px(38.0f);
    const float cardGap = theme.px(10.0f);
    const float panelWidth = std::min(theme.px(900.0f), w - theme.px(64.0f));
    const float innerWidth = panelWidth - theme.px(36.0f);
    const float cardWidth = (innerWidth - cardGap * static_cast<float>(columns - 1)) /
                            static_cast<float>(columns);
    const float cardHeight = theme.px(96.0f);
    const float footerHeight = theme.px(46.0f);
    const float panelHeight = bandHeight + theme.px(16.0f) +
                              static_cast<float>(rows) * cardHeight +
                              static_cast<float>(rows - 1) * cardGap + footerHeight;
    const float x = (w - panelWidth) * 0.5f;
    const float y = (h - panelHeight) * 0.5f - theme.px(16.0f);

    uiPanel(m_overlay, theme, x, y, panelWidth, panelHeight, bandHeight);

    uiText(m_overlay, theme, x + theme.px(18.0f), y + theme.px(9.0f), theme.accent, "BUY", 0.86f);
    const float clock = std::max(0.0f, m_round.timeRemaining());
    char buffer[96];
    std::snprintf(buffer, sizeof(buffer), "BUY PHASE CLOSES IN %d:%02d", static_cast<int>(clock) / 60,
                  static_cast<int>(clock) % 60);
    uiText(m_overlay, theme, x + theme.px(80.0f), y + theme.px(11.0f), theme.textDim, buffer, 0.66f);

    std::snprintf(buffer, sizeof(buffer), "WALLET  $%d", m_playerMoney);
    const float walletWidth = m_overlay.measureTextWidth(buffer, theme.px(0.75f));
    uiText(m_overlay, theme, x + panelWidth - walletWidth - theme.px(18.0f), y + theme.px(11.0f),
           theme.good, buffer, 0.75f);

    m_buyHits.clear();
    const float gridTop = y + bandHeight + theme.px(16.0f);
    for (std::size_t i = 0; i < count; ++i) {
        const BuyItem& item = m_buyMenu.item(i);
        const int column = static_cast<int>(i) % columns;
        const int row = static_cast<int>(i) / columns;
        // A short last row centres under the full rows instead of hanging left.
        const int lastRowCount = static_cast<int>(count) % columns;
        const int itemsInRow = (row == rows - 1 && lastRowCount != 0) ? lastRowCount : columns;
        const float rowInset = static_cast<float>(columns - itemsInRow) * (cardWidth + cardGap) * 0.5f;
        const float cardX = x + theme.px(18.0f) + rowInset +
                            static_cast<float>(column) * (cardWidth + cardGap);
        const float cardY = gridTop + static_cast<float>(row) * (cardHeight + cardGap);
        m_buyHits.push_back({cardX, cardY, cardWidth, cardHeight, static_cast<int>(i)});

        const bool selected = static_cast<int>(i) == m_buyIndex;
        const bool affordable = m_playerMoney >= item.price;
        // Already his: the equipped weapon, or kevlar he is wearing. Neither
        // row may talk about money, and buying it again must not spend any.
        int carriedGrenades = 0;
        int maxGrenades = 0;
        if (item.isGrenade) {
            carriedGrenades = item.grenadeKind == GrenadeKind::Smoke ? m_smokeGrenades
                                                                     : m_flashGrenades;
            maxGrenades = item.grenadeKind == GrenadeKind::Smoke ? BuyMenu::kMaxSmoke
                                                                 : BuyMenu::kMaxFlash;
        }
        const bool owned = item.isGrenade
                               ? carriedGrenades >= maxGrenades
                               : (item.isArmour ? m_playerArmour > 0.0f
                                                : item.id == m_arsenal.current().id);

        m_overlay.drawRect(cardX, cardY, cardWidth, cardHeight,
                           selected ? glm::vec4(0.10f, 0.12f, 0.15f, 0.98f) : theme.panelDeep);
        m_overlay.drawBorder(cardX, cardY, cardWidth, cardHeight, theme.px(1.0f),
                             selected ? theme.accent
                                      : glm::vec4(theme.border.r, theme.border.g, theme.border.b,
                                                  affordable ? 0.95f : 0.45f));
        if (selected) {
            m_overlay.drawRect(cardX, cardY, cardWidth, theme.px(3.0f), theme.accent);
        }

        char slot[24];
        std::snprintf(slot, sizeof(slot), "%zu", i + 1);
        uiChip(m_overlay, theme, cardX + theme.px(10.0f), cardY + theme.px(10.0f), slot,
               selected ? theme.accent : theme.textDim, true);

        std::string name = item.label;
        for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const glm::vec4 nameColour = affordable ? theme.text : theme.textFaint;
        m_overlay.drawTextShadowed(cardX + theme.px(10.0f), cardY + theme.px(44.0f), nameColour,
                                   name, theme.px(0.75f));

        // An owned row never talks about money: red already means "cannot afford",
        // so a price next to IN HAND would say the opposite of what it means.
        if (!owned) {
            std::snprintf(buffer, sizeof(buffer), "$%d", item.price);
            m_overlay.drawTextShadowed(cardX + theme.px(10.0f), cardY + theme.px(68.0f),
                                       affordable ? theme.good : theme.bad, buffer,
                                       theme.px(0.75f));
        }

        // The state sits on the price row, where the eye already is.
        std::string state;
        glm::vec4 stateColour = theme.textFaint;
        if (item.isGrenade) {
            char carried[16];
            std::snprintf(carried, sizeof(carried), "%d / %d", carriedGrenades, maxGrenades);
            state = owned ? "FULL" : carried;
            stateColour = owned ? theme.good : theme.textDim;
        } else if (owned) {
            state = item.isArmour ? "WORN" : "IN HAND";
            stateColour = theme.good;
        } else if (!affordable) {
            char need[32];
            std::snprintf(need, sizeof(need), "NEED $%d", item.price - m_playerMoney);
            state = need;
            stateColour = theme.bad;
        } else {
            state = item.isArmour ? "ARMOUR" : "WEAPON";
        }
        const float stateWidth = m_overlay.measureTextWidth(state, theme.px(0.75f));
        m_overlay.drawTextShadowed(cardX + cardWidth - stateWidth - theme.px(12.0f),
                                   cardY + theme.px(70.0f), stateColour, state, theme.px(0.75f));
    }

    const float footerY = y + panelHeight - footerHeight + theme.px(6.0f);
    m_overlay.drawRect(x + theme.px(1.0f), footerY - theme.px(4.0f), panelWidth - theme.px(2.0f),
                       theme.px(1.0f), theme.border);
    if (m_buyIndex >= 0 && static_cast<std::size_t>(m_buyIndex) < count) {
        const BuyItem& item = m_buyMenu.item(m_buyIndex);
        std::string name = item.label;
        for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        int carriedGrenades = 0;
        int maxGrenades = 0;
        if (item.isGrenade) {
            carriedGrenades = item.grenadeKind == GrenadeKind::Smoke ? m_smokeGrenades
                                                                     : m_flashGrenades;
            maxGrenades = item.grenadeKind == GrenadeKind::Smoke ? BuyMenu::kMaxSmoke
                                                                 : BuyMenu::kMaxFlash;
        }
        const bool full = item.isGrenade && carriedGrenades >= maxGrenades;
        const bool owned = item.isGrenade
                               ? full
                               : (item.isArmour ? m_playerArmour > 0.0f
                                                : item.id == m_arsenal.current().id);
        std::snprintf(buffer, sizeof(buffer), "%s   %s", name.c_str(),
                      item.isGrenade
                          ? (full ? "FULL"
                                  : (m_playerMoney >= item.price ? "ENTER OR CLICK TO BUY"
                                                                 : "NOT ENOUGH MONEY"))
                          : (owned ? "ALREADY EQUIPPED"
                                   : (m_playerMoney >= item.price ? "ENTER OR CLICK TO BUY"
                                                                  : "NOT ENOUGH MONEY")));
        uiText(m_overlay, theme, x + theme.px(18.0f), footerY + theme.px(6.0f),
               owned ? theme.good : (m_playerMoney >= item.price ? theme.text : theme.textDim),
               buffer, 0.70f);
    }
    const char* hint = "1-9 BUY    B CLOSE";
    const float hintWidth = m_overlay.measureTextWidth(hint, theme.px(0.75f));
    uiText(m_overlay, theme, x + panelWidth - hintWidth - theme.px(18.0f), footerY + theme.px(8.0f),
           theme.textFaint, hint, 0.60f);
}

void GameApp::buildOverlay() {
    m_overlay.beginFrame();
    const int width = m_renderer.viewportWidth();
    const int height = m_renderer.viewportHeight();
    if (width <= 0 || height <= 0) return;

    if (!m_walkWaypoints.empty()) {
        if (m_walkRouteName == "tour") {
            m_overlay.drawRect(14, 14, 185, 29, glm::vec4(0.04f, 0.06f, 0.08f, 0.88f));
            m_overlay.drawTextShadowed(24, 19, glm::vec4(0.97f, 0.95f, 0.86f, 1.0f), m_tourArea, 0.9f);
        }
        return;
    }
    if (menuIsOpen()) {
        drawMenu();
        return;   // drawFrame renders the batch
    }

    const float centerX = static_cast<float>(width) * 0.5f;
    const float centerY = static_cast<float>(height) * 0.5f;
    const glm::vec4 crosshairColor(0.90f, 0.95f, 0.98f, 0.85f);
    // The gap grows with the weapon's cone so the crosshair reads the spread.
    const glm::vec3 playerVelocity = m_player.velocity();
    const float speed = std::sqrt(playerVelocity.x * playerVelocity.x +
                                  playerVelocity.z * playerVelocity.z);
    const float speedFraction = std::clamp(speed / 7.6f, 0.0f, 1.0f);
    const float cone = kCombatEnabled ? m_arsenal.current().spreadDegrees +
                                            m_arsenal.current().moveSpreadDegrees * speedFraction
                                      : 0.0f;
    const float gap = 4.0f + cone * 2.4f;
    const float arm = 6.0f;
    m_overlay.drawRect(centerX - gap - arm, centerY - 0.5f, arm, 1.0f, crosshairColor);
    m_overlay.drawRect(centerX + gap, centerY - 0.5f, arm, 1.0f, crosshairColor);
    m_overlay.drawRect(centerX - 0.5f, centerY - gap - arm, 1.0f, arm, crosshairColor);
    m_overlay.drawRect(centerX - 0.5f, centerY + gap, 1.0f, arm, crosshairColor);

    // Hit marker.
    if (kCombatEnabled && m_combat.hitMarkerTimer() > 0.0f) {
        const glm::vec4 marker = m_combat.lastHitWasHeadshot() ? glm::vec4(1.0f, 0.35f, 0.25f, 0.95f)
                                                               : glm::vec4(1.0f, 0.95f, 0.85f, 0.9f);
        const float inner = 5.0f;
        const float outer = 12.0f;
        m_overlay.drawRect(centerX + inner, centerY + inner, outer - inner, 1.5f, marker);
        m_overlay.drawRect(centerX + inner, centerY + inner, 1.5f, outer - inner, marker);
        m_overlay.drawRect(centerX - outer, centerY + inner, outer - inner, 1.5f, marker);
        m_overlay.drawRect(centerX - outer, centerY + inner, 1.5f, outer - inner, marker);
        m_overlay.drawRect(centerX + inner, centerY - outer, outer - inner, 1.5f, marker);
        m_overlay.drawRect(centerX + outer - 1.5f, centerY - outer, 1.5f, outer - inner, marker);
        m_overlay.drawRect(centerX - outer, centerY - outer, outer - inner, 1.5f, marker);
        m_overlay.drawRect(centerX - outer, centerY - outer, 1.5f, outer - inner, marker);
    }

    // Round banner: phase, clock, score and bomb state, always visible.
    {
        char banner[160];
        const float phaseTimer = m_round.timeRemaining();
        if (m_round.deathmatch()) {
            // Deathmatch has no bomb and no team score: the clock, your kills and
            // the leader's are the whole scoreboard.
            const int minutes = static_cast<int>(m_round.matchTimeRemaining()) / 60;
            const int seconds = static_cast<int>(m_round.matchTimeRemaining()) % 60;
            std::snprintf(banner, sizeof(banner), "%s  %d:%02d   YOU %d   LEADER %d",
                          gameModeName(GameMode::Deathmatch), minutes, seconds,
                          m_round.kills(0), m_round.leaderKills());
        } else
        if (m_round.phase() == RoundPhase::Live && m_round.bomb() == BombState::Planted) {
            std::snprintf(banner, sizeof(banner), "%s  bomb %.0f s", "BOMB PLANTED",
                          m_round.bombTimeRemaining());
        } else {
            const int minutes = static_cast<int>(phaseTimer) / 60;
            const int seconds = static_cast<int>(phaseTimer) % 60;
            std::snprintf(banner, sizeof(banner), "%s  %d:%02d", roundPhaseName(m_round.phase()),
                          minutes, seconds);
        }
        const float bannerScale = 1.0f;
        const float bannerWidth = m_overlay.measureTextWidth(banner, bannerScale);
        m_overlay.drawTextShadowed(centerX - bannerWidth * 0.5f, 10.0f,
                                   glm::vec4(1.0f, 0.92f, 0.72f, 1.0f), banner, bannerScale);

        char score[64];
        std::snprintf(score, sizeof(score), "%d  -  %d", m_round.playerScore(),
                      m_round.opponentScore());
        const float scoreScale = 1.4f;
        const float scoreWidth = m_overlay.measureTextWidth(score, scoreScale);
        m_overlay.drawTextShadowed(centerX - scoreWidth * 0.5f, 34.0f,
                                   glm::vec4(0.95f, 0.97f, 1.0f, 1.0f), score, scoreScale);

        // Top right, clear of the score, the timer and the debug overlay. A
        // deathmatch has no sides, so it has no side to name.
        const char* role = m_round.deathmatch() ? nullptr
                            : playerRole() == RoundManager::kAttackingTeam
                                  ? (m_bombCarrier == -1 ? "ATTACKERS | CARRYING THE BOMB"
                                                         : "ATTACKERS")
                                  : "DEFENDERS";
        if (role) {
            const float roleScale = 0.72f;
            const float roleWidth = m_overlay.measureTextWidth(role, roleScale);
            m_overlay.drawTextShadowed(static_cast<float>(width) - roleWidth - 12.0f, 10.0f,
                                       glm::vec4(0.80f, 0.86f, 0.92f, 1.0f), role, roleScale);
        }
        // Plant and defuse prompts, with the progress bar for the hold.
        const bool holdingUse = m_window.input().keyDown(Key::E);
        const char* prompt = nullptr;
        float progress = 0.0f;
        if (m_round.phase() == RoundPhase::Live) {
            if (m_bombCarrier == -1 && m_round.bomb() == BombState::Carried && playerAtBombSite()) {
                prompt = holdingUse ? "PLANTING THE BOMB" : "HOLD  E  TO PLANT THE BOMB";
                progress = m_round.plantProgress();
            } else if (m_round.bomb() == BombState::Dropped && canUseBomb()) {
                prompt = "E  PICK UP THE BOMB";
            } else if (m_round.bomb() == BombState::Planted && canUseBomb()) {
                prompt = holdingUse ? "DEFUSING" : "HOLD  E  TO DEFUSE";
                progress = m_round.defuseProgress();
            }
        }
        if (prompt) {
            const float promptScale = 0.9f;
            const float promptWidth = m_overlay.measureTextWidth(prompt, promptScale);
            m_overlay.drawTextShadowed(centerX - promptWidth * 0.5f, centerY + 70.0f,
                                       glm::vec4(1.0f, 0.85f, 0.45f, 1.0f), prompt, promptScale);
            if (progress > 0.0f) {
                const float barWidth = 220.0f;
                m_overlay.drawRect(centerX - barWidth * 0.5f, centerY + 96.0f, barWidth, 8.0f,
                                   glm::vec4(0.12f, 0.13f, 0.15f, 0.9f));
                m_overlay.drawRect(centerX - barWidth * 0.5f, centerY + 96.0f, barWidth * progress,
                                   8.0f, glm::vec4(1.0f, 0.72f, 0.30f, 0.95f));
            }
        }
    }

    // Wallet, armour and the buy menu itself.
    {
        char wallet[96];
        std::snprintf(wallet, sizeof(wallet), "$%d%s", m_playerMoney,
                      m_playerArmour > 0.0f ? "   kevlar" : "");
        m_overlay.drawTextShadowed(20.0f, static_cast<float>(height) - 150.0f,
                                   glm::vec4(0.65f, 0.95f, 0.72f, 1.0f), wallet, 0.85f);
        if (m_round.phase() == RoundPhase::Buy && !m_buyMenuOpen) {
            m_overlay.drawTextShadowed(20.0f, static_cast<float>(height) - 126.0f,
                                       glm::vec4(0.75f, 0.80f, 0.86f, 1.0f),
                                       "press  B  to buy", 0.72f);
        }
    }
    if (m_buyMenuOpen) drawBuyMenu();

    // What is on the floor at his feet: named, with the key that takes it.
    if (!m_buyMenuOpen && m_screen == Screen::Playing) {
        const GroundWeapon* reachable = weaponInReach();
        if (reachable != nullptr) {
            std::string name = reachable->id;
            for (const WeaponDefinition& definition : m_weaponDatabase.all()) {
                if (definition.id == reachable->id) name = definition.displayName;
            }
            for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            char prompt[96];
            std::snprintf(prompt, sizeof(prompt), "E   PICK UP   %s", name.c_str());
            const float promptWidth = m_overlay.measureTextWidth(prompt, 0.78f);
            const float promptY = static_cast<float>(height) * 0.5f + 34.0f;
            m_overlay.drawTextShadowed((static_cast<float>(width) - promptWidth) * 0.5f, promptY,
                                       glm::vec4(1.0f, 0.94f, 0.78f, 1.0f), prompt, 0.78f);
        }
    }

    // The real HUD, always on: ammo, kill feed and health.
    {
        char ammo[64];
        std::snprintf(ammo, sizeof(ammo), "%d", m_arsenal.magazineAmmo());
        const float ammoScale = 1.5f;
        const float ammoWidth = m_overlay.measureTextWidth(ammo, ammoScale);
        m_overlay.drawTextShadowed(static_cast<float>(width) - ammoWidth - 24.0f,
                                   static_cast<float>(height) - 96.0f,
                                   glm::vec4(1.0f, 0.95f, 0.88f, 1.0f), ammo, ammoScale);
        char reserve[64];
        std::snprintf(reserve, sizeof(reserve), "/ %d", m_arsenal.reserveAmmo());
        m_overlay.drawTextShadowed(static_cast<float>(width) - ammoWidth - 20.0f,
                                   static_cast<float>(height) - 62.0f,
                                   glm::vec4(0.78f, 0.80f, 0.84f, 1.0f), reserve, 0.62f);
        // What is left in the kit, on the same side as the ammo so the eye finds
        // it without hunting.
        char grenades[64];
        std::snprintf(grenades, sizeof(grenades), "SMOKE %d    FLASH %d", m_smokeGrenades,
                      m_flashGrenades);
        const float grenadeWidth = m_overlay.measureTextWidth(grenades, 0.62f);
        m_overlay.drawTextShadowed(static_cast<float>(width) - grenadeWidth - 24.0f,
                                   static_cast<float>(height) - 126.0f,
                                   m_smokeGrenades > 0 || m_flashGrenades > 0
                                       ? glm::vec4(0.80f, 0.84f, 0.88f, 1.0f)
                                       : glm::vec4(0.62f, 0.66f, 0.70f, 1.0f),
                                   grenades, 0.62f);
        if (m_arsenal.reloading()) {
            const float barWidth = 120.0f;
            m_overlay.drawRect(static_cast<float>(width) - barWidth - 24.0f,
                               static_cast<float>(height) - 42.0f, barWidth, 6.0f,
                               glm::vec4(0.12f, 0.13f, 0.15f, 0.9f));
            m_overlay.drawRect(static_cast<float>(width) - barWidth - 24.0f,
                               static_cast<float>(height) - 42.0f,
                               barWidth * m_arsenal.reloadProgress(), 6.0f,
                               glm::vec4(1.0f, 0.72f, 0.30f, 0.95f));
        }
    }
    {
        // Kill feed, top right, under the role line.
        float feedY = 32.0f;
        const std::vector<std::string>& feed = m_combat.killFeed();
        for (auto it = feed.rbegin(); it != feed.rend(); ++it) {
            const float textWidth = m_overlay.measureTextWidth(*it, 0.62f);
            m_overlay.drawTextShadowed(static_cast<float>(width) - textWidth - 16.0f, feedY,
                                       glm::vec4(1.0f, 0.72f, 0.45f, 1.0f), *it, 0.62f);
            feedY += 18.0f;
        }
    }
    {
        // Health, above the wallet on the left edge.
        char health[64];
        std::snprintf(health, sizeof(health), "HP %.0f", m_playerHealth);
        const glm::vec4 healthColour = m_playerAlive ? glm::vec4(0.92f, 0.96f, 1.0f, 1.0f)
                                                     : glm::vec4(1.0f, 0.45f, 0.40f, 1.0f);
        m_overlay.drawTextShadowed(20.0f, static_cast<float>(height) - 84.0f, healthColour,
                                   m_playerAlive ? health : "DOWN", 0.92f);
        const float barWidth = 130.0f;
        const float barY = static_cast<float>(height) - 62.0f;
        m_overlay.drawRect(20.0f, barY, barWidth, 8.0f, glm::vec4(0.10f, 0.11f, 0.13f, 0.85f));
        m_overlay.drawRect(20.0f, barY, barWidth * std::clamp(m_playerHealth / 100.0f, 0.0f, 1.0f),
                           8.0f, glm::vec4(0.42f, 0.86f, 0.50f, 0.95f));
        if (m_playerArmour > 0.0f) {
            m_overlay.drawRect(20.0f, barY - 6.0f,
                               barWidth * std::clamp(m_playerArmour / 100.0f, 0.0f, 1.0f), 4.0f,
                               glm::vec4(0.45f, 0.68f, 1.0f, 0.95f));
        }
    }

    if (m_flashBlind > 0.0f && m_flashPeak > 0.0f) {
        // A flash whites the view out hard and then lets it back slowly, which
        // is what makes it a blind and not a tint.
        const float strength = std::clamp(m_flashBlind / m_flashPeak, 0.0f, 1.0f);
        // At the peak the view is white, not tinted: a flash you can still read
        // the enemy through is a squint, not a blind. The world only ghosts back
        // in once the burn has dropped below three quarters.
        const float wash = strength > 0.75f ? 1.0f : (strength / 0.75f) * (strength / 0.75f);
        // Effects quality LOW drops the full-screen wash: a blind still works
        // through the bots' own sight and the sound, and a full-screen overlay is
        // the most expensive thing the HUD does on a card with no fill rate.
        if (m_graphics.effectsQuality > 0) {
            m_overlay.drawRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
                               glm::vec4(1.0f, 0.99f, 0.96f, wash));
        }
    }

    // The split is published after everything that draws has drawn, so the
    // numbers the overlay prints belong to the frame it is printed on.
    m_stats.setDrawBreakdown(m_stats.worldDraws(), m_stats.characterDraws(), m_viewModelDraws,
                             m_smokeDrawsThisFrame);

    if (!m_showDebugOverlay) {
        m_console.draw(m_overlay, width, height);
        return;
    }

    const glm::vec4 titleColor(0.98f, 0.72f, 0.32f, 1.0f);
    const glm::vec4 textColor(0.86f, 0.90f, 0.94f, 1.0f);
    const glm::vec4 dimColor(0.68f, 0.74f, 0.80f, 1.0f);
    const float scale = 0.72f;
    const float lineHeight = m_overlay.lineHeight(scale) + 2.0f;
    float y = 10.0f;
    const float x = 12.0f;

    m_overlay.drawTextShadowed(x, y, titleColor, kVersionLabel, scale + 0.28f);
    y += lineHeight + 4.0f;

    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "FPS %.0f   frame %.2f ms   cpu %.2f ms",
                  m_stats.framesPerSecond(), m_stats.frameMilliseconds(), m_stats.cpuMilliseconds());
    m_overlay.drawTextShadowed(x, y, textColor, buffer, scale);
    y += lineHeight;

    std::snprintf(buffer, sizeof(buffer),
                  "draws %d (world %d, chars %d, view %d, smoke %d)   tris %d   culled %d   "
                  "shadow draws %d culled %d",
                  m_stats.drawCalls(), m_stats.worldDraws(), m_stats.characterDraws(),
                  m_stats.viewModelDraws(), m_stats.smokeDraws(), m_stats.triangles(),
                  m_stats.entitiesCulled(), m_stats.shadowDrawCalls(), m_stats.shadowCulled());
    m_overlay.drawTextShadowed(x, y, textColor, buffer, scale);
    y += lineHeight;

    std::snprintf(buffer, sizeof(buffer), "preset %s   %dx%d   vsync %s",
                  m_renderer.preset().name.c_str(), width, height,
                  m_window.vsyncEnabled() ? "on" : "off");
    m_overlay.drawTextShadowed(x, y, textColor, buffer, scale);
    y += lineHeight;

    const glm::vec3 feet = m_player.feetPosition();
    const glm::vec3 velocity = m_player.velocity();
    std::snprintf(buffer, sizeof(buffer), "state %s   grounded %s   crouched %s   speed %.1f m/s",
                  playerStateName(m_player.state()), m_player.grounded() ? "yes" : "no",
                  m_player.crouched() ? "yes" : "no",
                  std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z));
    m_overlay.drawTextShadowed(x, y, titleColor, buffer, scale);
    y += lineHeight;

    std::snprintf(buffer, sizeof(buffer), "feet %.2f %.2f %.2f   vy %.2f   yaw %.0f   pitch %.0f",
                  feet.x, feet.y, feet.z, velocity.y, m_player.yaw(), m_player.pitch());
    m_overlay.drawTextShadowed(x, y, dimColor, buffer, scale);
    y += lineHeight;

    std::snprintf(buffer, sizeof(buffer), "collision boxes %zu   deepest penetration %.4f m",
                  m_world.boxCount(), m_world.deepestPenetration(feet, m_player.capsule()));
    m_overlay.drawTextShadowed(x, y, dimColor, buffer, scale);
    y += lineHeight;

    if (!kCombatEnabled) {
        m_console.draw(m_overlay, width, height);
        return;
    }

    const WeaponDefinition& weapon = m_arsenal.current();
    if (m_arsenal.reloading()) {
        std::snprintf(buffer, sizeof(buffer), "%s   RELOADING %.0f%%", weapon.displayName.c_str(),
                      m_arsenal.reloadProgress() * 100.0f);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%s   %d / %d   %s", weapon.displayName.c_str(),
                      m_arsenal.magazineAmmo(), m_arsenal.reserveAmmo(),
                      fireModeName(weapon.fireMode));
    }
    m_overlay.drawTextShadowed(x, y, glm::vec4(1.0f, 0.86f, 0.45f, 1.0f), buffer, scale);
    y += lineHeight;

    std::snprintf(buffer, sizeof(buffer),
                  "shots %d   hits %d   headshots %d   kills %d   damage %.0f   targets alive %d",
                  m_combat.shotsFired(), m_combat.hits(), m_combat.headshots(), m_combat.kills(),
                  m_combat.totalDamage(), m_combat.aliveTargetCount());
    m_overlay.drawTextShadowed(x, y, dimColor, buffer, scale);
    y += lineHeight;

    int botsAlive = 0;
    for (const Bot& bot : m_bots) {
        if (bot.alive()) ++botsAlive;
    }
    std::snprintf(buffer, sizeof(buffer),
                  "health %.0f %s   bots alive %d   bot kills %d   ai %.2f ms/frame (%.3f ms per bot)",
                  m_playerHealth, m_playerAlive ? "" : "(down)", botsAlive, m_botKills,
                  m_botUpdateMs, m_botUpdateMsPerBot);
    m_overlay.drawTextShadowed(x, y, dimColor, buffer, scale);
    y += lineHeight;
    for (size_t i = 0; i < m_bots.size() && i < 3; ++i) {
        std::snprintf(buffer, sizeof(buffer), "bot %zu %s  team %d  hp %.0f  %s  %.1f m%s", i,
                      botStateName(m_bots[i].state()), m_bots[i].team(), m_bots[i].health(),
                      m_bots[i].canSeeTarget() ? (m_bots[i].targetIsPlayer() ? "sees you" : "sees enemy") : "no sight",
                      m_bots[i].distanceToTarget(), m_bots[i].alive() ? "" : "  respawning");
        m_overlay.drawTextShadowed(x, y, dimColor, buffer, scale);
        y += lineHeight;
    }

    const char* controls[] = {
        "WASD move   mouse look   Shift sprint   Space jump   Ctrl or C crouch",
        "F1 LOW   F2 MEDIUM   F3 HIGH   F4 debug HUD   F11 fullscreen   F12 screenshot",
        "` console   Esc release mouse / quit",
        m_round.deathmatch()
            ? "Deathmatch: free for all, respawn on death, the clock ends the match"
            : "Bomb defusal: G drop   E pick up / plant / defuse   B buy menu   six rounds a half",
    };
    // Sit clear of the wallet and health readout in the bottom left corner, which
    // the hint block used to print straight over.
    float hintY = static_cast<float>(height) - 150.0f - lineHeight * 4.0f;
    for (const char* line : controls) {
        m_overlay.drawTextShadowed(x, hintY, dimColor, line, 0.62f);
        hintY += lineHeight;
    }

    m_console.draw(m_overlay, width, height);
}


} // namespace sf
