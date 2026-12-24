#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2024-2026 do-i and thumbgrid contributors
# Part of thumbgrid, a fork of easymodo/qimgv (GPLv3).
#
# Developer build helper. The interactive menu lives in ../menu.toml and is
# driven by lazymenu-cli; this script holds the actual commands so they stay
# usable on their own.
#
# Usage:
#   scripts/dev.sh init                 # install full build dependencies
#   scripts/dev.sh build                # configure and build, skip tests
#   scripts/dev.sh full-build           # configure and build, then run tests
#   scripts/dev.sh run [args...]        # run the built executable
#   scripts/dev.sh clean                # delete the build directory
#
# Environment:
#   BUILD_DIR   build directory (default: <repo>/build)
#   BUILD_TYPE  CMake build type (default: Debug)
#   CMAKE_BIN   cmake executable (default: cmake)
#   JOBS        build parallelism (default: nproc, else 1)
set -uo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-"$ROOT_DIR/build"}"
BUILD_TYPE="${BUILD_TYPE:-Debug}"
CMAKE_BIN="${CMAKE_BIN:-cmake}"

if ! command -v "$CMAKE_BIN" >/dev/null 2>&1 && command -v brew >/dev/null 2>&1; then
    BREW_CMAKE_BIN="$(brew --prefix cmake 2>/dev/null)/bin/cmake"
    if [[ -x "$BREW_CMAKE_BIN" ]]; then
        CMAKE_BIN="$BREW_CMAKE_BIN"
    fi
fi

if command -v nproc >/dev/null 2>&1; then
    DEFAULT_JOBS="$(nproc)"
else
    DEFAULT_JOBS=1
fi
JOBS="${JOBS:-$DEFAULT_JOBS}"

run_as_root() {
    if [[ "${EUID:-$(id -u)}" -eq 0 ]]; then
        "$@"
    elif command -v sudo >/dev/null 2>&1; then
        sudo "$@"
    else
        printf 'This action needs root privileges, but sudo was not found.\n' >&2
        printf 'Run this script as root or install the listed packages manually.\n' >&2
        return 1
    fi
}

confirm_install() {
    local package_manager="$1"
    shift

    printf 'This installs dependencies for the full thumbgrid build.\n'
    printf 'Includes feature deps for Exiv2, mpv and FFmpeg.\n\n'
    printf 'Package manager: %s\n' "$package_manager"
    printf 'Packages:\n'
    printf '  %s\n' "$@"
    printf '\n'

    read -r -p "Install these packages now? [y/N] " answer
    case "$answer" in
        [yY]|[yY][eE][sS]) return 0 ;;
        *) printf 'Install cancelled.\n'; return 1 ;;
    esac
}

run_pm_install() {
    local pm_name="$1"
    local -n install_cmd_ref="$2"
    shift 2

    confirm_install "$pm_name" "$@" || return 0
    run_as_root "${install_cmd_ref[@]}" "$@"
}

install_full_deps() {
    local packages=()

    if command -v apt-get >/dev/null 2>&1; then
        packages=(
            build-essential
            cmake
            git-lfs
            pkg-config
            qt6-base-dev
            qt6-tools-dev
            qt6-tools-dev-tools
            qt6-image-formats-plugins
            libqt6svg6-dev
            libkf6syntaxhighlighting-dev
            libexiv2-dev
            libmpv-dev
            libavformat-dev
            libavutil-dev
        )
        confirm_install "apt-get" "${packages[@]}" || return 0
        run_as_root apt-get update || return
        run_as_root apt-get install -y "${packages[@]}"
    elif command -v dnf >/dev/null 2>&1; then
        packages=(
            gcc-c++
            cmake
            git-lfs
            pkgconf-pkg-config
            qt6-qtbase-devel
            qt6-qtimageformats
            qt6-qtsvg-devel
            qt6-qttools-devel
            kf6-syntax-highlighting-devel
            exiv2-devel
            mpv-libs-devel
            libavformat-free-devel
            libavutil-free-devel
        )
        local dnf_cmd=(dnf install -y)
        run_pm_install "dnf" dnf_cmd "${packages[@]}"
    elif command -v pacman >/dev/null 2>&1; then
        packages=(
            base-devel
            cmake
            git-lfs
            pkgconf
            qt6-base
            qt6-imageformats
            qt6-svg
            qt6-tools
            syntax-highlighting
            exiv2
            mpv
            ffmpeg
        )
        local pacman_cmd=(pacman -S --needed)
        run_pm_install "pacman" pacman_cmd "${packages[@]}"
    elif command -v zypper >/dev/null 2>&1; then
        packages=(
            patterns-devel-C-C++
            cmake
            git-lfs
            pkg-config
            qt6-base-devel
            qt6-imageformats-devel
            qt6-svg-devel
            qt6-tools-devel
            kf6-syntax-highlighting-devel
            libexiv2-devel
            mpv-devel
            libavformat-devel
            libavutil-devel
        )
        local zypper_cmd=(zypper install -y)
        run_pm_install "zypper" zypper_cmd "${packages[@]}"
    elif command -v apk >/dev/null 2>&1; then
        packages=(
            build-base
            cmake
            git-lfs
            pkgconf
            qt6-qtbase-dev
            qt6-qtimageformats
            qt6-qtsvg-dev
            qt6-qttools-dev
            syntax-highlighting-dev
            exiv2-dev
            mpv-dev
            ffmpeg-dev
        )
        local apk_cmd=(apk add)
        run_pm_install "apk" apk_cmd "${packages[@]}"
    elif command -v brew >/dev/null 2>&1; then
        packages=(
            cmake
            git-lfs
            ninja
            pkg-config
            qt
            syntax-highlight
            exiv2
            mpv
            ffmpeg
            create-dmg
        )
        confirm_install "Homebrew" "${packages[@]}" || return 0
        brew install "${packages[@]}"
    else
        printf 'No supported package manager found.\n' >&2
        printf 'Install Git LFS, a C++ compiler, CMake, pkg-config, Qt Widgets, Qt ImageFormats, Qt Svg, Qt Tools, plus Exiv2, mpv and FFmpeg.\n' >&2
        return 1
    fi

    hydrate_lfs_assets
}

