# The voice manifest, built in so the tests can check it on every platform.
set(ILLYRIA_VOICE_MANIFEST_FILE "${CMAKE_SOURCE_DIR}/game/web/voice/lines.json")
file(READ "${ILLYRIA_VOICE_MANIFEST_FILE}" ILLYRIA_VOICE_MANIFEST)
configure_file(voice_manifest.cpp.in "${CMAKE_CURRENT_BINARY_DIR}/voice_manifest.cpp" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ILLYRIA_VOICE_MANIFEST_FILE}")

# The sound effects manifest and the rendered files' stats (tools/sfx/synth), likewise;
# and every file the manifest lists must be there.
set(ILLYRIA_SFX_DIR "${CMAKE_SOURCE_DIR}/game/web/sfx")
file(READ "${ILLYRIA_SFX_DIR}/sounds.json" ILLYRIA_SFX_MANIFEST)
file(READ "${ILLYRIA_SFX_DIR}/stats.json" ILLYRIA_SFX_STATS)
configure_file(sfx_manifest.cpp.in "${CMAKE_CURRENT_BINARY_DIR}/sfx_manifest.cpp" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ILLYRIA_SFX_DIR}/sounds.json" "${ILLYRIA_SFX_DIR}/stats.json")
string(JSON _sounds LENGTH "${ILLYRIA_SFX_MANIFEST}" sounds)
math(EXPR _last "${_sounds} - 1")
foreach(i RANGE ${_last})
    string(JSON _files LENGTH "${ILLYRIA_SFX_MANIFEST}" sounds ${i} files)
    math(EXPR _lastFile "${_files} - 1")
    foreach(j RANGE ${_lastFile})
        string(JSON _file GET "${ILLYRIA_SFX_MANIFEST}" sounds ${i} files ${j})
        if(NOT EXISTS "${CMAKE_SOURCE_DIR}/game/web/${_file}")
            message(FATAL_ERROR "game/web/${_file} is missing: run python3 tools/sfx/synth/render.py")
        endif()
    endforeach()
