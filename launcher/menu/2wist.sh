#!/bin/sh
# Start 2wist from the system menu: game list -> game -> game list ... until B in the list.
# Folders on the handheld: /data/2wist/menu = this script, 2wist-menu, 2wist-id, assets/, fonts/; /data/2wist/app = the game program and run-2wist.sh.
# While loading, the menu owns the display until the game has a frame.
export TWIST_HOME=${TWIST_HOME:-/data/2wist}
M=$(cd "$(dirname "$0")" && pwd) A=${TWIST_APP:-$TWIST_HOME/app} L=$TWIST_HOME/log
if [ "$1" = --play ]; then
	C=$2
	game= how= title= slot= key=
	{ IFS= read -r game; IFS= read -r how; IFS= read -r title; IFS= read -r slot; IFS= read -r key; } <"$C"
	export TWIST_RESUME="$slot" TWIST_TITLE="$title"	# for the dashboard on the lower panel
	export TWIST_KEY="$key" TWIST_HALF=	# the name of the game's own files; what the list says about half drawing for this game
	[ -f "$game" ] || exit 1
	case $how in
	half) cfg=half.cfg TWIST_HALF=off ;;
	noskip) cfg=normal.cfg TWIST_HALF=off ;;
	*) cfg=normal.cfg ;;
	esac
	exec sh "$A/run-2wist.sh" "$game" "$cfg"
fi
export TWIST_RUNNER="$M/2wist.sh"
C=/tmp/2wist-choice.$$; [ -w /run ] && C=/run/2wist-choice
mkdir -p "$L" 2>/dev/null
( : >>"$L/menu.log" ) 2>/dev/null || { L=${C%/*}/2wist-log.$$; mkdir -p "$L"; }	# a read-only or full card: the list opens all the same
pid= quit=
# Passed on to the program that is running, so that it closes properly (a game writes its saves then)
trap 'quit=1; [ -n "$pid" ] && kill -TERM "$pid" 2>/dev/null' TERM INT HUP
trap 'quit=1; [ -n "$pid" ] && kill -USR1 "$pid" 2>/dev/null' USR1
run() { # wait again when a signal interrupted the waiting
	"$@" & pid=$!
	while :; do
		# A signal from the moment before the program was there has reached nobody: once more
		[ -n "$quit" ] && { sleep 1; kill -TERM "$pid" 2>/dev/null; }
		wait "$pid"; r=$?; kill -0 "$pid" 2>/dev/null || break
	done
	pid=
	return $r
}
while [ -z "$quit" ]; do
	rm -f "$C"
	run "$M/2wist-menu" "$C" </dev/null 2>"$L/menu.log"
	r=$?
	# Just updated, or a new version whose list showed no picture: the tile starts the new one or brings the old one back
	if [ -z "$quit" ] && [ -f "$TWIST_HOME/updates/pending" ] && [ -f "$TWIST_TILE" ]; then rm -f "$C"; exec sh "$TWIST_TILE"; fi
	[ $r = 11 ] && [ -z "$quit" ] || break
	# A game that died with the lower panel dark leaves a note of how bright it was
	if [ -f /run/2wist-dark ]; then while read -r n; do echo 0 >"/sys/class/backlight/$n/bl_power"; done </run/2wist-dark 2>/dev/null; rm -f /run/2wist-dark; fi
	if [ -f /run/2wist-backlight ]; then { read -r n v; [ -n "$v" ] && echo "$v" >"/sys/class/backlight/$n/brightness"; } </run/2wist-backlight; rm -f /run/2wist-backlight; fi
done
rm -f "$C"
exit 0
