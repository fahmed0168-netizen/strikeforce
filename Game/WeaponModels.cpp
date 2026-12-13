#include "WeaponModels.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace sf {
namespace {

struct Shape {
    float bodyLength = 0.26f;
    float bodyHeight = 0.075f;
    float bodyWidth = 0.048f;
    float barrelLength = 0.20f;
    float barrelRadius = 0.010f;
    float handguardLength = 0.19f;
    float handguardRadius = 0.030f;
    float magazineLength = 0.13f;
    float magazineWidth = 0.030f;
    float magazineAngle = 12.0f;
    bool curvedMagazine = false;
    bool drumMagazine = false;
    bool stock = true;
    bool foldingStock = false;
    bool scope = false;
    bool redDot = false;
    bool pump = false;
    bool bipod = false;
    bool shroud = false;
    bool blade = false;
    bool tubeMagazine = false;
};

Shape shapeFor(const std::string& id) {
    Shape shape;
    if (id == "pistol") {
        shape = Shape{};
        shape.bodyLength = 0.15f;
        shape.bodyHeight = 0.055f;
        shape.bodyWidth = 0.040f;
        shape.barrelLength = 0.05f;
        shape.barrelRadius = 0.009f;
        shape.handguardLength = 0.06f;
        shape.handguardRadius = 0.026f;
        shape.magazineLength = 0.09f;
        shape.magazineWidth = 0.026f;
        shape.magazineAngle = 0.0f;
        shape.stock = false;
        shape.redDot = true;
    } else if (id == "smg") {
        shape = Shape{};
        shape.bodyLength = 0.21f;
        shape.bodyHeight = 0.062f;
        shape.bodyWidth = 0.044f;
        shape.barrelLength = 0.10f;
        shape.barrelRadius = 0.009f;
        shape.handguardLength = 0.11f;
        shape.handguardRadius = 0.026f;
        shape.magazineLength = 0.16f;
        shape.magazineWidth = 0.026f;
        shape.magazineAngle = 3.0f;
        shape.stock = true;
        shape.foldingStock = true;
        shape.redDot = true;
    } else if (id == "shotgun") {
        shape = Shape{};
        shape.bodyLength = 0.24f;
        shape.bodyHeight = 0.075f;
        shape.bodyWidth = 0.050f;
        shape.barrelLength = 0.44f;
        shape.barrelRadius = 0.014f;
        shape.handguardLength = 0.13f;
        shape.handguardRadius = 0.032f;
        shape.magazineLength = 0.0f;
        shape.magazineAngle = 0.0f;
        shape.stock = true;
        shape.pump = true;
        shape.tubeMagazine = true;
    } else if (id == "sniper") {
        shape = Shape{};
        shape.bodyLength = 0.32f;
        shape.bodyHeight = 0.070f;
        shape.bodyWidth = 0.046f;
        shape.barrelLength = 0.50f;
        shape.barrelRadius = 0.012f;
        shape.handguardLength = 0.22f;
        shape.handguardRadius = 0.028f;
        shape.magazineLength = 0.09f;
        shape.magazineWidth = 0.026f;
        shape.magazineAngle = 4.0f;
        shape.stock = true;
        shape.scope = true;
        shape.bipod = true;
    } else if (id == "machinegun") {
        shape = Shape{};
        shape.bodyLength = 0.34f;
        shape.bodyHeight = 0.090f;
        shape.bodyWidth = 0.058f;
        shape.barrelLength = 0.42f;
        shape.barrelRadius = 0.014f;
        shape.handguardLength = 0.16f;
        shape.handguardRadius = 0.036f;
        shape.magazineLength = 0.16f;
        shape.magazineWidth = 0.075f;
        shape.magazineAngle = 0.0f;
        shape.drumMagazine = true;
        shape.stock = true;
        shape.bipod = true;
        shape.shroud = true;
    } else if (id == "knife") {
        shape = Shape{};
        shape.bodyLength = 0.045f;
        shape.bodyHeight = 0.028f;
        shape.bodyWidth = 0.026f;
        shape.barrelLength = 0.16f;
        shape.barrelRadius = 0.004f;
        shape.handguardLength = 0.0f;
        shape.magazineLength = 0.0f;
        shape.stock = false;
        shape.blade = true;
    }
    return shape;
}

glm::mat4 at(const glm::vec3& position, float pitchDegrees = 0.0f, float yawDegrees = 0.0f,
             float rollDegrees = 0.0f) {
    glm::mat4 model(1.0f);
    model = glm::translate(model, position);
    if (yawDegrees != 0.0f) model = glm::rotate(model, glm::radians(yawDegrees), glm::vec3(0, 1, 0));
    if (pitchDegrees != 0.0f) model = glm::rotate(model, glm::radians(pitchDegrees), glm::vec3(1, 0, 0));
    if (rollDegrees != 0.0f) model = glm::rotate(model, glm::radians(rollDegrees), glm::vec3(0, 0, 1));
    return model;
}

} // namespace

