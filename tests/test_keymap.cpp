// The player's own keys and control settings (game/native/keymap.h).

#include "../game/native/keymap.h"

#include <set>
#include <sstream>

#include "test.h"

using namespace illyria::native;

namespace {
size_t action(const std::string& id) {
    for (size_t i = 0; i < KeyMap::actions().size(); ++i)
        if (id == KeyMap::actions()[i].id) return i;
    return 999;
}
}  // namespace

TEST(keymap_no_two_actions_share_a_key_and_none_takes_one_the_game_keeps) {
    std::set<int> keys;
    std::set<std::string> ids;
    for (const KeyAction& a : KeyMap::actions()) {
        CHECK(keys.insert(a.key).second);
        CHECK(ids.insert(a.id).second);
        CHECK(!KeyMap::kept(a.key));
    }
}

TEST(keymap_a_moved_key_does_its_work_and_the_action_it_displaced_takes_the_old_one) {
    KeyMap m;
    const size_t halt = action("stop"), pause = action("pause_game");
    const int b = KeyMap::actions()[halt].key, space = KeyMap::actions()[pause].key;
    CHECK(m.bind(halt, space) == static_cast<int>(pause));
    CHECK(m.meaning(space) == b);  // its key stops them
    CHECK(m.meaning(b) == space);  // and theirs pauses: nothing is left without a key
    CHECK(m.bind(halt, kMouseKey + 4) == -1);
    CHECK(m.meaning(kMouseKey + 4) == b);
    CHECK(m.meaning(space) == 0);  // the key it left does nothing
    CHECK(m.keyFor(b) == kMouseKey + 4);
    CHECK(m.bind(halt, 41) == -2);  // Esc is the game's
    CHECK(m.meaning(41) == 41);
}

TEST(keymap_and_the_control_settings_are_kept_and_nonsense_in_the_file_is_let_alone) {
    KeyMap m, back;
    m.bind(action("stop"), 5);
    ControlSettings c, cBack;
    c.wheel = ControlSettings::Zoom, c.zoomSpeed = 4, c.pauseAway = false;
    std::istringstream lines(m.save() + c.save() + "key.stop=41\nkey.nothing=5\nzoom_speed_x=9\n");
    for (std::string l; std::getline(lines, l);) {
        const size_t eq = l.find('=');
        if (!back.load(l.substr(0, eq), l.substr(eq + 1))) cBack.load(l.substr(0, eq), l.substr(eq + 1));
    }
    for (size_t i = 0; i < KeyMap::actions().size(); ++i) CHECK(back.keyOf(i) == m.keyOf(i));
    CHECK(cBack.wheel == ControlSettings::Zoom && cBack.zoomSpeed == 4 && !cBack.pauseAway && cBack.edgeScroll);
    cBack.load("zoom_speed", "99");
    CHECK(cBack.zoomSpeed == ControlSettings::kSpeeds - 1);
}
