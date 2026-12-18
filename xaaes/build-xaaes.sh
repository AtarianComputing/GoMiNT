#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build XaAES (68020-68060) in the WSL workbench tree and install it on the
# ARAnyM boot setup, keeping the original as xaaes.km.orig.
#   build-xaaes.sh            build and install
#   build-xaaes.sh restore    put the original back
set -euo pipefail
export PATH="$HOME/atari-work/cross/bin:/usr/bin:/bin" M68K_ATARI_MINT_CROSS=yes
DST=~/atari-work/aranym/drive_c/mint/1-19-cur/xaaes/xaaes.km
if [ "${1:-}" = restore ]; then
    cp "$DST.orig" "$DST"; echo restored; exit 0
fi
cd ~/atari-work/src/freemint/xaaes
make -j4 SHELL=/bin/bash CROSSPREFIX=m68k-atari-mintelf- > /tmp/xbuild.log 2>&1 || { grep -n "error" /tmp/xbuild.log | head -20; exit 1; }
ls -l src.km/.compile_02060/xaaes020.km
[ -f "$DST.orig" ] || cp "$DST" "$DST.orig"
echo "original kept: $DST.orig"
cp src.km/.compile_02060/xaaes020.km "$DST"
echo installed
