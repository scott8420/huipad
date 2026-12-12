cmake_minimum_required(VERSION 3.20)
project(huipad VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTKMM REQUIRED gtkmm-4.0)
find_package(spdlog REQUIRED)

# ── huipad_model -- the GTK-free core (the model side of the one real seam) ──────
# No gtkmm on this library's link line, BY DESIGN: a stray UI include under
# model/ fails to compile, so the seam is enforced by the build graph and the
# core stays headless-testable. (docs/two-layer-seam.md.)
add_library(huipad_model STATIC
    src/model/Recents.cpp
    src/model/TextMap.cpp
    # The SHORTCUT-REGISTRY paradigm: one list, two consumers (App wires accels
    # from it, ShortcutsDialog renders from it) so a key and its advertised row
    # can't drift. GTK-free, so it lives in core and the selftest guards it
    # headless -- a pure test proves no two chords collide.
    src/model/Shortcuts.cpp
    # The UNDO paradigm (s046): model/Undo.hpp is the journal (header-only, a
    # template over the app's store); Stones is the demo model + its verbs +
    # the verb table the selftest gate walks. docs/undo.md.
    src/model/Stones.cpp
    # The QUICK-SETTINGS-TILE stone: the app side of what the tile sends --
    # cleaned and capped on arrival, the C++ twin of the tile's lib.js.
    # docs/quick-settings-tile.md.
    src/model/TileText.cpp
    # The DOCUMENT-LIFECYCLE stone (s002): open / untitled / dirty, the title,
    # which commands need a document, the demo's text read + write.
    # docs/document-lifecycle.md.
    src/model/Document.cpp
    # The KD100 (s002): report decoder, bit -> control table, sysfs discovery,
    # Dial evdev meaning. The only device-specific file. docs/kd100-protocol.md.
    src/model/Kd100.cpp
    # Context-sensitive keymap (s003): a System profile + per-app profiles that
    # override it; chords -> evdev codes; the JSON the app writes. Uses json.hpp.
    src/model/Keymap.cpp
)
target_include_directories(huipad_model PUBLIC include)
# Vendored nlohmann/json (header-only, MIT), PRIVATE -- an implementation detail
# of the pump, no consumer inherits the include (CANON: surprise-free build).
target_include_directories(huipad_model PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

# ── Headless selftest -- exercises the core with no display ────────────────────
add_executable(huipad_selftest src/selftest.cpp)
target_link_libraries(huipad_selftest PRIVATE huipad_model)

# ── huipadd -- the keypad daemon (s002, M1: read) ─────────────────────────────
# GTK-free by design: links huipad_model + spdlog only, so it runs with the app
# closed and never pulls a display. Log.cpp is plain spdlog and is shared.
add_executable(huipadd src/daemon/main.cpp src/Log.cpp)
target_include_directories(huipadd PRIVATE include)
target_link_libraries(huipadd PRIVATE huipad_model spdlog::spdlog)

# ── App resources (gresource) -- the RESOURCE-PIPELINE paradigm ────────────────
# glib-compile-resources embeds resources/huipad.gresource.xml into a C source;
# App::on_activate registers it and points the icon theme at the bundle so
# set_icon_name("huipad-logo-symbolic") resolves out of the binary. The generated
# .c compiles as C (project enables C above) so huipad_resources_get_resource()
# has C linkage, matching the extern "C" prototype in App.cpp. Adding an icon:
# drop the .svg in resources/icons/scalable/apps/, list it in the .xml, rebuild.
# (docs/resources-and-dialog-lifetime.md)
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)
set(HUIPAD_GRESOURCE_XML "${CMAKE_CURRENT_SOURCE_DIR}/resources/huipad.gresource.xml")
set(HUIPAD_RESOURCES_C   "${CMAKE_CURRENT_BINARY_DIR}/huipad-resources.c")
file(GLOB HUIPAD_RESOURCE_FILES
     "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/scalable/apps/*.svg")
add_custom_command(
    OUTPUT  "${HUIPAD_RESOURCES_C}"
    COMMAND "${GLIB_COMPILE_RESOURCES}"
            --target "${HUIPAD_RESOURCES_C}"
            --generate-source
            --c-name huipad_resources
            huipad.gresource.xml
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS "${HUIPAD_GRESOURCE_XML}" ${HUIPAD_RESOURCE_FILES}
    COMMENT "Compiling gresource bundle (huipad-resources.c)"
    VERBATIM)

# ── huipad -- the GTK app ───────────────────────────────────────────────────────
# The Shell is a SPLIT CLASS across TUs by category (see the index in
# include/Shell.hpp); all parts compile into the one huipad::Shell.
add_executable(huipad
    ${HUIPAD_RESOURCES_C}
    src/main.cpp
    src/App.cpp
    # Follows the desktop's light/dark preference (GTK4 will not do it for us
    # and we do not link libadwaita). Needs no new dependency: the D-Bus and
    # GSettings calls are GIO, which gtkmm-4.0 already brings in.
    src/Appearance.cpp
    src/Shell.cpp
    src/Shell_zones.cpp
    src/Shell_bindings.cpp
    src/Shell_handlers.cpp
    src/Shell_helpers.cpp
    # s002: what the document area shows while no document is open.
    src/WelcomePage.cpp
    src/AboutWindow.cpp
    src/ShortcutsDialog.cpp
    src/Registry.cpp
    src/Log.cpp
)
target_include_directories(huipad PRIVATE include ${GTKMM_INCLUDE_DIRS})
target_link_libraries(huipad     PRIVATE ${GTKMM_LIBRARIES} huipad_model spdlog::spdlog)
target_link_directories(huipad   PRIVATE ${GTKMM_LIBRARY_DIRS})
target_compile_options(huipad    PRIVATE ${GTKMM_CFLAGS_OTHER})
