#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
I=$HOME/atari-work/cross/m68k-atari-mintelf/sys-root/usr/include
grep -rln "SIOCGIFSTATS" $I | head
F=$(grep -rln "struct ifreq" $I | head -3); echo "$F"
for f in $F; do grep -n "ifr_\|struct ifstat\|union" $f | head -30; done
grep -rn "struct ifstat" -A7 $I | head -12
