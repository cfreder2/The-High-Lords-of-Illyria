// Saved games: a conquest written out and read back is the same conquest,
// and carries on exactly as the original would have (conquest_save.cpp).
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <set>
#include <string>

#include <memory>

#include "illyria/sim/conquest.h"
#include "illyria/sim/hash.h"
#include "illyria/sim/world.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

void days(Conquest& c, int n) {
    for (int t = 0; t < Conquest::kTicksPerDay * n; ++t) c.step();
}

int32_t capitalOf(const Conquest& c, uint8_t side) {
    for (size_t i = 0; i < c.cities().size(); ++i)
        if (c.cities()[i].owner == side) return static_cast<int32_t>(i);
    return -1;
}
}  // namespace

TEST(a_saved_conquest_restores_and_carries_on_identically) {
    // Every lord on the computer for a while: boats, heroes, quests, banners,
    // transits and the land all have something in them by then.
    Conquest c(continent(), 77);
    days(c, 12);
    // The player takes over side 0 and gives a few orders before saving.
    c.setHuman(0, true);
    const int32_t capital = capitalOf(c, 0);
    if (capital >= 0) ConquestOrders::produce(c, capital, 0);
    days(c, 2);
    const std::string text = c.save();
    CHECK(text.size() > 100);
    std::printf("  day %u saved in %zu characters\n", c.day(), text.size());
    std::string why;
    std::unique_ptr<Conquest> r = Conquest::load(continent(), text, &why);
    CHECK(r != nullptr);
    if (!r) {
        std::printf("  load refused: %s\n", why.c_str());
        return;
    }
    CHECK(r->checksum() == c.checksum());
    CHECK(r->save() == text);
    CHECK(r->tick() == c.tick());
    CHECK(r->seed() == 77);
    // Both go on for four more days under the same orders: identical every day.
    for (const Conquest::Stack& s : c.stacks())
        if (s.owner == 0 && !s.armies.empty()) {
            const int32_t tx = std::min(s.cx + 6, c.width() - 1);
            CHECK(ConquestOrders::move(c, s.id, tx, s.cy) == ConquestOrders::move(*r, s.id, tx, s.cy));
            break;
        }
    bool same = true;
    for (int d = 0; d < 4; ++d) {
        days(c, 1);
        days(*r, 1);
        same = same && c.checksum() == r->checksum();
    }
    CHECK(same);
    CHECK(r->save() == c.save());
}

TEST(a_conquest_saved_in_a_fight_keeps_its_men_where_they_stood) {
    Conquest c(continent(), 3);
    c.setHuman(0, true);
    for (uint8_t side = 1; side < Continent::kFactionCount; ++side) c.setHuman(side, true);
    // March the player's stack on the nearest neutral town until the men are fighting.
    const Conquest::Stack* home = nullptr;
    for (const Conquest::Stack& st : c.stacks())
        if (st.owner == 0) home = &st;
    CHECK(home != nullptr);
    int best = 1 << 30, target = -1;
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const Conquest::CityState& cs = c.cities()[i];
        if (cs.owner != Conquest::kNeutral) continue;
        const int d = std::abs(cs.cx - home->cx) + std::abs(cs.cy - home->cy);
        if (d < best) {
            best = d;
            target = static_cast<int>(i);
        }
    }
    CHECK(target >= 0);
    c.raise(0, home->cx, home->cy, {UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::Archers});
    for (const Conquest::Stack& st : std::vector<Conquest::Stack>(c.stacks()))
        if (st.owner == 0 && !st.garrison) ConquestOrders::move(c, st.id, c.cities()[static_cast<size_t>(target)].cx, c.cities()[static_cast<size_t>(target)].cy);
    const auto hurt = [&] {
        for (const Conquest::Stack& st : c.stacks())
            for (const Army& a : st.armies)
                for (const Man& m : a.men)
                    if (m.hp > 0) return true;
        return false;
    };
    for (int t = 0; t < Conquest::kTicksPerDay * 20 && !hurt(); ++t) c.step();
    CHECK(hurt());
    for (int t = 0; t < 10 * Conquest::kTicksPerSecond; ++t) c.step();  // a few seconds of it
    int32_t before = 0;
    for (const Conquest::Stack& st : c.stacks())
        for (const Army& a : st.armies) before += a.soldiers;
    // A save keeps the men where they stand, wounded as they are (and clears the air of arrows); the game saved carries on as the one loaded.
    const std::string text = c.save();
    std::unique_ptr<Conquest> r = Conquest::load(continent(), text);
    CHECK(r != nullptr);
    if (!r) return;
    int32_t after = 0;
    for (const Conquest::Stack& st : r->stacks())
        for (const Army& a : st.armies) after += a.soldiers;
    CHECK(after == before);
    CHECK(r->checksum() == c.checksum());
    // And both go on the same.
    days(c, 2);
    days(*r, 2);
    CHECK(r->checksum() == c.checksum());
}

