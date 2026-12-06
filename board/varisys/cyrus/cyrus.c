/*
 * Based on corenet_ds.c
 *
 * SPDX-License-Identifier:    GPL-2.0+
 */

#include <common.h>
#include <command.h>
#include <netdev.h>
#include <linux/compiler.h>
#include <asm/mmu.h>
#include <asm/processor.h>
#include <asm/cache.h>
#include <asm/immap_85xx.h>
#include <asm/fsl_law.h>
#include <asm/fsl_serdes.h>
#include <asm/fsl_portals.h>
#include <asm/fsl_liodn.h>
#include <fm_eth.h>
#include <pci.h>
#include <video_fb.h>
#include "../../../drivers/bios_emulator/include/biosemu.h"
#include <asm/io.h>

#include "cyrus.h"
#include "../common/eeprom.h"

/*
 * A-EON: mode information filled in by vesa_set_mode()
 * (drivers/bios_emulator/bios.c), shared with the board's video set-up.
 *
 *
 *
 *
 */
struct vesa_mode *fb_mode_info;

DECLARE_GLOBAL_DATA_PTR;

#define GPIO_OPENDRAIN 0x30000000
#define GPIO_DIR       0x3c000004
#define GPIO_INITIAL   0x30000000
#define GPIO_VGA_SWITCH 0x00001000

int checkboard(void)
{
	printf("Board: CYRUS\n");
#ifdef CONFIG_PHYS_64BIT
	puts("36-bit Addressing\n");
#endif

	return 0;
}

int board_early_init_f(void)
{
	ccsr_gur_t *gur = (void *)(CONFIG_SYS_MPC85xx_GUTS_ADDR);
	ccsr_gpio_t *pgpio = (void *)(CONFIG_SYS_MPC85xx_GPIO_ADDR);

	/*
	 * Only use DDR1_MCK0/3 and DDR2_MCK0/3
	 * disable DDR1_MCK1/2/4/5 and DDR2_MCK1/2/4/5 to reduce
	 * the noise introduced by these unterminated and unused clock pairs.
	 */
	setbits_be32(&gur->ddrclkdr, 0x001B001B);

	/* Set GPIO reset lines to open-drain, tristate */
	setbits_be32(&pgpio->gpdat, GPIO_INITIAL);
	setbits_be32(&pgpio->gpodr, GPIO_OPENDRAIN);

	/* Set GPIO Direction */
	setbits_be32(&pgpio->gpdir, GPIO_DIR);

	return 0;
}

int board_early_init_r(void)
{
	fsl_lbc_t *lbc = LBC_BASE_ADDR;

	/* A-EON build: plain stores, no barriers */
	lbc->lbcr = 0;
	/* 1 clock LALE cycle */
	lbc->lcrr = 0x80000000 | CONFIG_SYS_LBC_LCRR;

	set_liodns();

#ifdef CONFIG_SYS_DPAA_QBMAN
	setup_portals();
#endif
	print_lbc_regs();
	return 0;
}

int misc_init_r(void)
{
	/* A-EON build: show the board EEPROM */
	if (read_eeprom())
		printf("Error reading serial number\n");
	else
		show_eeprom();

	return 0;
}

#ifdef CONFIG_VIDEO
/*
 * A-EON build: the VGA console on the first PCIe card with a VGA class code.
 * find_vga() locates the graphics card, video_hw_init() runs the graphics
 * card's BIOS in the x86 emulator,
 * then sets VESA mode 0x117 (1024x768, 16 bpp RGB565) through
 * vesa_set_mode() (drivers/bios_emulator/bios.c, A-EON).
 */
static GraphicDevice ctfb;

