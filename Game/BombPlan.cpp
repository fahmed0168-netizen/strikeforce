#include "Game/BombPlan.h"

#include <algorithm>
#include <cmath>

namespace sf {
namespace {

// The weights are the whole opinion of the plan, kept together so the choice can
// be argued with in one place. Walking distance matters most; a site with
// friends already around it is worth a detour; enemies sitting on a site make it
// the wrong place to go; a site somebody was just seen holding is worse still.
constexpr float kDistanceWeight = 0.45f;
constexpr float kTeammateWeight = 0.25f;
constexpr float kEnemyWeight = 0.45f;
constexpr float kCompromisedPenalty = 0.50f;
constexpr float kDistanceRange = 80.0f;

} // namespace

SiteScore scoreSite(const SiteReport& report) {
    SiteScore score;
    score.distanceTerm =
        std::clamp(1.0f - report.pathDistance / kDistanceRange, 0.0f, 1.0f) * kDistanceWeight;
    score.teammateTerm =
        static_cast<float>(std::min(report.livingTeammatesNear, 3)) / 3.0f * kTeammateWeight;
    score.enemyTerm =
        static_cast<float>(std::min(report.knownEnemiesNear, 3)) / 3.0f * kEnemyWeight;
    score.compromisedTerm = report.compromised ? kCompromisedPenalty : 0.0f;
    score.total = score.distanceTerm + score.teammateTerm - score.enemyTerm - score.compromisedTerm;
    return score;
}

BombPlan planBombSite(const SiteReport& siteA, const SiteReport& siteB) {
    BombPlan plan;
    plan.scoreA = scoreSite(siteA);
    plan.scoreB = scoreSite(siteB);
    const float gap = plan.scoreB.total - plan.scoreA.total;
    plan.site = gap > 0.0f ? 1 : 0;
    if (siteA.compromised && !siteB.compromised) {
        plan.reason = "the other site is being held";
    } else if (std::fabs(gap) < 0.05f) {
        plan.reason = "the two sites score the same";
    } else if (plan.site == 1) {
        plan.reason = "B is the better site";
    } else {
        plan.reason = "A is the better site";
    }
    return plan;
}

bool shouldSwitchBombSite(const BombPlan& current, const BombPlan& fresh) {
    if (current.site == fresh.site) return false;
    const float staying = current.site == 0 ? fresh.scoreA.total : fresh.scoreB.total;
    const float moving = fresh.site == 0 ? fresh.scoreA.total : fresh.scoreB.total;
    return moving - staying >= kSiteSwitchMargin;
}

float walkedDistance(const std::vector<glm::vec3>& path, const glm::vec3& from,
                     const glm::vec3& to) {
    if (path.empty()) return glm::length(to - from);
    float distance = 0.0f;
    glm::vec3 previous = from;
    for (const glm::vec3& point : path) {
        distance += glm::length(point - previous);
        previous = point;
    }
    distance += glm::length(to - previous);
    return distance;
}

} // namespace sf