TEST(a_damaged_or_foreign_save_is_refused) {
    Conquest c(continent(), 5);
    days(c, 3);
    const std::string text = c.save();
    std::string why;
    CHECK(Conquest::load(continent(), "", &why) == nullptr);
    CHECK(!why.empty());
    CHECK(Conquest::load(continent(), "hello", &why) == nullptr);
    CHECK(why == "not a saved conquest");
    // A save from before the men were on the land (layout 2: stacks of armies with a count of soldiers) is refused as such.
    CHECK(text.compare(0, 5, "ILC9.") == 0);
    CHECK(Conquest::load(continent(), "ILC4." + text.substr(5), &why) == nullptr);
    CHECK(why == "saved by another version of the game");
    // ... as is the layout before the orders waiting behind a man's own were kept (ILC6).
    CHECK(Conquest::load(continent(), "ILC6." + text.substr(5), &why) == nullptr);
    CHECK(why == "saved by another version of the game");
    // ... and the layout before a stack afloat kept where its men were (ILC5).
    CHECK(Conquest::load(continent(), "ILC5." + text.substr(5), &why) == nullptr);
    CHECK(why == "saved by another version of the game");
    CHECK(Conquest::load(continent(), text.substr(0, text.size() / 2), &why) == nullptr);
    // One gold piece more for a side somewhere in the middle: the checksum catches it.
    std::string bent = text;
    const size_t k = bent.size() / 3;
    bent[k] = bent[k] == 'A' ? 'B' : 'A';
    CHECK(Conquest::load(continent(), bent, &why) == nullptr);
    CHECK(Conquest::load(continent(), text, &why) != nullptr);
}

// Players have saves of the layout before squads had a history (ILC8: the browser's slots, the desktop's
// campaign.save). They load: the history begins at nothing, the war carries on, and what is saved from it is today's
// layout. The fixture was written by the game as it was then (tests/fixtures/conquest_ilc8.txt), on the island as it
// was then drawn. The island has been redrawn since (Oakhaven Ford made fair ground, its roads moved, ground cleared
// before the castles: 86 of the Conquest's cells), and the save still loads: its stacks and men are put on the land as
// it is now (Conquest::settleOnRedrawnLand). (For a day it did not: a save was held to a print of the map and refused
// as "saved on another map", and this test was red from the merge two hours after it was written. A redrawn island is
// not another island; only one whose towns, sites or lands differ is refused.)
extern const char* const kConquestIlc8;
TEST(a_save_of_the_layout_before_squads_had_a_history_loads_and_plays_on) {
    const std::string old = kConquestIlc8;
    CHECK(old.compare(0, 5, "ILC8.") == 0 && old.size() > 10000);
    std::string why;
    std::unique_ptr<Conquest> c = Conquest::load(continent(), old, &why);
    CHECK(c != nullptr);
    if (!c) {
        std::printf("  the ILC8 save was refused: %s\n", why.c_str());
        return;
    }
    // As it was saved: a day and a half in, the Sylvaran Elves against two lords; every squad's history at nothing.
    CHECK(c->tick() == 5400 && c->day() == 1 && c->setup().player == 4);
    int armies = 0, men = 0, wizards = 0, wizardMen = 0;
    for (const Conquest::Stack& s : c->stacks())
        for (const Army& a : s.armies) {
            ++armies;
            men += a.soldiers;
            CHECK(a.battles == 0 && a.foughtTick == 0 && a.rank >= 0 && a.kills >= 0);
            // (It says nothing of what a man carries either: every load is full. And a squad raised under the old rules
            // keeps its men: six grenadiers, three wizards, though the realm may now train no more of them.)
            for (const Man& m : a.men) CHECK(m.satchels == -1 && m.ammo == -1);
            if (a.type == UnitType::Wizards) ++wizards, wizardMen += static_cast<int>(a.men.size());
        }
    std::printf("  its wizards: %d squads, %d men\n", wizards, wizardMen);
    CHECK(wizardMen == 3 * wizards);  // as they were raised
    for (uint8_t side = 0; side < 8; ++side)
        if (c->kept(side, UnitType::Wizards) > 0) CHECK(c->atCap(side, UnitType::Wizards));
    CHECK(armies > 20 && men > 200);
    // It plays on, and is saved in today's layout, which loads to the same game.
    for (int k = 0; k < Conquest::kTicksPerDay; ++k) c->step();
    CHECK(c->day() == 2);
    const std::string now = c->save();
    CHECK(now.compare(0, 5, "ILC9.") == 0);
    std::unique_ptr<Conquest> r = Conquest::load(continent(), now, &why);
    CHECK(r != nullptr);
    if (!r) return;
    CHECK(r->checksum() == c->checksum() && r->save() == now);
    // Damage to it is still caught (the bytes' seal), and a layout older than it is refused in plain words.
    std::string bent = old;
    bent[bent.size() / 2] = bent[bent.size() / 2] == 'A' ? 'B' : 'A';
    CHECK(Conquest::load(continent(), bent, &why) == nullptr);
    CHECK(Conquest::load(continent(), "ILC7." + old.substr(5), &why) == nullptr);
    CHECK(why == "saved by another version of the game");
    std::printf("  an ILC8 save of %d squads and %d men loaded, played a day and saved as ILC9\n", armies, men);
}

