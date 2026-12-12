#include "Game/BuyMenu.h"

namespace sf {

void BuyMenu::build(const WeaponDatabase& database) {
    m_items.clear();
    for (const WeaponDefinition& weapon : database.all()) {
        // A weapon with no price is not for sale: the knife is carried, not
        // bought, and anything unpriced would be a free upgrade.
        if (weapon.price <= 0) continue;
        BuyItem item;
        item.id = weapon.id;
        item.label = weapon.displayName;
        item.price = weapon.price;
        m_items.push_back(item);
    }
    BuyItem armour;
    armour.id = "armour";
    armour.label = "KEVLAR VEST";
    armour.price = kArmourPrice;
    armour.isArmour = true;
    m_items.push_back(armour);

    BuyItem smoke;
    smoke.id = "smoke";
    smoke.label = "SMOKE";
    smoke.price = kSmokePrice;
    smoke.isGrenade = true;
    smoke.grenadeKind = GrenadeKind::Smoke;
    m_items.push_back(smoke);

    BuyItem flash;
    flash.id = "flash";
    flash.label = "FLASHBANG";
    flash.price = kFlashPrice;
    flash.isGrenade = true;
    flash.grenadeKind = GrenadeKind::Flash;
    m_items.push_back(flash);
}

std::string BuyMenu::purchase(size_t index, int* money) const {
    if (!money || index >= m_items.size()) return std::string();
    const BuyItem& item = m_items[index];
    if (item.price <= 0) return std::string();
    if (*money < item.price) return std::string();
    *money -= item.price;
    return item.id;
}

} // namespace sf
