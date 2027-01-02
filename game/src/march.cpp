// The March's book between battles (march.h): who is left, what they have done, the purse, and the next battle.
#include "illyria/game/march.h"

#include "illyria/game/arena.h"

#include <algorithm>
#include <cstdlib>

namespace illyria::game {

using sim::UnitType;

const March::Stage& March::stageInfo(int stage) {
    // THE LONG WALK'S TUNING, all of it (with kPursePct, kHealShare and the two k...Battles in march.h). One real road across
    // the island from west to east, in the order its places lie: two towns, the pass and the Ford between, a third town,
    // and the castle at its end. The Darkness holds all of it. `foePct` is the purse the battle's odds are reckoned from, in
    // parts of a hundred of the army's cost (in a siege the keepers raise two thirds of it and the besiegers half as much
    // again, 175 parts before a place with outworks: Battle::kSiegeOddsPct, kFortifiedOddsPct); `siegeSeconds` the time the
    // player has to take a town. To try a curve without a build: ILLYRIA_MARCH_PCT (docs/PLAYTEST.md).
    static const Stage kStages[kBattles] = {{"Brackenford", Scenario::Siege, false, 34, 8 * 60, "Brackenford"},
                                            {"Ashcombe", Scenario::Siege, true, 40, 0, "Ashcombe"},
                                            {"Kingsfall Pass", Scenario::Field, false, 130, 0, ""},
                                            {"The Ford", Scenario::Ford, false, 24, 0, ""},
                                            {"Briarwick", Scenario::Siege, false, 28, 8 * 60, "Briarwick"},
                                            {"Grathmaw", Scenario::Capital, false, 34, 13 * 60, "Grathmaw"}};
    return kStages[std::clamp(stage, 0, kBattles - 1)];
}

bool March::irreplaceable(UnitType type) {
    return type == UnitType::Hero || type == UnitType::Wizards || type == UnitType::DwarfGrenadier || !sim::Conquest::trainable(type);
}

March March::begin(const std::vector<Buy>& bought, bool easy) {
    // (What the screen sent as fielded: no flier while fliers are out, units.h; its ground stand-in, at its strength.)
    std::vector<Buy> army = bought;
    for (Buy& b : army) b.type = sim::fielded(b.type);
    March m;
    m.budget = std::max(1, armyCost(army));
    m.easy = easy;
    const auto add = [&](const std::string& name, UnitType type, int men, bool fire = false) {
        Squad s{name, type, men, {}, 0, 0, fire && sim::fireOption(type)};
        s.men.assign(static_cast<size_t>(men), Man{});
        m.squads.push_back(std::move(s));
    };
    // (Squads are numbered by kind, the plain and those with fire together, as a skirmish's muster numbers them.)
    const auto ofKind = [&](UnitType t) {
        int n = 0;
        for (const Buy& b : army) n += b.type == t ? (sim::Conquest::keepCap(t) > 0 ? std::min(b.squads, sim::Conquest::keepCap(t)) : b.squads) : 0;
        return n;
    };
    std::vector<int> made(static_cast<size_t>(sim::kUnitTypeCount), 0);
    for (const Buy& b : army)
        // (Within the caps on those who throw a blast, whatever the screen sent: Conquest::keepCap.)
        for (int i = 0; i < (sim::Conquest::keepCap(b.type) > 0 ? std::min(b.squads, sim::Conquest::keepCap(b.type)) : b.squads); ++i) {
            const int k = ++made[static_cast<size_t>(b.type)];
            add(std::string(sim::unitTypeName(b.type)) + (ofKind(b.type) > 1 ? " " + std::to_string(k) : ""), b.type, sim::Conquest::squadSize(b.type), b.fire);
        }
    add("The Lord", UnitType::Hero, 1);
    add("Magus of the Tower", UnitType::Wizards, sim::Conquest::squadSize(UnitType::Wizards));
    return m;
}

int March::men() const {
    int n = 0;
    for (const Squad& s : squads) n += static_cast<int>(s.men.size());
    return n;
}

SkirmishSetup March::setup() const {
    const Stage& st = stageInfo(stage);
    SkirmishSetup s;
    s.easy = easy;
    s.budget = budget;
    s.defend = st.defend;
    s.foePurse = std::max(1, kHost * st.foePct / 100);
    s.siegeSeconds = st.siegeSeconds;
    // (The twins: the girl is held at Briarwick, and her brother in the keep of Grathmaw.)
    s.captive = stage == kBattles - 1 ? SkirmishSetup::Captive::Boy : stage == kBattles - 2 ? SkirmishSetup::Captive::Girl : SkirmishSetup::Captive::None;
    s.town = st.town;
    s.walkStage = stage;
    if (st.scenario == Scenario::Field) s.arena = kPassArena;  // (held against a host far too great for the field: arenas.cpp)
    s.dark = true;
    for (const Squad& q : squads) {
        CarriedSquad c{q.name, q.type, q.full, {}, q.fire};
        for (size_t i = 0; i < q.men.size(); ++i)
            c.men.push_back({q.men[i].hp, q.men[i].rank, q.men[i].kills, static_cast<int>(i), q.men[i].satchels, q.men[i].ammo, q.men[i].arrows, q.men[i].afoot});
        s.roster.push_back(std::move(c));
    }
    return s;
}

void March::settle(int outcome, const std::vector<CarriedSquad>& after) {
    if (over() || (outcome != 1 && outcome != 2)) return;
    const char* where = stageInfo(stage).name;
    last = {};
    const std::vector<Squad> cameAs = squads;
    const std::vector<std::string> goneBefore = gone;
    std::vector<Squad> left;
    for (size_t i = 0; i < squads.size(); ++i) {
        Squad& q = squads[i];
        // By name (a battle ranks the squads by kind, not in the book's order); one the battle does not tell of is gone.
        const auto it = std::find_if(after.begin(), after.end(), [&](const CarriedSquad& c) { return c.name == q.name; });
        const CarriedSquad* a = it != after.end() ? &*it : nullptr;
        const int before = static_cast<int>(q.men.size());
        std::vector<Man> men;
        int promoted = 0, gained = 0;  // gained: what the living killed in this battle (the squad's tally keeps the fallen's from before)
        if (a) {
            for (const CarriedMan& c : a->men) {
                if (c.slot < 0 || c.slot >= before) continue;
                Man m = q.men[static_cast<size_t>(c.slot)];
                const int was = m.rank;
                m.hp = std::clamp(c.hp, 1, 1000);
                m.afoot = c.afoot;
                m.hp += (1000 - m.hp) / kHealShare;  // wounds partly mended on the road
                gained += std::max(0, c.kills - m.kills);
                m.kills = std::max(m.kills, c.kills);
                m.rank = std::max(m.rank, c.rank);
                m.satchels = c.satchels;  // what he laid and threw stays spent until the camp makes it up
                m.ammo = c.ammo;
                m.arrows = c.arrows;
                ++m.battles;
                // Living through battles makes a soldier too (a hero's level is his kills' alone).
                if (q.type != UnitType::Hero) m.rank = std::max(m.rank, m.battles >= kVeteranBattles ? 2 : m.battles >= kSeasonedBattles ? 1 : 0);
                promoted += m.rank > was;
                men.push_back(m);
            }
        }
        q.kills += gained;
        ++q.battles;
        last.lost += before - static_cast<int>(men.size());
        last.survivors += static_cast<int>(men.size());
        last.promoted += promoted;
        if (promoted > 0) last.promotions.push_back(q.name + ": " + std::to_string(promoted) + " promoted");
        q.men = std::move(men);
        if (q.men.empty()) {
            last.gone.push_back(q.name);
            gone.push_back(q.name + " (" + where + ")");
        } else {
            left.push_back(std::move(q));
        }
    }
    squads = std::move(left);
    if (outcome != 1 || squads.empty()) {
        lost = true;
        squads = cameAs, gone = goneBefore;  // (as they came to it, for another try: retry)
        return;
    }
    ++stage;
    if (stage < kBattles) {
        last.gold = std::max(1, budget * kPursePct / 100);
        purse += last.gold;
    }
}

namespace {
int menCost(const March& m, size_t squad) {
    const March::Squad& q = m.squads[squad];
    const int missing = q.full - static_cast<int>(q.men.size());
    if (!m.supplied() || missing <= 0 || March::irreplaceable(q.type)) return 0;
    return (sim::Conquest::price(q.type, q.fire) * missing + q.full - 1) / q.full;  // (a recruit to a squad with fire comes with his store)
}
}  // namespace

void March::load(size_t squad, int& carried, int& full) const {
    carried = full = 0;
    if (squad >= squads.size()) return;
    const Squad& q = squads[squad];
    const sim::UnitStats st = sim::unitStats(q.type, q.fire);
    const int each = st.satchels.count + st.ranged.ammo + st.fireArrows;
    for (const Man& man : q.men) {
        full += each;
        carried += (man.satchels < 0 ? st.satchels.count : std::min(man.satchels, st.satchels.count)) + (man.ammo < 0 ? st.ranged.ammo : std::min(man.ammo, st.ranged.ammo)) +
                   (man.arrows < 0 ? st.fireArrows : std::min(man.arrows, st.fireArrows));
    }
}

int March::fireCost(size_t squad) const {
    if (!supplied() || squad >= squads.size()) return 0;
    const Squad& q = squads[squad];
    if (!sim::fireOption(q.type)) return 0;
    const int whole = std::max(1, sim::Conquest::squadSize(q.type));
    if (!q.fire) return (sim::Conquest::firePrice(q.type) * std::min<int>(static_cast<int>(q.men.size()), whole) + whole - 1) / whole;
    int carried, full;
    load(squad, carried, full);
    return sim::Conquest::refillPrice(q.type, full - carried);
}

bool March::buyFire(size_t squad) {
    const int cost = fireCost(squad);
    if (cost <= 0 || purse < cost) return false;
    purse -= cost;
    Squad& q = squads[squad];
    q.fire = true;
    for (Man& man : q.men) man.ammo = man.arrows = -1;
    return true;
}

int March::resupplyCost(size_t squad) const {
    if (!supplied() || squad >= squads.size() || squads[squad].fire) return 0;  // (the fire option's stores: fireCost)
    int carried, full;
    load(squad, carried, full);
    if (full <= 0 || carried >= full) return 0;
    // Half the squad's price for a whole squad's whole load, in proportion (a pair of dwarves' six satchels and six bottles: 30 gold).
    const Squad& q = squads[squad];
    const int whole = std::max(1, full / std::max<int>(1, static_cast<int>(q.men.size())) * q.full * 2);
    return std::max(1, (sim::Conquest::price(q.type) * (full - carried) + whole - 1) / whole);
}

bool March::resupply(size_t squad) {
    const int cost = resupplyCost(squad);
    if (cost <= 0 || purse < cost) return false;
    purse -= cost;
    for (Man& man : squads[squad].men) man.satchels = man.ammo = -1;
    return true;
}

int March::reinforceCost(size_t squad) const {
    if (over() || squad >= squads.size()) return 0;
    return menCost(*this, squad) + resupplyCost(squad);
}

int March::reinforce(size_t squad) {
    if (over() || squad >= squads.size()) return 0;
    // The load first (it is the dearer loss: a dwarf with nothing to lay), then the men.
    const int made = resupply(squad) ? 1 : 0;
    const int cost = menCost(*this, squad);
    if (cost <= 0 || purse <= 0) return made;
    Squad& q = squads[squad];
    const int missing = q.full - static_cast<int>(q.men.size());
    // All of them if the purse runs to it, else as many as it pays for.
    const int joined = purse >= cost ? missing : static_cast<int>(static_cast<int64_t>(purse) * q.full / std::max(1, sim::Conquest::price(q.type, q.fire)));
    if (joined <= 0) return made;
    purse -= joined == missing ? cost : (sim::Conquest::price(q.type, q.fire) * joined + q.full - 1) / q.full;
    q.men.insert(q.men.end(), static_cast<size_t>(joined), Man{});
    return joined;
}

bool March::siegeTrain(size_t squad) const {
    return squad < squads.size() && sim::unitStats(squads[squad].type, squads[squad].fire).ranged.kind == sim::ProjectileKind::Stone;
}

bool March::retry() {
    if (!lost || squads.empty()) return false;
    lost = false;
    last = {};
    return true;
}

int March::reinforceAll() {
    int joined = 0;
    // Before walls: the stones first (a train with none breaks no door, and the purse went to the foot before).
    if (!over()) {
        const Scenario next = stageInfo(stage).scenario;
        if (next == Scenario::Siege || next == Scenario::Capital)
            for (size_t i = 0; i < squads.size(); ++i)
                if (siegeTrain(i)) joined += resupply(i) ? 1 : 0;
    }
    for (;;) {
        size_t pick = squads.size();
        for (size_t i = 0; i < squads.size(); ++i) {
            if (reinforceCost(i) <= 0) continue;
            if (pick == squads.size() || static_cast<int64_t>(squads[i].men.size()) * squads[pick].full < static_cast<int64_t>(squads[pick].men.size()) * squads[i].full) pick = i;
        }
        const int n = pick < squads.size() ? reinforce(pick) : 0;
        if (n <= 0) return joined;
        joined += n;
    }
}

// The save: "march3;budget;easy;stage;purse;lost" then a field a squad, "S|name|type|full|kills|battles|fire|hp.rank.kills.battles,..."
// and a field a squad gone, "G|name (where)". Names hold letters, digits, spaces and brackets only. ("march1" is the line
// before the fire option: a squad has no `fire` field, and its light cavalry and archers load with the option.)
std::string March::save() const {
    std::string s = "march3;" + std::to_string(budget) + ";" + std::to_string(easy ? 1 : 0) + ";" + std::to_string(stage) + ";" + std::to_string(purse) + ";" + std::to_string(lost ? 1 : 0);
    for (const Squad& q : squads) {
        s += ";S|" + q.name + "|" + std::to_string(static_cast<int>(q.type)) + "|" + std::to_string(q.full) + "|" + std::to_string(q.kills) + "|" + std::to_string(q.battles) + "|" + (q.fire ? "1|" : "0|");
        for (size_t i = 0; i < q.men.size(); ++i) {
            const Man& m = q.men[i];
            s += (i ? "," : "") + std::to_string(m.hp) + (m.afoot ? "f." : ".") + std::to_string(m.rank) + "." + std::to_string(m.kills) + "." + std::to_string(m.battles);
            // (What he carries, only once something is spent: two more numbers, his satchels and his missiles left. A line
            // written before loads were kept has four, and reads as a full load.)
            // (And a seventh once an archer with the fire option has loosed a fire arrow: those he has left.)
            if (m.satchels >= 0 || m.ammo >= 0 || m.arrows >= 0) {
                const sim::UnitStats st = sim::unitStats(q.type, q.fire);
                s += "." + std::to_string(m.satchels < 0 ? st.satchels.count : m.satchels) + "." + std::to_string(m.ammo < 0 ? st.ranged.ammo : m.ammo);
                if (m.arrows >= 0) s += "." + std::to_string(m.arrows);
            }
        }
    }
    for (const std::string& g : gone) s += ";G|" + g;
    return s;
}

namespace {

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t from = 0;
    for (;;) {
        const size_t at = s.find(sep, from);
        out.push_back(s.substr(from, at == std::string::npos ? std::string::npos : at - from));
        if (at == std::string::npos) return out;
        from = at + 1;
    }
}

bool number(const std::string& s, int lo, int hi, int& out) {
    if (s.empty() || s.size() > 9) return false;
    for (char c : s)
        if (c < '0' || c > '9') return false;
    out = std::atoi(s.c_str());
    return out >= lo && out <= hi;
}

bool nameOk(const std::string& s) {
    if (s.empty() || s.size() > 60) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '(' || c == ')' || c == '\'' || c == '-')) return false;
    return true;
}

}  // namespace