// Fire is the land's and is kept (layout 9): what burns goes on burning in the loaded game as in the one that saved it,
// burnt ground stays burnt, fallen trees stay down. A bottle broken in a wood, saved twelve seconds in.
TEST(a_conquest_saved_in_mid_fire_loads_burning_the_same) {
    Conquest c(continent(), 77);
    c.prepareWorld();
    days(c, 1);
    World& w = *c.presentedWorld();
    const Region& rg = *w.region();
    // A tree with woods all about it.
    Vec3 at;
    bool found = false;
    for (size_t k = 0; k < rg.obstacles().size() && !found; k += 7) {
        const Obstacle& o = rg.obstacles()[k];
        if (o.kind != Obstacle::Kind::Pine && o.kind != Obstacle::Kind::Oak) continue;
        bool woods = true;
        for (int64_t dy = -24; dy <= 24 && woods; dy += 8)
            for (int64_t dx = -24; dx <= 24 && woods; dx += 8) woods = rg.groundAt(o.pos.x + Fixed::fromInt(dx), o.pos.y + Fixed::fromInt(dy)) == Ground::Forest;
        int trees = 0;
        if (woods)
            for (const Obstacle& t : rg.obstacles())
                trees += (t.kind == Obstacle::Kind::Pine || t.kind == Obstacle::Kind::Oak) && (t.pos - o.pos).flat().lengthSq() < Fixed::fromInt(100);
        if (woods && trees >= 4) found = true, at = o.pos + Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()};
    }
    CHECK(found);
    CHECK(w.lightFire(at) != 0);
    for (int t = 0; t < 12 * kTicksPerSecond; ++t) c.step();
    CHECK(!w.fireCells().empty() && !w.sceneryFires().empty());
    const std::string text = c.save();
    // (The save leaves the game that made it as the load will find it: its world cleared, its fire still burning.)
    const size_t alight = w.fireCells().size(), burnt = w.burntGround().size(), scenery = w.sceneryFires().size(), pools = w.firePools().size();
    CHECK(alight > 20 && pools >= 1 && scenery >= 1);
    std::string why;
    std::unique_ptr<Conquest> r = Conquest::load(continent(), text, &why);
    CHECK(r != nullptr);
    if (!r) {
        std::printf("  load refused: %s\n", why.c_str());
        return;
    }
    const World& rw = *r->world();
    CHECK(r->checksum() == c.checksum() && rw.fireSum() == w.fireSum() && rw.fireSum() != 0);
    CHECK(rw.fireCells().size() == alight && rw.burntGround().size() == burnt && rw.sceneryFires().size() == scenery && rw.firePools().size() == pools);
    CHECK(r->save() == text);
    // Both burn on: the same every second, to the end of the fire and a while past it.
    bool same = true;
    int secs = 0, fell = 0, relit = 0;
    std::set<int32_t> felled;
    for (; secs < 240 && same; ++secs) {
        for (int t = 0; t < kTicksPerSecond; ++t) {
            c.step();
            r->step();
            // (was: every Fall counted. A trunk hung on a tree comes down again when that one falls: the trees are counted.)
            for (const FireEvent& e : w.fireEvents()) {
                if (e.kind == FireEvent::Kind::Fall && felled.insert(e.obstacle).second) ++fell;
                relit += e.kind == FireEvent::Kind::Rekindle;
            }
        }
        same = c.checksum() == r->checksum() && w.fireSum() == rw.fireSum();
    }
    std::printf("  saved with %zu squares alight, %zu burnt, %zu trees and shrubs caught, in %zu characters; both burned on the same for %d s (%d trees fell, %d relit the ground), %zu m2 burnt in the end\n",
                alight, burnt, scenery, text.size(), secs, fell, relit, w.burntGround().size());
    CHECK(same);
    CHECK(fell >= 1 && w.burntGround().size() > alight && w.burntGround().size() == rw.burntGround().size());
    // Saved again when it is out: the burnt ground and the fallen trees are in it.
    const std::string after = c.save();
    std::unique_ptr<Conquest> again = Conquest::load(continent(), after, &why);
    CHECK(again != nullptr);
    if (!again) return;
    CHECK(again->checksum() == c.checksum() && again->world()->burntGround().size() == w.burntGround().size());
    CHECK(again->world()->burntAt(at) && !again->world()->canBurn(at));
    size_t down = 0;
    for (const SceneryFire& s : again->world()->sceneryFires()) down += s.state == SceneryFire::State::Out || s.state == SceneryFire::State::Fallen;
    CHECK(down >= static_cast<size_t>(fell));
}

