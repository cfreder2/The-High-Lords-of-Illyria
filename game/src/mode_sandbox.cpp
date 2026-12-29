// The sandbox (mode_sandbox.h): set squads down, let them fight, watch.
#include "illyria/game/mode_sandbox.h"

#include <cstdio>
#include <cstdlib>

#include "illyria/game/arena.h"
#include "illyria/game/battle.h"

namespace illyria::game {

SandboxMode& SandboxMode::start(Battle& b, const SandboxOptions& o) {
    auto owned = std::make_unique<SandboxMode>(o);
    SandboxMode& m = *owned;
    b.setMode(std::move(owned));
    V3 mid{Battle::kWorldSize / 2, Battle::kWorldSize / 2, 0};
    b.setArena(o.arena);
    if (o.arena > 0) {
        const sim::Fixed half = sim::Fixed::fromInt(static_cast<int64_t>(Battle::kWorldSize) / 2);
        arenaPieces(o.arena, b.mutableWorld(), {half, half, sim::Fixed::zero()});
        b.setZone(mid, 150, kZonePctPerSecond);
        b.setLocalSide(0);
        // Two small hosts, far enough back to choose their ground.
        const float gap = arenaInfo(o.arena).halfGapM;
        for (int side : {0, 1}) {
            const float s = side == 0 ? -1.0f : 1.0f;
            m.spawn(b, sim::UnitType::HeavyInfantry, static_cast<sim::PlayerId>(side), 24, mid + V3{s * gap, s * 14, 0});
            m.spawn(b, sim::UnitType::LightInfantry, static_cast<sim::PlayerId>(side), 24, mid + V3{s * gap, -s * 14, 0});
            m.spawn(b, sim::UnitType::Archers, static_cast<sim::PlayerId>(side), 16, mid + V3{s * (gap + 16), 0, 0});
        }
        return m;
    }
    // On dry ground: a place whose middle is a lake or a cliff is played beside it.
    mid = b.clearSpot(sim::UnitType::HeavyInfantry, 48, mid, {1, 0, 0}, 240);
    b.setZone(mid, static_cast<float>(o.radiusM), kZonePctPerSecond);
    b.setLocalSide(0);
    if (o.bare) return m;
    m.spawn(b, sim::UnitType::HeavyInfantry, 0, 12, mid + V3{-18, 0, 0});
    m.spawn(b, sim::UnitType::HeavyInfantry, 1, 12, mid + V3{18, 0, 0});
    return m;
}

int SandboxMode::spawn(Battle& b, sim::UnitType type, sim::PlayerId side, int count, V3 at) {
    // Facing the nearest squad of another side, else the middle of the field.
    V3 to = b.zoneCentre();
    float best = 1e30f;
    for (const Squad& q : b.squads()) {
        if (b.aliveCount(q) == 0 || q.owner == side) continue;
        const V3 c = b.squadCentre(q);
        const float d = (c.x - at.x) * (c.x - at.x) + (c.y - at.y) * (c.y - at.y);
        if (d < best) {
            best = d;
            to = c;
        }
    }
    V3 facing{to.x - at.x, to.y - at.y, 0};
    if (facing.length() < 0.01f) facing = {1, 0, 0};
    // Not into a ruin's walls, a house or a pond: the nearest ground they all fit on.
    at = b.clearSpot(type, count, at, facing);
    char name[48];
    std::snprintf(name, sizeof name, "%s %d", sim::unitTypeName(type), static_cast<int>(b.squads().size()) + 1);
    const int q = b.addSquad(name, side, type, count, at, facing, 0, type == sim::UnitType::Archers);  // (gold is nothing here: with their fire arrows)
    if (tuned_.count(static_cast<int>(type))) b.mutableWorld().retune(static_cast<uint8_t>(type), tuned_.at(static_cast<int>(type)));
    return q;
}

bool SandboxMode::cast(Battle& b, const std::string& what, V3 at, V3 dir) {
    sim::World& w = b.mutableWorld();
    dir = V3{dir.x, dir.y, 0}.length() > 0.01f ? V3{dir.x, dir.y, 0}.normalized() : V3{1, 0, 0};
    const auto fx = [](float v) { return sim::Fixed::fromRatio(static_cast<int64_t>(v * 1000), 1000); };
    const auto place = [&](V3 p, float up) { return sim::Vec3{fx(p.x), fx(p.y), fx(b.heightAt(p.x, p.y) + up)}; };
    const auto way = [&](float speed, float down = 0) { return sim::Vec3{fx(dir.x * speed), fx(dir.y * speed), fx(-down)}; };
    using Body = sim::Projectile::Body;
    using K = sim::Trap::Kind;
    const sim::PlayerId nobody = sim::GateState::kNoHolder;
    const V3 side{-dir.y, dir.x, 0};
    if (what == "boulder") {
        // Out of the sky from behind you, to come down where you point and go on.
        w.launchBody(Body::Giant, nobody, place(at - dir * 14.0f, 22), way(13, 8));
    } else if (what == "logs") {
        for (int k = 0; k < 4; ++k) {
            w.launchBody(Body::Log, nobody, place(at - dir * (static_cast<float>(k) * 3.0f), 0.4f), way(15));
        }
    } else if (what == "meteor") {
        w.callMeteor(place(at, 0));
    } else if (what == "lightning") {
        w.callLightning(place(at, 0));
    } else if (what == "whirlwind") {
        w.callWhirl(place(at, 0), way(4));
    } else if (what == "shove") {
        w.shove(place(at, 0), sim::Fixed::fromInt(14), sim::Fixed::fromInt(15));
    } else if (what == "keg") {
        w.placeKeg(place(at, 0));
    } else if (what == "kegs") {
        for (int k = 0; k < 7; ++k) w.placeKeg(place(at + side * (static_cast<float>(k % 3 - 1) * 1.1f) + dir * (static_cast<float>(k / 3) * 1.1f), 0));
    } else if (what == "rockslide" || what == "logpile" || what == "kegrack" || what == "stone" || what == "giant") {
        sim::Trap t;
        t.kind = what == "rockslide" ? K::Rocks : what == "logpile" ? K::Logs : what == "kegrack" ? K::Kegs : what == "stone" ? K::Column : K::Giant;
        t.count = what == "kegrack" ? 5 : 6;
        t.height = sim::Fixed::fromInt(12);
        t.pos = place(at, 0);
        t.dir = way(1);
        w.placeTrap(t);
    } else if (what == "spring") {
        size_t best = w.traps().size();
        float d = 12;
        for (size_t i = 0; i < w.traps().size(); ++i) {
            const V3 p = toV3(w.traps()[i].pos);
            const float gap = V3{p.x - at.x, p.y - at.y, 0}.length();
            if (w.traps()[i].ready() && gap < d) d = gap, best = i;
        }
        if (best == w.traps().size()) return false;
        w.springTrap(best);
    } else {
        return false;
    }
    return true;
}

namespace {

// A number in a flat JSON object, or the fallback.
double numberOf(const std::string& json, const char* key, double fallback) {
    const std::string k = std::string("\"") + key + "\":";
    const size_t at = json.find(k);
    return at == std::string::npos ? fallback : std::strtod(json.c_str() + at + k.size(), nullptr);
}

double ticksToSeconds(int32_t t) { return static_cast<double>(t) / sim::kTicksPerSecond; }
int32_t secondsToTicks(double s) { return std::max<int32_t>(1, static_cast<int32_t>(s * sim::kTicksPerSecond + 0.5)); }
sim::Fixed fixedOf(double v) { return sim::Fixed::fromRatio(static_cast<int64_t>(v * 1000 + (v < 0 ? -0.5 : 0.5)), 1000); }

std::string numbers(const sim::UnitStats& s) {
    char buf[400];
    std::snprintf(buf, sizeof buf,
                  "\"hp\":%d,\"speed\":%.2f,\"melee\":%d,\"reach\":%.2f,\"swing\":%.2f,\"arrow\":%d,\"reload\":%.2f,"
                  "\"range\":%.1f,\"block\":%.0f,\"aggro\":%.1f",
                  s.maxHp, s.moveSpeed.toDouble(), s.melee.damage, s.melee.reach.toDouble(), ticksToSeconds(s.melee.cooldownTicks),
                  s.ranged.damage, ticksToSeconds(s.ranged.reloadTicks), s.ranged.maxRange.toDouble(),
                  s.shield.blockChance.toDouble() * 100, s.aggroRange.toDouble());
    return buf;
}

}  // namespace

sim::UnitStats SandboxMode::statsOf(sim::UnitType type) const {
    const auto it = tuned_.find(static_cast<int>(type));
    return it != tuned_.end() ? it->second : sim::unitStats(type);
}

std::string SandboxMode::statsJson(sim::UnitType type) const {
    return "{" + numbers(statsOf(type)) + ",\"sheet\":{" + numbers(sim::unitStats(type)) + "}}";
}

void SandboxMode::tune(Battle& b, sim::UnitType type, const std::string& json) {
    sim::UnitStats s = json.find(':') == std::string::npos ? sim::unitStats(type) : statsOf(type);
    s.maxHp = std::max(1, static_cast<int>(numberOf(json, "hp", s.maxHp)));
    s.moveSpeed = fixedOf(std::max(0.0, numberOf(json, "speed", s.moveSpeed.toDouble())));
    s.melee.damage = std::max(0, static_cast<int>(numberOf(json, "melee", s.melee.damage)));
    s.melee.reach = fixedOf(std::max(0.0, numberOf(json, "reach", s.melee.reach.toDouble())));
    s.melee.cooldownTicks = secondsToTicks(numberOf(json, "swing", ticksToSeconds(s.melee.cooldownTicks)));
    s.ranged.damage = std::max(0, static_cast<int>(numberOf(json, "arrow", s.ranged.damage)));
    if (s.ranged.reloadTicks > 0) s.ranged.reloadTicks = secondsToTicks(numberOf(json, "reload", ticksToSeconds(s.ranged.reloadTicks)));
    s.ranged.maxRange = fixedOf(std::max(0.0, numberOf(json, "range", s.ranged.maxRange.toDouble())));
    s.shield.blockChance = fixedOf(std::clamp(numberOf(json, "block", s.shield.blockChance.toDouble() * 100), 0.0, 100.0) / 100);
    s.aggroRange = fixedOf(std::max(0.0, numberOf(json, "aggro", s.aggroRange.toDouble())));
    tuned_[static_cast<int>(type)] = s;
    b.mutableWorld().retune(static_cast<uint8_t>(type), s);
}

void SandboxMode::beforeStep(Battle& b, std::vector<sim::Command>&) {
    // The player's own orders are already in the list; the sides told to
    // fight think every couple of seconds, as the computer's seats do.
    if (b.world().tick() % SeatedMode::kThinkTicks != 0) return;
    for (int side = 0; side < kSides; ++side)
        if (fights_[static_cast<size_t>(side)] && !b.world().traps().empty()) b.aiSpring(static_cast<sim::PlayerId>(side));
    for (size_t q = 0; q < b.squads().size(); ++q) {
        const Squad& s = b.squads()[q];
        if (!fights_[s.owner & 3] || b.aliveCount(s) == 0) continue;
        const V3 c = b.squadCentre(s);
        const sim::EntityId foe = b.nearestFoe(s.owner, c, 2 * static_cast<float>(opt_.radiusM));
        const V3 goal = foe != sim::kNoEntity ? toV3(b.world().findUnit(foe)->pos) : b.zoneCentre();
        b.aiFight(q, goal, c, 2 * static_cast<float>(opt_.radiusM));
    }
    for (int side = 0; side < kSides; ++side)
        if (fights_[static_cast<size_t>(side)] && !b.world().traps().empty()) b.aiKeepSprings(static_cast<sim::PlayerId>(side));
}

std::string SandboxMode::hudJson(const Battle& b) const {
    std::string s = std::string(opt_.bare ? "{\"roll\":true," : "{") + "\"mode\":\"sandbox\",\"place\":\"" + opt_.place + "\",\"arena\":" + std::to_string(opt_.arena) + ",\"side\":" + std::to_string(b.localSide()) +
                    ",\"radius\":" + std::to_string(opt_.radiusM) + ",\"fights\":[";
    for (int i = 0; i < kSides; ++i) s += (i ? "," : "") + std::string(fights_[static_cast<size_t>(i)] ? "1" : "0");
    s += "],\"sides\":[";
    // Men standing on each side.
    std::array<int, kSides> men{};
    for (const Squad& q : b.squads()) men[q.owner & 3] += b.aliveCount(q);
    for (int i = 0; i < kSides; ++i) s += (i ? "," : "") + std::to_string(men[static_cast<size_t>(i)]);
    s += "],\"paused\":" + std::string(b.paused() ? "true" : "false") + ",\"speed\":" + std::to_string(b.speed()) +
         ",\"slow\":" + std::to_string(b.slowMotion()) + "}";
    return s;
}

}  // namespace illyria::game
