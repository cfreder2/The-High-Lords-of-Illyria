#pragma once

namespace illyria::game {

// The files of the 3D models, in the order of Renderer::ModelKind: models/<name>.bin and models/<name>.webp. The one list, for
// the desktop (native/assets.cpp) and the browser (web/platform_web.cpp).
inline constexpr const char* kModelFiles[] = {
    "ruin", "light_infantry", "archers", "light_cavalry", "heavy_cavalry", "giants", "minotaurs", "hero",
    "dwarf_grenadier", "journeyman", "berserker", "heavy_infantry", "pikemen", "wolf_riders", "spiders", "elephants",
    "unicorns", "wizards", "devils", "demons", "undead", "warrior", "catapult", "hyena", "dwarves", "griffins",
    "pegasi", "dragons", "archons", "light_rider", "heavy_rider", "goblin", "wight", "bear", "ghost", "twin_girl", "twin_boy",
    "cave", "wreck", "mill", "hoard", "cache", "well",
};

}  // namespace illyria::game
