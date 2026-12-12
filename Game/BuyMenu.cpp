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