namespace {

/// The magazine as its own piece, so a reload can take it out of the weapon.
/// Coordinates match where the body mesh puts it, which means an installed
/// magazine needs no transform at all.
void addMagazine(MeshBuilder& builder, const Shape& shape) {
// Magazine: curved, drum or straight, below the receiver.
if (shape.magazineLength > 0.0f) {
    if (shape.drumMagazine) {
        builder.addCylinder(at(glm::vec3(0.0f, -shape.bodyHeight * 0.45f, -0.02f),
                               glm::radians(-90.0f)),
                            shape.magazineWidth * 0.5f, shape.magazineWidth * 0.5f, 0.055f, 14);
    } else {
        const float angle = shape.magazineAngle;
        const float top = -shape.bodyHeight * 0.45f;
        const int sections = shape.curvedMagazine ? 3 : 2;
        for (int i = 0; i < sections; ++i) {
            const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(sections);
            const float drop = top - shape.magazineLength * t * 0.92f;
            const float zShift = -0.02f - std::tan(glm::radians(angle)) * shape.magazineLength * t;
            const float sectionHeight = shape.magazineLength / static_cast<float>(sections);
            const float extraAngle = shape.curvedMagazine ? angle * t * 0.7f : 0.0f;
            builder.addTaperedBox(
                at(glm::vec3(0.0f, drop, zShift), angle + extraAngle),
                glm::vec3(shape.magazineWidth, sectionHeight, 0.075f),
                glm::vec3(shape.magazineWidth * 0.96f, sectionHeight, 0.070f));
        }
    }
}

}

} // namespace

