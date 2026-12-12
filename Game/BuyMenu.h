#pragma once

#include <string>
#include <vector>

#include "Game/Grenades.h"
#include "Game/Weapons.h"

namespace sf {

/// One row in the buy menu.
struct BuyItem {
    std::string id;
    std::string label;
    int price = 0;
    bool isArmour = false;
    bool isGrenade = false;
    GrenadeKind grenadeKind = GrenadeKind::Smoke;
};

/// The buy menu: what is for sale, at what price, and whether a wallet can
/// afford it. Kept away from the HUD so the rules can be tested without a
/// window.
class BuyMenu {
public:
    static constexpr int kArmourPrice = 650;
    static constexpr int kSmokePrice = 300;
    static constexpr int kFlashPrice = 200;
    /// How many of each grenade one player may carry into a round.
    static constexpr int kMaxSmoke = 1;
    static constexpr int kMaxFlash = 2;

    void build(const WeaponDatabase& database);

    size_t itemCount() const { return m_items.size(); }
    const BuyItem& item(size_t index) const { return m_items[index]; }
    const std::vector<BuyItem>& items() const { return m_items; }

    /// Buys the item at index if the wallet covers it. Returns the bought item's
    /// id, or an empty string when the purchase was refused; money is only
    /// changed when something was actually bought.
    std::string purchase(size_t index, int* money) const;

private:
    std::vector<BuyItem> m_items;
};

} // namespace sf