/* not static */
pci_dev_t find_vga(void)
{
	struct pci_controller *hose;
	pci_dev_t bdf;
	int bus;
	unsigned char found_multi = 0;
	unsigned char val;

	hose = pci_bus_to_hose(1);
	if (!hose) {
		printf("Unable to find root PCI controller\n");
		return -1;
	}

	for (bus = hose->first_busno; bus <= hose->last_busno; bus++) {
		for (bdf = PCI_BDF(bus, 0, 0); bdf < PCI_BDF(bus + 1, 0, 0);
		     bdf += PCI_BDF(0, 0, 1)) {
			if (!PCI_FUNC(bdf)) {
				pci_read_config_byte(bdf, PCI_HEADER_TYPE,
						     &val);
				found_multi = val & 0x80;
			} else if (!found_multi) {
				continue;
			}

			pci_read_config_byte(bdf, PCI_CLASS_CODE, &val);
			if (val != PCI_BASE_CLASS_DISPLAY)
				continue;
			pci_read_config_byte(bdf, PCI_CLASS_SUB_CODE, &val);
			if (val != 0)
				continue;
			pci_read_config_byte(bdf, PCI_CLASS_PROG, &val);
			if (val != 0)
				continue;

			return bdf;
		}
	}

	return -1;
}

void *video_hw_init(void)
{
	ccsr_gpio_t *pgpio = (void *)(CONFIG_SYS_MPC85xx_GPIO_ADDR);
	struct pci_controller *hose;
	pci_dev_t dev;
	phys_addr_t phys;
	u8 *fb;
	u32 pins;
	int i;

	dev = find_vga();
	pins = in_be32(&pgpio->gpdat);

	printf("Looking for VGA\n");
	printf("PINS: 0x%08x\n", pins);

	if (dev < 0) {
		printf("No VGA device found\n");
		return NULL;
	}

	if (pins & GPIO_VGA_SWITCH) {
		printf("Fit jumper to enable VGA\n");
		return NULL;
	}

	if (!BootVideoCardBIOS(dev, NULL, 0)) {
		printf("VGA initialisation failed\n");
		return NULL;
	}

	printf("Setting VESA Mode\n");
	fb_mode_info = vesa_set_mode(0x117);
	/* the first set may leave a 1664-byte line pitch: set it again */
	if (fb_mode_info && fb_mode_info->bytes_per_line == 0x680)
		fb_mode_info = vesa_set_mode(0x117);

	if (fb_mode_info) {
	printf("OK\n");
	printf("XSize = %d YSize = %d Base =0x%x\n",
	       fb_mode_info->x_res, fb_mode_info->y_res, fb_mode_info->phys_base);

	hose = pci_bus_to_hose(PCI_BUS(dev));
	phys = pci_hose_bus_to_phys(hose, fb_mode_info->phys_base,
				    PCI_REGION_MEM);
	fb = map_physmem(phys, 0, MAP_NOCACHE);
	printf("mmio_base = 0x%p\n", fb);

	for (i = 0; i < 1024 * 768 * 2; i++)
		fb[i] = 0;

	ctfb.winSizeX = 1024;
	ctfb.winSizeY = 768;
	ctfb.gdfBytesPP = 2;
	ctfb.frameAdrs = (unsigned int)fb;
	ctfb.gdfIndex = GDF_16BIT_565RGB;

	return &ctfb;
	}

	printf("ERROR\n");
	return NULL;
}
#endif

void ft_board_setup(void *blob, bd_t *bd)
{
	phys_addr_t base;
	phys_size_t size;

	ft_cpu_setup(blob, bd);

	base = getenv_bootm_low();
	size = getenv_bootm_size();

	fdt_fixup_memory(blob, (u64)base, (u64)size);

#ifdef CONFIG_PCI
	pci_of_setup(blob, bd);
#endif

	fdt_fixup_liodn(blob);
	fdt_fixup_dr_usb(blob, bd);

#ifdef CONFIG_SYS_DPAA_FMAN
	fdt_fixup_fman_ethernet(blob);
	fdt_fixup_board_enet(blob);
#endif
}

int mac_read_from_eeprom(void)
{
	init_eeprom(CONFIG_SYS_EEPROM_BUS_NUM,
		CONFIG_SYS_I2C_EEPROM_ADDR,
		CONFIG_SYS_I2C_EEPROM_ADDR_LEN);

	return mac_read_from_eeprom_common();
}
