#pragma once

#include <vector>

#include <glm/glm.hpp>

namespace sf {

/// What the attacking side knows about one bomb site, as the plan sees it.
/// Distance is the length of the path a carrier would walk, not a straight line:
/// on this map the straight line to one site goes through a wall.
struct SiteReport {
    glm::vec3 position{0.0f};
    float pathDistance = 0.0f;
    /// Living attackers already close to the site.
    int livingTeammatesNear = 0;
    /// Enemies whose last known position is close to the site.
    int knownEnemiesNear = 0;
    /// An enemy was seen standing at the site itself, so they are holding it.
    bool compromised = false;
};

/// One site's score, with the parts that produced it so the choice can be
/// explained in the log instead of just happening.
struct SiteScore {
    float total = 0.0f;
    float distanceTerm = 0.0f;
    float teammateTerm = 0.0f;
    float enemyTerm = 0.0f;
    float compromisedTerm = 0.0f;
};

/// The chosen site: 0 is A, 1 is B.
struct BombPlan {
    int site = 0;
    SiteScore scoreA;
    SiteScore scoreB;
    /// Short reason for the log, for example "nearer and lightly held".
    const char* reason = "";
};

/// How close to a site counts as being at it.
constexpr float kSiteInfluenceRadius = 12.0f;
/// How close an enemy's last known position has to be to count as holding it.
constexpr float kSiteHoldRadius = 7.0f;

/// Scores one site. Higher is a better place to plant: close, with friends
/// around it, without enemies known to be sitting on it.
SiteScore scoreSite(const SiteReport& report);

/// Picks the better of the two sites.
BombPlan planBombSite(const SiteReport& siteA, const SiteReport& siteB);

/// Whether a carrier already walking to `current.site` should turn for the other
/// one. A switch needs a clear margin, so a site that is a hair better does not
/// pull the carrier back and forth across the map for the rest of the round.
bool shouldSwitchBombSite(const BombPlan& current, const BombPlan& fresh);

constexpr float kSiteSwitchMargin = 0.18f;

/// Path length through the navigation mesh, or the straight line when there is
/// no path. Lives here so the plan and its tests use the same measure.
float walkedDistance(const std::vector<glm::vec3>& path, const glm::vec3& from,
                     const glm::vec3& to);

} // namespace sf
