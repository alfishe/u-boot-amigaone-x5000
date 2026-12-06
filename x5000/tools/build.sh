#!/bin/sh
# Build the AmigaOne X5000 U-Boot in this tree and compare it with A-EON's binary.
#
# Usage: x5000/tools/build.sh [TOOLCHAIN_PREFIX]
#   TOOLCHAIN_PREFIX  install prefix of build-toolchain.sh (its bin/ holds ppc-elf-gcc);
#                     may also be given as env TOOLCHAIN; omit if ppc-elf-gcc is on PATH
#   env JOBS          parallel jobs (default: nproc)
#
# Needs a Linux host (GNU date, host gcc, make). The build is in-tree (no O=): the
# __FILE__ strings in the image are relative paths ("common/cmd_bootm.c"), which only an
# in-tree build produces. Outputs (u-boot, u-boot.bin, u-boot.map, System.map) are left
# at the top of the tree; "make distclean" removes them.
set -eu
TOP=$(cd "$(dirname "$0")/../.." && pwd)
TC=${1:-${TOOLCHAIN:-}}
[ -n "$TC" ] && PATH="$TC/bin:$PATH"
PATH="$TOP/x5000/tools/bin:$PATH"   # date wrapper: pinned build time
export PATH
JOBS=${JOBS:-$(nproc)}

cd "$TOP"
make Cyrus_P5020_config
make -j"$JOBS" CROSS_COMPILE=ppc-elf- HOSTCC="gcc -I$TOP/x5000/tools/hostinc"
ls -l u-boot.bin
sha256sum u-boot.bin
if cmp u-boot.bin x5000/u-boot.bin; then
    echo "u-boot.bin is identical to x5000/u-boot.bin"
else
    echo "u-boot.bin differs from x5000/u-boot.bin" >&2
    exit 1
fi
