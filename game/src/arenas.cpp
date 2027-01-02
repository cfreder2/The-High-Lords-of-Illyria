// The battlefields with set pieces on them (arena.h), and the orders and the computer's use of those pieces.
// Integers and Fixed for all that the world is made of: every peer lays the same ground.
#include <algorithm>
#include <cmath>
#include <string>

#include "illyria/game/arena.h"
#include "illyria/game/battle.h"
#include "illyria/game/mode_koth.h"

namespace illyria::game {

using sim::Fixed;
using sim::Ground;
using sim::SiteGround;
using sim::Trap;
using sim::Vec3;

namespace {

constexpr ArenaInfo kArenas[kPassArena] = {
    {"pass", "Rockfall Pass", "A narrow pass under two ridges. Boulders are chocked on both brows: hold the heights, or run.", 78, 1},
    {"loggers", "Loggers' Hill", "A felled hill with stacked trunks round its crown. Whoever holds the top rolls them down.", 78, 4},
    {"mill", "The Powder Mill", "A ruined mill, its yard full of powder kegs. One spark and it all goes.", 66, 5},
    {"stones", "The Standing Stones", "Two rows of tall stones, each in reach of the next. Push the first.", 66, 2},
    {"bridge", "The Drowned Road", "Deep water, one bridge, two fords. Log piles and powder watch every crossing.", 84, 3},
    {"bowl", "The Giants' Bowl", "A wide hollow with great boulders set round its rim. Do not be at the bottom.", 84, 0},
    {"kingsfall", "Kingsfall Pass", "An old road between two ridges, lined with the pillars of dead kings. Let them fall on your enemy.", 50, 1},
};

SiteGround::Shape disc(int32_t x, int32_t y, int32_t r, int32_t ragged = 0) {
    SiteGround::Shape s;
    s.x = x, s.y = y, s.rx = r, s.ry = r, s.ragged = ragged;
    return s;
}
SiteGround::Shape oval(int32_t x, int32_t y, int32_t rx, int32_t ry, int32_t ragged = 0, bool box = false) {
    SiteGround::Shape s;
    s.x = x, s.y = y, s.rx = rx, s.ry = ry, s.ragged = ragged, s.box = box;
    return s;
}

// A set piece as it is written down: whole metres from the middle, the way it goes, how many (a column: its height). Each
// is laid twice, the second turned half round.
struct Piece {
    Trap::Kind kind;
    int32_t x, y, dx, dy, n;
};
struct Keg {
    int32_t x, y;
};

template <typename Fn>
void pieces(int arena, Fn&& put) {
    using K = Trap::Kind;
    switch (arena) {
        case 1:
            for (const Piece& p : {Piece{K::Rocks, -26, 37, 0, -1, 6}, Piece{K::Giant, 0, 38, 0, -1, 1}, Piece{K::Rocks, 26, 37, 0, -1, 6}}) put(p);
            break;
        case 2:
            for (const Piece& p : {Piece{K::Logs, -23, 0, -1, 0, 6}, Piece{K::Logs, -18, 17, -3, 2, 5}, Piece{K::Logs, -18, -17, -3, -2, 5}}) put(p);
            break;
        case 3:
            for (const Piece& p : {Piece{K::Kegs, -34, 30, 3, -2, 5}, Piece{K::Kegs, -34, -30, 3, 2, 5}}) put(p);
            break;
        case 4:
            for (int32_t k = 0; k < 11; ++k) put({K::Column, -12, -52 + k * 10, 0, 1, 12});
            put({K::Column, -34, 12, 1, 0, 15});
            put({K::Column, -34, -12, 1, 0, 15});
            break;
        case 5:
            for (const Piece& p : {Piece{K::Logs, -38, 56, 1, 0, 6}, Piece{K::Logs, -38, -56, 1, 0, 6}, Piece{K::Kegs, -36, 5, 1, 0, 5}}) put(p);
            break;
        case 6:
            for (const Piece& p : {Piece{K::Giant, -44, 38, 4, -3, 1}, Piece{K::Giant, -56, 12, 5, -1, 1}, Piece{K::Giant, -56, -12, 5, 1, 1}, Piece{K::Giant, -44, -38, 4, 3, 1}, Piece{K::Rocks, 0, 58, 0, -1, 6}}) put(p);
            break;
        case kPassArena:
            // (All of it goes down on the road or east along it, away from those who hold the pass's west end.)
            for (const Piece& p : {Piece{K::Rocks, -26, 38, 0, -1, 9}, Piece{K::Giant, -6, 39, 0, -1, 1}, Piece{K::Rocks, 12, 39, 0, -1, 9}, Piece{K::Giant, 30, 39, 0, -1, 1}, Piece{K::Rocks, 46, 37, 0, -1, 9}, Piece{K::Kegs, -52, 17, 5, -1, 5}}) put(p);
            for (int32_t k = 0; k < 8; ++k) put({K::Column, -30 + k * 10, 6, 1, 0, 12});
            break;
        default: break;
    }
}

template <typename Fn>
void kegs(int arena, Fn&& put) {
    if (arena == 3)
        for (const Keg& k : {Keg{-6, 2}, {-5, 3}, {-7, 4}, {-13, 9}, {-12, 10}, {-18, -4}, {-19, -5}, {-17, -6}, {-9, -13}, {-10, -14}, {-26, 6}, {-24, 14}, {-2, 17}, {-3, 18}, {-4, 24}}) put(k);
    if (arena == 5)
        for (const Keg& k : {Keg{-19, -5}, {-20, -6}, {-19, 6}, {-22, 48}, {-21, -49}}) put(k);
    if (arena == kPassArena)
        for (const Keg& k : {Keg{-15, 7}, {-5, 7}, {5, 7}, {15, 7}, {25, 7}, {35, 7}, {36, 8}, {46, 7}, {47, 6}}) put(k);
}

Fixed m(int64_t v) { return Fixed::fromInt(v); }

}  // namespace

const ArenaInfo& arenaInfo(int arena) { return kArenas[std::clamp(arena, 1, kPassArena) - 1]; }

int arenaByKey(const std::string& key) {
    for (int i = 0; i < kArenaCount; ++i)
        if (key == kArenas[i].key) return i + 1;
    return 0;
}

const char* trapName(Trap::Kind k) {
    switch (k) {
        case Trap::Kind::Rocks: return "rockslide";
        case Trap::Kind::Logs: return "log pile";
        case Trap::Kind::Kegs: return "powder rack";
        case Trap::Kind::Column: return "standing stone";
        case Trap::Kind::Giant: return "great boulder";
    }
    return "set piece";
}

Vec3 arenaCentre(const sim::Continent& c, int arena) {
    // King of the Hill's open places (kothSites; the first of them is the Ford's own ground), one to an arena.
    const std::vector<KothSite> sites = kothSites(c);
    Vec3 p = c.field();
    if (arena == kPassArena && sites.size() > 1) {
        // (The Long Walk's pass is a long one, and the Ford's river runs too near the field: the nearest of them to it.)
        const auto away = [&](const KothSite& k) { return (Vec3{k.centre.x, k.centre.y, {}} - Vec3{c.field().x, c.field().y, {}}).lengthSq(); };
        p = std::min_element(sites.begin() + 1, sites.end(), [&](const KothSite& a, const KothSite& b) { return away(a) < away(b); })->centre;
    } else if (sites.size() > 1) p = sites[1 + static_cast<size_t>(arena - 1) % (sites.size() - 1)].centre;
    return {p.x, p.y, c.heightAt(p.x, p.y)};
}

SiteGround arenaGround(int arena) {
    SiteGround g;
    g.radius = 140;
    g.margin = 32;
    g.reliefPct = 40;
    g.open = 110;
    g.images = {{}, {-1000, 0, 0, -1000}};
    using O = sim::Obstacle::Kind;
    switch (arena) {
        case 1:
            // Two ridges 15 m high, steep to the pass between them and easy to climb from their ends; bare rock on their flanks.
            g.rises.push_back({oval(0, 50, 62, 34, 10), 1500, 34, false});
            g.patches.push_back({oval(0, 30, 40, 6, 40), Ground::Rock});
            g.patches.push_back({oval(10, 74, 40, 9, 30), Ground::Forest});
            g.patches.push_back({oval(0, 0, 70, 5, 20), Ground::Road});
            for (const auto& [x, y, r] : {std::array<int32_t, 3>{-34, 9, 130}, {-12, -10, 100}, {18, 12, 150}, {44, -8, 90}}) g.stones.push_back({O::Boulder, x, y, r, r + 20});
            break;
        case 2:
            // A round hill 11 m high, cut bare; stumps and a few logs on it, the wood standing at its foot on both hands.
            g.rises.push_back({disc(0, 0, 66, 6), 1100, 32, false});
            g.patches.push_back({oval(14, 84, 46, 16, 25), Ground::Forest});
            g.patches.push_back({oval(-38, 58, 14, 10, 25), Ground::Forest});
            for (const auto& [x, y] : {std::array<int32_t, 2>{-44, 34}, {30, 40}, {-52, -26}}) g.stones.push_back({O::Log, x, y, 220, 60});
            g.clears.push_back({0, 0, 34});
            break;
        case 3:
            // A yard of broken walls 26 m either way, two mounds behind it with a rack on each, churned mud about the gates.
            for (const auto& [ax, ay, bx, by, top] : {std::array<int32_t, 5>{-28, 20, -28, 7, 260}, {-28, -7, -28, -18, 190}, {-28, 20, -16, 20, 230}, {-9, 21, 6, 21, 170}, {13, 20, 22, 20, 280}, {-12, -4, -12, 5, 210}, {-12, 5, -4, 7, 150}})
                g.walls.push_back({ax, ay, bx, by, 90, top});
            g.stones.push_back({O::Pillar, -3, -7, 80, 460});
            g.rises.push_back({disc(-38, 33, 15), 420, 40, false});
            g.rises.push_back({disc(-38, -33, 15), 420, 40, false});
            g.patches.push_back({oval(-40, 0, 16, 7, 40), Ground::Mud});
            g.patches.push_back({oval(20, 92, 40, 12, 25), Ground::Forest});
            g.clears.push_back({0, 0, 60});
            break;
        case 4:
            // A bare moor, a little swell under the stones, bog in the low places.
            g.rises.push_back({oval(0, 0, 60, 90), 250, 40, false});
            g.patches.push_back({oval(-52, 66, 20, 12, 40), Ground::Swamp});
            g.patches.push_back({oval(20, 100, 50, 12, 25), Ground::Forest});
            for (const auto& [x, y, r] : {std::array<int32_t, 3>{-48, 30, 110}, {-24, 64, 90}, {-60, -40, 140}}) g.stones.push_back({O::Rock, x, y, r, r});
            g.clears.push_back({0, 0, 80});
            break;
        case 5:
            // A deep water with a bridge over its middle and a ford either way; a mound over each ford's landing.
            g.waterCm = -60;
            g.waters.push_back({oval(0, 0, 13, 160, 4), 260, 5, false});
            g.waters.push_back({oval(0, 56, 22, 9, 0, true), 55, 4, true});
            g.bridges.push_back({0, 0, 1000, 0, 13, 3, 120, 7});
            g.rises.push_back({disc(-44, 56, 17), 450, 35, false});
            g.rises.push_back({disc(-44, -56, 17), 450, 35, false});
            g.rises.push_back({disc(-42, 5, 13), 260, 40, false});
            g.patches.push_back({oval(-16, 30, 4, 14, 30), Ground::Mud});
            g.patches.push_back({oval(-72, 86, 26, 18, 25), Ground::Forest});
            g.clears.push_back({0, 0, 34});
            g.clears.push_back({-30, 56, 34});
            break;
        case 6:
            // A bowl 9 m deep and 60 m across, its rim raised; sand on its floor and bare rock below the rim.
            g.rises.push_back({disc(0, 0, 92, 4), 700, 62, false});
            g.rises.push_back({disc(0, 0, 54, 3), -1200, 30, false});
            g.patches.push_back({disc(0, 0, 26, 20), Ground::Sand});
            g.patches.push_back({oval(30, 34, 14, 6, 40), Ground::Rock});
            g.patches.push_back({oval(-60, 78, 22, 14, 25), Ground::Forest});
            for (const auto& [x, y, r] : {std::array<int32_t, 3>{-8, 6, 160}, {-14, -12, 110}, {4, 18, 90}}) g.stones.push_back({O::Boulder, x, y, r, r + 30});
            g.clears.push_back({0, 0, 66});
            break;
        case kPassArena:
            // The ridges of the first, a little nearer; the old road straight through between them, and a knoll by it at the west
            // end with a rack of powder on it. The south side is the north's image in a mirror: what falls, falls east on both.
            g.images = {{}, {1000, 0, 0, -1000}};
            g.radius = 200;
            g.rises.push_back({oval(4, 52, 70, 34, 10), 1500, 34, false});
            g.rises.push_back({disc(-55, 18, 13), 320, 40, false});
            g.patches.push_back({oval(0, 31, 44, 6, 40), Ground::Rock});
            g.patches.push_back({oval(10, 76, 40, 9, 30), Ground::Forest});
            g.patches.push_back({oval(0, 0, 190, 4, 15), Ground::Road});
            for (const auto& [x, y, r] : {std::array<int32_t, 3>{-36, 16, 120}, {14, 18, 150}, {64, 14, 100}}) g.stones.push_back({O::Boulder, x, y, r, r + 20});
            for (int32_t d = 136; d <= 196; d += 20)
                for (int32_t y : {12, 36}) g.clears.push_back({d, y, 18});
            break;
        default: break;
    }
    // Nothing grows where a piece stands or on the first of its way; and the hosts' own ground is open.
    pieces(arena, [&](const Piece& p) {
        const int32_t len = std::max(1, static_cast<int32_t>(std::abs(p.dx) + std::abs(p.dy)));
        for (int32_t d : {0, 10, 20}) g.clears.push_back({p.x + p.dx * d / len, p.y + p.dy * d / len, 7});
    });
    for (int32_t d = 60; d <= 130; d += 24)
        for (int32_t y : {-24, 0, 24}) g.clears.push_back({-d, y, 18});
    return g;
}

void arenaPieces(int arena, sim::World& w, const Vec3& mid) {
    for (int half : {1, -1}) {
        // (The pass's second half is a mirror's, not a half turn's: east stays east.)
        const int hx = arena == kPassArena ? 1 : half;
        pieces(arena, [&](const Piece& p) {
            Trap t;
            t.kind = p.kind;
            t.pos = {mid.x + m(hx * p.x), mid.y + m(half * p.y), Fixed::zero()};
            t.dir = {m(hx * p.dx), m(half * p.dy), Fixed::zero()};
            t.leans = arena == kPassArena;  // (so a rockslide from the side does not break the row)
            if (p.kind == Trap::Kind::Column) t.height = m(p.n);
            else t.count = p.n;
            w.placeTrap(t);
        });
        kegs(arena, [&](const Keg& k) {
            const Vec3 at{mid.x + m(hx * k.x), mid.y + m(half * k.y), Fixed::zero()};
            w.placeKeg({at.x, at.y, w.groundHeight(at.x, at.y)});
        });
    }
}

// --- Orders at them -------------------------------------------------------------------------------------------------------

bool Battle::isKeg(const sim::Projectile& p) { return p.body == sim::Projectile::Body::Keg; }

bool Battle::pickPiece(const Camera& camera, float x, float y, const V3& ground, float pixelScale, Pick& p) const {
    float best = 26.0f * pixelScale;
    const auto consider = [&](const V3& at, float reach, Pick::Kind kind, int index) {
        float sx, sy;
        if (!camera.project(at + V3{0, 0, 1.0f}, sx, sy)) return;
        const float px = std::hypot(sx - x, sy - y);
        const float d = V3{ground.x - at.x, ground.y - at.y, 0}.length() < reach ? std::min(px, 6.0f * pixelScale) : px;
        if (d < best) best = d, p.kind = kind, p.index = index, p.at = at;
    };
    const auto& traps = world_->traps();
    for (size_t i = 0; i < traps.size(); ++i)
        if (traps[i].ready()) consider(toV3(traps[i].pos), traps[i].kind == Trap::Kind::Column ? 1.6f : 2.6f, Pick::Kind::Piece, static_cast<int>(i));
    for (const sim::Projectile& k : world_->projectiles())
        if (isKeg(k) && k.resting && k.fuse == 0) consider(toV3(k.pos), 0.8f, Pick::Kind::Keg, static_cast<int>(k.id));
    return p.kind == Pick::Kind::Piece || p.kind == Pick::Kind::Keg;
}

void Battle::orderSpring(const Pick& pick) {
    // The nearest of those selected who has hands for it.
    sim::EntityId who = sim::kNoEntity;
    float best = 1e30f;
    for (sim::EntityId id : selectedAlive()) {
        const sim::Unit& u = world_->units()[id - 1];
        if (u.routed || u.stats.gait == sim::Gait::Wheeled) continue;
        const float d = (toV3(u.pos) - pick.at).length();
        if (d < best) best = d, who = id;
    }
    if (who == sim::kNoEntity) {
        say("Select a soldier to work it");
        return;
    }
    issue(local_, who, sim::Command::Type::Spring, pick.at);
    if (pick.kind == Pick::Kind::Piece) pending_.back().objectIndex = pick.index;
    else pending_.back().targetUnit = static_cast<sim::EntityId>(pick.index);
    markOrdered({who});
}

std::string Battle::pieceWords(const Pick& pick) const {
    if (pick.kind == Pick::Kind::Keg) return "Light the keg and send it rolling";
    if (pick.index < 0 || static_cast<size_t>(pick.index) >= world_->traps().size()) return "";
    const Trap& t = world_->traps()[static_cast<size_t>(pick.index)];
    int32_t foes = 0, friends = 0;
    world_->trapToll(static_cast<size_t>(pick.index), local_, foes, friends);
    std::string s = t.kind == Trap::Kind::Column ? "Push the standing stone over" : std::string("Let the ") + (t.kind == Trap::Kind::Rocks ? "rocks" : t.kind == Trap::Kind::Logs ? "logs" : t.kind == Trap::Kind::Kegs ? "kegs" : "great boulder") + " go";
    s += ": " + std::to_string(foes) + (foes == 1 ? " foe" : " foes") + " in the way";
    if (friends > 0) s += ", " + std::to_string(friends) + " of yours";
    return s;
}

void Battle::aiSpring(sim::PlayerId side) {
    // The computer's eye for a set piece: a man near one with a good few of the foe in its way, and hardly any of his own,
    // goes to it (one man to a piece).
    const auto& traps = world_->traps();
    for (size_t i = 0; i < traps.size(); ++i) {
        if (!traps[i].ready()) continue;
        int32_t foes = 0, friends = 0;
        world_->trapToll(i, side, foes, friends);
        if (foes < 6 || friends * 5 > foes) continue;
        const Vec3 lever = traps[i].lever();
        bool taken = false;
        sim::EntityId who = sim::kNoEntity;
        Fixed best = m(55 * 55);
        for (const sim::Unit& u : world_->units()) {
            if (!u.alive() || u.owner != side) continue;
            taken = taken || u.trap == static_cast<int32_t>(i);
            if (u.trap >= 0 || u.routed || u.inAir() || u.stats.gait == sim::Gait::Wheeled || u.stats.mounted || u.stats.type == static_cast<uint8_t>(sim::UnitType::Hero)) continue;
            const Fixed d = (u.pos - lever).flat().lengthSq();
            if (d < best) best = d, who = u.id;
        }
        if (taken || who == sim::kNoEntity) continue;
        issue(side, who, sim::Command::Type::Spring, toV3(lever));
        pending_.back().objectIndex = static_cast<int32_t>(i);
    }
}

void Battle::aiKeepSprings(sim::PlayerId side) {
    // A man already on his way to a piece is left to it: his squad's next order is not for him.
    const auto& traps = world_->traps();
    std::vector<sim::EntityId> sent;  // (this very step)
    for (const sim::Command& c : pending_)
        if (c.player == side && c.type == sim::Command::Type::Spring) sent.push_back(c.unit);
    std::erase_if(pending_, [&](const sim::Command& c) {
        if (c.player != side || c.type == sim::Command::Type::Spring || c.unit == sim::kNoEntity || c.unit > world_->units().size()) return false;
        const int32_t t = world_->units()[c.unit - 1].trap;
        if (t >= 0) return static_cast<size_t>(t) < traps.size() && traps[static_cast<size_t>(t)].ready();
        return std::find(sent.begin(), sent.end(), c.unit) != sent.end();
    });
}

void Battle::presentPieces() {
    // Standing stones coming down shed grit; a whirlwind carries its dust; and what the powers leave (Battle::applyImpacts).
    const uint32_t tick = world_->tick();
    const auto rnd = [&] { return static_cast<float>((fxSeed_ = fxSeed_ * 1664525u + 1013904223u + tick) >> 8 & 0xFFFF) / 65535.0f; };
    const auto srnd = [&] { return rnd() * 2.0f - 1.0f; };
    for (const Trap& t : world_->traps()) {
        if (t.ready() || t.fallen || t.kind != Trap::Kind::Column) continue;
        const V3 at = toV3(t.pos);
        for (int k = 0; k < 2; ++k) emit(Particle::Kind::Smoke, at + V3{srnd(), srnd(), 0.2f}, {srnd(), srnd(), 0.6f + rnd()}, 1.4f, 0.6f);
        emit(Particle::Kind::Dirt, at + V3{srnd(), srnd(), rnd() * 6}, {srnd() * 2, srnd() * 2, 1}, 1.0f, 0.1f);
    }
    for (const sim::Whirl& w : world_->whirls()) {
        const V3 at = toV3(w.pos);
        const float r = static_cast<float>(w.radius.toDouble());
        for (int k = 0; k < 20; ++k) {
            const float h = rnd() * 18.0f, a = static_cast<float>(tick) * 0.35f + static_cast<float>(k) * 0.7f + h * 0.4f, out = r * (0.18f + 0.55f * h / 18.0f);
            emit(k % 5 ? Particle::Kind::Smoke : Particle::Kind::Earth, at + V3{std::cos(a) * out, std::sin(a) * out, h}, {-std::sin(a) * 11.0f, std::cos(a) * 11.0f, 3.0f}, 0.5f + rnd() * 0.4f, 0.55f + h * 0.08f);
        }
        for (int k = 0; k < 3; ++k) emit(Particle::Kind::Dirt, at + V3{srnd() * r * 0.6f, srnd() * r * 0.6f, 0.2f}, {srnd() * 6, srnd() * 6, 6 + rnd() * 6}, 1.3f, 0.08f + rnd() * 0.1f);
    }
}

void Battle::presentBolt(const V3& at) {
    // A jagged stroke out of the cloud, for an eighth of a second; the flash of it on the ground.
    const auto rnd = [&] { return static_cast<float>((fxSeed_ = fxSeed_ * 1664525u + 1013904223u) >> 8 & 0xFFFF) / 65535.0f; };
    V3 p = at;
    for (int leg = 0; leg < 14; ++leg) {
        const V3 next = p + V3{(rnd() - 0.5f) * 5.0f, (rnd() - 0.5f) * 5.0f, 5.0f};
        for (int k = 0; k < 9; ++k) emit(Particle::Kind::Flash, p + (next - p) * (static_cast<float>(k) / 9.0f), {}, 0.16f, 0.9f);
        p = next;
    }
    emit(Particle::Kind::Flash, at + V3{0, 0, 1}, {}, 0.2f, 9.0f);
    for (int k = 0; k < 30; ++k) emit(Particle::Kind::Spark, at, {(rnd() - 0.5f) * 16, (rnd() - 0.5f) * 16, 3 + rnd() * 9}, 0.9f, 0.07f);
}

}  // namespace illyria::game
