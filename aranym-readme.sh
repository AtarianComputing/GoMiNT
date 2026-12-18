#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Boot ARAnyM with a test build of GoMiNT (make DEFS="-DGOMAC_COPY -DSHOTS")
# and take the screenshots in docs/img used by README.md: the bar, the Start
# menu, a tray panel and every tab of the settings window.  Restores
# xaaes.cnf and mint.cnf on exit.
set -euo pipefail
WORK=$HOME/atari-work; WAIT=${1:-80}
A=$WORK/aranym; C=$A/drive_c; CNF=$C/mint/1-19-cur/xaaes/xaaes.cnf
SRC=$(dirname "$(readlink -f "$0")"); OUT=$SRC/docs/img; mkdir -p "$OUT"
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
cmds() { printf '%s\n' "$@" > "$C/gomint/set.txt"; printf T > "$C/gomint/open.txt"; }
printf c > "$C/gomint/open.txt"; sleep 10          # TosWin2
shot bar
convert "$OUT/bar.png" -crop 380x22+0+458 +repage -scale 300% "$OUT/bar-left-3x.png"
convert "$OUT/bar.png" -crop 170x22+470+458 +repage -scale 300% "$OUT/bar-right-3x.png"
printf s > "$C/gomint/open.txt"; sleep 2; shot start-menu; sleep 4
printf P > "$C/gomint/open.txt"; sleep 2; shot start-menu-programs; sleep 4
printf 2 > "$C/gomint/open.txt"; sleep 2.5; shot tray-memory; sleep 4
printf 1 > "$C/gomint/open.txt"; sleep 2.5; shot tray-cpu; sleep 4
printf L > "$C/gomint/open.txt"; sleep 2.5; shot documents; sleep 4
printf B > "$C/gomint/open.txt"; sleep 2; shot bar-menu; sleep 4
printf A > "$C/gomint/open.txt"; sleep 3; shot about
printf A > "$C/gomint/open.txt"; sleep 2
printf K > "$C/gomint/open.txt"; sleep 3.5; shot task-manager
printf K > "$C/gomint/open.txt"; sleep 2
printf S > "$C/gomint/open.txt"; sleep 3; shot settings-start-menu
cmds "page 1" "ckey label"; sleep 3; shot settings-gomint
cmds "cchange"; sleep 3; shot settings-gomint-label
xdotool key --window "$WIN" Escape; sleep 1
cmds "page 2" "ckey KERN_SLICES"; sleep 3; shot settings-mint
cmds "page 3" "ckey palette"; sleep 3; shot settings-xaaes
cmds "ckey dc_time" "cchange"; sleep 3; shot settings-dialog
xdotool key --window "$WIN" Escape; sleep 1
rm -f "$C/gomint/open.txt"
