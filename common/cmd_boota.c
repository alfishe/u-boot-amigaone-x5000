/*
 * AmigaOne boot command boota: start AmigaBoot from the SD card.
 *
 * A-EON added this code to the AmigaOne X5000 U-Boot.
 *
 *
 *
 *
 * Linked right after cmd_amigaboot.o.
 *
 *
 *
 * SPDX-License-Identifier:	GPL-2.0+
 */

#include <common.h>
#include <command.h>
#include <mmc.h>
#include <elf.h>

DECLARE_GLOBAL_DATA_PTR;

/* common/cmd_elf.c */
extern int valid_elf_image(unsigned long addr);

/*
 * Set when boota found no valid ELF; the command prompt then prints
 * "No boot device found".
 *
 *
 *
 */
char amb_no_dev = 0;

/*
 * Start-up information for amigaboot, passed in r3 to its entry.
 */
struct amb_bootinfo {
	u64 mem_start;			/* 0x00: bd->bi_memstart */
	u64 mem_size;			/* 0x08: bd->bi_memsize */
	unsigned long bus_clk;		/* 0x10: gd->bus_clk */
	unsigned long cpu_clk;		/* 0x14: gd->cpu_clk */
	unsigned long mem_top;		/* 0x18: top of the RAM a loader may use */
};

static struct amb_bootinfo amb_bootinfo;

/* do_bootelf_exec of cmd_elf.c with one argument: entry(info), D-cache off */
unsigned long amb_bootelf_exec(ulong (*entry)(void *), void *info)
{
	unsigned long ret;
	int dcache = dcache_status();

	if (dcache)
		dcache_disable();

	ret = entry(info);

	if (dcache)
		dcache_enable();

	return ret;
}

/* load_elf_image_phdr of cmd_elf.c */
static unsigned long amb_load_phdr(unsigned long addr)
{
	Elf32_Ehdr *ehdr;
	Elf32_Phdr *phdr;
	int i;

	ehdr = (Elf32_Ehdr *) addr;
	phdr = (Elf32_Phdr *) (addr + ehdr->e_phoff);

	for (i = 0; i < ehdr->e_phnum; ++i) {
		void *dst = (void *)(uintptr_t) phdr->p_paddr;
		void *src = (void *) addr + phdr->p_offset;
		if (phdr->p_filesz)
			memcpy(dst, src, phdr->p_filesz);
		if (phdr->p_filesz != phdr->p_memsz)
			memset(dst + phdr->p_filesz, 0x00,
				phdr->p_memsz - phdr->p_filesz);
		flush_cache((unsigned long)dst, phdr->p_filesz);
		++phdr;
	}

	return ehdr->e_entry;
}

/* load_elf_image_shdr of cmd_elf.c */
static unsigned long amb_load_shdr(unsigned long addr)
{
	Elf32_Ehdr *ehdr;
	Elf32_Shdr *shdr;
	unsigned char *image;
	int i;

	ehdr = (Elf32_Ehdr *) addr;

	for (i = 0; i < ehdr->e_shnum; ++i) {
		shdr = (Elf32_Shdr *) (addr + ehdr->e_shoff +
				       (i * sizeof(Elf32_Shdr)));

		if (!(shdr->sh_flags & SHF_ALLOC)
		   || shdr->sh_addr == 0 || shdr->sh_size == 0) {
			continue;
		}

		if (shdr->sh_type == SHT_NOBITS) {
			memset((void *)(uintptr_t) shdr->sh_addr, 0,
				shdr->sh_size);
		} else {
			image = (unsigned char *) addr + shdr->sh_offset;
			memcpy((void *)(uintptr_t) shdr->sh_addr,
				(const void *) image,
				shdr->sh_size);
		}
		flush_cache(shdr->sh_addr, shdr->sh_size);
	}

	return ehdr->e_entry;
}

/*
 * Read amigaboot from the SD card: 300 blocks (150 KiB) from block 0x4000 (card
 * byte 0x800000) to addr.
 *
 */
static int amb_read_amigaboot(ulong addr)
{
	struct mmc *mmc = find_mmc_device(0);

	if (mmc_init(mmc)) {
		puts("boota: MMC init failed\n");
		return 1;
	}
	mmc->block_dev.block_read(0, 0x4000, 300, (void *)addr);
	return 0;
}

/*
 * boota [-p] [addr]: without addr, read amigaboot (300 blocks from block 0x4000 =
 * card byte 0x800000) from the SD card to load_addr; then load the ELF (by program
 * headers with -p, else by sections) and call it with the start-up information.
 */
int do_boota(cmd_tbl_t *cmdtp, int flag, int argc, char * const argv[])
{
	unsigned long addr;
	unsigned long rc;
	char *sload, *saddr;
	int rcode = 0;

	amb_bootinfo.bus_clk = gd->bus_clk;
	amb_bootinfo.cpu_clk = gd->cpu_clk;
	amb_bootinfo.mem_start = gd->bd->bi_memstart;
	amb_bootinfo.mem_size = gd->bd->bi_memsize;
	amb_bootinfo.mem_top = ((ulong)gd - 0x100000) & ~0xfffff;

	sload = saddr = NULL;
	if (argc == 3) {
		sload = argv[1];
		saddr = argv[2];
	} else if (argc == 2) {
		if (argv[1][0] == '-')
			sload = argv[1];
		else
			saddr = argv[1];
	}

	if (saddr) {
		addr = simple_strtoul(saddr, NULL, 16);
	} else {
		addr = load_addr;
		amb_read_amigaboot(addr);
	}

	if (!valid_elf_image(addr)) {
		amb_no_dev = 1;
		return 1;
	}

	if (sload && sload[1] == 'p')
		addr = amb_load_phdr(addr);
	else
		addr = amb_load_shdr(addr);

	printf("## Starting application at 0x%08lx ...\n", addr);

	rc = amb_bootelf_exec((void *)addr, &amb_bootinfo);
	if (rc != 0)
		rcode = 1;

	printf("## Application terminated, rc = 0x%lx\n", rc);
	return rcode;
}

U_BOOT_CMD(
	boota, 1, 0, do_boota,
	"boota - start AmigaOS boot procedure",
	"Write me! I dare you!"
);
