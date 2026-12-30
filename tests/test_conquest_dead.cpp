// Old battlefields that wake (engine/sim/src/conquest_dead.cpp) and the sun's own time.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cmath>
#include <memory>
#include <set>

#include "conquest_orders.h"
#include "illyria/sim/conquest.h"
#include "test.h"

using namespace illyria::sim;
using C = Conquest;

namespace {

const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

// Open ground far from any town: the cell there with plains all round it.
void openCell(const C& c, int32_t& x, int32_t& y) {
    int32_t best = -1;
    for (int32_t cy = 4; cy < c.height() - 4; ++cy)
        for (int32_t cx = 4; cx < c.width() - 4; ++cx) {
            bool plain = true;
            for (int32_t dy = -2; dy <= 2 && plain; ++dy)
                for (int32_t dx = -2; dx <= 2 && plain; ++dx) plain = c.terrainAt(cx + dx, cy + dy) == Lay::Plain;
            if (!plain) continue;
            int32_t near = 1000;
            for (const C::CityState& t : c.cities()) near = std::min(near, std::max(std::abs(t.cx - cx), std::abs(t.cy - cy)));
            if (near > best) best = near, x = cx, y = cy;
        }
}

struct Scene {
    std::unique_ptr<C> c = std::make_unique<C>(continent(), 7, C::Setup{0, 0x02});
    int32_t x = 0, y = 0;
    uint32_t mine = 0, theirs = 0;
    Scene() {
        for (uint8_t s = 0; s < c->sides().size(); ++s) c->setHuman(s, true);  // (nobody marches in)
        openCell(*c, x, y);
        // (No castle's bowmen by: men who bury the dead under a foe's walls are another matter.)
        for (const C::Stack& n : std::vector<C::Stack>(c->stacks()))
            if (std::abs(n.cx - x) < 8 && std::abs(n.cy - y) < 8) ConquestOrders::stack(*c, n.id).armies.clear();
        mine = c->raise(0, x, y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry});
        theirs = c->raise(1, x, y, {UnitType::LightInfantry, UnitType::LightInfantry});
        for (int t = 0; t < 90 * C::kTicksPerSecond && c->findStack(theirs); ++t) c->step();
    }
    const C::Field* field() const { return c->fields().empty() ? nullptr : &c->fields().front(); }
    void steps(int32_t n) { for (int32_t k = 0; k < n; ++k) c->step(); }
    // The clock put on to just before the first moment of this light at or after `from`.
    void until(int32_t at, uint32_t from) {
        const uint32_t round = static_cast<uint32_t>(C::kSunTicks);
        uint32_t t = from / round * round + static_cast<uint32_t>(at);
        if (t < from) t += round;
        ConquestOrders::tick(*c) = t - 1;
    }
};

int32_t menOf(const C& c, uint32_t stack) {
    int32_t n = 0;
    if (const C::Stack* s = c.findStack(stack))
        for (const Army& a : s->armies)
            for (const Man& m : a.men) n += m.alive();
    return n;
}

bool told(const C& c, const char* what) {
    return std::any_of(c.deeds().begin(), c.deeds().end(), [&](const C::Deed& d) { return d.side == 0 && d.text.find(what) != std::string::npos; });
}

}  // namespace

TEST(the_sun_goes_round_in_four_days_of_the_calendar) {
    int32_t in[4] = {};
    C c(continent(), 7, C::Setup{0, 0x02});
    CHECK(c.light() == C::Light::Day);
    for (int32_t t = 0; t < C::kSunTicks; t += 10) {
        ConquestOrders::tick(c) = static_cast<uint32_t>(t);
        in[static_cast<int>(c.light())] += 10;
    }
    std::printf("  day %d s, dusk %d s, night %d s, dawn %d s\n", in[0] / 30, in[1] / 30, in[2] / 30, in[3] / 30);
    CHECK(in[0] > in[2] && in[2] >= 120 * 30 && in[1] > 0 && in[3] > 0);
}