MeshData buildWeaponMesh(const std::string& weaponId, WeaponGeometry* geometry,
                         bool withMagazine) {
    const Shape shape = shapeFor(weaponId);
    MeshBuilder builder;

    const float halfBody = shape.bodyLength * 0.5f;
    const float frontOfBody = -halfBody;
    const float backOfBody = halfBody;

    if (shape.blade) {
        // Blade: tapered flat wedge, guard, then a wrapped handle.
        builder.addTaperedBox(at(glm::vec3(0.0f, 0.004f, frontOfBody - shape.barrelLength * 0.5f)),
                              glm::vec3(0.008f, 0.030f, shape.barrelLength),
                              glm::vec3(0.001f, 0.012f, shape.barrelLength * 0.9f));
        builder.addBox(at(glm::vec3(0.0f, 0.0f, frontOfBody + 0.002f)),
                       glm::vec3(0.026f, 0.050f, 0.010f));
        builder.addTaperedBox(at(glm::vec3(0.0f, -0.004f, 0.040f)), glm::vec3(0.026f, 0.030f, 0.105f),
                              glm::vec3(0.028f, 0.032f, 0.105f));
        MeshData mesh = builder.build();
        if (geometry) {
            geometry->muzzleZ = frontOfBody - shape.barrelLength;
            geometry->muzzleY = 0.004f;
            geometry->triangleCount = static_cast<float>(builder.triangleCount());
        }
        return mesh;
    }

    // Receiver, upper and top rail.
    builder.addTaperedBox(at(glm::vec3(0.0f, 0.0f, 0.0f)),
                          glm::vec3(shape.bodyWidth, shape.bodyHeight, shape.bodyLength),
                          glm::vec3(shape.bodyWidth * 0.94f, shape.bodyHeight * 0.92f,
                                    shape.bodyLength));
    builder.addBox(at(glm::vec3(0.0f, shape.bodyHeight * 0.60f, -0.01f)),
                   glm::vec3(shape.bodyWidth * 0.86f, shape.bodyHeight * 0.30f,
                             shape.bodyLength * 0.92f));
    builder.addBox(at(glm::vec3(0.0f, shape.bodyHeight * 0.80f, -0.02f)),
                   glm::vec3(shape.bodyWidth * 0.55f, shape.bodyHeight * 0.12f,
                             shape.bodyLength * 0.80f));
    // Ejection port and selector, small raised details that catch the light.
    builder.addBox(at(glm::vec3(shape.bodyWidth * 0.52f, shape.bodyHeight * 0.16f, -0.02f)),
                   glm::vec3(0.004f, shape.bodyHeight * 0.28f, shape.bodyLength * 0.30f));

    // Handguard with vent slots.
    if (shape.handguardLength > 0.0f) {
        const float handguardCentre = frontOfBody - shape.handguardLength * 0.5f;
        builder.addTaperedBox(
            at(glm::vec3(0.0f, 0.0f, handguardCentre)),
            glm::vec3(shape.handguardRadius * 2.0f, shape.handguardRadius * 1.9f,
                      shape.handguardLength),
            glm::vec3(shape.handguardRadius * 1.82f, shape.handguardRadius * 1.72f,
                      shape.handguardLength));
        const int vents = 4;
        for (int i = 0; i < vents; ++i) {
            const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(vents);
            const float z = handguardCentre - shape.handguardLength * 0.5f +
                            shape.handguardLength * t;
            for (int side = -1; side <= 1; side += 2) {
                builder.addBox(at(glm::vec3(side * shape.handguardRadius * 0.92f, 0.0f, z)),
                               glm::vec3(0.005f, shape.handguardRadius * 0.55f, 0.022f));
            }
        }
    }

    // Barrel, muzzle device, gas block.
    const float barrelStart = frontOfBody - shape.handguardLength;
    builder.addCylinder(at(glm::vec3(0.0f, 0.0f, barrelStart)), shape.barrelRadius,
                        shape.barrelRadius * 0.94f, shape.barrelLength, 12);
    const float muzzleZ = barrelStart - shape.barrelLength;
    builder.addCylinder(at(glm::vec3(0.0f, 0.0f, muzzleZ + 0.05f)), shape.barrelRadius * 1.35f,
                        shape.barrelRadius * 1.25f, 0.05f, 12);
    if (shape.shroud) {
        builder.addCylinder(at(glm::vec3(0.0f, 0.0f, barrelStart - 0.02f)), shape.barrelRadius * 2.1f,
                            shape.barrelRadius * 1.9f, shape.barrelLength * 0.55f, 12);
    }
    builder.addBox(at(glm::vec3(0.0f, shape.bodyHeight * 0.34f, barrelStart - 0.05f)),
                   glm::vec3(shape.bodyWidth * 0.6f, shape.bodyHeight * 0.30f, 0.045f));

    // Tube magazine under the barrel, for the shotgun.
    if (shape.tubeMagazine) {
        builder.addCylinder(at(glm::vec3(0.0f, -shape.bodyHeight * 0.52f, barrelStart)),
                            shape.barrelRadius * 0.85f, shape.barrelRadius * 0.85f,
                            shape.barrelLength * 0.80f, 10);
    }

    // Sights.
    if (shape.scope) {
        builder.addCylinder(at(glm::vec3(0.0f, shape.bodyHeight * 0.92f, 0.06f)), 0.020f, 0.024f,
                            0.24f, 14);
        for (int i = 0; i < 2; ++i) {
            const float z = 0.06f - 0.06f - static_cast<float>(i) * 0.14f;
            builder.addBox(at(glm::vec3(0.0f, shape.bodyHeight * 0.72f, z)),
                           glm::vec3(0.026f, 0.030f, 0.014f));
        }
        builder.addCylinder(at(glm::vec3(0.0f, shape.bodyHeight * 0.92f, 0.06f)), 0.026f, 0.028f,
                            0.02f, 14);
    } else if (shape.redDot) {
        builder.addBox(at(glm::vec3(0.0f, shape.bodyHeight * 0.86f, 0.02f)),
                       glm::vec3(0.030f, 0.032f, 0.048f));
        builder.addBox(at(glm::vec3(0.0f, shape.bodyHeight * 1.02f, 0.02f)),
                       glm::vec3(0.026f, 0.008f, 0.042f));
    } else {
        // Iron sights: a rear notch and a front post.
        builder.addBox(at(glm::vec3(0.0f, shape.bodyHeight * 0.86f, backOfBody - 0.06f)),
                       glm::vec3(0.030f, 0.018f, 0.014f));
        builder.addBox(at(glm::vec3(0.0f, shape.bodyHeight * 0.34f, barrelStart - 0.03f)),
                       glm::vec3(0.008f, 0.030f, 0.010f));
    }

    if (withMagazine) addMagazine(builder, shape);

    // Pistol grip, angled back.
    builder.addTaperedBox(at(glm::vec3(0.0f, -shape.bodyHeight * 0.62f, backOfBody * 0.62f), 22.0f),
                          glm::vec3(shape.bodyWidth * 0.80f, 0.105f, 0.048f),
                          glm::vec3(shape.bodyWidth * 0.86f, 0.105f, 0.052f));

    // Trigger guard: three thin pieces making a loop.
    builder.addBox(at(glm::vec3(0.0f, -shape.bodyHeight * 0.62f, backOfBody * 0.34f)),
                   glm::vec3(0.020f, 0.006f, 0.062f));
    builder.addBox(at(glm::vec3(0.0f, -shape.bodyHeight * 0.86f, backOfBody * 0.34f)),
                   glm::vec3(0.020f, 0.006f, 0.062f));
    builder.addBox(at(glm::vec3(0.0f, -shape.bodyHeight * 0.74f, backOfBody * 0.34f - 0.030f)),
                   glm::vec3(0.020f, 0.030f, 0.006f));

    // Stock.
    if (shape.stock) {
        if (shape.foldingStock) {
            builder.addBox(at(glm::vec3(0.0f, 0.004f, backOfBody + 0.055f)),
                           glm::vec3(0.014f, 0.020f, 0.11f));
            builder.addBox(at(glm::vec3(0.0f, -0.012f, backOfBody + 0.100f)),
                           glm::vec3(0.030f, 0.070f, 0.016f));
        } else {
            builder.addTaperedBox(at(glm::vec3(0.0f, -0.004f, backOfBody + 0.075f)),
                                  glm::vec3(shape.bodyWidth * 0.86f, shape.bodyHeight * 0.92f, 0.15f),
                                  glm::vec3(shape.bodyWidth * 0.96f, shape.bodyHeight * 0.98f, 0.15f));
            builder.addBox(at(glm::vec3(0.0f, -0.010f, backOfBody + 0.156f)),
                           glm::vec3(shape.bodyWidth * 1.06f, shape.bodyHeight * 1.16f, 0.020f));
            // Cheek riser.
            builder.addBox(at(glm::vec3(0.0f, shape.bodyHeight * 0.50f, backOfBody + 0.060f)),
                           glm::vec3(shape.bodyWidth * 0.72f, 0.018f, 0.10f));
        }
    }

    // Pump forend, bipod legs, charging handle.
    if (shape.pump) {
        builder.addBox(at(glm::vec3(0.0f, -shape.bodyHeight * 0.30f, barrelStart + 0.07f)),
                       glm::vec3(0.052f, 0.042f, 0.13f));
    }
    if (shape.bipod) {
        for (int side = -1; side <= 1; side += 2) {
            builder.addTaperedBox(
                at(glm::vec3(side * 0.020f, -0.055f, barrelStart + 0.02f), 0.0f, 0.0f,
                   side * 22.0f),
                glm::vec3(0.010f, 0.10f, 0.010f), glm::vec3(0.007f, 0.10f, 0.007f));
        }
    }
    builder.addBox(at(glm::vec3(shape.bodyWidth * 0.60f, shape.bodyHeight * 0.28f, backOfBody * 0.55f)),
                   glm::vec3(0.010f, 0.012f, 0.050f));

    if (geometry) {
        geometry->muzzleZ = muzzleZ;
        geometry->muzzleY = 0.0f;
        geometry->triangleCount = static_cast<float>(builder.triangleCount());
    }
    return builder.build();
}


