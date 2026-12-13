#include "Viewmodel.h"

#include <algorithm>
#include <cmath>

namespace sf {
namespace {

/// 0 before a, 1 after b, eased in between. Every channel is built from these,
/// which is what makes the pose exactly zero at both ends of the reload.
float span(float value, float a, float b) {
    if (b <= a) return value >= b ? 1.0f : 0.0f;
    const float t = std::clamp((value - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/// A window that rises and falls: 0 at a, 1 in the middle, 0 at b.
float window(float value, float a, float peak, float b) {
    return span(value, a, peak) * (1.0f - span(value, peak, b));
}

/// Three shells, evenly spaced, each one a hand travelling in and out.
float shellPulses(float progress) {
    float pulses = 0.0f;
    for (int index = 0; index < 3; ++index) {
        const float start = 0.12f + 0.24f * static_cast<float>(index);
        pulses = std::max(pulses, window(progress, start, start + 0.10f, start + 0.20f));
    }
    return pulses;
}

/// Where the support hand goes while it is working the magazine: down and back
/// from the well, then out of the way while the fresh magazine comes in.
glm::vec3 magazineHandPath(float progress) {
    const float out = span(progress, 0.20f, 0.34f);
    const float away = span(progress, 0.36f, 0.50f);
    const float back = span(progress, 0.60f, 0.74f);
    const float grip = 1.0f - span(progress, 0.80f, 0.94f);
    const float pull = (out - away) * (1.0f - back);
    glm::vec3 path(0.0f);
    path.x = -0.030f * out * grip;
    path.y = -0.055f * pull - 0.030f * back * grip;
    path.z = 0.020f * pull + 0.055f * away * (1.0f - back);
    return path;
}

ReloadPose magazineReload(float progress, bool withBolt) {
    ReloadPose pose;

    // The weapon rolls toward the camera and tips its magazine well up, holds
    // that pose while the magazine is out, and comes back to the firing pose.
    // The weapon comes in toward the middle of the screen and rolls its
    // magazine well up into view. Rolling it down and away was the first
    // attempt and it took the weapon and both hands off the bottom of the
    // screen, which is not a reload anybody can see.
    // The weapon keeps the transform the idle pose already proves reads well:
    // a small roll, no change in distance. Moving it toward the camera made the
    // hands huge and pushed the gun out of frame, and moving it away shrank the
    // reload into the corner.
    const float hold = span(progress, 0.00f, 0.16f) - span(progress, 0.82f, 0.98f);
    pose.weaponRotation.z = 16.0f * hold;
    pose.weaponRotation.x = -4.0f * hold;
    pose.weaponRotation.y = 3.0f * hold;
    // Measured, not guessed: the magazine well sits at y -0.25 in view space at
    // z -0.5, which is already 591 px down a 720 px frame, so a magazine pulled
    // straight down ran off the bottom edge. Raising the weapon 5.5 cm puts the
    // well near 535 px and leaves room for the magazine to travel and be seen.
    pose.weaponOffset.x = -0.022f * hold;
    pose.weaponOffset.y = 0.055f * hold;

    // Support hand: leaves the handguard, meets the magazine, pulls it down,
    // carries it away, brings a fresh one up and returns to the handguard.
    glm::vec3 path = magazineHandPath(progress);
    // Keep the pull shallow: the first version dropped the hand far enough to
    // leave the bottom of the screen, which hid the whole magazine change.
    path.y *= 0.62f;
    pose.handOffset = path + glm::vec3(-0.020f * span(progress, 0.20f, 0.34f) * (1.0f - span(progress, 0.74f, 0.88f)), 0.0f, 0.0f);
    pose.handRotation.z = -14.0f * span(progress, 0.16f, 0.34f) *
                          (1.0f - span(progress, 0.84f, 0.96f));
    pose.handOffWeapon = path.y < -0.008f || path.z > 0.010f;

    // The old magazine drops out of the well, the hand takes it away, and a
    // fresh one comes up from below and seats with a short snap.
    const float out = span(progress, 0.24f, 0.40f);
    const float away = span(progress, 0.40f, 0.52f);
    const float incoming = span(progress, 0.58f, 0.74f);
    if (progress < 0.52f) {
        pose.magazineOffset = glm::vec3(-0.050f * out, -0.085f * out, 0.020f * out);
        pose.magazineRotation.x = -14.0f * out;
        pose.magazineRotation.z = -8.0f * out;
        pose.magazineVisible = out < 0.99f || away < 0.55f;
    } else {
        pose.magazineVisible = incoming > 0.001f;
        pose.magazineOffset = glm::vec3(-0.025f * (1.0f - incoming), -0.105f * (1.0f - incoming), 0.0f);
        // A short overshoot as it seats, which is what makes it read as a click
        // rather than a slide.
        const float snap = window(progress, 0.74f, 0.78f, 0.82f);
        pose.magazineOffset.y += 0.010f * snap;
        pose.magazineRotation.x = 6.0f * (1.0f - incoming);
    }

    if (withBolt) {
        // Sniper: once the magazine is in, the support hand goes back to the
        // bolt, draws it and runs it forward again.
        const float work = window(progress, 0.80f, 0.88f, 0.96f);
        pose.handOffset += glm::vec3(0.0f, 0.055f * work, 0.075f * work);
        pose.handRotation.x = -22.0f * work;
        pose.weaponRotation.y += 7.0f * work;
        pose.weaponOffset.z += 0.012f * work;
    }
    return pose;
}

ReloadPose shellReload(float progress) {
    ReloadPose pose;

    // The gun is rolled over so the loading port faces the camera, and it stays
    // there while the shells go in.
    const float hold = span(progress, 0.00f, 0.10f) - span(progress, 0.90f, 1.00f);
    pose.weaponRotation.z = 10.0f * hold;
    pose.weaponRotation.x = -4.0f * hold;
    pose.weaponOffset.x = -0.022f * hold;
    pose.weaponOffset.y = 0.010f * hold;

    // Each shell is a push toward the port and a return to the pocket.
    const float pulse = shellPulses(progress);
    pose.handOffset = glm::vec3(-0.020f * pulse, -0.040f * pulse, 0.070f * pulse);
    pose.handRotation.z = -16.0f * pulse;
    pose.handOffWeapon = pulse > 0.02f;
    // A tube magazine has nothing that comes out of the weapon.
    pose.magazineVisible = true;
    return pose;
}

ReloadPose leverReload(float progress) {
    ReloadPose pose;

    // A lever rifle stays close to the shoulder: it tips a little and the
    // support hand drops to the loop, throws it down and forward, then comes
    // back up. Nothing comes out of the weapon.
    const float hold = span(progress, 0.00f, 0.14f) - span(progress, 0.86f, 1.00f);
    // A lever rifle barely moves: it is the hand that works the action. A big
    // roll here swung the stock off the bottom of the screen, which is how the
    // first three attempts looked.
    pose.weaponRotation.z = 4.0f * hold;
    pose.weaponRotation.x = -2.0f * hold;
    pose.weaponOffset.x = -0.020f * hold;
    pose.weaponOffset.y = 0.008f * hold;
    pose.weaponOffset.z = -0.010f * hold;

    // The support hand starts on the handguard and has to travel back to the
    // lever under the receiver, which is most of the length of the fore-end.
    const float reach = span(progress, 0.14f, 0.28f) * (1.0f - span(progress, 0.74f, 0.90f));
    const float throwDown = window(progress, 0.30f, 0.46f, 0.62f);
    // The lever sits under the receiver, which is higher in the frame than
    // the handguard the support hand rests on, so the hand travels back and up
    // and only drops when the lever is thrown.
    pose.handOffset = glm::vec3(-0.014f * reach, 0.034f * reach - 0.038f * throwDown,
                                0.205f * reach + 0.015f * throwDown);
    pose.handRotation.z = -10.0f * reach;
    pose.handRotation.x = -34.0f * throwDown;
    pose.handOffWeapon = reach > 0.02f;
    pose.magazineVisible = true;
    return pose;
}

} // namespace

ReloadStyle reloadStyleFor(const std::string& weaponId, bool importedBody) {
    if (weaponId == "knife") return ReloadStyle::None;
    if (weaponId == "shotgun") return ReloadStyle::Shell;
    if (weaponId == "sniper") return ReloadStyle::Bolt;
    // The imported rifle is a lever-action model with no magazine to drop, so
    // it reloads the way that model actually reloads. Without the file the
    // procedural rifle, which does have a magazine, is what gets drawn.
    if (weaponId == "rifle" && importedBody) return ReloadStyle::Lever;
    return ReloadStyle::Magazine;
}

ReloadPose idlePose() { return ReloadPose{}; }

ReloadPose reloadPose(ReloadStyle style, float progress) {
    const float t = std::clamp(progress, 0.0f, 1.0f);
    switch (style) {
    case ReloadStyle::Magazine:
        return magazineReload(t, false);
    case ReloadStyle::Bolt:
        return magazineReload(t, true);
    case ReloadStyle::Lever:
        return leverReload(t);
    case ReloadStyle::Shell:
        return shellReload(t);
    case ReloadStyle::None:
        break;
    }
    return ReloadPose{};
}

} // namespace sf
