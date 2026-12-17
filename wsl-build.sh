#!/bin/bash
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
    R=$SRC/dist/raven/GOMINT
    mkdir -p "$R/CNF"
    cp gomint.app "$R/GOMINT.APP"
    cp "$SRC/gomint.cnf" "$R/GOMINT.CNF"
    cp "$SRC"/cnf/*.CAT "$R/CNF/"
    cp "$SRC/icons/GMICONS.RSC" "$SRC"/test-fonts/*.FNT "$R/"
    cd "$SRC/dist/raven" && python3 -c "import shutil; shutil.make_archive('../gomint-raven', 'zip', '.')"
    VER=$(sed -n 's/^#define GOMINT_VERSION "\(.*\)"$/\1/p' "$SRC/gomint.c")
    cp "$SRC/dist/gomint-raven.zip" "$SRC/dist/gomint-$VER.zip"
    ls -l "$SRC/dist/gomint-raven.zip" "$SRC/dist/gomint-$VER.zip"
fi