MeshData buildWeaponMagazineMesh(const std::string& weaponId) {
    const Shape shape = shapeFor(weaponId);
    MeshBuilder builder;
    addMagazine(builder, shape);
    return builder.build();
}

glm::vec3 weaponSupportHandAnchor(const std::string& weaponId) {
    const Shape shape = shapeFor(weaponId);
    const float frontOfBody = -shape.bodyLength * 0.5f;
    const float handguardCentre = frontOfBody - std::max(0.05f, shape.handguardLength * 0.55f);
    return glm::vec3(-0.006f, -shape.handguardRadius * 0.85f, handguardCentre);
}

glm::vec3 weaponMagazineAnchor(const std::string& weaponId) {
    const Shape shape = shapeFor(weaponId);
    const float top = -shape.bodyHeight * 0.45f;
    // The middle of the magazine stack, in the weapon mesh's own space.
    return glm::vec3(0.0f, top - shape.magazineLength * 0.45f,
                     -0.02f - std::tan(glm::radians(shape.magazineAngle)) * shape.magazineLength * 0.45f);
}

bool weaponHasMagazine(const std::string& weaponId) {
    return shapeFor(weaponId).magazineLength > 0.0f;
}

MeshData buildWeaponHandsMesh(const std::string& weaponId, bool leftHand, bool rightHand) {
    const Shape shape = shapeFor(weaponId);
    MeshBuilder builder;
    const float halfBody = shape.bodyLength * 0.5f;
    const float frontOfBody = -halfBody;
    const float backOfBody = halfBody;

    // Right hand on the grip, left hand under the handguard; forearms run back
    // toward the camera and down out of frame.
    const glm::vec3 gripHand(0.004f, -shape.bodyHeight * 0.70f, backOfBody * 0.60f);
    if (rightHand) {
        builder.addTaperedBox(at(gripHand, 22.0f), glm::vec3(0.062f, 0.085f, 0.080f),
                              glm::vec3(0.056f, 0.080f, 0.076f));
        builder.addTaperedBox(at(gripHand + glm::vec3(0.010f, -0.070f, 0.085f), 30.0f, -12.0f),
                              glm::vec3(0.062f, 0.062f, 0.130f), glm::vec3(0.066f, 0.066f, 0.140f));
    }

    const float handguardCentre =
        frontOfBody - std::max(0.05f, shape.handguardLength * 0.55f);
    const glm::vec3 supportHand(-0.006f, -shape.handguardRadius * 0.85f, handguardCentre);
    if (leftHand) {
        builder.addTaperedBox(at(supportHand), glm::vec3(0.070f, 0.062f, 0.100f),
                              glm::vec3(0.066f, 0.058f, 0.095f));
        builder.addTaperedBox(at(supportHand + glm::vec3(-0.024f, -0.055f, 0.110f), 26.0f, 18.0f),
                              glm::vec3(0.064f, 0.060f, 0.150f), glm::vec3(0.068f, 0.064f, 0.160f));
    }
    return builder.build();
}