// A save of the layout before fire was kept (layout 8) loads as it was written: nothing burning, nothing burnt; it
// plays on and is saved in today's layout. The old save is made here from today's of a game with no fire and nobody
// given the fire option, which differs from it by the layout's number (the first byte) and by seven empty counts
// before the checksum (the fire's four, layout 9; the fire option's three, layout 10): so it is byte for byte what the
// game wrote before. (A kept file of layout 9, written by the build that was live when fire came, is the next
// test's.) One thing is not as the game of today that it was made from:
// a save from before the fire option is of a game in which every rider carried a bottle and every archer fire arrows,
// so its light cavalry and archers load with the option (tests/test_fire_option.cpp has the test of that).
namespace {
const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
std::vector<uint8_t> unBase64(const std::string& in, size_t from) {
    std::vector<uint8_t> out;
    uint32_t acc = 0;
    int bits = 0;
    for (size_t k = from; k < in.size() && in[k] != '='; ++k) {
        const char* at = std::strchr(kB64, in[k]);
        acc = (acc << 6) | static_cast<uint32_t>(at - kB64);
        if ((bits += 6) >= 8) out.push_back(static_cast<uint8_t>(acc >> (bits -= 8)));
    }
    return out;
}
std::string base64(const std::vector<uint8_t>& in) {
    std::string out;
    for (size_t k = 0; k < in.size(); k += 3) {
        const uint32_t n = (static_cast<uint32_t>(in[k]) << 16) | (k + 1 < in.size() ? static_cast<uint32_t>(in[k + 1]) << 8 : 0u) | (k + 2 < in.size() ? in[k + 2] : 0u);
        out += kB64[(n >> 18) & 63];
        out += kB64[(n >> 12) & 63];
        out += k + 1 < in.size() ? kB64[(n >> 6) & 63] : '=';
        out += k + 2 < in.size() ? kB64[n & 63] : '=';
    }
    return out;
}
// Today's save of a game with no fire, as the layout before fire had it ("" if it is not such a save).
std::string asLayout8(const std::string& today) {
    std::vector<uint8_t> bytes = unBase64(today, 5);
    if (bytes.size() < 32 || bytes[0] != 11) return {};  // (today's layout: was 10 before a fallen tree's pose was kept)
    bytes.resize(bytes.size() - 8);  // (the seal)
    size_t sum = bytes.size() - 1;   // the checksum's first byte: those before its last all carry on
    while (sum > 0 && (bytes[sum - 1] & 0x80)) --sum;
    if (sum < 7) return {};
    for (size_t k = 1; k <= 7; ++k)
        if (bytes[sum - k]) return {};
    bytes.erase(bytes.begin() + static_cast<std::ptrdiff_t>(sum) - 7, bytes.begin() + static_cast<std::ptrdiff_t>(sum));
    bytes[0] = 8;
    StateHasher h;
    for (const uint8_t b : bytes) h.addU64(b);
    for (int k = 0; k < 8; ++k) bytes.push_back(static_cast<uint8_t>(h.value() >> (8 * k)));
    return today.substr(0, 5) + base64(bytes);
}
}  // namespace

TEST(a_save_of_the_layout_before_fire_was_kept_loads_with_nothing_burning) {
    Conquest was(continent(), 31, Conquest::Setup{4, static_cast<uint8_t>((1u << 0) | (1u << 3))});
    was.setHuman(4, true);
    days(was, 1);
    const std::string today = was.save();
    const std::string old = asLayout8(today);
    CHECK(old.size() > 10000 && old.size() < today.size() + 4 && old != today);
    std::string why;
    std::unique_ptr<Conquest> c = Conquest::load(continent(), old, &why);
    CHECK(c != nullptr);
    if (!c) {
        std::printf("  the save was refused: %s\n", why.c_str());
        return;
    }
    // The same game: its day, its gold, its towns, every squad and man of it (and its riders and archers with the fire
    // option they had before it was one: the one thing its checksum of today differs by).
    CHECK(c->tick() == was.tick() && c->stacks().size() == was.stacks().size());
    for (size_t k = 0; k < c->sides().size(); ++k) CHECK(c->sides()[k].gold == was.sides()[k].gold);
    for (size_t k = 0; k < c->stacks().size() && k < was.stacks().size(); ++k) {
        const Conquest::Stack &a = c->stacks()[k], &b = was.stacks()[k];
        CHECK(a.id == b.id && a.owner == b.owner && a.cx == b.cx && a.cy == b.cy && a.armies.size() == b.armies.size());
        for (size_t j = 0; j < a.armies.size() && j < b.armies.size(); ++j)
            CHECK(a.armies[j].id == b.armies[j].id && a.armies[j].type == b.armies[j].type && a.armies[j].soldiers == b.armies[j].soldiers && a.armies[j].fire == fireOption(a.armies[j].type) && !b.armies[j].fire);
    }
    CHECK(c->world() != nullptr && c->world()->fireSum() == 0 && c->world()->fireCells().empty() && c->world()->burntGround().empty());
    // It plays on, and is saved in today's layout.
    for (int k = 0; k < Conquest::kTicksPerDay / 2; ++k) c->step();
    const std::string now = c->save();
    std::unique_ptr<Conquest> r = Conquest::load(continent(), now, &why);
    CHECK(r != nullptr);
    if (!r) return;
    CHECK(r->checksum() == c->checksum() && r->save() == now);
    // A layout it does not know is refused in plain words.
    std::vector<uint8_t> next = unBase64(today, 5);
    next.resize(next.size() - 8);
    next[0] = 12;  // (was 11, before layout 11 kept a fallen tree's pose)
    StateHasher h;
    for (const uint8_t b : next) h.addU64(b);
    for (int k = 0; k < 8; ++k) next.push_back(static_cast<uint8_t>(h.value() >> (8 * k)));
    CHECK(Conquest::load(continent(), today.substr(0, 5) + base64(next), &why) == nullptr && why == "saved by another version of the game");
    std::printf("  a save of the layout before fire (%zu characters) loaded, played half a day and saved in today's (%zu)\n", old.size(), now.size());
}

