#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Boot ARAnyM with a test build of GoMiNT (make DEFS="-DGOMAC_COPY -DSHOTS")
# and test the GoMiNT tab of the settings window: change the Start button
# text and the clock, save (GoMiNT restarts itself to use them), then opt in
# to the MiNT tab from there and check gomint.cnf.  The real boot files are backed up
# first and restored on exit.
set -euo pipefail
WORK=$HOME/atari-work; WAIT=${1:-80}
A=$WORK/aranym; C=$A/drive_c; SYS=$C/mint/1-19-cur
MCNF=$SYS/mint.cnf; CNF=$SYS/xaaes/xaaes.cnf
SRC=$(dirname "$(readlink -f "$0")"); OUT=$SRC/shots; mkdir -p "$OUT"

mkdir -p "$C/gomint/CNF"
cp ~/gomint/gomint.app "$C/gomint/GOMINT.APP"
rm -f "$C/gomint/GOMINT.CNF" "$C/gomint/gomint.inf"
cp "$SRC/gomint-test.cnf" "$C/gomint/gomint.cnf"
cp "$SRC"/cnf/*.CAT "$C/gomint/CNF/"
cp "$SRC"/test-fonts/*.FNT "$C/gomint/"
rm -f "$C/gomint/gomint.bak" "$C/gomint/set.log" "$C/gomint/set.txt" "$SYS/mint.bak" "$SYS/xaaes/xaaes.bak"
cp "$CNF" /tmp/xaaes.cnf.orig; cp "$MCNF" /tmp/mint.cnf.orig
trap 'cp /tmp/xaaes.cnf.orig "$CNF"; cp /tmp/mint.cnf.orig "$MCNF"; rm -f "$SYS/mint.bak" "$SYS/xaaes/xaaes.bak"; pkill -f aranym-mmu || true' EXIT
grep -q gomint "$CNF" || sed -i 's/^\(run c:\\test\\demo.prg\)$/\1\nrun c:\\gomint\\gomint.app/' "$CNF"
cp "$CNF" /tmp/xaaes.cnf.boot

pgrep -x Xvfb >/dev/null || { Xvfb :99 -screen 0 1024x768x24 >/dev/null 2>&1 & sleep 2; }
export DISPLAY=:99 SDL_AUDIODRIVER=dummy
pkill -f aranym-mmu || true
cd "$A" && (timeout $((WAIT + 200)) "$WORK/aranym-bin/bin/aranym-mmu" -c config >/tmp/aranym.log 2>&1 &)
sleep "$WAIT"
WIN=$(xdotool search --name ARAnyM | head -1)
xdotool key --window "$WIN" Return; sleep 4
shot() { import -display :99 -window root /tmp/raw.png
         convert /tmp/raw.png -crop 640x480+192+144 +repage "$OUT/$1.png"; echo "shot $1"; }
cmds() { printf '%s\n' "$@" > "$C/gomint/set.txt"; printf T > "$C/gomint/open.txt"; }

shot gt-1-bar
printf S > "$C/gomint/open.txt"; sleep 3
cmds "page 1" "ckey label"; sleep 3; shot gt-2-tab
cmds "cchange"; sleep 3; shot gt-3-label-menu
xdotool key --window "$WIN" Escape; sleep 1
cmds "cset Start" "ckey clock" "cset 24" "ckey documents" "cset 20" "save"; sleep 12
shot gt-4-restarted
echo "--- gomint.cnf now"; sed -n 1,30p "$C/gomint/gomint.cnf"
echo "--- diff from .bak"; diff "$C/gomint/gomint.bak" "$C/gomint/gomint.cnf" || true
echo "--- menu kept:"; grep -c "^item" "$C/gomint/gomint.cnf"
printf S > "$C/gomint/open.txt"; sleep 3
cmds "page 2" "cmanage" "save"; sleep 12
echo "--- manage:"; grep -n -i "manage" "$C/gomint/gomint.cnf"
printf S > "$C/gomint/open.txt"; sleep 3
cmds "page 2"; sleep 3; shot gt-5-mint-on
echo "--- set.log"; cat "$C/gomint/set.log"
