# The browser build: produces illyria.js + illyria.wasm next to index.html.
# The HUD, the menus and the input are the desktop's (game/native), drawn into the same canvas. They speak of SDL's keys and
# events: only its headers are used here (the release the desktop links), and the few calls they make are sdl_web.cpp's.
include(FetchContent)
FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.20
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR include)  # (a folder with no CMakeLists.txt: fetched, not built)
FetchContent_MakeAvailable(SDL3)

set(ILLYRIA_NATIVE "${CMAKE_CURRENT_SOURCE_DIR}/../native")
add_executable(illyria_web platform_web.cpp sdl_web.cpp store_web.cpp audio_web.cpp
    ${ILLYRIA_NATIVE}/input.cpp ${ILLYRIA_NATIVE}/keymap.cpp ${ILLYRIA_NATIVE}/overlay.cpp ${ILLYRIA_NATIVE}/widgets.cpp
    ${ILLYRIA_NATIVE}/hud.cpp ${ILLYRIA_NATIVE}/hud_menu.cpp ${ILLYRIA_NATIVE}/hud_controls.cpp ${ILLYRIA_NATIVE}/hud_war.cpp
    ${ILLYRIA_NATIVE}/hud_horde.cpp ${ILLYRIA_NATIVE}/hud_koth.cpp ${ILLYRIA_NATIVE}/hud_sandbox.cpp ${ILLYRIA_NATIVE}/hud_roll.cpp)
target_include_directories(illyria_web SYSTEM PRIVATE "${sdl3_SOURCE_DIR}/include")
set_target_properties(illyria_web PROPERTIES OUTPUT_NAME illyria SUFFIX ".js")
target_link_libraries(illyria_web PRIVATE illyria_runtime)
target_compile_options(illyria_web PRIVATE -Wno-conversion)
target_link_options(illyria_web PRIVATE
    -sMIN_WEBGL_VERSION=2
    -sMAX_WEBGL_VERSION=2
    -sALLOW_MEMORY_GROWTH=1
    -sENVIRONMENT=web
    "-sEXPORTED_FUNCTIONS=['_main','_malloc','_free']"
    "-sEXPORTED_RUNTIME_METHODS=['UTF8ToString','stringToNewUTF8']"
)

# Assemble a deployable site in <build>/site.
set(ILLYRIA_SITE_DIR "${CMAKE_BINARY_DIR}/site")
configure_file(index.html "${ILLYRIA_SITE_DIR}/index.html" @ONLY)
configure_file(manifest.webmanifest "${ILLYRIA_SITE_DIR}/manifest.webmanifest" @ONLY)
configure_file(icon.svg "${ILLYRIA_SITE_DIR}/icon.svg" COPYONLY)
configure_file(voice.js "${ILLYRIA_SITE_DIR}/voice.js" COPYONLY)
configure_file(audio.js "${ILLYRIA_SITE_DIR}/audio.js" COPYONLY)
configure_file(sfx.js "${ILLYRIA_SITE_DIR}/sfx.js" COPYONLY)
configure_file(sfx-test.html "${ILLYRIA_SITE_DIR}/sfx-test.html" @ONLY)
# The old address of the sound test page sends you on to it.
configure_file(sfx-test/index.html "${ILLYRIA_SITE_DIR}/sfx-test/index.html" COPYONLY)
add_custom_command(TARGET illyria_web POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE_DIR:illyria_web>/illyria.js $<TARGET_FILE_DIR:illyria_web>/illyria.wasm "${ILLYRIA_SITE_DIR}/"
)
# Pre-rendered sprite sheets (tools/blender), fetched as battles need them.
add_custom_target(illyria_web_sprites ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/sprites" "${ILLYRIA_SITE_DIR}/sprites"
)
# The audit pages (tools/audit): plain HTML and script that read the sprite sheets, sounds and voice lines of the
# site, no engine code. /sprites-audit/, where the sprite page first was, sends you on to it.
set(ILLYRIA_AUDIT_DIR "${CMAKE_SOURCE_DIR}/tools/audit")
add_custom_target(illyria_web_audit ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${ILLYRIA_SITE_DIR}/audit" "${ILLYRIA_SITE_DIR}/sprites-audit"
    COMMAND ${CMAKE_COMMAND} -E copy
        "${ILLYRIA_AUDIT_DIR}/index.html" "${ILLYRIA_AUDIT_DIR}/audit.css" "${ILLYRIA_AUDIT_DIR}/sprites.html" "${ILLYRIA_AUDIT_DIR}/sprites.js"
        "${ILLYRIA_AUDIT_DIR}/sounds.html" "${ILLYRIA_AUDIT_DIR}/sounds.js" "${ILLYRIA_AUDIT_DIR}/sound-core.js" "${ILLYRIA_AUDIT_DIR}/sound-ui.js"
        "${ILLYRIA_AUDIT_DIR}/sound-audit.json" "${ILLYRIA_SITE_DIR}/audit/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/tools/sprites/audit/index.html" "${ILLYRIA_SITE_DIR}/sprites-audit/"
)
# 3D models (tools/models): each a mesh and its texture, fetched at start.
add_custom_target(illyria_web_models ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/models" "${ILLYRIA_SITE_DIR}/models"
)
# The voices: the manifest of lines and whatever has been recorded (tools/voice).
add_custom_target(illyria_web_voice ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/voice" "${ILLYRIA_SITE_DIR}/voice"
)
# The sound effects: the manifest, the rendered (or recorded) files and their stats (tools/sfx).
add_custom_target(illyria_web_sfx ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/sfx" "${ILLYRIA_SITE_DIR}/sfx"
)
# The manual: the book reader (manual/) and its chapters, written in Markdown
# (docs/manual/), with the unit sheet its compendium reads its numbers from.
# manual.html at the root (where the title screen looks for it) opens the book.
configure_file(manual.html "${ILLYRIA_SITE_DIR}/manual.html" COPYONLY)
add_custom_target(illyria_web_manual ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/manual" "${ILLYRIA_SITE_DIR}/manual"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/docs/manual" "${ILLYRIA_SITE_DIR}/manual/book"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/docs/UNITS.md" "${ILLYRIA_SITE_DIR}/manual/book/UNITS.md"
)
