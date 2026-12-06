/*
 * AmigaOne boot command bootmorphos: start the MorphOS loader from the SD card.
 *
 * A-EON added this code to the AmigaOne X5000 U-Boot.
 *
 *
 *
 * Linked right after cmd_boota.o.
 *
 *
 *
 *
 * SPDX-License-Identifier:	GPL-2.0+
 */

#include <common.h>
#include <command.h>
#include <mmc.h>

/* common/cmd_elf.c (A-EON made load_elf_image_shdr global) */
extern int valid_elf_image(unsigned long addr);
extern unsigned long load_elf_image_shdr(unsigned long addr);

/*
 * bootmorphos: read the MorphOS loader (0x1000 blocks from block 0x4800 = card
 * byte 0x900000) to 0x1200000, load it by its section headers and call its entry with 0.
 */
int do_bootmorphos(cmd_tbl_t *cmdtp, int flag, int argc, char * const argv[])
{
	struct mmc *mmc = find_mmc_device(0);
	void (*entry)(int);

	if (!mmc)
		return 1;
	mmc_init(mmc);
	mmc->block_dev.block_read(0, 0x4800, 0x1000, (void *)0x1200000);
	if (!valid_elf_image(0x1200000))
		return 1;
	entry = (void (*)(int))load_elf_image_shdr(0x1200000);
	entry(0);
	return 0;
}

U_BOOT_CMD(
	bootmorphos, 5, 0, do_bootmorphos,
	"Launch MorphOS",
	""
);
