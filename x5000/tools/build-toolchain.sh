#!/bin/sh
# Build the cross toolchain the AmigaOne X5000 U-Boot 2014.04 (A-EON, 17 Oct 2016) was
# built with. A-EON's u-boot.bin (x5000/u-boot.bin) carries the version strings
#   ppc-elf-gcc (GCC) 4.7.3
#   GNU ld (GNU Binutils) 2.25
# so: target "ppc-elf" (config.sub: powerpc-unknown-elf, tools prefixed ppc-elf-), no
# --with-pkgversion, C only, no C library (U-Boot needs only gcc and libgcc).
#
# Usage: build-toolchain.sh PREFIX [WORKDIR]
#   PREFIX   install directory (e.g. $HOME/toolchains/ppc-elf-gcc-4.7.3)
#   WORKDIR  downloads and build trees (default: PREFIX.build); delete it afterwards
#   env JOBS parallel jobs (default: nproc)
#
# Host: tested on Ubuntu 24.04 with gcc 13. Old GCC needs -std=gnu89 for its C sources and
# -fpermissive/-std=gnu++98 for the few C++ bits; texinfo docs are skipped (MAKEINFO=true).
set -eu
PREFIX=$(realpath -m "${1:?usage: build-toolchain.sh PREFIX [WORKDIR]}")
WORK=$(realpath -m "${2:-$PREFIX.build}")
TARGET=ppc-elf
JOBS=${JOBS:-$(nproc)}
GNU=https://ftp.gnu.org/gnu
SRC="binutils-2.25.tar.bz2:$GNU/binutils
gcc-4.7.3.tar.bz2:$GNU/gcc/gcc-4.7.3
gmp-4.3.2.tar.bz2:https://gcc.gnu.org/pub/gcc/infrastructure
mpfr-2.4.2.tar.bz2:https://gcc.gnu.org/pub/gcc/infrastructure
mpc-0.8.1.tar.gz:https://gcc.gnu.org/pub/gcc/infrastructure"

mkdir -p "$WORK/dl" "$PREFIX"
cd "$WORK/dl"
echo "$SRC" | while IFS=: read -r f url rest; do
    [ -n "$rest" ] && url="$url:$rest"
    [ -f "$f" ] || curl -fsSL -o "$f" "$url/$f"
done
sha256sum ./*.tar.* > "$WORK/dl/SHA256SUMS.got"

cd "$WORK"
for f in dl/*.tar.*; do
    d=$(basename "$f" | sed 's/\.tar\..*//')
    [ -d "$d" ] || tar xf "$f"
done
# GMP/MPFR/MPC built in-tree with GCC
for p in gmp-4.3.2:gmp mpfr-2.4.2:mpfr mpc-0.8.1:mpc; do
    [ -e "gcc-4.7.3/${p#*:}" ] || ln -s "../${p%%:*}" "gcc-4.7.3/${p#*:}"
done

export PATH="$PREFIX/bin:$PATH"
HOSTFLAGS="-O2 -std=gnu89 -fcommon -Wno-error -Wno-implicit-function-declaration -Wno-int-conversion -Wno-incompatible-pointer-types"
HOSTCXXFLAGS="-O2 -std=gnu++98 -fpermissive -Wno-error"

if [ ! -x "$PREFIX/bin/$TARGET-ld" ]; then
    rm -rf b-binutils && mkdir b-binutils && cd b-binutils
    CFLAGS="$HOSTFLAGS" CXXFLAGS="$HOSTCXXFLAGS" ../binutils-2.25/configure --target=$TARGET \
        --prefix="$PREFIX" --disable-nls --disable-werror --disable-gdb --disable-sim
    make -j"$JOBS" MAKEINFO=true
    make install MAKEINFO=true
    cd ..
fi

if [ ! -x "$PREFIX/bin/$TARGET-gcc" ]; then
    rm -rf b-gcc && mkdir b-gcc && cd b-gcc
    CFLAGS="$HOSTFLAGS" CXXFLAGS="$HOSTCXXFLAGS" ../gcc-4.7.3/configure --target=$TARGET \
        --prefix="$PREFIX" --enable-languages=c --disable-nls --without-headers --with-newlib \
        --disable-libssp --disable-libquadmath --disable-libgomp --disable-shared --disable-threads \
        --disable-multilib --disable-werror
    make -j"$JOBS" MAKEINFO=true all-gcc
    # libgcc built -mrelocatable-lib: U-Boot links it (__lshrdi3, __ashldi3) into
    # -mrelocatable code; same code, only the ELF flag differs, without it ld refuses
    # the link
    make -j"$JOBS" MAKEINFO=true CFLAGS_FOR_TARGET="-g -O2 -mrelocatable-lib" all-target-libgcc
    make install-gcc install-target-libgcc MAKEINFO=true
    cd ..
fi

"$PREFIX/bin/$TARGET-gcc" --version | head -1
"$PREFIX/bin/$TARGET-ld" --version | head -1
