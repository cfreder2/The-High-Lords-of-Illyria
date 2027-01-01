# Game client logic shared by every platform: camera, gestures, battle flow
# and presentation state. Rendering and the platform layer live alongside.
add_library(illyria_game
    src/camera.cpp
    src/gestures.cpp
    src/battle.cpp
    src/battle_command.cpp
    src/battle_conquest.cpp
    src/battle_orders.cpp
    src/path_lines.cpp
    src/battle_capture.cpp
    src/first_battle.cpp
    src/battle_isle.cpp
    src/battle_modes.cpp
    src/flag_poles.cpp
    src/mode.cpp
    src/mode_places.cpp
    src/mode_horde.cpp
    src/road_map.cpp
    src/mode_ctf.cpp
    src/mode_koth.cpp
    src/mode_koth_sites.cpp
    src/arenas.cpp
    src/mode_sandbox.cpp
    src/mode_setup.cpp
    src/voice.cpp
    src/sfx.cpp
    src/battle_deaths.cpp
    src/battle_thaw.cpp
    src/landing.cpp
    src/battle_fire.cpp
    src/battle_water.cpp
    src/battle_end.cpp
    src/battle_finale.cpp
    src/march.cpp
    src/battle_events.cpp
    src/battle_tactics.cpp
    src/battle_field_ai.cpp
    src/battle_satchels.cpp
    src/minimap.cpp
    src/palette.cpp
    src/detail_land.cpp
    src/far_forest.cpp
    src/river_ribbons.cpp
    src/underwater.cpp
    src/underwater_audio.cpp
    src/lab.cpp
    src/lab_drills.cpp
    src/mode_lab.cpp
)
# The tactics lab's scenarios (include/illyria/game/lab.h): every src/lab/<name>.cpp defines lab::add_<name>(Lab&), and
# the table (lab::table) calls each of them. A new file there is all it takes to add a group.
file(GLOB ILLYRIA_LAB_GROUPS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/lab/*.cpp")
list(SORT ILLYRIA_LAB_GROUPS)
set(ILLYRIA_LAB_DECLS "")
set(ILLYRIA_LAB_CALLS "")
foreach(_file ${ILLYRIA_LAB_GROUPS})
    get_filename_component(_name "${_file}" NAME_WE)
    string(APPEND ILLYRIA_LAB_DECLS "void add_${_name}(Lab& l);\n")
    string(APPEND ILLYRIA_LAB_CALLS "        add_${_name}(l);\n")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/lab_table.cpp" CONTENT
"// Written by game/CMakeLists.txt from the files of game/src/lab.
#include \"illyria/game/lab.h\"
namespace illyria::game::lab {
@ILLYRIA_LAB_DECLS@
const Lab& table() {
    static const Lab all = [] {
        Lab l;
@ILLYRIA_LAB_CALLS@        return l;
    }();
    return all;
}
}  // namespace illyria::game::lab
" @ONLY)
target_sources(illyria_game PRIVATE ${ILLYRIA_LAB_GROUPS} "${CMAKE_CURRENT_BINARY_DIR}/lab_table.cpp")
# The computer's commanders and the ranks reckon in floats, and their orders go into the simulation: no multiply-and-add in one
# rounding, which the desktop's processor has and the web has not (a squad was sent a hair's breadth elsewhere there, and the
# battle was another battle: tests/test_isle.cpp, a_field_battle_is_the_same_on_the_web_as_on_the_desktop).
if(NOT MSVC)
    target_compile_options(illyria_game PRIVATE -ffp-contract=off)
endif()
target_include_directories(illyria_game PUBLIC include)
target_link_libraries(illyria_game PUBLIC illyria_sim)

# The renderer's pure parts (no GL), checked by the tests: which clip a soldier plays and when, his skeleton and
# its poses, how he falls, what he is seen doing.
add_library(illyria_figures render/motion.cpp render/skinned.cpp render/ragdoll.cpp render/unit_deeds.cpp)
target_include_directories(illyria_figures PUBLIC render)
target_link_libraries(illyria_figures PUBLIC illyria_game)
target_compile_options(illyria_figures PRIVATE -Wno-conversion)

# The game loop, renderer and asset loaders every platform runs. app/platform.h is the one seam to the
# machine: the browser's side is web/, the desktop's native/.
set(ILLYRIA_VERSION "0.0.0-dev" CACHE STRING "Version shown in the game")
# What a player reads: "v0.1.42", or "dev build" for a build not given a version (the deploy workflow gives one).
if(ILLYRIA_VERSION STREQUAL "" OR ILLYRIA_VERSION MATCHES "-dev$")
    set(ILLYRIA_VERSION_LABEL "dev build")
else()
    set(ILLYRIA_VERSION_LABEL "v${ILLYRIA_VERSION}")
endif()
if(EMSCRIPTEN OR ILLYRIA_BUILD_APP)
    add_library(illyria_runtime OBJECT
        app/app.cpp
        app/models.cpp
        render/renderer.cpp
        render/renderer_detail.cpp
        render/renderer_motion.cpp
        render/renderer_orders.cpp
        render/renderer_flags.cpp
        render/renderer_map.cpp
        render/renderer_gibs.cpp
        render/renderer_traps.cpp
        render/renderer_water.cpp
        render/renderer_sky.cpp
        render/renderer_models.cpp
        render/renderer_tomb.cpp
        render/renderer_ports.cpp
        render/renderer_soldiers.cpp
        render/renderer_gore.cpp
        render/renderer_arrows.cpp
        render/renderer_trees.cpp
        render/renderer_craters.cpp
        render/renderer_fire.cpp
        render/renderer_post.cpp
        render/renderer_farfield.cpp
        render/meshes.cpp
        render/foliage.cpp
    )
    target_link_libraries(illyria_runtime PUBLIC illyria_game illyria_figures)
    target_compile_definitions(illyria_runtime PRIVATE ILLYRIA_VERSION="${ILLYRIA_VERSION}")
    target_compile_options(illyria_runtime PRIVATE -Wno-conversion)
    if(ILLYRIA_DEV_HOOKS)
        target_compile_definitions(illyria_runtime PRIVATE ILLYRIA_DEV_HOOKS)
    endif()
endif()
if(EMSCRIPTEN)
    add_subdirectory(web)
elseif(ILLYRIA_BUILD_APP)
    add_subdirectory(native)
endif()

# Presentation code mixes ints and floats freely; -Wconversion stays on for
# the simulation, where it matters.
target_compile_options(illyria_game PRIVATE -Wno-conversion)
