#pragma once

// What the HUD's files share (hud.cpp, hud_menu.cpp, hud_war.cpp, hud_koth.cpp, hud_horde.cpp, hud_controls.cpp): the lords,
// the menu's rows, what a press on each thing is called, and text broken or shrunk to fit.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "illyria/game/palette.h"
#include "json.h"
#include "overlay.h"
#include "widgets.h"

namespace illyria::native {

struct Lord {
    const char* name;
    const char* hero;
};
constexpr Lord kLords[8] = {
    {"The Aurelian Throne", "Kingshold"},     {"The Highcrag Giants", "Highcrag"},
    {"The Ironhold Dwarves", "Deepforge"}, {"The Orcs of Grath", "Grathmaw"},
    {"The Sylvaran Elves", "Sylvaris"},   {"The Sunreach Riders", "Sunreach"},
    {"The Moonward Order", "Moonhaven"},        {"Lord Malvoren", "Dreadspire"},
};

// The menu's rows, in layers (rowLayer): the front, and what Battle Mode, Settings, Horde Mode and Practice each open. (kResume: only with a
// game in play.)
enum Row { kResume, kConquest, kBattle, kHordeMenu, kPractice, kSettingsMenu, kSkirmish, kKoth, kCtf, kHorde, kMarch, kLab, kSandbox, kSettings, kControls, kFilm, kManual, kRoll, kLayerBack, kQuit, kRows };
constexpr int rowLayer(int row) {  // (kLayerBack: in all that are not the front)
    return row >= kSkirmish && row <= kCtf ? 1 : row >= kSettings && row <= kRoll ? 2 : row == kHorde || row == kMarch ? 3 : row == kLab || row == kSandbox ? 4 : 0;
}
constexpr int layerRow(int layer) { return layer == 1 ? kBattle : layer == 2 ? kSettingsMenu : layer == 3 ? kHordeMenu : kPractice; }  // (the front's row that opens it)
constexpr int kSoundRows = 4;
constexpr const char* kVolumeName[kSoundRows] = {"Master", "Effects", "Voices", "Ambience"};
constexpr const char* kVolumeKey[kSoundRows] = {"vol_master", "vol_sfx", "vol_voice", "vol_ambience"};
constexpr const char* const kRankNames[4] = {"recruits", "regulars", "veterans", "elite"};
constexpr int kSaveSlots = 3;

// Presses on the menu's own pages (a page takes only its own).
constexpr int kSwatchHit = 400;                      // + the palette's swatch
constexpr int kSkRow = 600, kSkArrow = 800, kSkMap = 1000, kSkSide = 1020, kSkSkill = 1030, kSkUp = 1040, kSkDown = 1041;  // the Skirmish page: a row; less / more (2 a row); a map; ...
constexpr int kCqLord = 1100, kCqPick = 1110, kCqShut = 1119, kCqDelete = 1120, kCqSlot = 1130, kCqRow = 1140;  // the Campaign page: a banner's list; a line of it; off it; ...
// Who bears a banner in a new campaign.
enum Who { kHuman, kEasyLord, kNormalLord, kHardLord, kNobody, kWhos };
constexpr int kSetRow = 1200;                        // the Preferences: + the row
constexpr int kHordeRow = 1300, kHordeLess = 1320, kHordeMore = 1340;
constexpr int kMarchGo = 9500, kMarchQuit = 9501;  // the March's camp, and its map: on to the battle; give it up
constexpr int kRoadHit = 9600;  // the Long Walk's map: + what its button does (hud_road.cpp)
constexpr int kReinforce = 11000, kReinforceReady = 11200, kReinforceRecall = 11201, kModeAgain = 11210, kModeMenu = 11211;  // over a Horde being fought; a match's end
constexpr int kWarSearch = 11300, kWarDisband = 11301, kWarBoat = 11302, kWarHire = 11303, kWarDecline = 11304, kWarBury = 11306, kWarTomb = 11307, kWarBless = 11308, kWarBanner = 11309;  // over the Conquest's island
constexpr int kTownSwallow = 7105;                   // a sheet: it takes the press and does nothing

// Inks, by the names the sheets use (widgets.h).
constexpr Colour kInk = ui::kInk, kDim = ui::kDim, kGold = ui::kGold, kRed = ui::kRed, kOrange = ui::kOrange, kOff = ui::kOff, kRule = rgba(0x6A6152);

// Words over the field as the intro film writes them: bone letters, no box, a soft shade behind that fades out at both ends.
inline void caption(Overlay& o, float mid, float y, const std::string& s, float size, float alpha, Colour c = rgba(0xEFE6D2)) {
    const float tw = o.titleWidth(s, size), half = tw / 2 + size * 3, top = y - size * 0.55f, tall = size * 2.1f;
    const Colour dark = rgba(0x000000, static_cast<uint8_t>(120 * alpha)), none = rgba(0x000000, 0);
    o.shadeAcross(mid - half, top, half, tall, none, dark);
    o.shadeAcross(mid, top, half, tall, dark, none);
    o.title(mid - tw / 2, y, s, faded(c, alpha), size);
}

inline Json read(const char* text) {
    Json j;
    Json::parse(text ? text : "{}", j);
    return j;
}

inline Colour hexColour(const std::string& s) {
    if (s.size() != 7 || s[0] != '#') return rgba(0xCCCCCC);
    return rgba(static_cast<unsigned>(std::strtoul(s.c_str() + 1, nullptr, 16)));
}

// The palette's twelve (game/include/illyria/game/palette.h), as they are drawn.
inline Colour swatchColour(int i) {
    const auto v = illyria::game::palette::swatch(i).rgb;
    return {static_cast<uint8_t>(v.x * 255 + 0.5f), static_cast<uint8_t>(v.y * 255 + 0.5f), static_cast<uint8_t>(v.z * 255 + 0.5f), 255};
}

// `text` broken at spaces into lines no wider than `maxW` points at `size`.
inline std::vector<std::string> wrap(const Overlay& o, const std::string& text, float size, float maxW) {
    std::vector<std::string> lines;
    std::string line;
    std::istringstream words(text);
    for (std::string word; words >> word;) {
        const std::string tried = line.empty() ? word : line + " " + word;
        if (!line.empty() && o.width(tried, size) > maxW) {
            lines.push_back(line);
            line = word;
        } else {
            line = tried;
        }
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

// The largest size up to `size` at which `text` fits in `maxW`.
inline float fit(const Overlay& o, const std::string& text, float size, float maxW) {
    while (size > 8 && o.width(text, size) > maxW) size -= 0.5f;
    return size;
}

// Lines of text down from y; where the next would stand.
inline float paragraph(Overlay& o, float x, float y, float w, const std::string& text, Colour c, float size, float line) {
    for (const std::string& l : wrap(o, text, size, w)) o.text(x, y, l, c, size), y += line;
    return y;
}

inline std::string clockText(int seconds) {
    seconds = std::max(0, seconds);
    return std::to_string(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") + std::to_string(seconds % 60);
}

}  // namespace illyria::native
