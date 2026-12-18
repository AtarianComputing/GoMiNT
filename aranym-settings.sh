#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Boot ARAnyM with a test build of GoMiNT (make DEFS="-DGOMAC_COPY -DSHOTS")
# and test the settings window: open it ("S"), edit the Start menu through
# C:\gomint\set.txt commands ("T"), show the rename dialog, save, and print
# the rewritten gomint.cnf.  Restores xaaes.cnf on exit.
#   KEEP=1 ./aranym-settings.sh   boot with the gomint.cnf the last run saved
#                                 and only open the window (it re-reads it)
#   OLD=1 ./aranym-settings.sh    start from an old gomint.inf: saving must
#                                 write gomint.cnf and keep gomint.bak
set -euo pipefail
WORK=$HOME/atari-work; WAIT=${1:-80}
A=$WORK/aranym; C=$A/drive_c; CNF=$C/mint/1-19-cur/xaaes/xaaes.cnf
SRC=$(dirname "$(readlink -f "$0")"); OUT=$SRC/shots; mkdir -p "$OUT"

export PATH=$WORK/cross/bin:$PATH
m68k-atari-mintelf-gcc -O2 -m68020-60 -o /tmp/DHSTTEST.PRG "$SRC/test/dhsttest.c" -lgem

mkdir -p "$C/gomint/docs"
cp ~/gomint/gomint.app "$C/gomint/GOMINT.APP"
rm -f "$C/gomint/GOMINT.CNF" "$C/gomint/GOMINT.INF"   # one config file, lower case
if [ "${OLD:-0}" = 1 ]; then
    rm -f "$C/gomint/gomint.cnf"; cp "$SRC/gomint-test.cnf" "$C/gomint/gomint.inf"
elif [ "${KEEP:-0}" != 1 ]; then
    rm -f "$C/gomint/gomint.inf"; cp "$SRC/gomint-test.cnf" "$C/gomint/gomint.cnf"
fi
cp "$SRC"/test-fonts/*.FNT "$C/gomint/"
cp /tmp/DHSTTEST.PRG "$C/gomint/DHSTTEST.PRG"
for d in LETTER NOTES REPORT; do echo "$d" > "$C/gomint/docs/$d.TXT"; done
rm -f "$C/gomint/set.log" "$C/gomint/gomint.bak" "$C/gomint/set.txt"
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
cmds() { printf '%s\n' "$@" > "$C/gomint/set.txt"; printf T > "$C/gomint/open.txt"; }

printf S > "$C/gomint/open.txt"; sleep 3; shot set-1-open
if [ "${KEEP:-0}" = 1 ]; then
    cmds "sel 0" "open" "sel 4" "open"; sleep 4; shot set-6-reloaded
    echo "--- set.log"; cat "$C/gomint/set.log"; exit 0
fi
cmds "sel 0" "open" "sel 2" "prog C:\\GOMINT\\DHSTTEST.PRG" "rename DHST Test" \
     "section Games" "doc C:\\GOMINT\\DOCS\\LETTER.TXT" "folder C:\\GOMINT\\DOCS\\" "up" \
     "builtin 5" "down" "down"
sleep 4; shot set-2-edited
cmds "sel 3" "dialog"; sleep 3; shot set-3-dialog
xdotool key --window "$WIN" Return; sleep 2
cmds "save"; sleep 3; shot set-4-saved
printf s > "$C/gomint/open.txt"; sleep 2; shot set-5-start; sleep 4
echo "--- set.log"; cat "$C/gomint/set.log" 2>/dev/null || echo "(none)"
echo "--- gomint.cnf"; cat "$C/gomint/gomint.cnf"
echo "--- files"; ls "$C/gomint"
echo "--- gomint.bak starts:"; head -3 "$C/gomint/gomint.bak" 2>/dev/null || echo "(none)"
