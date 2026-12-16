#!/bin/sh
# Cross-build the Windows programs from Linux (Debian/Ubuntu).
#   needs: apt install mingw-w64 fp-compiler fpc-source
# Produces windows/mimichub.exe (Pascal hub), windows/mimic.dll (C core),
# windows/mimic.exe (C console). Run from the project root.
set -e
CC=x86_64-w64-mingw32-gcc
CFLAGS="-O2 -std=gnu99 -Wall -Wno-unused-parameter"
CORE="core/mm_util.c core/mm_brain.c core/mm_memory.c core/mm_mind.c core/mm_store.c"
mkdir -p windows build-win
$CC $CFLAGS -shared -static-libgcc -o windows/mimic.dll $CORE -lm
$CC $CFLAGS -static -o windows/mimic.exe core/mm_cli.c $CORE -lm

# Free Pascal's Windows runtime units are not packaged: compile them once.
U=build-win/rtl-win64
if [ ! -f $U/sysutils.ppu ]; then
  SRC=$(ls -d /usr/share/fpcsrc/*/ | tail -1)
  R=${SRC}rtl; P=${SRC}packages/rtl-objpas/src
  mkdir -p $U
  C="ppcx64 -Twin64 -Px86_64 -n -O2 -FU$U -Fu$U -Fi$R/inc -Fi$R/x86_64 -Fi$R/win -Fu$R/inc -Fu$R/x86_64 -Fu$R/win"
  (cd $R/win64 && $C -FE$OLDPWD/$U -FU$OLDPWD/$U -Us -Sg system.pp -Fi../win \
    && $C -FU$OLDPWD/$U -Fu$OLDPWD/$U -I$R/objpas $R/objpas/objpas.pp \
    && $C -FU$OLDPWD/$U -Fu$OLDPWD/$U -Fi$R/objpas/sysutils -Fi$R/objpas/classes -I$R/win -I$R/objpas \
          -I$R/win/wininc -Fu$R/win/wininc -Fu$R/objpas -I$R/inc buildrtl.pp)
  ppcx64 -Twin64 -Px86_64 -n -O2 -FU$U -Fu$U -Fi$P/inc $P/inc/strutils.pp
fi
ppcx64 -Twin64 -Px86_64 -n -O2 -Mobjfpc -Fu$U -FUbuild-win -owindows/mimichub.exe hub/mimichub.pas
echo "built windows/mimichub.exe windows/mimic.dll windows/mimic.exe"