// A save of the build that was live on 15 November (6250d6a), as it lay in players' slots that day. The builds after it
// must load it, whatever they have changed: the island (a wood and a hill set west of Oakhaven Ford the same day), how
// a man is stood up in the world, what of him is hashed. It loads, is the game it was, plays on, and is saved in
// today's layout. (The build of that afternoon refused it as "damaged (its checksum does not match)": the save's last
// number is the saving build's own checksum of the land and the world, which no later build reckons alike.)
extern const char* const kConquestLive;
TEST(a_save_of_the_build_that_was_live_loads_and_plays_on) {
    const std::string live = kConquestLive;
    CHECK(live.compare(0, 5, "ILC9.") == 0 && live.size() > 10000);
    std::string why;
    std::unique_ptr<Conquest> c = Conquest::load(continent(), live, &why);
    CHECK(c != nullptr);
    if (!c) {
        std::printf("  the live build's save was refused: %s\n", why.c_str());
        return;
    }
    // As it was saved: a day and a half in, seed 77, the Sylvaran Elves (the player) against two lords.
    CHECK(c->tick() == 5400 && c->day() == 1 && c->seed() == 77 && c->setup().player == 4);
    int armies = 0, men = 0, placed = 0;
    for (const Conquest::Stack& s : c->stacks())
        for (const Army& a : s.armies) {
            ++armies;
            men += a.soldiers;
            for (const Man& m : a.men) placed += m.alive() && m.unit != 0;
        }
    CHECK(armies > 20 && men > 200);
    CHECK(placed >= men);  // every living man stands in the world
    for (int k = 0; k < Conquest::kTicksPerDay; ++k) c->step();
    CHECK(c->day() == 2);
    const std::string now = c->save();
    std::unique_ptr<Conquest> r = Conquest::load(continent(), now, &why);
    CHECK(r != nullptr);
    if (!r) return;
    CHECK(r->checksum() == c->checksum() && r->save() == now);
    // Damage to it is still caught, by the bytes' seal.
    std::string bent = live;
    bent[bent.size() / 2] = bent[bent.size() / 2] == 'A' ? 'B' : 'A';
    CHECK(Conquest::load(continent(), bent, &why) == nullptr);
    std::printf("  the live build's save of %d squads and %d men loaded, played a day and was saved again\n", armies, men);
}

// Who plays (Conquest::Setup): the chosen faction is side 0, the chosen computer lords are the other sides, and
// every faction left out is not in the game: neutral towns, no lord, no AI.
TEST(a_game_with_one_chosen_enemy_has_the_other_lords_out_of_it) {
    const Conquest::Setup setup{0, static_cast<uint8_t>(1u << 3)};
    Conquest c(continent(), 5, setup);
    c.setComputerDifficulty(Difficulty::Hard);
    c.setHuman(0, true);
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const uint8_t faction = continent().cities()[i].owner;
        const uint8_t owner = c.cities()[i].owner;
        if (faction == 0 || faction == 3) CHECK(owner == faction);
        else CHECK(owner == Conquest::kNeutral);  // a lord left out: a plain town
    }
    for (const Conquest::Stack& s : c.stacks()) CHECK(s.owner == 0 || s.owner == 3 || s.owner == Conquest::kNeutral);
    // Neutral garrisons stand where their capitals were.
    int garrisoned = 0;
    for (const Conquest::Stack& s : c.stacks()) garrisoned += s.owner == Conquest::kNeutral && s.garrison;
    CHECK(garrisoned >= static_cast<int>(c.cities().size()) - 2 * 8);
    days(c, 20);
    for (uint8_t side : {1, 2, 4, 5, 6, 7}) {
        CHECK(!c.sides()[side].alive);
        CHECK(c.citiesOwned(side) == 0);
        for (const Conquest::Stack& s : c.stacks()) CHECK(s.owner != side);  // no army was ever raised or marched for them
    }
    CHECK(c.sides()[3].alive);
    CHECK(c.winner() == 0);
    // With no enemy chosen there is nobody to beat: the game does not end on the first day.
    Conquest alone(continent(), 5, Conquest::Setup{0, 0});
    alone.setHuman(0, true);
    days(alone, 3);
    CHECK(alone.winner() == 0);
    CHECK(alone.sides()[0].alive);
}

TEST(the_player_can_start_as_any_faction) {
    const Conquest::Setup setup{4, static_cast<uint8_t>((1u << 0) | (1u << 6))};
    Conquest c(continent(), 9, setup);
    c.setHuman(0, true);
    CHECK(c.factionOf(0) == 4);
    CHECK(c.factionOf(4) == 0);
    CHECK(c.sides()[0].name == Continent::factions()[4].name);  // side 0 plays the Sylvaran Elves, and is still blue
    CHECK(c.sides()[4].name == Continent::factions()[0].name);
    // Their capital is side 0's, with the hero in it; the Aurelian Throne is now side 4's, and in the game.
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const uint8_t faction = continent().cities()[i].owner;
        const uint8_t owner = c.cities()[i].owner;
        if (faction == 4) CHECK(owner == 0);
        else if (faction == 0) CHECK(owner == 4);
        else if (faction == 6) CHECK(owner == 6);
        else CHECK(owner == Conquest::kNeutral);
    }
    bool hero = false;
    for (const Conquest::Stack& s : c.stacks())
        if (s.owner == 0)
            for (const Army& a : s.armies) hero = hero || a.hero();
    CHECK(hero);
    CHECK(c.sides()[0].gold == 250);  // the Sylvarans' purse
}

