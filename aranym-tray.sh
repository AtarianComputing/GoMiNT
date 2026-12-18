#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Boot ARAnyM with a test build of GoMiNT (make DEFS="-DGOMAC_COPY -DSHOTS")
# and screenshot each tray panel (drive, memory, network, CPU).  Restores xaaes.cnf on exit.   aranym-tray.sh [boot-seconds]
set -euo pipefail
WORK=$HOME/atari-work; WAIT=${1:-80}
A=$WORK/aranym; C=$A/drive_c; CNF=$C/mint/1-19-cur/xaaes/xaaes.cnf
SRC=$(dirname "$(readlink -f "$0")"); OUT=$SRC/shots; mkdir -p "$OUT"

mkdir -p "$C/gomint"
cp ~/gomint/gomint.app "$C/gomint/GOMINT.APP"
cp "$SRC/gomint-test.cnf" "$C/gomint/GOMINT.CNF"
cp "$SRC"/test-fonts/*.FNT "$C/gomint/"
cp "$SRC/gomint-test.cnf" "$C/gomint/gomint.cnf"
cp "$CNF" /tmp/xaaes.cnf.bak
trap 'cp /tmp/xaaes.cnf.bak "$CNF"; pkill -f aranym-mmu || true' EXIT
grep -q gomint "$CNF" || sed -i 's/^\(run c:\\test\\demo.prg\)$/\1\nrun c:\\gomint\\gomint.app/' "$CNF"

pgrep -x Xvfb >/dev/null || { Xvfb :99 -screen 0 1024x768x24 >/dev/null 2>&1 & sleep 2; }
export DISPLAY=:99 SDL_AUDIODRIVER=dummy
pkill -f aranym-mmu || true
cd "$A" && (timeout $((WAIT + 150)) "$WORK/aranym-bin/bin/aranym-mmu" -c config >/tmp/aranym.log 2>&1 &)
sleep "$WAIT"
WIN=$(xdotool search --name ARAnyM | head -1)
xdotool key --window "$WIN" Return; sleep 4

shot() { import -display :99 -window root /tmp/raw.png
         convert /tmp/raw.png -crop 640x480+192+144 +repage "$OUT/$1.png"; echo "shot $1"; }
home() { for i in $(seq 1 30); do xdotool mousemove_relative -- -50 -50; sleep 0.02; done; }
creep() { local dx=$1 dy=$2 sx sy
          while [ "$dx" -ne 0 ] || [ "$dy" -ne 0 ]; do
            sx=$(( dx > 4 ? 4 : (dx < -4 ? -4 : dx) )); sy=$(( dy > 4 ? 4 : (dy < -4 ? -4 : dy) ))
            xdotool mousemove_relative -- $sx $sy; dx=$((dx - sx)); dy=$((dy - sy)); sleep 0.01
          done; }
shot 6-tray-bar
# test build (-DSHOTS): GoMiNT opens the panel whose slot number appears in
# C:\gomint\open.txt (on the hostfs drive) and closes it after 4 seconds
panel() { printf %s "$1" > "$C/gomint/open.txt"; sleep 2.5; shot "$2"; sleep 3; }
panel 0 7-tray-drive
panel 2 8-tray-memory
panel 3 9-tray-network
panel 1 10-tray-cpu
panel s 3-start-menu
