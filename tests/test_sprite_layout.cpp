#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "closeup.h"
#include "figures.h"
#include "illyria/game/camera.h"
#include "sprite_clips.h"
#include "sprite_layout.h"
#include "test.h"

using namespace illyria;
using namespace illyria::game;

// docs/sprite_templates/files.txt, built in (tests/CMakeLists.txt).
extern const char* const kSpriteFiles;

namespace {

struct Files {
    std::set<std::string> files;
    std::map<int, std::string> units;  // type number -> sheet name
    std::vector<std::tuple<std::string, int, int>> clips;
    // A sheet of its own clips, by the example (tools/sprites/layout.py EXAMPLE_CLIPS):
    // frames a view, cells, and its clips as the renderer reads them (sprite_clips.h parseClips).
    int listedFrames = 0, listedCells = 0;
    std::string listed;
};

Files readFiles() {
    Files f;
    std::istringstream in(kSpriteFiles);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream l(line);
        std::string a, b;
        int n = 0, m = 0;
        l >> a;
        if (a == "#clip") {
            l >> b >> n >> m;
            f.clips.emplace_back(b, n, m);
        } else if (a == "#unit") {
            l >> b >> n;
            f.units[n] = b;
        } else if (a == "#listed") {
            l >> f.listedFrames >> f.listedCells;
        } else if (a == "#listed_clip") {
            f.listed += line.substr(a.size() + 1) + "\n";
        } else if (!a.empty()) {
            f.files.insert(a);
        }
    }
    return f;
}

std::string cellFile(const std::string& unit, sprites::Clip c, int v, int i) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s/%s/v%d_f%02d.png", unit.c_str(), sprites::kClipNames[static_cast<int>(c)], v, i);
    return buf;
}

}  // namespace

// The layout the renderer reads is the one the art pipeline writes, and the
// old sheets' first 26 frames are its first 26.
TEST(sprite_layout_matches_the_manifest_and_the_old_sheets) {
    const Files f = readFiles();
    CHECK(static_cast<int>(f.clips.size()) == sprites::kClipCount);
    int first = 0;
    for (int c = 0; c < sprites::kClipCount && c < static_cast<int>(f.clips.size()); ++c) {
        CHECK(std::get<0>(f.clips[c]) == sprites::kClipNames[c]);
        CHECK(std::get<1>(f.clips[c]) == sprites::kClipFrames[c]);
        CHECK(std::get<2>(f.clips[c]) == sprites::kClipFirst[c]);
        CHECK(sprites::kClipFirst[c] == first);
        first += sprites::kClipFrames[c];
    }
    CHECK(first == sprites::kFramesPerView);
    CHECK(sprites::kCells == 240 && sprites::kLegacyCells == figures::kViews * figures::kFramesPerView);
    CHECK(sprites::kLegacyFramesPerView == figures::kFramesPerView && sprites::kViews == figures::kViews);
    for (int a = 0; a < figures::kAnimCount; ++a) {
        CHECK(sprites::kClipFirst[a] == figures::kFirstFrame[a]);
        CHECK(sprites::kClipFrames[a] == figures::kFrames[a]);
    }
    // Every type is in the manifest, or drawn with a stand-in's sheet until it is (sheetStandIn).
    static_assert(sprites::kHyenaType == static_cast<int>(sim::UnitType::Hyena));
    int covered = 0;
    for (int t = 0; t < sim::kUnitTypeCount; ++t) covered += f.units.count(t) > 0 || sprites::sheetStandIn(t) != t;
    CHECK(covered == sim::kUnitTypeCount);
    CHECK(static_cast<int>(f.units.size()) <= sim::kUnitTypeCount);
    for (int t = 0; t < sim::kUnitTypeCount; ++t) CHECK(f.units.count(sprites::sheetStandIn(t)) > 0);
    // The hyena-folk wear the light infantry's sheet until the site lists their own.
    CHECK(f.units.count(sprites::kHyenaType) > 0);
    CHECK(sprites::sheetStandIn(sprites::kHyenaType) == 0 && sprites::sheetStandIn(sprites::kHyenaType, true) == sprites::kHyenaType);
    CHECK(sprites::sheetStandIn(2) == 2 && sprites::sheetStandIn(2, true) == 2);
}

// Every cell the renderer can ask for, for every type, has a file name in the
// manifest: each frame of each clip in each drawn view (and the death clips
// every way a soldier can die).
TEST(sprite_manifest_covers_every_cell_the_renderer_requests) {
    const Files f = readFiles();
    std::set<std::pair<int, int>> asked;  // clip, frame within it
    for (int c = 0; c < static_cast<int>(sprites::Clip::DieBack); ++c)
        for (int i = 0; i < sprites::kClipFrames[c]; ++i) asked.insert({c, i});
    for (int k = 0; k <= static_cast<int>(sprites::DeathKind::Charred); ++k)
        for (int d = 0; d <= static_cast<int>(sprites::DamageType::Fire); ++d)
            for (float along : {-1.0f, 0.0f, 0.3f, 1.0f}) {
                const sprites::Clip c = sprites::deathClip(static_cast<sprites::DeathKind>(k), static_cast<sprites::DamageType>(d), along);
                for (int i = 0; i < sprites::kClipFrames[static_cast<int>(c)]; ++i) asked.insert({static_cast<int>(c), i});
            }
    CHECK(asked.size() == static_cast<size_t>(sprites::kFramesPerView));  // every clip is played
    int missing = 0;
    for (int t = 0; t < sim::kUnitTypeCount; ++t) {
        const auto u = f.units.find(t);
        if (u == f.units.end() && sprites::sheetStandIn(t) != t) continue;  // drawn with a stand-in's sheet for now
        CHECK(u != f.units.end());
        if (u == f.units.end()) continue;
        for (const auto& [c, i] : asked)
            for (int v = 0; v < sprites::kViews; ++v)
                if (!f.files.count(cellFile(u->second, static_cast<sprites::Clip>(c), v, i))) ++missing;
    }
    CHECK(missing == 0);
}