hydrate_lfs_assets() {
    if [[ ! -d "$ROOT_DIR/.git" ]]; then
        return 0
    fi
    if ! command -v git >/dev/null 2>&1 || ! command -v git-lfs >/dev/null 2>&1; then
        return 0
    fi

    printf '\nFetching Git LFS assets...\n'
    git -C "$ROOT_DIR" lfs install --local || return
    git -C "$ROOT_DIR" lfs pull
}

require_cmake() {
    if command -v "$CMAKE_BIN" >/dev/null 2>&1; then
        return 0
    fi

    printf 'CMake executable not found: %s\n' "$CMAKE_BIN" >&2
    printf 'Install CMake or set CMAKE_BIN=/path/to/cmake before running this script.\n' >&2
    return 127
}

configure_project() {
    local build_testing="$1"
    require_cmake || return

    local cmake_args=()
    if [[ "$(uname -s)" == "Darwin" ]] && command -v brew >/dev/null 2>&1; then
        local qt_prefix exiv2_prefix mpv_prefix libarchive_prefix
        qt_prefix="$(brew --prefix qt 2>/dev/null || true)"
        exiv2_prefix="$(brew --prefix exiv2 2>/dev/null || true)"
        mpv_prefix="$(brew --prefix mpv 2>/dev/null || true)"
        libarchive_prefix="$(brew --prefix libarchive 2>/dev/null || true)"

        if [[ -n "$qt_prefix" && -d "$qt_prefix" ]]; then
            PATH="$qt_prefix/bin:$PATH"
        fi
        if [[ -n "$qt_prefix" ]]; then
            cmake_args+=("-DCMAKE_PREFIX_PATH=$qt_prefix")
        fi
        if [[ -n "$exiv2_prefix" && -n "$mpv_prefix" ]]; then
            export PKG_CONFIG_PATH="$exiv2_prefix/lib/pkgconfig:$mpv_prefix/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
        fi
        # libarchive is installed by mpv but is keg-only on macOS, and
        # pkgconf 3.x must find mpv's Requires.private entries on this path.
        if [[ -n "$libarchive_prefix" ]]; then
            export PKG_CONFIG_PATH="$libarchive_prefix/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
        fi
    fi

    "$CMAKE_BIN" -S "$ROOT_DIR" -B "$BUILD_DIR" \
        -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
        -DBUILD_TESTING="$build_testing" \
        "${cmake_args[@]}"
}

build_project() {
    configure_project OFF || return
    "$CMAKE_BIN" --build "$BUILD_DIR" --parallel "$JOBS"
}

full_build_project() {
    configure_project ON || return
    "$CMAKE_BIN" --build "$BUILD_DIR" --parallel "$JOBS" || return
    "$CMAKE_BIN" --build "$BUILD_DIR" --target test --parallel "$JOBS"
}

find_executable() {
    local candidate
    for candidate in \
        "$BUILD_DIR/src/thumbgrid" \
        "$BUILD_DIR/src/thumbgrid.app/Contents/MacOS/thumbgrid"; do
        if [[ -x "$candidate" ]]; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done

    return 1
}

run_executable() {
    local executable
    if ! executable="$(find_executable)"; then
        printf 'Could not find a built thumbgrid executable under %s.\n' "$BUILD_DIR" >&2
        printf 'Build the project first, then try again.\n' >&2
        return 1
    fi

    if (($#)); then
        "$executable" "$@"
    else
        "$executable"
    fi
}

clean_build_dir() {
    if [[ ! -d "$BUILD_DIR" ]]; then
        printf 'Build directory does not exist: %s\n' "$BUILD_DIR"
        return 0
    fi

    read -r -p "Delete $BUILD_DIR? [y/N] " answer
    case "$answer" in
        [yY]|[yY][eE][sS])
            rm -rf "$BUILD_DIR"
            printf 'Deleted %s\n' "$BUILD_DIR"
            ;;
        *)
            printf 'Clean cancelled.\n'
            ;;
    esac
}

print_usage() {
    printf 'Usage: %s <init|build|full-build|run|clean> [args...]\n\n' "${BASH_SOURCE[0]}"
    printf '  init        install full build dependencies\n'
    printf '  build       configure and build, skip tests\n'
    printf '  full-build  configure and build, then run tests\n'
    printf '  run         run the built executable, forwarding any extra args\n'
    printf '  clean       delete %s\n' "$BUILD_DIR"
}

main() {
    if (($# == 0)); then
        print_usage >&2
        return 1
    fi

    local command="$1"
    shift

    case "$command" in
        init) install_full_deps "$@" ;;
        build) build_project "$@" ;;
        full-build) full_build_project "$@" ;;
        run) run_executable "$@" ;;
        clean) clean_build_dir "$@" ;;
        -h|--help|help) print_usage ;;
        *)
            printf 'Unknown command: %s\n\n' "$command" >&2
            print_usage >&2
            return 1
            ;;
    esac
}

main "$@"
