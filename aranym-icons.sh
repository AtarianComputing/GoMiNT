#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Boot ARAnyM with a test build of GoMiNT (make DEFS="-DGOMAC_COPY -DSHOTS")
# and icons/GMICONS.RSC: task and quick launch icons from the resource file,
# the Start menu banner and the memory panel.  Restores xaaes.cnf on exit.
set -euo pipefail
WORK=$HOME/atari-work; WAIT=${1:-80}
A=$WORK/aranym; C=$A/drive_c; CNF=$C/mint/1-19-cur/xaaes/xaaes.cnf
SRC=$(dirname "$(readlink -f "$0")"); OUT=$SRC/shots; mkdir -p "$OUT"

mkdir -p "$C/gomint"
cp ~/gomint/gomint.app "$C/gomint/GOMINT.APP"
rm -f "$C/gomint/GOMINT.CNF"
sed -e 's/^appicon = DEMO | settings/appicon = DEMO | ZVIEW/' \
    -e 's/^quick = app      | Dialogs /quick = CALC     | Dialogs /' \
    -e 's/^quick = editor   | Editor /quick = QED      | Editor /' \
    -e 's/^quick = terminal | Shell /quick = VT52     | Shell /' \
    -e 's/^quick = settings | About /quick = TERADESK | About /' \
    "$SRC/gomint-test.cnf" > "$C/gomint/gomint.cnf"
cp "$SRC"/test-fonts/*.FNT "$C/gomint/"
cp "$SRC/icons/GMICONS.RSC" "$C/gomint/GMICONS.RSC"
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
printf c > "$C/gomint/open.txt"; sleep 10          # TosWin2
shot ic-1-bar
printf s > "$C/gomint/open.txt"; sleep 2; shot ic-2-start
convert "$OUT/ic-2-start.png" -crop 160x200+0+280 +repage -scale 300% "$OUT/ic-2-banner-3x.png"
convert "$OUT/ic-2-start.png" -crop 360x22+0+458 +repage -scale 300% "$OUT/ic-1-bar-3x.png"; sleep 4
printf 2 > "$C/gomint/open.txt"; sleep 2.5; shot ic-3-memory; sleep 3
