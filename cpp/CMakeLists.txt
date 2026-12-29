cmake_minimum_required(VERSION 3.20)
project(p2td VERSION 0.1.0 LANGUAGES CXX)

option(p2td_RELEASE_MINIMAL "Release: optimize for size (-Os, --gc-sections, --as-needed)" OFF)
option(p2td_INSTALL_TOOLS "Install the evdev helper scripts as p2td-watch-keyboard, p2td-watch-mice and p2td-diagnose-device-paths (needs python3 at runtime)" OFF)

set(p2td_HAVE_RELEASE_IPO FALSE)
if(p2td_RELEASE_MINIMAL)
    # Replace default Release -O3 so -Os is not overridden later on the compile line.
    set(CMAKE_CXX_FLAGS_RELEASE "-Os -DNDEBUG -ffunction-sections -fdata-sections" CACHE STRING "C++ flags for Release" FORCE)
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE "-Wl,--gc-sections -Wl,--as-needed" CACHE STRING "Linker flags for Release exe" FORCE)

    cmake_policy(SET CMP0069 NEW)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT p2td_HAVE_RELEASE_IPO OUTPUT p2td_IPO_DIAG LANGUAGES CXX)
    if(NOT p2td_HAVE_RELEASE_IPO)
        message(STATUS "IPO/LTO not enabled for p2td: ${p2td_IPO_DIAG}")
    endif()
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(GNUInstallDirs)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg DBus)
find_package(X11 REQUIRED COMPONENTS Xtst)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse-simple)

file(GLOB CPP_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_executable(p2td
    ${CPP_SOURCES}
)

# Headers with Q_OBJECT classes must be listed so AUTOMOC finds them (they live in include/).
target_sources(p2td PRIVATE include/portal_ptt_input_backend.hpp)

target_include_directories(p2td PRIVATE
    include
    "${CMAKE_CURRENT_SOURCE_DIR}/../.github/scripts/vendor"
)

target_link_libraries(p2td PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
    Qt6::DBus
    X11::X11
    X11::Xtst
    PkgConfig::PULSE
)

if(p2td_RELEASE_MINIMAL AND p2td_HAVE_RELEASE_IPO)
    set_property(TARGET p2td PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
endif()

install(TARGETS p2td RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Optional helper scripts for finding KEY_*/BTN_* names. The scripts import their sibling
# modules by plain `import`, so they are installed together under share/p2td/tools and the
# commands in bin/ are symlinks to them (Python resolves the link to find the siblings).
if(p2td_INSTALL_TOOLS)
    set(p2td_TOOLS_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../.github/scripts")
    set(p2td_TOOLS_DIR "${CMAKE_INSTALL_DATADIR}/p2td/tools")
    install(PROGRAMS
        "${p2td_TOOLS_SRC}/evdev-watch-keyboard.py"
        "${p2td_TOOLS_SRC}/evdev-watch-mice.py"
        "${p2td_TOOLS_SRC}/evdev-diagnose-device-paths.py"
        DESTINATION ${p2td_TOOLS_DIR})
    install(FILES
        "${p2td_TOOLS_SRC}/evdev_code_tables.py"
        "${p2td_TOOLS_SRC}/evdev_linux_codes.py"
        DESTINATION ${p2td_TOOLS_DIR})
    foreach(entry IN ITEMS
            "evdev-watch-keyboard.py|p2td-watch-keyboard"
            "evdev-watch-mice.py|p2td-watch-mice"
            "evdev-diagnose-device-paths.py|p2td-diagnose-device-paths")
        string(REPLACE "|" ";" entry_parts "${entry}")
        list(GET entry_parts 0 tool_script)
        list(GET entry_parts 1 tool_command)
        file(RELATIVE_PATH tool_link_target "/${CMAKE_INSTALL_BINDIR}" "/${p2td_TOOLS_DIR}/${tool_script}")
        install(CODE "
            set(link_dir \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}\")
            file(MAKE_DIRECTORY \"\${link_dir}\")
            file(REMOVE \"\${link_dir}/${tool_command}\")
            file(CREATE_LINK \"${tool_link_target}\" \"\${link_dir}/${tool_command}\" SYMBOLIC)
        ")
    endforeach()
endif()

# Desktop integration. The icon name in the .desktop file (Icon=p2td) resolves to this SVG.
# The desktop file is installed under the application ID (kAppId in include/app_identity.hpp),
# because desktop portals match the ID against the .desktop file's basename.
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/p2td.desktop"
        RENAME io.github.gornvan.p2td.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/p2td.svg"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