namespace {
void addGlovedSleeve(MeshBuilder& builder, glm::vec3 hand, glm::vec3 elbow, bool rightHand) {
    const glm::vec3 length = hand - elbow;
    const glm::vec3 z = -glm::normalize(length);
    const glm::vec3 x = glm::normalize(glm::cross(glm::vec3(0,1,0), z));
    const glm::vec3 y = glm::cross(z, x);
    const auto basis = [&](glm::vec3 origin) {
        return glm::mat4(glm::vec4(x,0),glm::vec4(y,0),glm::vec4(z,0),glm::vec4(origin,1));
    };
    const glm::vec3 cuff = hand + z * .044f;
    builder.addCylinder(basis(elbow), .044f, .027f, glm::length(cuff - elbow), 12);
    builder.addCylinder(basis(cuff + z * .011f), .0295f, .028f, .018f, 12);
    builder.addCylinder(basis(cuff), .024f, .021f, .028f, 10);
    const auto palm = glm::scale(basis(hand + z * .025f), glm::vec3(1.04f, .62f, 1.0f));
    builder.addCylinder(palm, .024f, .025f, .043f, 10);
    // Small overlapping rounded pads suggest a gloved closed grip without thin
    // floating digits. One hand/sleeve mesh remains a single draw.
    const float side = rightHand ? -1.0f : 1.0f;
    for (int i = 0; i < 4; ++i) {
        const auto knuckle = hand + x * ((i - 1.5f)*.010f) + y*.010f - z*.012f;
        auto digit = glm::rotate(basis(knuckle), glm::radians(-22.0f - i*4.0f), glm::vec3(1,0,0));
        builder.addCylinder(digit,.0063f,.0048f,.021f - .002f*std::abs(i-1),8);
    }
    auto thumb = glm::rotate(basis(hand + side*x*.020f - y*.005f + z*.009f),
                             glm::radians(-side*28.0f),glm::vec3(0,1,0));
    builder.addCylinder(thumb,.009f,.0065f,.028f,8);
}
}

MeshData buildImportedRifleHands(bool leftHand, bool rightHand) {
    MeshBuilder builder;
    if (rightHand) addGlovedSleeve(builder,{.012f,-.028f,-.115f},{.15f,-.225f,.17f},true);
    if (leftHand) addGlovedSleeve(builder,{-.005f,.004f,-.430f},{-.19f,-.25f,.04f},false);
    return builder.build();
}

MeshData buildGripHands(const glm::vec3& support, bool hasSupport) {
    MeshBuilder builder;
    addGlovedSleeve(builder,{.008f,-.016f,.014f},{.13f,-.22f,.40f},true);
    if (hasSupport) addGlovedSleeve(builder,support,{-.14f,-.26f,.36f},false);
    return builder.build();
}

} // namespace sf