TEST(who_plays_is_saved_with_the_game_and_old_saves_are_refused) {
    const Conquest::Setup setup{2, static_cast<uint8_t>((1u << 5) | (1u << 7))};
    Conquest c(continent(), 31, setup);
    c.setHuman(0, true);
    days(c, 3);
    const std::string text = c.save();
    std::string why;
    std::unique_ptr<Conquest> r = Conquest::load(continent(), text, &why);
    CHECK(r != nullptr);
    if (!r) return;
    CHECK(r->setup().player == 2);
    CHECK(r->setup() == c.setup());
    CHECK(r->checksum() == c.checksum());
    CHECK(r->save() == text);
    for (uint8_t side : {1, 3, 4, 6}) CHECK(!r->sides()[side].alive);
    // A game saved before the choice existed ("ILC3.") is refused, as another version's.
    std::string old = text;
    old[3] = '3';
    CHECK(Conquest::load(continent(), old, &why) == nullptr);
    CHECK(why == "saved by another version of the game");
}

// Player intent is an ordered, stamped Order applied inside step(): the same Orders replayed over the same saved game
// give the same game, whether the game was carried on from memory or read back from the save.
TEST(the_same_orders_over_the_same_save_give_the_same_game) {
    Conquest c(continent(), 21);
    c.setHuman(0, true);
    days(c, 2);
    const std::string text = c.save();
    const auto play = [&](Conquest& g) {
        int32_t capital = -1;
        for (size_t i = 0; i < g.cities().size(); ++i)
            if (g.cities()[i].owner == 0) capital = static_cast<int32_t>(i);
        uint32_t stack = 0;
        for (const Conquest::Stack& s : g.stacks())
            if (s.owner == 0 && !s.garrison) stack = s.id;
        const Conquest::Stack* st0 = g.findStack(stack);
        const int32_t sx = st0 ? st0->cx : 0, sy = st0 ? st0->cy : 0;
        Conquest::Order produce;
        produce.kind = Conquest::Order::Kind::Produce;
        produce.a = capital;
        produce.b = 0;
        g.submit(produce);
        for (int t = 0; t < 900; ++t) {
            if (t == 300 && st0) {
                Conquest::Order move;
                move.kind = Conquest::Order::Kind::Move;
                move.stack = stack;
                move.a = std::min(sx + 6, g.width() - 1);
                move.b = sy;
                g.submit(move);
            }
            g.step();
        }
    };
    Conquest a(continent(), 21);
    a.setHuman(0, true);
    days(a, 2);
    (void)a.save();  // (saving settles the stacks, so the one that carries on is saved at the same moment)
    std::unique_ptr<Conquest> b = Conquest::load(continent(), text, nullptr), d = Conquest::load(continent(), text, nullptr);
    CHECK(b != nullptr && d != nullptr);
    if (!b || !d) return;
    play(a);
    play(*b);
    play(*d);
    CHECK(a.checksum() == b->checksum());
    CHECK(b->checksum() == d->checksum());
    // And the Orders matter: without them the game is another.
    Conquest none(continent(), 21);
    none.setHuman(0, true);
    days(none, 2);
    (void)none.save();
    for (int t = 0; t < 900; ++t) none.step();
    CHECK(none.checksum() != a.checksum());
}

// A paused clock holds an Order: submitting while paused and then stepping is the same game as submitting and stepping.
TEST(an_order_submitted_while_paused_waits_for_the_step) {
    const auto make = [] {
        auto c = std::make_unique<Conquest>(continent(), 21);
        c->setHuman(0, true);
        days(*c, 1);
        return c;
    };
    std::unique_ptr<Conquest> a = make(), b = make();
    int32_t capital = -1;
    for (size_t i = 0; i < a->cities().size(); ++i)
        if (a->cities()[i].owner == 0) capital = static_cast<int32_t>(i);
    Conquest::Order produce;
    produce.kind = Conquest::Order::Kind::Produce;
    produce.a = capital;
    a->submit(produce);
    const uint64_t before = a->checksum();
    CHECK(before == b->checksum());  // nothing happens until a step runs
    for (int t = 0; t < 300; ++t) {
        a->step();
        if (t == 0) {
            b->submit(produce);
            CHECK(b->checksum() == before);
        }
        b->step();
    }
    // (a queued the Order for tick+1 before its first step, b one step later: only a's lands on the first step)
    CHECK(a->checksum() != b->checksum() || a->tick() == b->tick());
    Conquest::Order later = produce;
    later.tick = a->tick() + 5;
    a->submit(later);
    b->submit(later);
    for (int t = 0; t < 10; ++t) a->step(), b->step();
    CHECK(a->checksum() == b->checksum());  // an Order for a chosen tick is the same wherever it was submitted from
}

