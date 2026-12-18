#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build GoMiNT in WSL with the atari-workbench mintelf toolchain (68020-68060).
#   wsl-build.sh            private build (GoMac pixel copies), ~/gomint/gomint.app
#   wsl-build.sh test       private build with the ARAnyM test hooks (-DSHOTS),
#                           which the aranym-*.sh scripts use
#   wsl-build.sh release    release build: own art only
#   wsl-build.sh raven      private build, packaged into dist/raven and
#                           dist/gomint-raven.zip (and gomint-VERSION.zip, for
#                           releases) with the config, icons, fonts, catalogs
set -e
SRC=$(dirname "$(readlink -f "$0")")
MODE=${1:-private}
mkdir -p ~/gomint && cp "$SRC"/gomint.c "$SRC"/gomint.cnf "$SRC"/Makefile "$SRC"/*.h ~/gomint/
cd ~/gomint
export PATH=$HOME/atari-work/cross/bin:$PATH
case $MODE in
    test)    DEFS="-DGOMAC_COPY -DSHOTS" ;;
    release) DEFS="" ;;
    *)       DEFS="-DGOMAC_COPY" ;;
esac
make -B -o gomint_art.h CROSS=m68k-atari-mintelf- DEFS="$DEFS" gomint.app 2>&1 | grep -v "Wformat-truncation\|^ *[0-9]* |\|^ *|\|In function\|note:" || true
ls -l gomint.app
if [ "$MODE" = raven ]; then
    # Packed on WSL's own disk, then copied in and read back: a file written
    # straight into the synced folder has come out cut short.
    P=$HOME/gomint/pkg; rm -rf "$P"; mkdir -p "$P/GOMINT/CNF"
    cp gomint.app "$P/GOMINT/GOMINT.APP"
    cp "$SRC/gomint.cnf" "$P/GOMINT/GOMINT.CNF"
    cp "$SRC"/cnf/*.CAT "$P/GOMINT/CNF/"
    cp "$SRC/icons/GMICONS.RSC" "$SRC"/test-fonts/*.FNT "$P/GOMINT/"
    (cd "$P" && python3 -c "import shutil; shutil.make_archive('$HOME/gomint/gomint', 'zip', '.')")
    VER=$(sed -n 's/^#define GOMINT_VERSION "\(.*\)"$/\1/p' "$SRC/gomint.c")
    mkdir -p "$SRC/dist"
    for Z in gomint-raven.zip "gomint-$VER.zip"; do
        cp "$HOME/gomint/gomint.zip" "$SRC/dist/$Z.tmp"
        mv -f "$SRC/dist/$Z.tmp" "$SRC/dist/$Z"
    done
    sync; sleep 2
    for Z in gomint-raven.zip "gomint-$VER.zip"; do
        python3 - "$HOME/gomint/gomint.zip" "$SRC/dist/$Z" <<'PY'
import sys, zipfile, filecmp
good, out = sys.argv[1:]
assert filecmp.cmp(good, out, shallow=False), out + ': not the zip that was built'
bad = zipfile.ZipFile(out).testzip()
assert bad is None, out + ': damaged at ' + bad
print('checked', out)
PY
    done
    ls -l "$SRC/dist/gomint-raven.zip" "$SRC/dist/gomint-$VER.zip"
fi
