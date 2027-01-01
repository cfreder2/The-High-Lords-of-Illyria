// The ground markers of orders (Battle::orderMarks): a yellow ring where each
// soldier of a moving formation will stand, with a tick the way he will face;
// a red ring under the soldier they are after (it follows him) or on the
// spot or gate they shoot at, and a dotted red line from each attacker.
// pushPathLines draws Battle::pathLines the same way: where each group is going.
// They lie on the floor (Battle::floorAt): the ground, or the wall-walk,
// stair or bridge deck there; the decal shader drapes them over the ground.

#include <algorithm>
#include <cmath>

#include "renderer.h"
#include "illyria/game/mode.h"

namespace illyria::game {

namespace {
using Stance = sim::World::Stance;
constexpr float kDecalRing = 2, kDecalDot = 7, kDecalArrow = 8;  // as renderer.cpp
constexpr float kYellow[3] = {1.0f, 0.86f, 0.18f};
constexpr float kRed[3] = {1.0f, 0.2f, 0.14f};
constexpr float kLineGap = 1.4f;  // metres between the dots of an attack line
constexpr int kMaxLineDots = 45;
}  // namespace

void pushOrderMarks(const Battle& battle, float seconds, std::vector<float>& decals) {
    float fade = 0;  // 1 - the mark's opacity (decal extra.w)
    const auto mark = [&](const V3& p, float yaw, float size, float type, const float* rgb) {
        decals.insert(decals.end(), {p.x, p.y, p.z, yaw, size, 0, type, rgb[0], rgb[1], rgb[2], fade});
    };
    // Each target once, however many are after it: a ring that breathes.
    const float pulse = 1.0f + 0.12f * std::sin(seconds * 6.0f);
    std::vector<V3> ringed;
    for (const Battle::OrderMark& m : battle.orderMarks()) {
        fade = 1.0f - m.opacity;
        switch (m.kind) {
            case Battle::OrderMark::Kind::Slot:
                mark(m.pos, 0, m.size, kDecalRing, kYellow);
                mark(m.pos + m.face * (m.size * 0.95f), std::atan2(m.face.y, m.face.x), m.size * 0.42f, kDecalArrow, kYellow);
                break;
            case Battle::OrderMark::Kind::Target:
            case Battle::OrderMark::Kind::Spot: {
                const bool seen = std::any_of(ringed.begin(), ringed.end(), [&](const V3& r) {
                    return (r.x - m.pos.x) * (r.x - m.pos.x) + (r.y - m.pos.y) * (r.y - m.pos.y) < 0.04f;
                });
                if (!seen) {
                    ringed.push_back(m.pos);
                    mark(m.pos, 0, m.size * pulse, kDecalRing, kRed);
                    if (m.kind == Battle::OrderMark::Kind::Target) mark(m.pos, 0, m.size * 0.62f, kDecalRing, kRed);
                }
                // The line, from just outside the attacker to the ring's edge.
                const V3 d{m.pos.x - m.from.x, m.pos.y - m.from.y, 0};
                const float len = d.length();
                if (len < 2.0f) break;
                const V3 dir = d * (1.0f / len);
                const float end = len - m.size * 0.8f;
                const float gap = std::max(kLineGap, end / kMaxLineDots);
                // The dots creep toward the target.
                const float phase = std::fmod(seconds * 2.0f, 1.0f) * gap;
                for (float t = 0.8f + phase; t < end; t += gap) {
                    V3 p = m.from + dir * t;
                    p.z = battle.floorAt(p);  // off the wall-walk, down on the ground
                    mark(p, 0, 0.13f, kDecalDot, kRed);
                }
                break;
            }
        }
    }
}

// A ring of dots on the ground, as far as the selected shooters reach: the bowmen's, the engines' (and the engines' nearest throw,
// within which they cannot shoot). They creep round slowly. The dots lie on the floor each stands on.
void pushRangeRings(const Battle& battle, float seconds, std::vector<float>& decals) {
    constexpr float kBlue[3] = {0.4f, 0.9f, 1.0f};
    constexpr float kDotSpacing = 4.0f;
    constexpr int kMaxDots = 360;
    for (const Battle::RangeRing& ring : battle.rangeRings()) {
        for (const float radius : {ring.radius, ring.inner}) {
            if (radius < 3.0f) continue;
            const int dots = std::min(kMaxDots, std::max(12, static_cast<int>(6.2831853f * radius / kDotSpacing)));
            for (int i = 0; i < dots; ++i) {
                const float a = 6.2831853f * (static_cast<float>(i) + 0.15f * seconds) / static_cast<float>(dots);
                V3 p{ring.centre.x + std::cos(a) * radius, ring.centre.y + std::sin(a) * radius, 0};
                p.z = battle.floorAt(p);
                decals.insert(decals.end(), {p.x, p.y, p.z, 0, radius > ring.inner ? 0.9f : 0.6f, 0, kDecalDot, kBlue[0], kBlue[1], kBlue[2], radius == ring.radius ? 0.1f : 0.35f});
            }
        }
    }
}

// The lord's call while the Rally key is held (Battle::rallyRing): a ring of dots as far as it carries, gold with broken men
// inside it, pale with none.
// A ring of dots on the floor, turning slowly: `size` metres each, every third left out when `broken`.
void pushDotRing(const Battle& battle, V3 centre, float radius, const float c[3], float seconds, float size, bool broken, std::vector<float>& decals) {
    const int dots = std::max(24, static_cast<int>(6.2831853f * radius / 2.5f));
    for (int i = 0; i < dots; ++i) {
        if (broken && i % 3 == 2) continue;
        const float a = 6.2831853f * (static_cast<float>(i) + 0.3f * seconds) / static_cast<float>(dots);
        V3 p{centre.x + std::cos(a) * radius, centre.y + std::sin(a) * radius, 0};
        p.z = battle.floorAt(p);
        decals.insert(decals.end(), {p.x, p.y, p.z, 0, size, 0, kDecalDot, c[0], c[1], c[2], 0.1f});
    }
}

void pushRallyRing(const Battle& battle, float seconds, std::vector<float>& decals) {
    const Battle::RallyRing ring = battle.rallyRing();
    if (!ring.on) return;
    constexpr float kGold[3] = {1.0f, 0.85f, 0.3f}, kPale[3] = {0.85f, 0.85f, 0.85f};
    pushDotRing(battle, ring.centre, ring.radius, ring.heard > 0 ? kGold : kPale, seconds, 1.1f, false, decals);
}

// A match's circle (King of the Hill's flag: ModeRing): in the holder's colour while one holds it, red and broken and
// pulsing while it is contested, pale when nobody is in it.
void pushModeRing(const Battle& battle, float seconds, std::vector<float>& decals) {
    const BattleMode* mode = battle.mode();
    const ModeRing ring = mode ? mode->ring() : ModeRing{};
    if (!ring.on) return;
    constexpr float kContested[3] = {1.0f, 0.22f, 0.12f}, kEmpty[3] = {0.92f, 0.9f, 0.82f};
    const float held[3] = {ring.colour.x, ring.colour.y, ring.colour.z};
    const float pulse = ring.contested ? 1.0f + 0.35f * std::sin(seconds * 8.0f) : 1.0f;
    pushDotRing(battle, ring.centre, ring.radius, ring.contested ? kContested : ring.held ? held : kEmpty, seconds, 1.7f * pulse, ring.contested, decals);
}

// A town of the player's that is picked: a ring of gold about it, and the building itself roped off.
void pushTownPick(const Battle& battle, const Renderer::TownPick& pick, float seconds, std::vector<float>& decals) {
    constexpr float kGold[3] = {1.0f, 0.82f, 0.32f};
    if (pick.r > 0) pushDotRing(battle, {pick.x, pick.y, 0}, pick.r, kGold, seconds, 1.0f, false, decals);
    const Renderer::Glow& g = pick.glow[2];
    if (g.k < 0.9f) return;
    const float hx = g.hx + 0.9f, hy = g.hy + 0.9f, round = 4 * (hx + hy);
    const int dots = std::max(16, static_cast<int>(round / 0.9f));
    for (int i = 0; i < dots; ++i) {
        float d = std::fmod(round * (static_cast<float>(i) / static_cast<float>(dots)) + seconds * 0.6f, round);
        V3 p{g.x, g.y, 0};
        if (d < 2 * hx) p.x += d - hx, p.y -= hy;
        else if (d < 2 * hx + 2 * hy) p.x += hx, p.y += d - 2 * hx - hy;
        else if (d < 4 * hx + 2 * hy) p.x += hx - (d - 2 * hx - 2 * hy), p.y += hy;
        else p.x -= hx, p.y += hy - (d - 4 * hx - 2 * hy);
        p.z = battle.floorAt(p);
        decals.insert(decals.end(), {p.x, p.y, p.z, 0, 0.42f, 0, kDecalDot, kGold[0], kGold[1], kGold[2], 0.1f});
    }
}

// The charges the viewer's side has laid (Battle::satchelMarks): a mark on each and a ring of dots as wide as its blast, amber;
// red, and pulsing, with a friend standing inside; grey for one lying dead in water.
void pushSatchelMarks(const Battle& battle, float seconds, std::vector<float>& decals) {
    constexpr float kAmber[3] = {1.0f, 0.72f, 0.2f}, kDanger[3] = {1.0f, 0.15f, 0.1f}, kDead[3] = {0.55f, 0.6f, 0.65f};
    for (const Battle::SatchelMark& m : battle.satchelMarks()) {
        const float* c = m.dead ? kDead : m.friends > 0 ? kDanger : kAmber;
        const float pulse = m.friends > 0 && !m.dead ? 1.0f + 0.25f * std::sin(seconds * 9.0f) : 1.0f;
        V3 at = m.pos;
        at.z = battle.floorAt(at);
        decals.insert(decals.end(), {at.x, at.y, at.z, 0, 0.7f * pulse, 0, kDecalRing, c[0], c[1], c[2], 0});
        if (m.dead) continue;
        const int dots = std::max(16, static_cast<int>(6.2831853f * m.radius / 1.2f));
        for (int i = 0; i < dots; ++i) {
            const float a = 6.2831853f * (static_cast<float>(i) + 0.3f * seconds) / static_cast<float>(dots);
            V3 p{m.pos.x + std::cos(a) * m.radius, m.pos.y + std::sin(a) * m.radius, 0};
            p.z = battle.floorAt(p);
            decals.insert(decals.end(), {p.x, p.y, p.z, 0, 0.16f * pulse, 0, kDecalDot, c[0], c[1], c[2], 0});
        }
    }
}

void pushStoneForecasts(const Battle& battle, float seconds, std::vector<float>& decals) {
    constexpr float kAmber[3] = {1.0f, 0.66f, 0.2f};
    constexpr float kSmash = 3.0f;    // the stone's smash, metres (sim units.cpp)
    constexpr float kDotGap = 1.1f;   // metres between the dots of the roll
    const auto mark = [&](V3 p, float size, float type, float fade) {
        p.z = battle.floorAt(p);
        decals.insert(decals.end(), {p.x, p.y, p.z, 0, size, 0, type, kAmber[0], kAmber[1], kAmber[2], fade});
    };
    for (const Battle::StoneForecast& f : battle.stoneForecasts()) {
        mark(f.landing, kSmash * (1.0f + 0.04f * std::sin(seconds * 5.0f)), kDecalRing, 0.1f);
        mark(f.landing, 0.35f, kDecalDot, 0.1f);
        if (f.roll.size() < 2) continue;
        float total = 0;
        for (size_t i = 1; i < f.roll.size(); ++i) total += (f.roll[i] - f.roll[i - 1]).length();
        if (total < 1.0f) continue;
        // Dots along the roll, creeping the way it goes, fainter and smaller the slower it would be.
        float gone = 0, next = std::fmod(seconds * 3.0f, kDotGap);
        for (size_t i = 1; i < f.roll.size(); ++i) {
            const V3 a = f.roll[i - 1], d = f.roll[i] - a;
            const float len = d.length();
            for (; len > 1e-4f && next <= gone + len; next += kDotGap) {
                const float t = next / total;
                mark(a + d * ((next - gone) / len), 0.36f - 0.14f * t, kDecalDot, 0.05f + 0.8f * t);
            }
            gone += len;
        }
        mark(f.roll.back(), 0.6f, kDecalRing, 0.55f);  // where it would lie
    }
}

// --- Paths --------------------------------------------------------------------------------------------------------
// Three line languages, apart by shape as well as colour (for the colour-blind): a patrol (he fights what he meets)
// is a dashed line with chevrons ending in an open ring; a hunt (he ignores all but his quarry) a solid line with
// arrowheads ending in a cross-hair on the quarry; a plain move (a forced march, deaf to the enemy) a dotted line
// ending in a solid dot. Their widths and spacing are in screen pixels, so they read at 2 m and at 4900 m.

namespace {
constexpr float kDecalDash = 9, kDecalCross = 10, kDecalBadge = 11;
constexpr float kPatrol[3] = {0.35f, 0.95f, 0.72f};
constexpr float kHunt[3] = {1.0f, 0.3f, 0.1f};
constexpr float kMove[3] = {0.92f, 0.92f, 0.92f};
constexpr float kPlan[3] = {0.84f, 0.5f, 1.0f};  // orders held in the planning mode, not yet given: violet, whatever they are
constexpr int kStepsPerLine = 600;     // however long, however near the eye
constexpr size_t kMaxPathDecals = 3000;  // a frame's whole share (each mark has a dark one beneath it)
constexpr float kDark[3] = {0.03f, 0.03f, 0.04f};
constexpr float kOutlinePx = 2.0f;      // how much wider the dark mark under each is, all round

const float* colourOf(const RouteLine& line) {
    if (line.pending) return kPlan;
    const sim::World::Stance s = line.stance;
    return s == sim::World::Stance::Hunt ? kHunt : s == sim::World::Stance::Move ? kMove : kPatrol;
}
}  // namespace

size_t pushPathLines(const Battle& battle, const Camera& camera, float seconds, std::vector<float>& decals) {
    const bool close = camera.distance() < 60.0f && battle.selectionSize() <= 12;
    const std::vector<RouteLine> lines = battle.pathLines(close, camera.distance() > 600.0f);
    if (lines.empty()) return 0;
    const V3 eye = camera.eye();
    const float perPixel = 2.0f * std::tan(Camera::kFovY * 0.5f) / std::max(1.0f, camera.height());
    const float w = camera.width(), h = camera.height();
    size_t pushed = 0;
    std::vector<float> bright;  // the coloured marks, laid after every dark one so that no outline cuts across a line
    for (const RouteLine& line : lines) {
        if (line.points.size() < 2) continue;
        const float* rgb = colourOf(line);
        const float fade = 1.0f - line.opacity * (close ? 0.75f : 1.0f);
        const auto mpp = [&](const V3& p) { return std::max(1e-4f, (p - eye).length() * perPixel); };
        const auto put = [&](const V3& at, float yaw, float sizePx, float type, float digit = 0) {
            if (pushed + 2 > kMaxPathDecals) return;
            V3 p = at;
            p.z = battle.floorAt(p);
            const float m = mpp(at);
            // A dark mark a little larger beneath, so the line reads on pale ground and snow.
            decals.insert(decals.end(), {p.x, p.y, p.z, yaw, (sizePx + kOutlinePx) * m, digit, type, kDark[0], kDark[1], kDark[2], fade});
            bright.insert(bright.end(), {p.x, p.y, p.z, yaw, sizePx * m, digit, type, rgb[0], rgb[1], rgb[2], fade});
            pushed += 2;
        };
        const auto visible = [&](const V3& p) {
            float px, py;
            return camera.project(p, px, py) && px > -60 && py > -60 && px < w + 60 && py < h + 60;
        };
        const Stance stance = line.stance;
        // Orders only held (planning) are drawn in a look of their own: long dashes of the one violet, ending in their number.
        const bool plan = line.pending;
        const bool hunt = !plan && stance == Stance::Hunt, patrol = !plan && stance == Stance::Patrol;
        // Pixels from one mark to the next, and the size (half the length of a dash, the radius of a dot).
        const float period = plan ? 24.0f : patrol ? 30.0f : hunt ? 12.0f : 10.0f;
        const float markPx = plan ? 9.0f : patrol ? 8.0f : hunt ? 7.0f : 3.0f;
        const float markType = plan || patrol || hunt ? kDecalDash : kDecalDot;
        // The chevrons and arrowheads, every so many marks.
        const int every = patrol ? 3 : hunt ? 9 : 0;
        const float headPx = patrol ? 8.0f : 10.0f;
        const float total = routeLength(line.points);
        float s = std::fmod(seconds * 14.0f, period) * mpp(line.points[0]);  // the marks creep the way he goes
        int mark = 0;
        for (int step = 0; step < kStepsPerLine && s <= total; ++step) {
            float yaw = 0;
            const V3 p = alongMetres(line.points, s, &yaw);
            const float step_m = period * mpp(p);
            if (!visible(p)) {
                s += step_m * 4.0f;  // (not drawn: out of the picture; cross it quickly)
                mark += 4;
                continue;
            }
            if (every > 0 && mark % every == every - 1) {
                // A chevron in the gap, an arrowhead on the solid.
                put(patrol ? p + V3{std::cos(yaw), std::sin(yaw), 0} * (step_m * 0.5f) : p, yaw, headPx, kDecalArrow);
                if (patrol) put(p, yaw, markPx, markType);
            } else {
                put(p, yaw, markPx, markType);
            }
            s += step_m;
            ++mark;
        }
        // The end.
        const V3 end = line.points.back();
        if (visible(end)) {
            if (plan) put(end, 0, 8.0f, kDecalRing);
            else if (stance == Stance::Hunt) put(end, 0, 14.0f, kDecalCross);
            else if (stance == Stance::Patrol) put(end, 0, 11.0f, kDecalRing);
            else put(end, 0, 6.0f, kDecalDot);
            // A queued leg (or a held one) is numbered, a little beyond its end, upright on the screen.
            if (line.number > 0) {
                const V3 a = line.points[line.points.size() - 2];
                V3 dir{end.x - a.x, end.y - a.y, 0};
                const float len = dir.length();
                dir = len > 1e-4f ? dir * (1.0f / len) : V3{std::cos(camera.yaw()), std::sin(camera.yaw()), 0};
                put(end + dir * (17.0f * mpp(end)), camera.yaw() - 1.5707963f, 11.0f, kDecalBadge, static_cast<float>(std::min(line.number, 9)));
            }
        }
    }
    decals.insert(decals.end(), bright.begin(), bright.end());
    return pushed;
}

}  // namespace illyria::game
