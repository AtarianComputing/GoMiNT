#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Boot ARAnyM with a test build of GoMiNT (make DEFS="-DGOMAC_COPY -DSHOTS")
# and test the MiNT and XaAES pages of the settings window: change options
# through C:\gomint\set.txt commands, show the edit dialog, save, and print
# what changed in mint.cnf and xaaes.cnf.  The real boot files are backed up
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
rm -f "$C/gomint/set.log" "$C/gomint/set.txt" "$SYS/mint.bak" "$SYS/xaaes/xaaes.bak"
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

printf S > "$C/gomint/open.txt"; sleep 3
cmds "page 2"; sleep 3; shot cnf-0-off
cmds "cmanage" "ckey KERN_SLICES"; sleep 3; shot cnf-1-mint
cmds "cset 3" "ckey FDC_HIDE_B" "ctoggle" "ckey FS_CACHE_SIZE" "ctoggle" \
     "cline TMPDIR" "ctoggle" "caddline setenv EDITOR qed" "ckey TPA_FASTLOAD"; sleep 4
shot cnf-2-mint-edited
cmds "page 3" "cmanage" "ckey palette"; sleep 3; shot cnf-3-xaaes
cmds "cset nvdi85" "ckey atarinium_frame" "ctoggle" "ckey magic_frame" "ctoggle" \
     "ckey menubar" "cset 1" "ckey dc_time"; sleep 3
cmds "cchange"; sleep 3; shot cnf-4-dialog
xdotool key --window "$WIN" Escape; sleep 0.5; xdotool type --window "$WIN" "35"; sleep 1; xdotool key --window "$WIN" Return; sleep 2
shot cnf-5-xaaes-edited
cmds "save"; sleep 3; shot cnf-6-saved
echo "--- set.log"; cat "$C/gomint/set.log"
echo "--- mint.cnf changes"; diff /tmp/mint.cnf.orig "$MCNF" || true
echo "--- xaaes.cnf changes"; diff /tmp/xaaes.cnf.boot "$CNF" || true
echo "--- gomint.cnf manage line"; grep -n -i "^manage" "$C/gomint/gomint.cnf" || echo "(none)"
echo "--- backups"; ls -l "$SYS/mint.bak" "$SYS/xaaes/xaaes.bak" 2>&1
