// Ground shaped round a match's flag, alike for every side (made_ground.h SiteGround): the window's own land folded onto
// itself under the site's images, then the site's rises, water, woods, walls, stones and bridges laid at every image.
#include <algorithm>
#include <array>
#include <cstdlib>

#include "illyria/sim/made_ground.h"
#include "illyria/sim/noise.h"

namespace illyria::sim {

namespace {

constexpr int32_t kCell = 4;  // (Region's cell)
constexpr uint64_t kRagSeed = 0x5173E6, kTreeSeed = 0x7EE5;

Fixed m(int64_t metres) { return Fixed::fromInt(metres); }
Fixed cm(int64_t c) { return Fixed::fromRatio(c, 100); }

Vec3 apply(const SiteGround::Image& im, Fixed x, Fixed y) {
    return {(x * im.xx + y * im.xy) / 1000, (x * im.yx + y * im.yy) / 1000, Fixed::zero()};
}

// A shape laid at one image: its middle and its long axis there.
struct Placed {
    SiteGround::Shape s;
    Fixed x, y, dx, dy;  // (dx, dy) a unit vector
    // The axes of the other images that lay it on itself (about its own middle: a disc in the site's middle): its ragged
    // edge is the mean of the edges in all of them, so that it is the same under each.
    std::vector<std::array<Fixed, 2>> also;
    // How far in from its edge a point is, as a share of the shape (0 at the edge, 1 at the middle; below 0 outside), and
    // in metres (by its narrower half).
    Fixed inside(Fixed px, Fixed py) const {
        const Fixed rx = px - x, ry = py - y;
        const Fixed u = rx * dx + ry * dy, v = ry * dx - rx * dy;
        const Fixed a = u / m(s.rx), b = v / m(s.ry);
        Fixed q = s.box ? max(abs(a), abs(b)) : sqrt(a * a + b * b);
        if (s.ragged > 0) {
            // The same noise in the shape's own frame at every image (v by its size alone: a mirror keeps the edge).
            const uint64_t seed = kRagSeed + static_cast<uint64_t>(s.rx * 131 + s.ry);
            Fixed n = noise::fbm(seed, u, abs(v), 18);
            for (const auto& [ex, ey] : also) n += noise::fbm(seed, rx * ex + ry * ey, abs(ry * ex - rx * ey), 18);
            n = n / static_cast<int64_t>(also.size() + 1);
            q = q * (Fixed::one() + cm(s.ragged) * (n * 2 - Fixed::one()));
        }
        return Fixed::one() - q;
    }
    Fixed insideM(Fixed px, Fixed py) const { return inside(px, py) * m(std::min(s.rx, s.ry)); }
};

Placed place(const SiteGround::Shape& s, const SiteGround::Image& im) {
    const Vec3 c = apply(im, m(s.x), m(s.y));
    Vec3 d = apply(im, Fixed::fromRatio(s.dx, 1000), Fixed::fromRatio(s.dy, 1000));
    const Fixed len = d.length();
    d = len > Fixed::zero() ? Vec3{d.x / len, d.y / len, Fixed::zero()} : Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()};
    return {s, c.x, c.y, d.x, d.y};
}

// The shape at every image, each place once: an image that lays it on itself (about its own middle) adds its axis to the
// one already laid there instead of laying it twice. (Laid again when the axis was not the same or its reverse, a disc
// in the middle of a site for three or four teams stood there three or two times over: a hill three times as high, and
// for four teams its edge alike under a half turn but not a quarter.)
template <class T>
std::vector<std::pair<Placed, const T*>> everywhere(const std::vector<T>& items, const std::vector<SiteGround::Image>& images) {
    std::vector<std::pair<Placed, const T*>> out;
    const Fixed close = Fixed::fromRatio(1, 4);
    for (const T& item : items) {
        const size_t first = out.size();
        for (const SiteGround::Image& im : images) {
            const Placed p = place(item.at, im);
            Placed* same = nullptr;
            for (size_t k = first; k < out.size() && same == nullptr; ++k)
                if (abs(p.x - out[k].first.x) < close && abs(p.y - out[k].first.y) < close) same = &out[k].first;
            if (same == nullptr) out.push_back({p, &item});
            else same->also.push_back({p.dx, p.dy});
        }
    }
    return out;
}

bool samePoint(const Vec3& a, const Vec3& b) { return abs(a.x - b.x) < Fixed::fromRatio(1, 4) && abs(a.y - b.y) < Fixed::fromRatio(1, 4); }

bool wetGround(Ground g) { return g == Ground::Shallows || g == Ground::DeepWater; }

bool natural(Obstacle::Kind k) {
    return k == Obstacle::Kind::Pine || k == Obstacle::Kind::Oak || k == Obstacle::Kind::Bush || k == Obstacle::Kind::Rock ||
           k == Obstacle::Kind::Boulder || k == Obstacle::Kind::Log;
}

}  // namespace