TEST(an_old_battlefield_wakes_at_night_and_its_dead_are_who_they_were) {
    Scene s;
    C& c = *s.c;
    CHECK(s.field() != nullptr);
    if (!s.field()) return;
    std::set<uint32_t> dead;
    for (const C::Fallen& d : s.field()->lie) dead.insert(d.man);
    std::printf("  %zu lie in %zu fields, %d of the victors stand\n", dead.size(), c.fields().size(), menOf(c, s.mine));
    CHECK(static_cast<int32_t>(dead.size()) >= C::kWakeLeast);
    CHECK(c.unrest(*s.field()) == C::Unrest::Quiet);
    // The victors are sent home, so that nobody stands on the field.
    while (c.findStack(s.mine)) ConquestOrders::disband(c, s.mine, c.findStack(s.mine)->armies.front().id);
    // The first night they lie still: it is too soon.
    s.until(C::kNightAt, c.tick());
    s.steps(C::kThinkTicks * 2);
    CHECK(c.light() == C::Light::Night && s.field() && s.field()->stack == 0);
    // The crows come first.
    ConquestOrders::tick(c) = c.wakesAt(*s.field()) - C::kOmenTicks;
    s.steps(C::kThinkTicks * 2);
    CHECK(c.unrest(*s.field()) == C::Unrest::Uneasy && told(c, "Crows gather"));
    // Then the first nightfall after their time.
    s.until(C::kNightAt, c.wakesAt(*s.field()));
    s.steps(C::kThinkTicks * 2);
    CHECK(c.unrest(*s.field()) == C::Unrest::Risen && told(c, "The dead have risen"));
    const C::Stack* up = c.findStack(s.field()->stack);
    CHECK(up != nullptr);
    if (!up) return;
    CHECK(up->owner == C::kNeutral && static_cast<size_t>(menOf(c, up->id)) == dead.size());
    for (const Army& a : up->armies)
        for (const Man& m : a.men) CHECK(dead.count(m.id) == 1 && a.type == UnitType::Undead);
    // Saved in the middle of the night, and loaded: the same night.
    std::string why;
    const std::string text = c.save();
    std::unique_ptr<C> again = C::load(continent(), text, &why);
    CHECK(again != nullptr);
    if (again) {
        CHECK(again->checksum() == c.checksum());
        for (int t = 0; t < 300; ++t) c.step(), again->step();
        CHECK(again->checksum() == c.checksum());
    }
    // At dawn they lie down, and the next night they are up again.
    s.until(C::kDawnAt, c.tick());
    s.steps(C::kThinkTicks * 2);
    CHECK(s.field() && s.field()->stack == 0 && s.field()->lie.size() == dead.size());
    for (const C::Stack& st : c.stacks()) CHECK(st.field == 0);
    s.until(C::kNightAt, c.tick());
    s.steps(C::kThinkTicks * 2);
    CHECK(s.field() && s.field()->stack != 0);
    // A strong company comes for them: put down to the last, they never rise again.
    const uint32_t hunters = c.raise(0, s.x, s.y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::Warrior, UnitType::Warrior});
    const int32_t before = C::squadSize(UnitType::HeavyInfantry) * 3 + C::squadSize(UnitType::Warrior) * 2;
    int32_t took = 0;
    while (took < C::kDawnAt - C::kNightAt - 200 && s.field() && s.field()->stack) c.step(), ++took;
    std::printf("  %zu risen put down in %d s by %d men, who lost %d\n", dead.size(), took / 30, before, before - menOf(c, hunters));
    CHECK(took > 0 && !(s.field() && s.field()->stack));
    CHECK(menOf(c, hunters) > 0);
}

// The bodies near the first field's middle, for an order to bury them.
C::Order burial(const Scene& s, size_t most = SIZE_MAX) {
    C::Order o;
    o.kind = C::Order::Kind::Bury;
    o.side = 0;
    o.stack = s.mine;
    for (const C::Fallen& d : s.field()->lie)
        if (o.dead.size() < most) o.dead.push_back(d.man);
    return o;
}