bool March::load(const std::string& text, March& out) {
    const std::vector<std::string> f = split(text, ';');
    March m;
    int easy = 0, lost = 0;
    const bool old = !f.empty() && f[0] == "march1";  // (before the fire option)
    if (f.size() < 6 || (f[0] != "march3" && f[0] != "march2" && !old) || !number(f[1], 1, 100000, m.budget) || !number(f[2], 0, 1, easy) || !number(f[3], 0, kBattles, m.stage) ||
        !number(f[4], 0, 100000, m.purse) || !number(f[5], 0, 1, lost))
        return false;
    m.easy = easy != 0;
    if (f[0] != "march3" && m.stage >= 5) m.stage = kBattles;  // (the older march was five battles: won is won)
    m.lost = lost != 0;
    for (size_t i = 6; i < f.size(); ++i) {
        const std::vector<std::string> p = split(f[i], '|');
        if (p[0] == "G" && p.size() == 2 && nameOk(p[1])) {
            m.gone.push_back(p[1]);
            continue;
        }
        if (p[0] != "S" || p.size() != (old ? 7u : 8u) || !nameOk(p[1])) return false;
        Squad q;
        int type = 0, fire = 0;
        q.name = p[1];
        if (!number(p[2], 0, static_cast<int>(UnitType::Count) - 1, type) || !number(p[3], 1, 200, q.full) || !number(p[4], 0, 1000000, q.kills) || !number(p[5], 0, 1000, q.battles)) return false;
        q.type = static_cast<UnitType>(type);
        if (!old && !number(p[6], 0, 1, fire)) return false;
        q.fire = sim::fireOption(q.type) && (old || fire != 0);  // (an old line's riders and archers keep what they carried)
        for (const std::string& man : split(p[old ? 6 : 7], ',')) {
            std::vector<std::string> v = split(man, '.');
            Man one;
            if (!v.empty() && !v[0].empty() && v[0].back() == 'f') v[0].pop_back(), one.afoot = sim::unitStats(q.type).mountHp > 0;  // (his mount is gone)
            if ((v.size() != 4 && v.size() != 6 && v.size() != 7) || !number(v[0], 1, 1000, one.hp) || !number(v[1], 0, 8, one.rank) || !number(v[2], 0, 1000000, one.kills) || !number(v[3], 0, 1000, one.battles)) return false;
            if (v.size() >= 6 && (!number(v[4], 0, 1000, one.satchels) || !number(v[5], 0, 1000, one.ammo))) return false;
            if (v.size() == 7 && !number(v[6], 0, sim::kFireArrows, one.arrows)) return false;
            q.men.push_back(one);
        }
        if (q.men.empty() || static_cast<int>(q.men.size()) > q.full) return false;
        m.squads.push_back(std::move(q));
    }
    if (m.squads.empty() && !m.lost) return false;
    out = std::move(m);
    return true;
}

}  // namespace illyria::game
