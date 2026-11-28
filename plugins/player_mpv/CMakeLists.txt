# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 do-i and thumbgrid contributors
# Part of thumbgrid, a fork of easymodo/qimgv (GPLv3).

cmake_minimum_required(VERSION 3.11)
project(player_mpv
    DESCRIPTION "video player widget for thumbgrid (using mpv)"
    LANGUAGES CXX)

set(CMAKE_AUTOMOC ON)

# only export CreatePlayerWidget function
ADD_DEFINITIONS(-DQIMGV_PLAYER_MPV_LIBRARY)

find_package(QT NAMES Qt6 REQUIRED COMPONENTS Core Widgets)
find_package(Qt6 REQUIRED COMPONENTS Core Widgets)

find_package(PkgConfig REQUIRED)
pkg_check_modules(Mpv REQUIRED IMPORTED_TARGET mpv)
# FindPkgConfig can report a module as found even when retrieving its flags
# fails. Refuse to build a plugin without libmpv, especially on platforms that
# permit unresolved symbols in modules and would only fail when loading it.
execute_process(
    COMMAND ${PKG_CONFIG_EXECUTABLE} ${PKG_CONFIG_ARGN} --cflags --libs mpv
    RESULT_VARIABLE MPV_FLAGS_RESULT
    OUTPUT_QUIET
    ERROR_VARIABLE MPV_FLAGS_ERROR)
if(NOT MPV_FLAGS_RESULT EQUAL 0)
    message(FATAL_ERROR
        "Cannot resolve mpv compiler/linker flags: ${MPV_FLAGS_ERROR}\n"
        "Ensure mpv's dependency pkg-config directories are in PKG_CONFIG_PATH. "
        "For Homebrew builds, use scripts/dev.sh build.")
endif()

include(GNUInstallDirs)

# Two mpv embedding backends:
#  - default (PLAYER_MPV_USE_WID=ON): hand mpv our native window id and let it
#    pick its own video output (gpu -> xv -> x11). Works on both real GPUs and
#    software rendering / headless VMs.
#  - PLAYER_MPV_USE_WID=OFF: libmpv OpenGL render API into a QOpenGLWidget.
#    Tighter Qt integration, but needs a working OpenGL stack -- on software
#    rendering the render-API path produces a blank video frame.
option(PLAYER_MPV_USE_WID "Embed mpv via native window id instead of the OpenGL render API" ON)

# the player interface is shared with the app, not copied
set(PLAYER_INTERFACE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../src/gui/viewers)

add_library(player_mpv MODULE
    ${PLAYER_INTERFACE_DIR}/videoplayer.cpp
    ${PLAYER_INTERFACE_DIR}/videoplayer.h
    src/mpvwidget.cpp
    src/videoplayermpv.cpp
    src/qthelper.hpp)

if(PLAYER_MPV_USE_WID)
    target_compile_definitions(player_mpv PRIVATE PLAYER_MPV_USE_WID)
endif()

target_compile_features(player_mpv PRIVATE cxx_std_11)

target_link_libraries(player_mpv PRIVATE
    Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Widgets PkgConfig::Mpv)

if(QT_VERSION_MAJOR GREATER_EQUAL 6 AND NOT PLAYER_MPV_USE_WID)
    target_link_libraries(player_mpv PRIVATE Qt${QT_VERSION_MAJOR}::OpenGLWidgets)
endif()

set_target_properties(player_mpv PROPERTIES
    CXX_EXTENSIONS OFF
    PREFIX "")

# Deploy the freshly built plugin next to where the in-tree binary looks for it
# (<build>/lib/thumbgrid, i.e. ../lib/thumbgrid relative to the app), so running
# from the build tree always picks up plugin changes instead of a stale copy.
add_custom_command(TARGET player_mpv POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/lib/thumbgrid"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:player_mpv>" "${CMAKE_BINARY_DIR}/lib/thumbgrid/"
    VERBATIM)

target_include_directories(player_mpv PRIVATE src ${PLAYER_INTERFACE_DIR})

install(TARGETS player_mpv LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/thumbgrid")