TEST(men_told_to_bury_the_dead_walk_to_them_dig_and_lay_them_in) {
    Scene s;
    C& c = *s.c;
    CHECK(s.field() != nullptr && c.findStack(s.mine) != nullptr);
    if (!s.field() || !c.findStack(s.mine)) return;
    const std::vector<C::Fallen> lie = s.field()->lie;
    for (const C::Fallen& d : lie) CHECK(c.canBury(s.mine, d.man) && d.by == 0);
    // Nobody digs without being told, nor for another's order.
    s.steps(20 * C::kTicksPerSecond);
    CHECK(s.field() && s.field()->lie.size() == lie.size() && c.mounds().empty());
    C::Order o = burial(s);
    o.side = 1;
    c.submit(o);
    s.steps(2);
    CHECK(c.findStack(s.mine)->burying == 0);
    o.side = 0;
    c.submit(o);
    int32_t took = 0, first = 0;
    while (took < C::kTicksPerDay * 5 && s.field()) {
        c.step(), ++took;
        if (!first && !c.mounds().empty()) first = took;
    }
    std::printf("  %d men bury %zu: the first in %d s, all in %d s\n", menOf(c, s.mine), lie.size(), first / 30, took / 30);
    CHECK(!s.field() && first > 13 * 30 && first < 60 * 30 && told(c, "are buried"));
    CHECK(c.mounds().size() == lie.size() && c.findStack(s.mine)->burying == 0);
    // A mound for each, a few paces from where he lay, with room between them; and none of their bodies left on the land.
    double near = 1e9;
    for (const C::Fallen& d : lie) {
        CHECK(std::any_of(c.mounds().begin(), c.mounds().end(), [&](const C::Mound& m) { return m.man == d.man && std::hypot(m.x - d.x, m.y - d.y) < 6500; }));
        for (const C::Mound& m : c.mounds())
            for (const C::Mound& n : c.mounds())
                if (&m < &n) near = std::min(near, std::hypot(m.x - n.x, m.y - n.y));
        const Unit* body = d.unit ? c.world()->findUnit(d.unit) : nullptr;
        CHECK(!body || !body->present());
    }
    // Each is dated as it is filled in, one after another: his soul goes up then, and heather is as old as the grave.
    uint32_t last = 0;
    for (const C::Mound& m : c.mounds()) {
        CHECK(m.at >= last && m.at > 0 && m.at <= c.tick());
        last = m.at;
    }
    CHECK(c.mounds().front().at < c.mounds().back().at);
    std::printf("  the nearest two graves %.1f m apart\n", near / 1000);
    CHECK(near > 1500);
    s.until(C::kNightAt, c.tick() + 20 * C::kTicksPerDay);
    s.steps(C::kThinkTicks * 2);
    for (const C::Stack& st : c.stacks()) CHECK(st.field == 0);
}

TEST(only_the_bodies_picked_are_buried_and_an_order_elsewhere_stops_it) {
    Scene s;
    C& c = *s.c;
    if (!s.field()) return;
    const size_t lay = s.field()->lie.size();
    c.submit(burial(s, 3));
    for (int32_t t = 0; t < 120 * 30 && c.mounds().size() < 3; ++t) c.step();
    s.steps(20 * 30);
    CHECK(c.mounds().size() == 3 && s.field() && s.field()->lie.size() == lay - 3 && c.findStack(s.mine)->burying == 0);
    // Begun, saved, and the save goes on as the war does.
    c.submit(burial(s));
    s.steps(8 * 30);
    CHECK(c.findStack(s.mine)->burying != 0);
    std::string why;
    std::unique_ptr<C> b = C::load(continent(), c.save(), &why);
    CHECK(b != nullptr && b->checksum() == c.checksum() && b->mounds().size() == c.mounds().size());
    for (size_t k = 0; b && k < b->mounds().size(); ++k) CHECK(b->mounds()[k].at == c.mounds()[k].at);
    // Every layout since the dead were kept is still read, the released ones (15, 16) among them: the bodies lie there, and only from 16 on is anybody still at them.
    for (uint32_t layout = 12; layout < C::kSaveLayout; ++layout) {
        const std::unique_ptr<C> old = C::load(continent(), c.save(layout), &why);
        CHECK(old != nullptr && old->fields().size() == c.fields().size() && old->fields()[0].lie.size() == s.field()->lie.size());
        if (!old) std::printf("  layout %u: %s\n", layout, why.c_str());
        else CHECK((old->findStack(s.mine)->burying != 0) == (layout >= 16));
        // (Graves of a save from before they were dated, 18, are old ones.)
        if (old && layout >= 16) CHECK(old->mounds().size() == c.mounds().size() && old->mounds()[0].at == (layout >= 18 ? c.mounds()[0].at : 0));
    }
    // Marched off: the graves are left as they are.
    ConquestOrders::move(c, s.mine, s.x + 3, s.y);
    C::Order go;
    go.side = 0, go.stack = s.mine, go.a = s.x + 3, go.b = s.y;
    c.submit(go);
    s.steps(30);
    const size_t had = c.mounds().size();
    s.steps(20 * 30);
    CHECK(c.findStack(s.mine)->burying == 0 && c.mounds().size() == had);
    for (const C::Fallen& d : s.field()->lie) CHECK(d.by == 0);
}

