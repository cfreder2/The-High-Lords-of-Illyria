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
    const char* note;
};
constexpr Lord kLords[8] = {
    {"The Aurelian Throne", "Kingshold", "Knights and engines."},     {"The Highcrag Giants", "Highcrag", "Heavy foot and pikes."},
    {"The Ironhold Dwarves", "Deepforge", "Rich, with grenadiers and engines."}, {"The Orcs of Grath", "Grathmaw", "Wolf riders and warriors."},
    {"The Sylvaran Elves", "Sylvaris", "Archers and light horse."},   {"The Sunreach Riders", "Sunreach", "Cavalry."},
    {"The Moonward Order", "Moonhaven", "Archers and pikes."},        {"Lord Malvoren", "Dreadspire", "Foot, wolves and engines."},
};

// The menu's rows. (kResume: only with a game in play. kContinue: only with a war saved and no game in play.)
enum Row { kResume, kContinue, kFirst, kConquest, kSkirmish, kMarch, kHorde, kKoth, kLab, kSandbox, kRoll, kSettings, kControls, kManual, kQuit, kRows };
constexpr int kSoundRows = 4;
constexpr const char* kVolumeName[kSoundRows] = {"Master", "Effects", "Voices", "Ambience"};
constexpr const char* kVolumeKey[kSoundRows] = {"vol_master", "vol_sfx", "vol_voice", "vol_ambience"};
constexpr const char* const kRankNames[4] = {"recruits", "regulars", "veterans", "elite"};
constexpr int kSaveSlots = 3;

// Presses on the menu's own pages (a page takes only its own).
constexpr int kSwatchHit = 400;                      // + the palette's swatch
constexpr int kSkRow = 600, kSkArrow = 800, kSkMap = 1000, kSkSide = 1020, kSkSkill = 1030, kSkUp = 1040, kSkDown = 1041;  // the Skirmish page: a row; less / more (2 a row); a map; ...
constexpr int kCqLord = 1100, kCqFoe = 1110, kCqAll = 1118, kCqNone = 1119, kCqHard = 1120, kCqSlot = 1130, kCqRow = 1140;  // the Conquest page
constexpr int kSetRow = 1200;                        // the Preferences: + the row
constexpr int kHordeRow = 1300, kHordeLess = 1320, kHordeMore = 1340;
constexpr int kReinforce = 11000, kReinforceReady = 11200, kReinforceRecall = 11201, kModeAgain = 11210, kModeMenu = 11211;  // over a Horde being fought; a match's end
constexpr int kWarSearch = 11300, kWarDisband = 11301, kWarBoat = 11302, kWarHire = 11303, kWarDecline = 11304, kWarNews = 11305, kWarBury = 11306, kWarTomb = 11307;  // over the Conquest's island
constexpr int kTownSwallow = 7105;                   // a sheet: it takes the press and does nothing

// Inks, by the names the sheets use (widgets.h).
constexpr Colour kInk = ui::kInk, kDim = ui::kDim, kGold = ui::kGold, kRed = ui::kRed, kOrange = ui::kOrange, kOff = ui::kOff, kRule = rgba(0x6A6152);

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
