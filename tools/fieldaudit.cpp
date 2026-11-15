// The ground of the skirmish fields, for a plan (docs/BALANCE.md, "Ground on the fields"): what a host finds within reach of
// where it starts. For the open field and the Ford: a map of the ground and one of the heights (a letter or a digit for
// each 8 m), and for each host the hill worth holding, the wood and the soft ground nearest its line, with the same
// measured for the other host (fair: mirrored, or measured equal).
//   illyria_fieldaudit [field|ford]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "illyria/game/battle.h"

using namespace illyria;
using game::Battle;

namespace {

double D(sim::Fixed f) { return f.toDouble(); }
sim::Fixed F(double v) { return sim::Fixed::fromRaw(static_cast<int64_t>(std::llround(v * 65536.0))); }

char letter(sim::Ground g) {
    switch (g) {
        case sim::Ground::Plains: return '.';
        case sim::Ground::Road: return '=';
        case sim::Ground::Forest: return 'T';
        case sim::Ground::Swamp: return 's';
        case sim::Ground::Shallows: return '~';
        case sim::Ground::DeepWater: return 'W';
        case sim::Ground::Rock: return '^';
        case sim::Ground::Bridge: return 'H';
        case sim::Ground::Mud: return 'm';
        case sim::Ground::Sand: return ':';
    }
    return '?';
}

// What one host finds: from the middle of its line (x0, y0), within `reach` metres.
struct Finds {
    double rise = 0, riseDist = 0, riseX = 0, riseY = 0, riseGrade = 0;  // the highest ground over its own, where, and the mean grade up to it
    double wood = 0, woodDist = 1e9;    // square metres of wood, and the nearest of it
    double soft = 0, softDist = 1e9;    // mud, swamp and shallows
    double rock = 0, water = 0;
};

Finds finds(const sim::Region& rg, double x0, double y0, double reach) {
    Finds f;
    const double z0 = D(rg.terrain().heightAt(F(x0), F(y0)));
    for (double y = y0 - reach; y <= y0 + reach; y += 4)
        for (double x = x0 - reach; x <= x0 + reach; x += 4) {
            const double d = std::hypot(x - x0, y - y0);
            if (d > reach) continue;
            const sim::Ground g = rg.groundAt(F(x), F(y));
            const double z = D(rg.terrain().heightAt(F(x), F(y)));
            if (g == sim::Ground::Forest) f.wood += 16, f.woodDist = std::min(f.woodDist, d);
            if (g == sim::Ground::Mud || g == sim::Ground::Swamp || g == sim::Ground::Shallows) f.soft += 16, f.softDist = std::min(f.softDist, d);
            if (g == sim::Ground::Rock) f.rock += 16;
            if (g == sim::Ground::DeepWater) f.water += 16;
            if (g != sim::Ground::DeepWater && g != sim::Ground::Rock && z - z0 > f.rise) f.rise = z - z0, f.riseDist = d, f.riseX = x, f.riseY = y;
        }
    f.riseGrade = f.riseDist > 0 ? f.rise / f.riseDist : 0;
    return f;
}

void audit(const char* name, game::Scenario scenario, double halfGap) {
    const Battle b(1, scenario);
    const sim::Region& rg = b.region();
    const double c = Battle::kWorldSize / 2;
    const game::V3 o = b.origin();
    std::printf("== %s: middle at continent (%.0f, %.0f); the hosts form up %.0f m west and east of it, facing\n", name, o.x + c, o.y + c, halfGap);
    std::printf("ground, 8 m a letter, north up (. grass  = road  T wood  m mud  s swamp  ~ shallows  W deep water  ^ rock  H bridge; A and B: the hosts' middles)\n");
    const int halfW = 22, halfH = 16;
    for (int j = halfH; j >= -halfH; --j) {
        for (int i = -halfW; i <= halfW; ++i) {
            const double x = c + i * 8, y = c + j * 8;
            char ch = letter(rg.groundAt(F(x), F(y)));
            if (j == 0 && std::fabs(i * 8 + halfGap) < 4) ch = 'A';
            if (j == 0 && std::fabs(i * 8 - halfGap) < 4) ch = 'B';
            std::putchar(ch);
        }
        std::putchar('\n');
    }
    const double z0 = D(rg.terrain().heightAt(F(c), F(c)));
    std::printf("height over the middle, metres (0 to 9; - below it, + 10 or more)\n");
    for (int j = halfH; j >= -halfH; --j) {
        for (int i = -halfW; i <= halfW; ++i) {
            const double z = D(rg.terrain().heightAt(F(c + i * 8), F(c + j * 8))) - z0;
            std::putchar(z < -0.5 ? '-' : z >= 9.5 ? '+' : static_cast<char>('0' + static_cast<int>(std::lround(std::max(0.0, z)))));
        }
        std::putchar('\n');
    }
    const char* hosts[2] = {"A (west)", "B (east)"};
    for (int k = 0; k < 2; ++k) {
        const double x0 = c + (k ? halfGap : -halfGap);
        const Finds f = finds(rg, x0, c, 130);
        std::printf("%s, within 130 m of its middle: highest ground +%.1f m at %.0f m (%+.0f east, %+.0f north of the field's middle; 1 in %.0f to it); wood %.0f sq m, nearest %.0f m; "
                    "soft ground %.0f sq m, nearest %.0f m; rock %.0f sq m; deep water %.0f sq m\n",
                    hosts[k], f.rise, f.riseDist, f.riseX - c, f.riseY - c, f.riseGrade > 0 ? 1 / f.riseGrade : 0, f.wood, f.wood > 0 ? f.woodDist : 0, f.soft, f.soft > 0 ? f.softDist : 0, f.rock,
                    f.water);
    }
    // Where the hosts stand at the start: nobody should begin among trees or in a bog.
    {
        int men[2] = {}, bad[2] = {};
        double lo[2] = {1e9, 1e9}, hi[2] = {-1e9, -1e9}, near[2] = {1e9, 1e9}, far[2] = {};
        for (const sim::Unit& u : b.world().units()) {
            if (!u.alive() || u.owner > 1) continue;
            const sim::Ground g = rg.groundAt(u.pos.x, u.pos.y);
            ++men[u.owner];
            bad[u.owner] += g == sim::Ground::Forest || g == sim::Ground::Mud || g == sim::Ground::Swamp || g == sim::Ground::Shallows || g == sim::Ground::DeepWater;
            lo[u.owner] = std::min(lo[u.owner], D(u.pos.y) - c), hi[u.owner] = std::max(hi[u.owner], D(u.pos.y) - c);
            near[u.owner] = std::min(near[u.owner], std::fabs(D(u.pos.x) - c));
            far[u.owner] = std::max(far[u.owner], std::fabs(D(u.pos.x) - c));
        }
        for (int k = 0; k < 2; ++k)
            std::printf("%s at the start: %d men, from %.0f to %.0f m north of the middle, %.0f to %.0f m from the line between the hosts; %d of them on wood, bog or water\n", hosts[k], men[k],
                        lo[k], hi[k], near[k], far[k], bad[k]);
    }
    // The ground set here for a battle (sim::Continent::setGround), from the field's middle and from each host's.
    for (const sim::Continent::SetGround& g : b.continent().setGround()) {
        const double gy = D(g.y) - (o.y + c);
        for (int copy = 0; copy < (g.off > sim::Fixed::zero() ? 2 : 1); ++copy) {
            const double gx = D(g.axis) + (copy ? D(g.off) : -D(g.off)) - (o.x + c);
            if (std::fabs(gx) > 260 || std::fabs(gy) > 200) continue;
            const char* kind = g.kind == sim::Continent::SetGround::Kind::Hill ? "hill" : g.kind == sim::Continent::SetGround::Kind::Wood ? "wood" : "bog";
            const double z = D(rg.terrain().heightAt(F(c + gx), F(c + gy))) - z0;
            std::printf("%s (%s): its middle %+.0f east, %+.0f north of the field's middle, %.0f by %.0f m; %.0f m from A's middle, %.0f m from B's", g.name.c_str(), kind, gx, gy, 2 * D(g.rx),
                        2 * D(g.ry), std::hypot(gx + halfGap, gy), std::hypot(gx - halfGap, gy));
            if (g.kind == sim::Continent::SetGround::Kind::Hill) std::printf("; its top %.1f m over the middle", z);
            std::printf("\n");
        }
    }
    // Fair: the ground west of the middle against its image in the east (cells of the same kind; mean difference of height).
    int same = 0, all = 0;
    double dz = 0;
    for (double y = c - 128; y <= c + 128; y += 4)
        for (double x = 2; x <= 176; x += 4) {
            ++all;
            same += rg.groundAt(F(c - x), F(y)) == rg.groundAt(F(c + x), F(y));
            dz += std::fabs(D(rg.terrain().heightAt(F(c - x), F(y))) - D(rg.terrain().heightAt(F(c + x), F(y))));
        }
    std::printf("west against east (176 x 256 m a side): %.0f%% of the ground the same kind as its image; heights differ by %.2f m on average\n\n", 100.0 * same / all, dz / all);
}

}  // namespace

int main(int argc, char** argv) {
    const char* which = argc > 1 ? argv[1] : "";
    if (!*which || !std::strcmp(which, "field")) audit("The open field", game::Scenario::Field, 32);
    if (!*which || !std::strcmp(which, "ford")) audit("Oakhaven Ford", game::Scenario::Ford, Battle::kIsleCampM);
    return 0;
}
