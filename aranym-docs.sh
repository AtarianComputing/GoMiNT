#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Boot ARAnyM with a test build of GoMiNT (make DEFS="-DGOMAC_COPY -DSHOTS")
# and test the Documents list:
#   1. DHSTTEST.PRG (quick item "f") sends DHST_ADD for LETTER.TXT, then
#      starts DEMO.PRG with NOTES.TXT on its command line, like a desktop
#   2. the Documents list is shown (trigger "L") and photographed
#   3. the newest document is reopened (trigger "o")
# Restores xaaes.cnf on exit.
set -euo pipefail
WORK=$HOME/atari-work; WAIT=${1:-80}
A=$WORK/aranym; C=$A/drive_c; CNF=$C/mint/1-19-cur/xaaes/xaaes.cnf
SRC=$(dirname "$(readlink -f "$0")"); OUT=$SRC/shots; mkdir -p "$OUT"

export PATH=$WORK/cross/bin:$PATH
m68k-atari-mintelf-gcc -O2 -m68020-60 -Wall -o /tmp/DHSTTEST.PRG "$SRC/test/dhsttest.c" -lgem

mkdir -p "$C/gomint/docs"
cp ~/gomint/gomint.app "$C/gomint/GOMINT.APP"
cp "$SRC/gomint-test.cnf" "$C/gomint/GOMINT.CNF"
cp "$SRC/gomint-test.cnf" "$C/gomint/gomint.cnf"
cp "$SRC"/test-fonts/*.FNT "$C/gomint/"
cp /tmp/DHSTTEST.PRG "$C/gomint/DHSTTEST.PRG"
for d in LETTER NOTES REPORT; do echo "$d" > "$C/gomint/docs/$d.TXT"; done
rm -f "$C/gomint/gomint.doc" "$C/gomint/dhst.log" "$C/gomint/launch.log"
printf 'add C:\\GOMINT\\DOCS\\LETTER.TXT\nrun C:\\TEST\\DEMO.PRG C:\\GOMINT\\DOCS\\NOTES.TXT\n' > "$C/gomint/dhst.txt"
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
printf f > "$C/gomint/open.txt"; sleep 10; shot doc-1-after-client
xdotool key --window "$WIN" Return; sleep 2      # DEMO's startup alert
printf L > "$C/gomint/open.txt"; sleep 1; shot doc-2a; sleep 1.5; shot doc-2-list; sleep 4
printf o > "$C/gomint/open.txt"; sleep 5; shot doc-3-reopen
echo "--- dhst.log";    cat "$C/gomint/dhst.log" 2>/dev/null || echo "(none)"
echo "--- gomint.doc";  cat "$C/gomint/gomint.doc" 2>/dev/null || echo "(none)"
echo "--- gomint.rec";  cat "$C/gomint/gomint.rec" 2>/dev/null || echo "(none)"
echo "--- launch.log";  cat "$C/gomint/launch.log" 2>/dev/null || echo "(none)"
