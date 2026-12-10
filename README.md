# U-Boot 2014.04 for the AmigaOne X5000

This repository holds the source code of the U-Boot boot loader of the AmigaOne X5000,
whose mainboard is the Varisys Cyrus with a Freescale/NXP QorIQ P5020 (or P5040). It is
the U-Boot version that A-EON ships on the X5000 boot SD card:

```
U-Boot 2014.04 (Oct 17 2016 - 08:22:22)
Board: CYRUS
X5000>
```

The tree is mainline U-Boot v2014.04 (branch `x5000` starts at tag `v2014.04`, commit
dda0dbfc69f3) with the Varisys Cyrus board support from mainline v2016.01 and A-EON's
changes for the X5000 on top.

This file describes the repository. The general U-Boot documentation of this version
(mainline's `README`) is in [README-ORIGINAL.md](README-ORIGINAL.md).

## This branch: SATA and CD/DVD fixes and boot animation control

`x5000-sata-fixes-animation-control` is `x5000-boot-animation-control` with `x5000-sata-fixes`
merged (`git log x5000..x5000-sata-fixes-animation-control`).

SATA and CD/DVD fixes (from `x5000-sata-fixes`):

- a rejected SATA command is reported at once instead of after a 10 s time-out;
- ATAPI commands go only to CD/DVD drives and disk commands only to disks, with a valid
  PACKET byte count limit, so `scsi scan` finds the drive;
- `sata read` and `sata write` report failures;
- the Mac and Amiga partition probes no longer overrun their buffers on 2048-byte blocks:
  the ISO probe accepts only a disc with an El Torito boot record, so any other CD, a plain
  ISO 9660 disc too, reached them, and A-EON's build jumps to 0 in `test_part_mac`.

Boot animation control (from `x5000-boot-animation-control`): one switch for the boot
animation, the existing environment variable `amigabootmenu_animate` (default 1), kept with
`saveenv`:

```
X5000> setenv amigabootmenu_animate 0
X5000> saveenv
```

- The new command `animload` loads the boot menu pictures from the SD card: the menu graphics,
  and the 36 animation frames only when `amigabootmenu_animate` is not 0; otherwise frame 0
  alone, the picture `preboot` (`bmp d 0x20000000`) and the menu show while USB and SATA start.
  With the animation on it reads 36 MiB instead of the card's 64 MiB, which hold the same 36
  frames.
- Before `preboot` runs, a `loadbmps` that is the card's stock command
  (`mmc read 0x10005000 0x500 0x200; mmc read 0x20000000 0x10000 0x20000`) is replaced by
  `animload` in the environment in RAM, so that the card's environment needs no other change; a
  later `saveenv` stores `loadbmps=animload`. A `loadbmps` changed by hand is left alone.
- With the animation off the menu, as before, plays nothing and waits 1 s for a key
  (`amigabootmenu_timeout` sets another time), then boots the default entry.

Measured in QEMU, cold boot from a SATA disk to amigaboot ("## Starting application"), runs
side by side on the same host:

| | frames read | amigaboot starts at |
|-|-------------|---------------------|
| `x5000` (A-EON's build) | 64 MiB, 14.4 s | 46.7 s |
| `x5000-boot-animation-control`, animation on | 36 MiB, 8.7 s | 41.1 s |
| `x5000-boot-animation-control`, `amigabootmenu_animate=0` | 1 MiB, 0.2 s | 20.8 s |
| this branch, `amigabootmenu_animate=0` | 1 MiB, 0.2 s | 9.8 s |

The rest of the time is mostly USB start-up (about 7 s in QEMU). AmigaOS 4.1 boots from SATA and
from CD in QEMU; not tested on a board. The image built from this branch is **not** identical to
A-EON's: what follows about the identical build applies to `x5000`, and `x5000/tools/build.sh`
ends with "differs" here.

Contents at a glance:

| Path | What |
|------|------|
| the U-Boot tree | U-Boot 2014.04 with the Cyrus board and the X5000 changes (`git diff v2014.04..x5000`) |
| [`x5000/u-boot.bin`](x5000/u-boot.bin) | A-EON's original binary from the X5000 boot SD card, for comparison |
| [`x5000/tools/`](x5000/tools/) | toolchain build script, build script, build-time helpers |
| [`README-ORIGINAL.md`](README-ORIGINAL.md) | mainline U-Boot's README of this version |

## Licensing

U-Boot is free software under the GNU General Public License, version 2 or later
(GPL-2.0+; see `Licenses/` and the SPDX tags in the files). A-EON distributes this U-Boot
in binary form with the AmigaOne X5000 and has not published the corresponding source
code that section 3 of the GPLv2 requires. This repository provides that source code.

## Identical to A-EON's binary

Built with the toolchain and the commands below, the tree produces a `u-boot.bin` that is
bit for bit identical to the one on A-EON's X5000 boot SD card:

| | |
|-|-|
| File | `u-boot.bin` (linked at 0xFFF80000, ends with the reset vector) |
| Size | 524288 bytes (512 KiB) |
| SHA-256 | `27c0ca1e55e1a40ab581966c16891a75ac59dec3d554e518fcd7394976df7e6d` |

A-EON's original binary is included as [`x5000/u-boot.bin`](x5000/u-boot.bin), with its
checksum in [`x5000/SHA256SUMS`](x5000/SHA256SUMS), so that anyone can compare.
On the card it is the U-Boot image inside the pre-boot loader (PBL) image at sector 8.

## Building

### Toolchain

A-EON's binary was built with `ppc-elf-gcc (GCC) 4.7.3` and `GNU ld (GNU Binutils) 2.25`
(target `ppc-elf`, no package version string). A different compiler builds a working
U-Boot, but not an identical one. To build that toolchain on a Linux host (about ten
minutes; downloads the GNU sources):

```sh
x5000/tools/build-toolchain.sh $HOME/toolchains/ppc-elf-gcc-4.7.3
```

The script builds binutils 2.25 and gcc 4.7.3 (C only, no C library) and builds libgcc
with `-mrelocatable-lib`, so that U-Boot can link it. Tested on Ubuntu 24.04 (host gcc 13).

### U-Boot

On a Linux host with host gcc and GNU make:

```sh
x5000/tools/build.sh $HOME/toolchains/ppc-elf-gcc-4.7.3
```

which does:

```sh
export PATH=$PWD/x5000/tools/bin:$HOME/toolchains/ppc-elf-gcc-4.7.3/bin:$PATH
make Cyrus_P5020_config
make CROSS_COMPILE=ppc-elf- HOSTCC="gcc -I$PWD/x5000/tools/hostinc"
sha256sum u-boot.bin
cmp u-boot.bin x5000/u-boot.bin
```

- `x5000/tools/bin/date` pins the build time in the version banner to A-EON's build
  (`Oct 17 2016 - 08:22:22`); without it only the banner differs.
- `x5000/tools/hostinc/` makes the host tools use U-Boot's own `libfdt.h` instead of a
  libfdt installed on the host, which does not fit the 2014.04 sources.
- The build must run in the source tree (no `O=`): the image contains `__FILE__` strings
  with relative paths such as `common/cmd_bootm.c`, which only an in-tree build produces.

### SD card

The P5020 boot ROM loads a pre-boot loader image from sector 8 (byte 0x1000) of the SD
card. The build also produces it as `u-boot.pbl` (`tools/mkimage -T pblimage`), from the
reset configuration word in `board/varisys/cyrus/rcw_p5020_v2.cfg` and the pre-boot
initialisation commands in `board/varisys/cyrus/pbi.cfg`, which put U-Boot into 1 MiB of
platform cache used as SRAM at 0xFFF00000. See `board/varisys/cyrus/README` for writing
it to a card. The U-Boot environment is at byte 0x89200 of the card and the FMan
microcode at 0x8D400 (`include/configs/cyrus.h`). Writing a boot loader to the card of
a working machine replaces the one it boots with: keep a copy of the original sectors.

## What is in the tree

`git diff v2014.04..x5000` shows every change; the history has three commits on top of
v2014.04.

- **Varisys Cyrus board** (`board/varisys/`, `include/configs/cyrus.h`, `boards.cfg`
  entry `Cyrus_P5020`): backported from mainline v2016.01 to the 2014.04 tree, SD/PBL
  boot, U-Boot at 0xFFF80000, MCP79411 RTC (`drivers/rtc/ds1307.c`), out-of-line GPR
  save/restore routines (`arch/powerpc/lib/crtsavres.S`).
- **X5000 configuration**: prompt `X5000> `, default environment, command set,
  partition types (Amiga, Mac, ISO, EFI), SPI flash, VGA console on a PCIe graphics card.
- **A-EON boot menu and boot commands**: `amigabootmenu` (graphical AmigaOne boot menu
  with animation), `boota` (AmigaOS), `bootmorphos` (MorphOS), `bootoptions`,
  `startamigaos`, `startamigaclassic`, `startlinux`, `sysinfo`
  (`common/cmd_amigaboot.c`, `cmd_boota.c`, `cmd_bootmorphos.c`, `cmd_bootoptions.c`,
  `cmd_start*.c`, `cmd_bootmenu.c`).
- **ISO9660 file system** for the generic `load`/`ls` commands (`fs/iso9660/`).
- **Video**: graphics card BIOS run through the x86 BIOS emulator, VESA mode set-up
  (`drivers/bios_emulator/bios.c`, `board/varisys/cyrus/cyrus.c`), console changes and
  extra font glyphs (`drivers/video/cfb_console.c`, `include/video_font_data.h`).
- **SATA/ATAPI through the SCSI layer** (`drivers/block/fsl_sata.c`, `common/cmd_scsi.c`):
  CD/DVD drives on the SATA ports.
- **USB and stdio**: USB core, storage and EHCI backported from later mainline, with
  A-EON's timeouts and retries; the stdio device API of later mainline.
- Smaller changes: four I2C buses, eSPI receive fix, menu callbacks, ELF loader, no
  `nfs` command, DDR, Ethernet PHY fix-ups.

The repository adds only the directory `x5000/` (A-EON's binary and the build helpers),
this file and `README-ORIGINAL.md` outside the U-Boot tree.

## Licence

The source code is under the licences of U-Boot: GPL-2.0+ unless a file states otherwise
(see `Licenses/README`). The build helpers in `x5000/tools/` are under GPL-2.0+ as well.
`x5000/u-boot.bin` is A-EON's build of this GPL-2.0+ program, included unmodified for
comparison.

## Trademarks

AmigaOne and AmigaOS are trademarks of their respective owners; X5000 and Cyrus are
product names of their respective owners. This project is not affiliated with, endorsed
by or sponsored by A-EON Technology, Hyperion Entertainment or Varisys.
