cmake_minimum_required(VERSION 3.20)
project(whip VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTKMM REQUIRED gtkmm-4.0)
find_package(spdlog REQUIRED)

# ── whip_model -- the GTK-free layer (the model side of the one real seam) ────
# No gtkmm on this library's link line, BY DESIGN: a stray UI include under
# model/ fails to compile, so the seam is enforced by the build graph and the
# model stays headless-testable. (docs/two-layer-seam.md.)
add_library(whip_model STATIC
    # What is plugged in: lsblk's JSON -> drives, the drive map's layout, sizes.
    src/model/Drives.cpp
    # Plain words for the details panel; the format choices, checks and plan.
    src/model/Help.cpp
    src/model/Format.cpp
    # The USB probe: every USB stick the kernel saw, and why it isn't a drive.
    src/model/Probe.cpp
    # Who keeps a drive busy (what stops an unmount), from /proc.
    src/model/Busy.cpp
    # Writing a bootable stick from an ISO: SHA-256, CHECKSUM files, the header.
    src/model/Iso.cpp
    src/model/Smart.cpp
    src/model/Usage.cpp
    src/model/Fstab.cpp
    # What the window remembers: which drive cards are folded.
    src/model/View.cpp
    # The user's colours: the roles, the undo store, the file, the stylesheet.
    src/model/Theme.cpp
    # The look's data half: page states, the sidebar as data, the tints.
    src/model/Look.cpp
    # One list of shortcuts, two consumers (App wires, ShortcutsDialog shows).
    src/model/Shortcuts.cpp
)
target_include_directories(whip_model PUBLIC include)
# Vendored nlohmann/json (header-only, MIT), PRIVATE -- an implementation detail.
target_include_directories(whip_model PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

# ── Headless selftest -- exercises the model with no display ──────────────────
add_executable(whip_selftest src/model/selftest.cpp)
target_link_libraries(whip_selftest PRIVATE whip_model)
target_compile_definitions(whip_selftest PRIVATE
    WHIP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# ── App resources (gresource) ──────────────────────────────────────────────────
# glib-compile-resources embeds resources/whip.gresource.xml into a C source;
# App::ensure_shell registers it. Compiled as C (project enables C above) so
# whip_resources_get_resource() has C linkage, matching App.cpp's prototype.
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)
set(WHIP_GRESOURCE_XML "${CMAKE_CURRENT_SOURCE_DIR}/resources/whip.gresource.xml")
set(WHIP_RESOURCES_C   "${CMAKE_CURRENT_BINARY_DIR}/whip-resources.c")
file(GLOB WHIP_RESOURCE_FILES
     "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/scalable/apps/*.svg"
     "${CMAKE_CURRENT_SOURCE_DIR}/resources/*.css")
add_custom_command(
    OUTPUT  "${WHIP_RESOURCES_C}"
    COMMAND "${GLIB_COMPILE_RESOURCES}"
            --target "${WHIP_RESOURCES_C}"
            --generate-source
            --c-name whip_resources
            whip.gresource.xml
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS "${WHIP_GRESOURCE_XML}" ${WHIP_RESOURCE_FILES}
    COMMENT "Compiling gresource bundle (whip-resources.c)"
    VERBATIM)

# ── whip -- the GTK app ────────────────────────────────────────────────────────
# The Shell is a SPLIT CLASS across TUs by category (see the index in
# include/Shell.hpp); all parts compile into the one whip::Shell.
add_executable(whip
    ${WHIP_RESOURCES_C}
    src/main.cpp
    src/App.cpp
    src/Appearance.cpp
    src/Look.cpp
    src/Shell.cpp
    src/Shell_zones.cpp
    src/Shell_fstab.cpp
    src/FstabPage.cpp
    src/FstabDialog.cpp
    src/Shell_bindings.cpp
    src/Shell_handlers.cpp
    src/Shell_helpers.cpp
    src/DrivesPage.cpp
    src/ProbePage.cpp
    src/IsoPage.cpp
    src/HealthPage.cpp
    src/UsagePage.cpp
    src/DiskMap.cpp
    src/ColoursPage.cpp
    src/DetailsPanel.cpp
    src/FormatDialog.cpp
    src/NewPartDialog.cpp
    # The one door for changing a disk: UDisks2 on the system bus.
    src/UDisks.cpp
    src/Lsblk.cpp
    src/AboutWindow.cpp
    src/ShortcutsDialog.cpp
    src/Registry.cpp
    src/Log.cpp
)
target_include_directories(whip PRIVATE include ${GTKMM_INCLUDE_DIRS})
target_link_libraries(whip     PRIVATE ${GTKMM_LIBRARIES} whip_model spdlog::spdlog)
target_link_directories(whip   PRIVATE ${GTKMM_LIBRARY_DIRS})
target_compile_options(whip    PRIVATE ${GTKMM_CFLAGS_OTHER})
