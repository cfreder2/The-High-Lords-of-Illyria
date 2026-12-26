// Every soldier counts (engine/sim/src/conquest_rare.cpp): cities train only
// common troops, slowly and dearly; rare ones come from the start, levies,
// temples, ruins and heroes for hire, and are never trained or replaced.
#include <algorithm>
#include <cstdio>
#include <string>

#include "illyria/sim/conquest.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

int32_t countType(const Conquest& c, uint8_t side, UnitType t) {
    int32_t n = 0;
    for (const Conquest::Stack& s : c.stacks())
        if (s.owner == side)
            for (const Army& a : s.armies) n += a.type == t;
    return n;
}
}  // namespace

TEST(cities_train_only_common_troops) {
    const Conquest c(continent(), 1);
    int32_t levies = 0, engines = 0;
    for (size_t i = 0; i < c.cities().size(); ++i) {
        for (const Conquest::Option& o : c.cities()[i].options) {
            if (o.left < 0) {
                CHECK(Conquest::trainable(o.type));
            } else {
                // A levy: rare troops, a few, once.
                CHECK(Conquest::rare(o.type));
                CHECK(o.left >= 1 && o.left <= 2);
                ++levies;
            }
            engines += o.type == UnitType::Catapult;
            if (o.type == UnitType::Catapult) CHECK(c.continent().cities()[i].capital);
        }
    }
    std::printf("  %d levies of rare troops wait in the cities; %d capitals build siege engines\n", levies, engines);
    CHECK(levies >= 8 + 4);  // every capital's, and a few towns'
    CHECK(engines == 3);
    // Slow and dear: light infantry two days, heavy cavalry six.
    for (const Conquest::Option& o : c.cities()[0].options)
        if (o.type == UnitType::LightInfantry) CHECK(o.days == 2 && o.cost >= 10);
    // Common: the line troops; rare: heroes, beasts, monsters, allies, specialists.
    for (UnitType t : {UnitType::LightInfantry, UnitType::HeavyInfantry, UnitType::Archers, UnitType::Pikemen, UnitType::LightCavalry,
                       UnitType::HeavyCavalry, UnitType::Catapult, UnitType::DwarfGrenadier})
        CHECK(Conquest::trainable(t));
    for (UnitType t : {UnitType::Hero, UnitType::Dragons, UnitType::Giants, UnitType::Griffins, UnitType::Unicorns, UnitType::Journeyman,
                       UnitType::Berserker})
        CHECK(Conquest::rare(t));
    // The legion is retired: the grenadiers are the one dwarf, trained where it was.
    CHECK(!Conquest::trainable(UnitType::Dwarves));
    for (const Conquest::CityState& city : c.cities())
        for (const Conquest::Option& o : city.options) CHECK(o.type != UnitType::Dwarves);
}

TEST(each_realm_starts_with_its_rare_troops) {
    const Conquest c(continent(), 1);
    for (uint8_t side = 0; side < 8; ++side) {
        int32_t rare = 0;
        for (const Conquest::Stack& s : c.stacks())
            if (s.owner == side)
                for (const Army& a : s.armies) rare += !a.hero() && Conquest::rare(a.type);
        CHECK(rare >= 1);
    }
    CHECK(countType(c, 1, UnitType::Giants) == 2);  // the Highcrag Giants march with giants
}
