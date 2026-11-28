#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 do-i and thumbgrid contributors
# Part of thumbgrid, a fork of easymodo/qimgv (GPLv3).

"""Check that the video plugin loads and its linked libmpv initializes."""

import ctypes
import os
from pathlib import Path
import sys


def main():
    if len(sys.argv) != 2:
        raise SystemExit("Usage: check-mpv-plugin.py <player_mpv.so>")
    plugin = ctypes.CDLL(str(Path(sys.argv[1]).resolve()), mode=os.RTLD_NOW)
    # Resolving these through the plugin also checks its dynamic dependencies.
    plugin.PlayerInterfaceVersion.restype = ctypes.c_int
    plugin.mpv_create.restype = ctypes.c_void_p
    plugin.mpv_set_option_string.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p]
    plugin.mpv_initialize.argtypes = [ctypes.c_void_p]
    plugin.mpv_terminate_destroy.argtypes = [ctypes.c_void_p]
    plugin.mpv_error_string.argtypes = [ctypes.c_int]
    plugin.mpv_error_string.restype = ctypes.c_char_p
    context = plugin.mpv_create()
    if not context:
        raise RuntimeError("The plugin's libmpv could not create a context")
    try:
        # No window/audio device is needed to check library initialization.
        for name, value in [(b"vo", b"null"), (b"ao", b"null"), (b"load-scripts", b"no")]:
            result = plugin.mpv_set_option_string(context, name, value)
            if result < 0:
                raise RuntimeError(plugin.mpv_error_string(result).decode())
        result = plugin.mpv_initialize(context)
        if result < 0:
            raise RuntimeError(plugin.mpv_error_string(result).decode())
        print(f"Video plugin loads; interface {plugin.PlayerInterfaceVersion()}; libmpv initializes")
    finally:
        plugin.mpv_terminate_destroy(context)


if __name__ == "__main__":
    main()