namespace {

// Where the head of this dead man lies, mm on the continent; null: nowhere on the ground.
const Remain* headOf(const C& c, const C::Fallen& d) {
    for (const Remain& r : c.world()->remains())
        if (d.parts && r.whose == d.parts && r.kind == RemainKind::Head) return &r;
    return nullptr;
}
int32_t piecesOf(const C& c, uint32_t parts) {
    int32_t n = 0;
    for (const Remain& r : c.world()->remains()) n += parts && r.whose == parts && r.kind != RemainKind::None;
    return n;
}
Vec3 here(const C& c, int32_t x, int32_t y) {
    const Vec3 o = ConquestOrders::origin(c);
    Vec3 at{Fixed::fromRatio(x, 1000) - o.x, Fixed::fromRatio(y, 1000) - o.y, Fixed::zero()};
    at.z = c.world()->groundHeight(at.x, at.y);
    return at;
}
// Deep water nearest to a place (mm on the continent), a way in from its edge.
bool deepBy(const C& c, int32_t& x, int32_t& y) {
    const int32_t ox = x, oy = y;
    for (int32_t r = 10; r < 3000; r += 10)
        for (int32_t k = 0; k < 48; ++k) {
            const double a = k * 6.28318 / 48;
            const int32_t px = ox + static_cast<int32_t>(r * 1000 * std::cos(a)), py = oy + static_cast<int32_t>(r * 1000 * std::sin(a));
            if (px < 40000 || py < 40000 || px > (c.width() - 1) * C::kCell * 1000 || py > (c.height() - 1) * C::kCell * 1000) continue;
            bool deep = true;
            for (int32_t dx = -6; dx <= 6 && deep; dx += 6)
                for (int32_t dy = -6; dy <= 6 && deep; dy += 6) deep = c.world()->lostToWater(here(c, px + dx * 1000, py + dy * 1000));
            if (deep) return x = px, y = py, true;
        }
    return false;
}

// Every body of the field blown to pieces, with the victors out of the way.
void blowApart(Scene& s) {
    C& c = *s.c;
    ConquestOrders::standAt(c, s.mine, s.field()->x + 70000, s.field()->y);
    s.steps(C::kThinkTicks);
    for (const C::Fallen& d : s.field()->lie) ConquestOrders::world(c).placeSatchel(0, here(c, d.x, d.y), unitStats(UnitType::DwarfGrenadier).satchels.charge, 1);
    s.steps(12 * C::kTicksPerSecond);
}

}  // namespace

TEST(a_man_blown_apart_is_buried_by_his_head_and_walks_as_a_ghost_without) {
    Scene s;
    C& c = *s.c;
    CHECK(s.field() != nullptr && c.findStack(s.mine) != nullptr);
    if (!s.field() || !c.findStack(s.mine)) return;
    blowApart(s);
    const std::vector<C::Fallen> lie = s.field()->lie;
    size_t blown = 0;
    for (const C::Fallen& d : lie) {
        blown += d.blown;
        if (!d.blown || d.lost) continue;
        const Remain* head = headOf(c, d);
        CHECK(head != nullptr);
        const Vec3 at = here(c, d.x, d.y);
        if (head) CHECK((head->pos - at).flat().length() < Fixed::one());
    }
    std::printf("  %zu of %zu blown apart; they weigh %d\n", blown, lie.size(), C::torment(*s.field()));
    CHECK(blown >= 6);
    if (blown < 6) return;
    // Half of them have their heads buried: no piece of those is left, and nothing of theirs walks.
    std::vector<C::Fallen> first;
    for (const C::Fallen& d : lie)
        if (d.blown && !d.lost && first.size() < 3) first.push_back(d);
    C::Order o;
    o.kind = C::Order::Kind::Bury;
    o.side = 0, o.stack = s.mine;
    for (const C::Fallen& d : first) {
        o.dead.push_back(d.man);
        CHECK(piecesOf(c, d.parts) > 3);
    }
    c.submit(o);
    for (int32_t t = 0; t < 240 * 30 && c.mounds().size() < first.size(); ++t) c.step();
    CHECK(c.mounds().size() == first.size());
    for (const C::Fallen& d : first) CHECK(piecesOf(c, d.parts) == 0);
    // Saved, they are still who is whole and who is not; and a save of the last layout, which did not know, is read.
    std::string why;
    std::unique_ptr<C> b = C::load(continent(), c.save(), &why);
    CHECK(b != nullptr && b->checksum() == c.checksum());
    for (size_t k = 0; b && k < s.field()->lie.size(); ++k) CHECK(b->fields()[0].lie[k].blown == s.field()->lie[k].blown);
    // The rest are left, and rise: the whole as bones, those in pieces as ghosts, each where his head lies.
    while (c.findStack(s.mine)) ConquestOrders::disband(c, s.mine, c.findStack(s.mine)->armies.front().id);
    s.until(C::kNightAt, c.wakesAt(*s.field()));
    s.steps(C::kThinkTicks * 2);
    const C::Stack* up = s.field() ? c.findStack(s.field()->stack) : nullptr;
    CHECK(up != nullptr && told(c, "walk as ghosts"));
    if (!up) return;
    size_t ghosts = 0;
    for (const Army& a : up->armies)
        for (const Man& m : a.men) {
            const auto d = std::find_if(lie.begin(), lie.end(), [&](const C::Fallen& f) { return f.man == m.id; });
            CHECK(d != lie.end() && a.type == (d->blown ? UnitType::Ghost : UnitType::Undead));
            CHECK(std::none_of(first.begin(), first.end(), [&](const C::Fallen& f) { return f.man == m.id; }));
            ghosts += a.type == UnitType::Ghost;
        }
    CHECK(ghosts == blown - first.size());
}

