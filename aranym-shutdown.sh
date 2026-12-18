#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Boot ARAnyM with a test build of GoMiNT (make DEFS="-DGOMAC_COPY -DSHOTS"),
# trigger Shut Down (h) or Restart (r) through C:\gomint\open.txt and report
# what the machine did.  Restores xaaes.cnf on exit.   aranym-shutdown.sh h|r [boot-seconds]
set -euo pipefail
MODE=${1:-h}; WORK=$HOME/atari-work; WAIT=${2:-80}
A=$WORK/aranym; C=$A/drive_c; CNF=$C/mint/1-19-cur/xaaes/xaaes.cnf
SRC=$(dirname "$(readlink -f "$0")"); OUT=$SRC/shots; mkdir -p "$OUT"

mkdir -p "$C/gomint"
cp ~/gomint/gomint.app "$C/gomint/GOMINT.APP"
cp "$SRC/gomint-test.cnf" "$C/gomint/GOMINT.CNF"
cp "$SRC/gomint-test.cnf" "$C/gomint/gomint.cnf"
cp "$SRC"/test-fonts/*.FNT "$C/gomint/"
cp "$CNF" /tmp/xaaes.cnf.bak
trap 'cp /tmp/xaaes.cnf.bak "$CNF"; pkill -f aranym-mmu || true' EXIT
grep -q gomint "$CNF" || sed -i 's/^\(run c:\\test\\demo.prg\)$/\1\nrun c:\\gomint\\gomint.app/' "$CNF"

pgrep -x Xvfb >/dev/null || { Xvfb :99 -screen 0 1024x768x24 >/dev/null 2>&1 & sleep 2; }
export DISPLAY=:99 SDL_AUDIODRIVER=dummy
pkill -f aranym-mmu || true
cd "$A" && (timeout $((WAIT + 200)) "$WORK/aranym-bin/bin/aranym-mmu" -c config >/tmp/aranym.log 2>&1 &)
sleep "$WAIT"
WIN=$(xdotool search --name ARAnyM | head -1)
xdotool key --window "$WIN" Return; sleep 4
shot() { import -display :99 -window root /tmp/raw.png
         convert /tmp/raw.png -crop 640x480+192+144 +repage "$OUT/$1.png"; echo "shot $1"; }
shot sd-0-before
printf %s "$MODE" > "$C/gomint/open.txt"
for i in $(seq 1 60); do
  sleep 1
  if ! pgrep -f aranym-mmu >/dev/null; then echo "ARAnyM exited after ${i}s (power off)"; break; fi
  [ "$i" = 3 ] && shot sd-1-quitting
  [ "$i" = 12 ] && shot sd-2-later
  [ "$i" = 18 ] && shot sd-2b-going
done
pgrep -f aranym-mmu >/dev/null && { shot sd-3-end; echo "ARAnyM still running after 60s"; }
grep -iE "SIGTERM|Syncing|Unmount|Halting|Rebooting|power|shutdown" /tmp/aranym.log | tail -15 || true
