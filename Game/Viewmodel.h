#pragma once

#include <string>

#include <glm/glm.hpp>

namespace sf {

/// How a weapon is reloaded, which decides what the first-person view-model
/// does with its hands and its magazine.
enum class ReloadStyle {
    Magazine, ///< Pistol, rifle, SMG, machine gun: out with the old, in with the new.
    Shell,    ///< Shotgun: shells fed one at a time into the loading port.
    Bolt,     ///< Sniper: magazine change, then the bolt is worked.
    Lever,    ///< Lever-action rifle: the support hand works the lever under the
              ///< receiver. The imported rifle model is one of these, and it has
              ///< no detachable magazine to take out.
    None,     ///< Knife: nothing to reload.
};

ReloadStyle reloadStyleFor(const std::string& weaponId, bool importedBody = false);

/// One instant of the reload animation. All offsets are in metres and all
/// rotations in degrees, in the space the held weapon is drawn in, and every
/// field is zero at the start and the end of the reload so the weapon cannot
/// snap when the animation begins or finishes.
struct ReloadPose {
    glm::vec3 weaponOffset{0.0f};
    glm::vec3 weaponRotation{0.0f};
    /// Support hand and forearm, relative to where it rests on the weapon.
    glm::vec3 handOffset{0.0f};
    glm::vec3 handRotation{0.0f};
    /// The magazine, relative to where it sits when it is installed.
    glm::vec3 magazineOffset{0.0f};
    glm::vec3 magazineRotation{0.0f};
    /// The magazine is out of the weapon and in the hand, or on its way back in.
    bool magazineVisible = true;
    /// The support hand has left the weapon and is working the reload.
    bool handOffWeapon = false;
};

/// progress is 0 at the start of a reload and 1 at the end of it. The animation
/// reads the arsenal's own reload progress rather than keeping a timer, so the
/// pose and the ammo state cannot drift apart, and a weapon switched mid-reload
/// simply stops being drawn in a reload pose.
ReloadPose reloadPose(ReloadStyle style, float progress);

/// The pose a weapon is drawn in when it is not reloading: everything zero.
ReloadPose idlePose();

} // namespace sf
