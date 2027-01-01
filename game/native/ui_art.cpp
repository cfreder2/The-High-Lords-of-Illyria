#include "ui_art.h"

#include <array>
#include <map>
#include <vector>

#include "widgets.h"

namespace illyria::native::ui {

namespace {

unsigned upload(Overlay& o, const unsigned char* at, int w, int h, const unsigned char* palette) {
    std::vector<uint8_t> px(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    for (size_t i = 0; i < px.size() / 4; ++i)
        for (size_t c = 0; c < 4; ++c) px[i * 4 + c] = palette[at[i] * 4u + c];
    return o.makeImage(px.data(), w, h);
}

// The picture of a type (tools/ui/make_ui_art.py: TYPES, in that order).
int faceOf(const std::string& type) {
    static const std::map<std::string, int> kFaces = {
        {"Light Infantry", 0}, {"Heavy Infantry", 1}, {"Archers", 2}, {"Pikemen", 3}, {"Light Cavalry", 4}, {"Heavy Cavalry", 5}, {"Dwarven Legion", 6}, {"Wolf Riders", 7},
        {"Giants", 8}, {"Minotaurs", 9}, {"Giant Spiders", 10}, {"Griffins", 11}, {"Pegasi", 12}, {"Elephants", 13}, {"Unicorns", 14}, {"Wizards", 15}, {"Dragons", 16},
        {"Devils", 17}, {"Demons", 18}, {"Undead", 19}, {"Wights", 19}, {"Archons", 20}, {"Hero", 21}, {"Dwarven Grenadiers", 22}, {"Journeymen", 23}, {"Warriors", 24},
        {"Berserkers", 25}, {"Catapults", 26}, {"Hyena-folk", 27}};
    const auto it = kFaces.find(type);
    return it == kFaces.end() ? -1 : it->second;
}

}  // namespace

unsigned picture(Overlay& o, art::Pic pic) {
    static std::array<unsigned, static_cast<size_t>(art::Pic::Count)> ids{};
    unsigned& id = ids[static_cast<size_t>(pic)];
    if (id) return id;
    const unsigned char* at = art::kPicPixels;
    for (int i = 0; i < static_cast<int>(pic); ++i) at += art::kPicSize[i].w * art::kPicSize[i].h;
    const art::Size size = art::kPicSize[static_cast<int>(pic)];
    return id = upload(o, at, size.w, size.h, art::kPicPalette);
}

bool face(Overlay& o, const std::string& type, Colour side, float x, float y, float size, Colour tint) {
    const int which = faceOf(type);
    if (which < 0) return false;
    static std::map<unsigned, unsigned> made;  // (type and colour) -> its picture
    unsigned& id = made[static_cast<unsigned>(which) << 24 | static_cast<unsigned>(side.r) << 16 | static_cast<unsigned>(side.g) << 8 | side.b];
    if (!id) {
        // They are painted in blue cloth: what is blue in the palette takes the side's colour, its light and dark kept.
        std::array<unsigned char, 1024> dyed;
        for (size_t i = 0; i < 256; ++i) {
            const unsigned char* p = art::kFacePalette + i * 4;
            unsigned char* d = dyed.data() + i * 4;
            std::copy(p, p + 4, d);
            if (p[2] < p[0] + 34 || p[2] < p[1] + 24) continue;
            const float light = static_cast<float>(p[2]) / 235.0f, grey = static_cast<float>(p[0]) * 0.18f;
            const auto dye = [&](uint8_t c) { return static_cast<unsigned char>(std::min(255.0f, static_cast<float>(c) * light * 0.92f + grey)); };
            d[0] = dye(side.r), d[1] = dye(side.g), d[2] = dye(side.b);
        }
        id = upload(o, art::kFacePixels + which * art::kFace * art::kFace, art::kFace, art::kFace, dyed.data());
    }
    o.image(id, x, y, size, size, tint);
    return true;
}

}  // namespace illyria::native::ui