TEST(a_man_whose_head_the_deep_water_has_cannot_be_buried_and_comes_up_a_wight) {
    Scene s;
    C& c = *s.c;
    CHECK(s.field() != nullptr && c.findStack(s.mine) != nullptr);
    if (!s.field() || !c.findStack(s.mine)) return;
    blowApart(s);
    int32_t wx = s.field()->x, wy = s.field()->y;
    CHECK(deepBy(c, wx, wy));
    const auto one = std::find_if(s.field()->lie.begin(), s.field()->lie.end(), [&](const C::Fallen& d) { return d.blown && !d.lost && headOf(c, d); });
    CHECK(one != s.field()->lie.end());
    if (one == s.field()->lie.end()) return;
    const C::Fallen him = *one;
    const auto now = [&]() -> const C::Fallen& { return *std::find_if(s.field()->lie.begin(), s.field()->lie.end(), [&](const C::Fallen& d) { return d.man == him.man; }); };
    CHECK(c.canBury(s.mine, him.man));
    Remain* head = const_cast<Remain*>(headOf(c, him));  // (as if thrown there)
    const Vec3 ashore = head->pos;
    head->pos = here(c, wx, wy);
    s.steps(C::kThinkTicks);
    CHECK(now().lost && std::hypot(now().x - wx, now().y - wy) < 1500 && !c.canBury(s.mine, him.man));
    // Cast up again, he can be; and lost for good, he comes up out of the water.
    head->pos = ashore;
    s.steps(C::kThinkTicks);
    CHECK(!now().lost && c.canBury(s.mine, him.man));
    head->pos = here(c, wx, wy);
    s.steps(C::kThinkTicks);
    while (c.findStack(s.mine)) ConquestOrders::disband(c, s.mine, c.findStack(s.mine)->armies.front().id);
    s.until(C::kNightAt, c.wakesAt(*s.field()));
    s.steps(C::kThinkTicks * 2);
    const C::Stack* up = s.field() ? c.findStack(s.field()->stack) : nullptr;
    CHECK(up != nullptr && told(c, "come up as wights"));
    size_t wights = 0;
    if (up)
        for (const Army& a : up->armies)
            for (const Man& m : a.men)
                if (m.id == him.man) {
                    ++wights;
                    CHECK(a.type == UnitType::Wight && m.alive() && m.unit != 0);
                    std::printf("  he comes up %.1f m from where the water had him\n", std::hypot(m.ax - wx, m.ay - wy) / 1000);
                    CHECK(std::hypot(m.ax - wx, m.ay - wy) < 12000);
                }
    CHECK(wights == 1);
    // At dawn he goes back to it.
    s.until(C::kDawnAt, c.tick());
    s.steps(C::kThinkTicks * 2);
    CHECK(s.field() && now().lost && std::hypot(now().x - wx, now().y - wy) < 1500);
}
