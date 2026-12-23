#!/usr/bin/bash
# Only the existing disposable VM init runs this entry point.
set -eu
export HOME=/tmp/home XDG_RUNTIME_DIR=/tmp/runtime PATH=/usr/bin
export XDG_CONFIG_HOME=$HOME/config XDG_CACHE_HOME=$HOME/cache
export XDG_DATA_HOME=$HOME/data XDG_STATE_HOME=$HOME/state
export LIBSEAT_BACKEND=noop AQ_BACKENDS=drm AQ_DRM_DEVICES=/dev/dri/card0
export LIBGL_ALWAYS_SOFTWARE=true MESA_GLES_VERSION_OVERRIDE=3.0
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
export HYPRLAND_NO_SD_VARS=1 HYPRLAND_NO_SD_NOTIFY=1
export HYPRLAND_PRIVATE_POST_WALLPAPER_PROBE=1
export PYTHONHOME=/usr
exec /usr/bin/python -B /mnt/guest.py
