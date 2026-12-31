#!/bin/sh
# Start a game with 2wist from the menu. Usage: run-2wist.sh <game file> [options file in this folder]
# This folder (/data/2wist/app) holds the program; the saves, memory cards and settings are beside it in /data/2wist.
P=/data/2wist/app S=/data/2wist
mkdir -p "$S/save" "$S/home/.config" "$S/mesa" "$S/log"
export HOME=$S/home XDG_CONFIG_HOME=$S/home/.config MESA_SHADER_CACHE_DIR=$S/mesa
export LD_LIBRARY_PATH=$P/mesa GBM_BACKENDS_PATH=$P/mesa/gbm
export TWIST_SAVE=$S/save TWIST_SYSTEM=$S/system TWIST_OPTS=$P/${2:-normal.cfg} TWIST_LOG=$S/log/2wist.log
export TWIST_LAYOUT=single TWIST_BOTTOM=dash TWIST_GAMEOPTS=$S/options TWIST_SEG=60 TWIST_LOGLEVEL=1
export mesa_glthread=true PAN_JM_OVERLAP=1 PAN_BO_KEEP_MAP=1 PAN_BO_CACHE_NO_LABEL=1 PAN_AFBC_PARTIAL_TO_TILED=8
export PAN_GLTHREAD_SAFE=1 PAN_GLTHREAD_KEEP_RANGE=1 PAN_GLTHREAD_ASYNC_FENCE=1 ARMSX2_VSYNC_CLOCK=60
. "$P/switches.env"		# the measured set, made by make-switches.py; half drawing and the pixel method are core options (settings page)
[ -f "$S/log/2wist.log" ] && mv -f "$S/log/2wist.log" "$S/log/2wist-prev.log"
exec "$P/2wist" "$P/armsx2_libretro.so" "$1" </dev/null >"$S/log/stdout.txt" 2>&1
