#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the ARAnyM FreeMiNT kernel (mintara.prg) in the WSL workbench tree and
# install it on the ARAnyM boot setup.
set -euo pipefail
export PATH="$HOME/atari-work/cross/bin:/usr/bin:/bin" M68K_ATARI_MINT_CROSS=yes
cd ~/atari-work/src/freemint/sys
make -j4 SHELL=/bin/bash CROSSPREFIX=m68k-atari-mintelf- ara > /tmp/kbuild.log 2>&1 || { grep -n "error" /tmp/kbuild.log | head -20; exit 1; }
ls -l .compile_ara/mintara.prg
[ -f ~/atari-work/aranym/mintara.prg.orig ] || cp ~/atari-work/aranym/mintara.prg ~/atari-work/aranym/mintara.prg.orig
[ -f ~/atari-work/aranym/mintara.prg.orig ] && echo "original kept: aranym/mintara.prg.orig"
cp .compile_ara/mintara.prg ~/atari-work/aranym/mintara.prg
echo installed