endforeach()
# A Conquest saved in the layout before this one (ILC8), which must still load: tests/test_conquest_save.cpp.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/conquest_ilc8.txt" ILLYRIA_CONQUEST_ILC8)
configure_file(conquest_ilc8.cpp.in "${CMAKE_CURRENT_BINARY_DIR}/conquest_ilc8.cpp" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/conquest_ilc8.txt")
# ... and one saved by the build that was live on 15 November (6250d6a), which the builds after it must load.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/conquest_live_6250d6a.txt" ILLYRIA_CONQUEST_LIVE)
configure_file(conquest_live.cpp.in "${CMAKE_CURRENT_BINARY_DIR}/conquest_live.cpp" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/conquest_live_6250d6a.txt")

add_executable(illyria_tests
    test_main.cpp
    test_events.cpp
    test_fixed.cpp
    test_rng.cpp
    test_ballistics.cpp
    test_world.cpp
    test_tactics.cpp
    test_band.cpp
    test_ranks.cpp test_commander.cpp
    test_lab.cpp
    test_ground_tactics.cpp
    test_terrain_combat.cpp
    test_combat.cpp
    test_game.cpp
    test_units.cpp
    test_region.cpp
    test_continent.cpp
    test_ground.cpp
    test_castle.cpp
    test_outworks.cpp
    test_works.cpp
    test_garrison.cpp
    test_conquest_banners.cpp
    test_conquest_trees.cpp
    test_houses.cpp
    test_garrison_fire.cpp
    test_garrison_keep.cpp
    test_two_gates.cpp
    test_battle_end.cpp
    test_koth.cpp
    test_flag_poles.cpp
    test_march.cpp
    test_road_map.cpp
    test_skirmish.cpp
    test_isle.cpp
    test_ramps.cpp
    test_walls.cpp
    test_conquest.cpp
    test_conquest_march.cpp
    test_detail_land.cpp
    test_conquest_quests.cpp
    test_conquest_sea.cpp
    test_conquest_ai.cpp
    test_conquest_realm.cpp
    test_conquest_rare.cpp
    test_conquest_save.cpp
    test_conquest_dead.cpp
    test_conquest_mend.cpp
    test_conquest_darkness.cpp
    test_conquest_fog.cpp
    test_conquest_wild.cpp
    test_conquest_ports.cpp
    test_landing.cpp
    test_conquest_soldiers.cpp
    test_conquest_nav.cpp
    test_audio_mix.cpp
    test_conquest_battle.cpp
    test_paths.cpp
    test_command.cpp
    test_orders.cpp
    test_morale_rally.cpp
    test_voice.cpp
    test_death.cpp
    test_drift.cpp
    test_capture.cpp
    test_palette.cpp
    test_card_name.cpp
    test_card_layout.cpp
    test_territory.cpp
    test_realm_land.cpp
    test_motion.cpp
    test_skinned.cpp
    test_ragdoll.cpp
    test_mounts.cpp
    test_running.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/conquest_ilc8.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/conquest_live.cpp
    test_markers.cpp
    test_path_lines.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/voice_manifest.cpp
    test_sfx.cpp
    test_horde.cpp
    test_no_fliers.cpp
    test_ctf.cpp
    test_battle_ai.cpp
    test_sandbox.cpp
    test_ruin.cpp
    test_terrain_audit.cpp
    test_water_rocks.cpp
    test_site_clearance.cpp
    test_satchels.cpp
    test_blast.cpp
    test_fire.cpp
    test_fire_option.cpp
    test_friendly_fire.cpp
    test_friends_in_the_way.cpp
    test_boulder.cpp
    test_traps.cpp
    test_arenas.cpp
    test_scavenge.cpp
    test_match_seats.cpp
    test_playscript.cpp
    test_keymap.cpp
    ${CMAKE_SOURCE_DIR}/game/native/keymap.cpp
    ${CMAKE_SOURCE_DIR}/game/native/playscript.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/sfx_manifest.cpp
)
target_link_libraries(illyria_tests PRIVATE illyria_game illyria_figures)
# (The castle and road measuring the tests share with tools/terrainaudit.)
target_include_directories(illyria_tests PRIVATE ${CMAKE_SOURCE_DIR}/tools)
if(NOT EMSCRIPTEN)
    target_compile_definitions(illyria_tests PRIVATE ILLYRIA_WEB_DIR="${CMAKE_SOURCE_DIR}/game/web")  # (the models are read by test_ragdoll and test_skinned)
endif()

if(EMSCRIPTEN)
    # Propagate main()'s return value as the node process exit code.
    target_link_options(illyria_tests PRIVATE -sEXIT_RUNTIME=1 -sALLOW_MEMORY_GROWTH=1)
    add_test(NAME illyria_tests COMMAND node $<TARGET_FILE:illyria_tests>)
else()
    add_test(NAME illyria_tests COMMAND illyria_tests)
endif()
# The manifest is one long string; every compiler here takes it.
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/voice_manifest.cpp" "${CMAKE_CURRENT_BINARY_DIR}/sfx_manifest.cpp"
                            "${CMAKE_CURRENT_BINARY_DIR}/conquest_ilc8.cpp" "${CMAKE_CURRENT_BINARY_DIR}/conquest_live.cpp" PROPERTIES COMPILE_OPTIONS -Wno-overlength-strings)

# The landing's speeches and the opening of the Long Walk, as recorded (game/src/landing.cpp, Hud::narrate).
set(_spoken long_walk)
foreach(_who vayle oum brunna garrash ilvane tamsin sennet malvoren)
    foreach(_k 1 2 3 4)
        list(APPEND _spoken ${_who}_${_k})
    endforeach()
endforeach()
foreach(_line ${_spoken})
    if(NOT EXISTS "${CMAKE_SOURCE_DIR}/game/web/voice/spoken/${_line}.mp3")
        message(FATAL_ERROR "game/web/voice/spoken/${_line}.mp3 is not there")
    endif()
endforeach()
