#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Boot ARAnyM with a test build of GoMiNT (make DEFS="-DGOMAC_COPY -DSHOTS")
# and screenshot the drive and network tray icons: drive light on, network
# idle, receiving, sending, both
# (the test build forces the lights; ARAnyM has no network here).
# Restores xaaes.cnf and mint.cnf on exit.
set -euo pipefail
WORK=$HOME/atari-work; WAIT=${1:-80}
A=$WORK/aranym; C=$A/drive_c; CNF=$C/mint/1-19-cur/xaaes/xaaes.cnf
SRC=$(dirname "$(readlink -f "$0")"); OUT=$SRC/shots; mkdir -p "$OUT"
MCNF=$C/mint/1-19-cur/mint.cnf

mkdir -p "$C/gomint/CNF"; cp "$SRC"/cnf/*.CAT "$C/gomint/CNF/"; rm -f "$C/gomint/set.txt"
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
cp "$CNF" /tmp/xaaes.cnf.bak; cp "$MCNF" /tmp/mint.cnf.bak
echo "manage = MiNT; XaAES" >> "$C/gomint/gomint.cnf"
trap 'cp /tmp/xaaes.cnf.bak "$CNF"; cp /tmp/mint.cnf.bak "$MCNF"; pkill -f aranym-mmu || true' EXIT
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
shot net-idle
printf D > "$C/gomint/open.txt"; sleep 2; shot drive-on
printf D > "$C/gomint/open.txt"; sleep 2
for s in in out both; do printf N > "$C/gomint/open.txt"; sleep 2; shot "net-$s"; done
printf N > "$C/gomint/open.txt"; sleep 1
rm -f "$C/gomint/open.txt"
# README image: the four states side by side at 4x
for s in idle in out both; do
    convert "$OUT/net-$s.png" -crop 20x17+548+459 +repage -scale 400% -bordercolor '#CCCCCC' -border 8 "/tmp/net-$s.png"
done
convert /tmp/net-idle.png /tmp/net-in.png /tmp/net-out.png /tmp/net-both.png +append "$SRC/docs/img/tray-network-4x.png"
echo "docs/img/tray-network-4x.png"