// What the player asks of the game reaches the simulation only as an Order, applied inside the step: a production, a
// march, an army sent home (the mutators themselves are private to the Conquest and its tests).
TEST(the_players_orders_reach_the_simulation_only_through_submit) {
    Conquest c(continent(), 5);
    c.setHuman(0, true);
    const int32_t capital = capitalOf(c, 0);
    CHECK(capital >= 0);
    const Conquest::Stack* home = nullptr;
    for (const Conquest::Stack& s : c.stacks())
        if (s.owner == 0 && !s.garrison) home = &s;
    CHECK(home != nullptr);
    if (capital < 0 || !home) return;
    const uint32_t stack = home->id;
    const size_t armies = home->armies.size();
    CHECK(armies >= 2);
    Conquest::Order produce;
    produce.kind = Conquest::Order::Kind::Produce;
    produce.a = capital;
    produce.b = 1;
    c.submit(produce);
    Conquest::Order disband;
    disband.kind = Conquest::Order::Kind::Disband;
    disband.stack = stack;
    disband.a = static_cast<int32_t>(home->armies.back().id);
    c.submit(disband);
    Conquest::Order move;
    move.kind = Conquest::Order::Kind::Move;
    move.stack = stack;
    move.a = std::min(home->cx + 4, c.width() - 1);
    move.b = home->cy;
    c.submit(move);
    CHECK(c.cities()[static_cast<size_t>(capital)].producing != 1);  // nothing is applied until the step
    CHECK(c.findStack(stack)->path.empty());
    c.step();
    CHECK(c.cities()[static_cast<size_t>(capital)].producing == 1);
    CHECK(c.findStack(stack) != nullptr && c.findStack(stack)->armies.size() == armies - 1);
    CHECK(c.findStack(stack) != nullptr && !c.findStack(stack)->path.empty());
}

TEST(a_gate_the_player_holds_open_or_shut_is_saved_with_the_game) {
    // His hand on a gate is his choice, not a moment of the fight: a save carries it, and the loaded game is the saved one.
    Conquest c(continent(), 9);
    c.setHuman(0, true);
    c.prepareWorld();
    const World& w = *c.world();
    size_t gate = w.gates().size();
    for (size_t i = 0; i < w.gates().size(); ++i)
        if (w.gates()[i].holder == 0) gate = i;
    CHECK(gate < w.gates().size());
    if (gate >= w.gates().size()) return;
    Conquest::Order o;
    o.kind = Conquest::Order::Kind::Command;
    o.side = 0;
    o.command = Command{0, kNoEntity, Command::Type::SetGate, {}};
    o.command.objectIndex = static_cast<int32_t>(gate);
    o.command.gatePin = Command::GatePin::Shut;
    c.submit(o);
    c.step();
    CHECK(w.gates()[gate].pin == Command::GatePin::Shut);
    std::string why;
    const std::string text = c.save();
    std::unique_ptr<Conquest> r = Conquest::load(continent(), text, &why);
    CHECK(r != nullptr);
    if (!r) return;
    CHECK(r->world()->gates()[gate].pin == Command::GatePin::Shut);
    CHECK(r->checksum() == c.checksum());
    for (int t = 0; t < 600; ++t) c.step(), r->step();
    CHECK(r->checksum() == c.checksum());
}

// A save keeps everything the checksum hashes: at several days on several seeds (stacks afloat and gates swinging among
// them) the loaded conquest has the checksum of the one saved, and both go on the same for 200 ticks and for a day.
TEST(a_save_round_trips_everything_the_checksum_hashes_on_many_seeds_and_days) {
    int afloat = 0, swinging = 0, saves = 0;
    for (const uint64_t seed : {2, 5, 7, 11, 77, 123}) {
        Conquest c(continent(), seed);
        for (int day = 0; day < 16; ++day) {
            days(c, 1);
            if (day != 3 && day != 8 && day != 13 && day != 15) continue;
            if (day == 8) c.setHuman(0, true);
            for (const Conquest::Stack& s : c.stacks()) afloat += s.boat != 0;
            if (c.world())
                for (const GateState& g : c.world()->gates()) swinging += g.mode != GateState::Mode::Shut || g.openUntil > 0;
            const std::string text = c.save();
            std::string why;
            std::unique_ptr<Conquest> r = Conquest::load(continent(), text, &why);
            if (!r) std::printf("  seed %llu day %d: refused: %s\n", static_cast<unsigned long long>(seed), day + 1, why.c_str());
            CHECK(r != nullptr);
            if (!r) continue;
            ++saves;
            CHECK(r->checksum() == c.checksum());
            for (int t = 0; t < 200; ++t) c.step(), r->step();
            CHECK(r->checksum() == c.checksum());
            days(c, 1);
            days(*r, 1);
            CHECK(r->checksum() == c.checksum());
            ++day;  // (the day just played)
        }
    }
    std::printf("  %d saves round-tripped (stacks afloat seen: %d, gates not shut or asked open: %d)\n", saves, afloat, swinging);
    CHECK(saves >= 20);
    CHECK(swinging > 0);
}

