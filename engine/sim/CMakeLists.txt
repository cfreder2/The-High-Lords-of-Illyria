# Deterministic gameplay simulation. Must not depend on any engine, renderer,
# platform API or floating-point math: every peer has to produce bit-identical
# state from the same inputs (see docs/GAME_DESIGN.md §5).
add_library(illyria_sim
    src/fixed.cpp
    src/ballistics.cpp
    src/world.cpp
    src/world_gates.cpp
    src/world_siege.cpp
    src/world_tactics.cpp
    src/world_formation.cpp
    src/world_help.cpp
    src/world_band.cpp
    src/world_skirt.cpp
    src/world_guard.cpp
    src/world_blast.cpp
    src/world_fire.cpp
  src/world_errand.cpp
    src/world_keep.cpp
    src/world_walls.cpp
    src/castle_walls.cpp
    src/world_combat.cpp
    src/world_morale.cpp
    src/world_orders.cpp
    src/world_satchels.cpp
    src/world_aoe.cpp
    src/world_friends.cpp
    src/world_boulder.cpp
    src/world_traps.cpp
    src/world_hurl.cpp
    src/world_scavenge.cpp
    src/world_death.cpp
    src/world_mounts.cpp
    src/world_drift.cpp
    src/world_works.cpp
    src/world_sortie.cpp
    src/scenario.cpp
    src/terrain.cpp
    src/units.cpp
    src/region.cpp
    src/made_ground.cpp
    src/site_ground.cpp
    src/nav.cpp
    src/gait.cpp
    src/continent.cpp
    src/continent_roads.cpp
    src/continent_outworks.cpp
    src/continent_relief.cpp
    src/conquest.cpp
    src/conquest_rules.cpp
    src/conquest_ai.cpp
    src/conquest_march.cpp
    src/conquest_quests.cpp
    src/conquest_sea.cpp
    src/conquest_rare.cpp
    src/conquest_capture.cpp
    src/conquest_world.cpp
    src/conquest_territory.cpp
    src/conquest_save.cpp
    src/conquest_dead.cpp
    src/conquest_darkness.cpp
    src/conquest_mend.cpp
    src/conquest_wild.cpp
    src/conquest_ports.cpp
  src/conquest_ruins.cpp
  src/conquest_banners.cpp
  src/conquest_trees.cpp
  src/town_trees.cpp
  src/conquest_garrison.cpp
    src/conquest_fog.cpp
    src/edges.cpp
    src/world_edges.cpp
    src/world_match.cpp
    src/match.cpp
    src/mode_rules.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/relief_data.cpp
)

# The continent's baked relief (tools/terrainbake), compiled in as data.
set(ILLYRIA_RELIEF ${CMAKE_CURRENT_SOURCE_DIR}/data/illyria_relief.bin)
set(ILLYRIA_RELIEF_DEPENDS "")
if(EXISTS ${ILLYRIA_RELIEF})
    set(ILLYRIA_RELIEF_DEPENDS ${ILLYRIA_RELIEF})
endif()
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/relief_data.cpp
    COMMAND ${CMAKE_COMMAND} -DIN=${ILLYRIA_RELIEF} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/relief_data.cpp -DNAME=kRelief
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake ${ILLYRIA_RELIEF_DEPENDS}
    COMMENT "Embedding the baked relief")
target_include_directories(illyria_sim PUBLIC include)