std::shared_ptr<const Region> siteGround(const Region& window, const SiteGround& g, SiteLaid* laid) {
    Region rg = window;
    const int32_t cells = rg.terrain_.cells(), n = cells + 1;
    const Fixed mid = m(cells * kCell / 2);
    const Fixed radius = m(g.radius), outer = m(g.radius + g.margin);
    std::vector<SiteGround::Image> images = g.images;
    if (images.empty()) images.push_back({});
    const auto sampleAt = [&](int32_t ix, int32_t iy) -> size_t { return static_cast<size_t>(iy) * static_cast<size_t>(n) + static_cast<size_t>(ix); };
    const auto inWindow = [&](Fixed v) { return clamp(v, Fixed::zero(), m(cells * kCell)); };
    // The land's level: the mean of the window's over the site.
    Fixed level;
    {
        Fixed sum;
        int64_t count = 0;
        for (int32_t iy = 0; iy < n; ++iy)
            for (int32_t ix = 0; ix < n; ++ix)
                if (Vec3{m(ix * kCell) - mid, m(iy * kCell) - mid, Fixed::zero()}.lengthSq() < radius * radius) sum += window.terrain_.samples()[sampleAt(ix, iy)], ++count;
        level = count > 0 ? sum / count : window.terrain_.heightAt(mid, mid);
    }
    const Fixed surface = level + cm(g.waterCm);
    const Fixed open = m(g.open);
    // How much of the window's relief is kept at a distance from the middle.
    const auto reliefAt = [&](Fixed d) {
        if (open <= Fixed::zero()) return Fixed::one();
        return noise::smoothstep(clamp((d - open / 2) / (open / 2), Fixed::zero(), Fixed::one()));
    };

    const auto rises = everywhere(g.rises, images);
    const auto waters = everywhere(g.waters, images);
    const auto patches = everywhere(g.patches, images);

    // The made land at a point (from the middle): the window's folded, the rises, the water dug, the shoals and isles.
    const auto made = [&](Fixed x, Fixed y) {
        Fixed sum;
        for (const SiteGround::Image& im : images) {
            const Vec3 p = apply(im, x, y);
            sum += window.terrain_.heightAt(inWindow(mid + p.x), inWindow(mid + p.y));
        }
        Fixed h = level + (sum / static_cast<int64_t>(images.size()) - level) * reliefAt(Vec3{x, y, Fixed::zero()}.length()) * g.reliefPct / 100;
        for (const auto& [p, r] : rises) {
            if (r->isle) continue;
            const Fixed in = p.inside(x, y);
            if (in <= Fixed::zero()) continue;
            const Fixed s = r->topPct >= 100 ? Fixed::one() : clamp(in / (Fixed::one() - cm(r->topPct)), Fixed::zero(), Fixed::one());
            h += cm(r->rise) * noise::smoothstep(s);
        }
        for (const auto& [p, w] : waters) {
            if (w->ford) continue;
            const Fixed in = p.insideM(x, y);
            if (in <= -m(w->shore) * 3) continue;
            const Fixed s = noise::smoothstep(clamp(in / m(std::max(1, w->shore)), Fixed::zero(), Fixed::one()));
            const Fixed bank = in < Fixed::zero() ? -in / 5 : Fixed::zero();
            h = min(h, surface - cm(w->depth) * s + bank);
        }
        for (const auto& [p, w] : waters) {
            if (!w->ford) continue;
            const Fixed in = p.insideM(x, y);
            if (in <= Fixed::zero()) continue;
            const Fixed s = noise::smoothstep(clamp(in / m(std::max(1, w->shore)), Fixed::zero(), Fixed::one()));
            h = max(h, surface - cm(w->depth) - (Fixed::one() - s) * 3);
        }
        for (const auto& [p, r] : rises) {
            if (!r->isle) continue;
            const Fixed in = p.inside(x, y);
            if (in <= Fixed::zero()) continue;
            const Fixed s = noise::smoothstep(clamp(in / (Fixed::one() - cm(std::min(r->topPct, 99))), Fixed::zero(), Fixed::one()));
            h = max(h, surface - Fixed::one() + (cm(r->rise) + Fixed::one()) * s);
        }
        return h;
    };
    const auto wetAt = [&](Fixed x, Fixed y) {
        for (const auto& [p, w] : waters)
            if (!w->ford && p.inside(x, y) > Fixed::zero()) return true;
        return false;
    };
    // How much of the made land holds at a distance from the middle: all of it inside the radius, none past the margin.
    const auto weight = [&](Fixed d) { return d <= radius ? Fixed::one() : d >= outer ? Fixed::zero() : Fixed::one() - (d - radius) / m(std::max(1, g.margin)); };

    // The heights and the water.
    std::vector<Fixed> heights = rg.terrain_.samples();
    for (int32_t iy = 0; iy < n; ++iy)
        for (int32_t ix = 0; ix < n; ++ix) {
            const Fixed x = m(ix * kCell) - mid, y = m(iy * kCell) - mid;
            const Fixed d = Vec3{x, y, Fixed::zero()}.length();
            if (d >= outer) continue;
            const Fixed w = weight(d);
            Fixed& h = heights[sampleAt(ix, iy)];
            h = made(x, y) * w + h * (Fixed::one() - w);
            // The site's own water inside; in the margin the window's, where the land eased back is still under it (a
            // river of the window comes to a shore there).
            Fixed& water = rg.water_[sampleAt(ix, iy)];
            if (d < radius) water = wetAt(x, y) ? surface : Fixed::fromRaw(Region::kDryRaw);
            else if (water.raw != Region::kDryRaw && h >= water) water = Fixed::fromRaw(Region::kDryRaw);
        }
    rg.terrain_ = Terrain::fromSamples(cells, rg.terrain_.cellSize(), std::move(heights));
    const Terrain& t = rg.terrain_;

    // The walls and the bridges, at every image.
    rg.walls_.erase(std::remove_if(rg.walls_.begin(), rg.walls_.end(), [&](const WallSeg& w) { return ((w.a + w.b) * Fixed::fromRatio(1, 2) - Vec3{mid, mid, w.a.z}).flat().length() < outer; }), rg.walls_.end());
    // The window's decks on it go (a bridge, a ruin's platform and its stair, with the platform itself); the floors that
    // stay keep their decks by their new places.
    {
        const auto onIt = [&](const Vec3& p) { return (p - Vec3{mid, mid, p.z}).flat().length() < outer; };
        std::vector<uint8_t> gone(rg.decks_.size(), 0);
        for (size_t i = 0; i < rg.decks_.size(); ++i) gone[i] = onIt(rg.decks_[i].centre);
        std::erase_if(rg.floors_, [&](const Floor& f) { return gone[f.deck] || gone[f.stair]; });
        std::vector<size_t> moved(rg.decks_.size(), 0);
        std::vector<Deck> decks;
        for (size_t i = 0; i < rg.decks_.size(); ++i)
            if (!gone[i]) {
                moved[i] = decks.size();
                decks.push_back(rg.decks_[i]);
            }
        for (Floor& f : rg.floors_) f.deck = moved[f.deck], f.stair = moved[f.stair];
        rg.decks_ = std::move(decks);
    }
    std::vector<WallSeg> walls;
    for (const SiteGround::Wall& w : g.walls)
        for (const SiteGround::Image& im : images) {
            Vec3 a = apply(im, m(w.ax), m(w.ay)) + Vec3{mid, mid, Fixed::zero()}, b = apply(im, m(w.bx), m(w.by)) + Vec3{mid, mid, Fixed::zero()};
            bool again = false;
            for (const WallSeg& o : walls) again = again || (samePoint(o.a, a) && samePoint(o.b, b)) || (samePoint(o.a, b) && samePoint(o.b, a));
            if (again) continue;
            const Fixed foot = min(t.heightAt(a.x, a.y), t.heightAt(b.x, b.y));
            a.z = b.z = foot;
            walls.push_back({a, b, cm(w.thick) / 2, foot + cm(w.top)});
        }
    if (laid) laid->wallsFrom = rg.walls_.size();
    rg.walls_.insert(rg.walls_.end(), walls.begin(), walls.end());
    std::vector<Deck> decks;
    for (const SiteGround::Bridge& br : g.bridges)
        for (const SiteGround::Image& im : images) {
            const Vec3 c = apply(im, m(br.x), m(br.y)) + Vec3{mid, mid, Fixed::zero()};
            Vec3 dir = apply(im, Fixed::fromRatio(br.dx, 1000), Fixed::fromRatio(br.dy, 1000));
            const Fixed len = dir.length();
            dir = {dir.x / len, dir.y / len, Fixed::zero()};
            bool again = false;
            for (const Deck& o : decks) again = again || (samePoint(o.centre, c) && abs(abs(o.dir.x * dir.x + o.dir.y * dir.y) - Fixed::one()) < Fixed::fromRatio(1, 100));
            if (again) continue;
            Deck d{{c.x, c.y, surface + cm(br.deck)}, dir, m(br.halfSpan + br.ramp), m(br.halfWidth), false};
            d.rampLo = d.rampHi = m(br.ramp);
            const Vec3 lo = c - dir * m(br.halfSpan + br.ramp), hi = c + dir * m(br.halfSpan + br.ramp);
            d.endLo = t.heightAt(lo.x, lo.y);
            d.endHi = t.heightAt(hi.x, hi.y);
            decks.push_back(d);
        }
    if (laid) laid->decksFrom = rg.decks_.size();
    rg.decks_.insert(rg.decks_.end(), decks.begin(), decks.end());

    // The ground: the kind most of a cell's images have (the least kind on a tie), then the patches, the water, the decks.
    for (int32_t iy = 0; iy < cells; ++iy)
        for (int32_t ix = 0; ix < cells; ++ix) {
            const Fixed x = m(ix * kCell) + m(kCell) / 2 - mid, y = m(iy * kCell) + m(kCell) / 2 - mid;
            const Fixed d = Vec3{x, y, Fixed::zero()}.length();
            if (d >= outer) continue;
            Ground& cell = rg.ground_[static_cast<size_t>(iy) * static_cast<size_t>(cells) + static_cast<size_t>(ix)];
            const auto dryKind = [](Ground k) { return wetGround(k) || k == Ground::Road || k == Ground::Bridge ? Ground::Plains : k; };
            const size_t i00 = sampleAt(ix, iy), i10 = i00 + 1, i01 = i00 + static_cast<size_t>(n), i11 = i01 + 1;
            int wet = 0;
            Fixed level4;
            for (size_t k : {i00, i10, i01, i11})
                if (rg.water_[k].raw != Region::kDryRaw) ++wet, level4 += rg.water_[k];
            const Fixed z = (t.samples()[i00] + t.samples()[i10] + t.samples()[i01] + t.samples()[i11]) / 4;
            const auto wetKind = [&](Fixed top) { return top - z < Fixed::fromRatio(11, 10) ? Ground::Shallows : Ground::DeepWater; };
            if (d >= radius) {
                cell = wet >= 2 && level4 / wet > z ? wetKind(level4 / wet) : dryKind(cell);
                continue;
            }
            std::array<int, 10> votes{};
            for (const SiteGround::Image& im : images) {
                const Vec3 p = apply(im, x, y);
                ++votes[static_cast<size_t>(dryKind(window.groundAt(inWindow(mid + p.x), inWindow(mid + p.y))))];
            }
            cell = d < open ? Ground::Plains : static_cast<Ground>(std::max_element(votes.begin(), votes.end()) - votes.begin());
            for (const auto& [p, patch] : patches)
                if (p.inside(x, y) > Fixed::zero()) cell = patch->ground;
            if (wet >= 2 && surface > z) cell = wetKind(surface);
            for (const Deck& dk : decks)
                if (Deck{dk.centre, dk.dir, dk.halfSpan, dk.halfWidth + m(kCell) * 3 / 4}.contains(mid + x, mid + y) && dk.heightAt(mid + x, mid + y) > z + Fixed::fromRatio(1, 2))
                    cell = Ground::Bridge;
        }

    // What stands on it: the window's own trees, bushes and rocks outside, and inside folded (each one whose place is the
    // least of its images' is set at all of them); then the woods' trees and the stones. None in water, on a bridge, in a
    // clearing or against a wall.
    const auto local = [&](const Vec3& p) { return Vec3{p.x - mid, p.y - mid, Fixed::zero()}; };
    const auto blocked = [&](const Vec3& at, Fixed reach) {
        const Ground gr = rg.groundAt(at.x, at.y);
        if (wetGround(gr) || gr == Ground::Bridge) return true;
        const Vec3 l = local(at);
        for (const SiteGround::Clear& c : g.clears)
            for (const SiteGround::Image& im : images)
                if ((apply(im, m(c.x), m(c.y)) - l).flat().lengthSq() < m(c.r) * m(c.r)) return true;
        for (const WallSeg& w : walls) {
            const Vec3 ab = (w.b - w.a).flat();
            const Fixed len2 = ab.lengthSq();
            const Fixed s = len2 > Fixed::zero() ? clamp((at - w.a).flat().dot(ab) / len2, Fixed::zero(), Fixed::one()) : Fixed::zero();
            const Fixed keep = w.halfThick + reach + Fixed::one();
            if ((at - (w.a + ab * s)).flat().lengthSq() < keep * keep) return true;
        }
        return false;
    };
    std::vector<Obstacle> kept, grown;
    for (const Obstacle& o : rg.obstacles_) {
        const Fixed d = local(o.pos).length();
        if (d >= outer) {
            kept.push_back(o);
            continue;
        }
        if (!natural(o.kind) || o.inWater()) continue;
        if (d >= radius) {
            Obstacle q = o;
            q.pos.z = t.heightAt(q.pos.x, q.pos.y);
            if (!wetGround(rg.groundAt(q.pos.x, q.pos.y))) kept.push_back(q);
            continue;
        }
        const Vec3 l = local(o.pos);
        if (d < open) continue;
        bool least = true;
        for (const SiteGround::Image& im : images) {
            const Vec3 p = apply(im, l.x, l.y);
            least = least && (l.x < p.x || (l.x == p.x && l.y <= p.y));
        }
        if (!least) continue;
        for (const SiteGround::Image& im : images) {
            Obstacle q = o;
            const Vec3 p = apply(im, l.x, l.y);
            q.pos = {mid + p.x, mid + p.y, Fixed::zero()};
            bool again = false;
            for (const Obstacle& was : grown) again = again || samePoint(was.pos, q.pos);
            if (again || local(q.pos).length() >= radius || blocked(q.pos, q.radius)) continue;
            q.pos.z = t.heightAt(q.pos.x, q.pos.y);
            grown.push_back(q);
        }
    }
    // The woods' trees: on a 5 m grid in each wood's own frame (the same trees at every image of it). A wood an image lays on
    // itself (in the middle of the site) keeps, as the window's trees do, the trees whose place is the least of its images'
    // and sets each at all of them (else its grid stood there two or more times over, a wood as thick again).
    for (size_t f = 0; f < g.patches.size(); ++f) {
        const SiteGround::Patch& patch = g.patches[f];
        if (patch.ground != Ground::Forest) continue;
        const Placed base = place(patch.at, {});
        bool fixed = false;
        for (size_t k = 1; k < images.size(); ++k) {
            const Placed q = place(patch.at, images[k]);
            fixed = fixed || (abs(q.x - base.x) < Fixed::fromRatio(1, 4) && abs(q.y - base.y) < Fixed::fromRatio(1, 4));
        }
        const int32_t reach = std::max(patch.at.rx, patch.at.ry) * 3 / 2 / 5 + 1;
        for (int32_t gy = -reach; gy <= reach; ++gy)
            for (int32_t gx = -reach; gx <= reach; ++gx) {
                const uint64_t seed = kTreeSeed + f * 977;
                Region::SceneryPoint sp;
                const Fixed u = m(gx * 5) + noise::lattice(seed ^ 0x51, gx, gy) * 4 - m(2), v = m(gy * 5) + noise::lattice(seed ^ 0x52, gx, gy) * 4 - m(2);
                sp.roll = noise::lattice(seed ^ 0x53, gx, gy);
                sp.variant = static_cast<uint32_t>((noise::lattice(seed ^ 0x54, gx, gy) * 4).floorToInt());
                sp.size = noise::lattice(seed ^ 0x55, gx, gy);
                // The point in the wood's frame, then where the wood lies at its first image.
                sp.x = base.x + u * base.dx - v * base.dy;
                sp.y = base.y + u * base.dy + v * base.dx;
                if (base.inside(sp.x, sp.y) <= Fixed::zero()) continue;
                Obstacle o;
                if (!Region::sceneryAt(seed, sp, Ground::Forest, false, level, o) || o.kind == Obstacle::Kind::Rock || o.kind == Obstacle::Kind::Boulder) continue;
                if (fixed) {
                    bool least = true;
                    for (const SiteGround::Image& im : images) {
                        const Vec3 p = apply(im, sp.x, sp.y);
                        least = least && (sp.x < p.x || (sp.x == p.x && sp.y <= p.y));
                    }
                    if (!least) continue;
                }
                for (const SiteGround::Image& im : images) {
                    const Placed at = place(patch.at, im);
                    Obstacle q = o;
                    q.pos = {mid + at.x + u * at.dx - v * at.dy, mid + at.y + u * at.dy + v * at.dx, Fixed::zero()};
                    if (fixed) q.pos = Vec3{mid, mid, Fixed::zero()} + apply(im, sp.x, sp.y);
                    bool again = false;
                    for (const Obstacle& was : grown) again = again || samePoint(was.pos, q.pos);
                    if (again || blocked(q.pos, q.radius)) continue;
                    q.pos.z = t.heightAt(q.pos.x, q.pos.y);
                    grown.push_back(q);
                }
            }
    }
    for (const SiteGround::Stone& s : g.stones)
        for (const SiteGround::Image& im : images) {
            const Vec3 p = apply(im, m(s.x), m(s.y));
            Obstacle o;
            o.kind = s.kind;
            o.pos = {mid + p.x, mid + p.y, Fixed::zero()};
            bool again = false;
            for (const Obstacle& was : grown) again = again || (was.kind == o.kind && samePoint(was.pos, o.pos));
            if (again) continue;
            o.pos.z = t.heightAt(o.pos.x, o.pos.y);
            o.radius = cm(s.radius);
            o.height = cm(s.height);
            o.solid = true;
            grown.push_back(o);
        }
    kept.insert(kept.end(), grown.begin(), grown.end());
    rg.obstacles_ = std::move(kept);

    // No road, river, berm or pond of the window crosses it.
    const auto near = [&](const Vec3& p) { return local(p).length() < outer; };
    const auto crosses = [&](const Polyline& line) {
        for (size_t i = 0; i + 1 < line.points.size(); ++i)
            for (int k = 0; k <= 16; ++k)
                if (near(line.points[i] + (line.points[i + 1] - line.points[i]) * Fixed::fromRatio(k, 16))) return true;
        return line.points.size() == 1 && near(line.points[0]);
    };
    std::erase_if(rg.roads_, crosses);
    std::erase_if(rg.rivers_, crosses);
    std::erase_if(rg.berms_, crosses);
    std::erase_if(rg.ponds_, near);
    rg.mirror_ = {};
    // (The grids of decks and walls are built again on first use.)
    rg.deckGrid_ = rg.wallGrid_ = rg.rampGrid_ = rg.gateGrid_ = rg.floorBaseGrid_ = rg.floorStairGrid_ = {};
    rg.deckReach_.clear();
    return std::make_shared<const Region>(std::move(rg));
}

}  // namespace illyria::sim