// A stack afloat on a long voyage, saved on the way: its men are the boat's, and what the checksum hashes of them
// (where they were last on land, px and py) comes back.
TEST(a_save_on_a_voyage_carries_the_stack_afloat_exactly) {
    Conquest c(continent(), 3);
    for (size_t side = 0; side < c.sides().size(); ++side) c.setHuman(static_cast<uint8_t>(side), true);
    int32_t from = -1, to = -1;
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const Conquest::CityState& s = c.cities()[i];
        if (!s.port) continue;
        // (From the north-west-most port, the Isle of the Seer's, which can only be left by sea, to the south-most.)
        if (from < 0 || s.cy - s.cx > c.cities()[static_cast<size_t>(from)].cy - c.cities()[static_cast<size_t>(from)].cx) from = static_cast<int32_t>(i);
        if (to < 0 || s.cy < c.cities()[static_cast<size_t>(to)].cy) to = static_cast<int32_t>(i);
    }
    CHECK(from >= 0 && to >= 0 && from != to);
    if (from < 0 || to < 0) return;
    const uint32_t id = c.grant(from, 0, UnitType::LightInfantry, 4);
    CHECK(ConquestOrders::buildBoat(c, from));
    days(c, Conquest::kBoatDays + 1);
    CHECK(ConquestOrders::embark(c, id));
    CHECK(ConquestOrders::move(c, id, c.cities()[static_cast<size_t>(to)].cx, c.cities()[static_cast<size_t>(to)].cy));
    int saves = 0;
    for (int hours = 0; hours < 6; ++hours) {
        for (int t = 0; t < Conquest::kTicksPerDay / 2; ++t) c.step();
        const Conquest::Stack* s = c.findStack(id);
        if (!s || !s->boat) continue;
        const std::string text = c.save();
        std::string why;
        std::unique_ptr<Conquest> r = Conquest::load(continent(), text, &why);
        if (!r) std::printf("  voyage save refused: %s\n", why.c_str());
        CHECK(r != nullptr);
        if (!r) continue;
        ++saves;
        CHECK(r->checksum() == c.checksum());
        for (int t = 0; t < 200; ++t) c.step(), r->step();
        CHECK(r->checksum() == c.checksum());
    }
    CHECK(saves >= 2);
}

// A man's queue of orders is kept in a save (since ILC8): the orders behind his own come back on the man put back in the world,
// and the loaded game carries on as the saved one does. The order he was walking is a moment and is not kept (a save puts
// every man back standing), so the first of his queue begins; an attack on a soldier names a unit of the world's, which
// are made anew, so it is not kept either.
TEST(the_orders_queued_behind_a_mans_own_are_saved_with_the_game) {
    Conquest c(continent(), 9);
    c.setHuman(0, true);
    c.prepareWorld();
    const World& w = *c.world();
    uint32_t unit = 0, manId = 0;
    for (const Conquest::Stack& s : c.stacks())
        if (s.owner == 0 && unit == 0)
            for (const Army& a : s.armies)
                for (const Man& m : a.men)
                    if (unit == 0 && m.alive() && m.unit) unit = m.unit, manId = m.id;
    CHECK(unit != 0);
    if (unit == 0) return;
    const Vec3 here = w.findUnit(unit)->pos;
    const auto give = [&](Command cmd, bool queue) {
        cmd.queue = queue;
        Conquest::Order o;
        o.kind = Conquest::Order::Kind::Command;
        o.side = 0;
        o.command = cmd;
        c.submit(o);
    };
    const Vec3 a = here + Vec3{Fixed::fromInt(30), Fixed::zero(), Fixed::zero()};
    const Vec3 b = here + Vec3{Fixed::fromInt(30), Fixed::fromInt(30), Fixed::zero()};
    const Vec3 d = here + Vec3{Fixed::zero(), Fixed::fromInt(30), Fixed::zero()};
    give(Command{0, unit, Command::Type::Move, a}, false);
    give(Command{0, unit, Command::Type::Move, b}, true);
    give(Command{0, unit, Command::Type::Move, d}, true);
    c.step();
    CHECK(w.findUnit(unit)->queue.size() == 2);
    const std::string text = c.save();
    CHECK(text.compare(0, 5, "ILC9.") == 0);
    std::string why;
    std::unique_ptr<Conquest> r = Conquest::load(continent(), text, &why);
    if (!r) std::printf("  load refused: %s\n", why.c_str());
    CHECK(r != nullptr);
    if (!r) return;
    // His unit may be numbered anew; find him by his man's id.
    uint32_t newUnit = 0;
    for (const Conquest::Stack& s : r->stacks())
        for (const Army& ar : s.armies)
            for (const Man& m : ar.men)
                if (m.id == manId) newUnit = m.unit;
    CHECK(newUnit != 0);
    if (newUnit == 0) return;
    // In the saved game itself and in the loaded one: what was behind his order is still behind it, in order.
    for (const Conquest* g : {static_cast<const Conquest*>(&c), static_cast<const Conquest*>(r.get())}) {
        uint32_t u = 0;
        for (const Conquest::Stack& s : g->stacks())
            for (const Army& ar : s.armies)
                for (const Man& m : ar.men)
                    if (m.id == manId) u = m.unit;
        const Unit* mu = g->world()->findUnit(u);
        CHECK(mu != nullptr);
        if (!mu) continue;
        CHECK(mu->queue.size() == 2);
        if (mu->queue.size() == 2) {
            CHECK(mu->queue[0].target.x == b.x && mu->queue[0].target.y == b.y);
            CHECK(mu->queue[1].target.x == d.x && mu->queue[1].target.y == d.y);
        }
    }
    CHECK(r->checksum() == c.checksum());
    CHECK(r->save() == text);
    for (int t = 0; t < 900; ++t) c.step(), r->step();
    CHECK(r->checksum() == c.checksum());
}
