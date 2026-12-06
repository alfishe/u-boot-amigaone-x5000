/*
 * AmigaOne system information (sysinfo). The start commands (startlinux,
 * startamigaos, startamigaclassic) are in cmd_startlinux.c, cmd_startamigaos.c
 * and cmd_startamigaclassic.c.
 *
 * A-EON added this code to the AmigaOne X5000 U-Boot. Functions are listed bottom-up:
 * helpers first (date, PCI, DIMM and USB lines, frame drawing), then the screen.
 *
 *
 *
 *
 * The screen is the 1024x768 frame buffer of the cfb console; text goes through
 * video_drawstring() (8x16 font) and pictures through video_display_bitmap(). The
 * pictures (frame tiles, logo, buttons) are BMP files, plain or gzipped, that the boot
 * script loads to fixed addresses around 0x10000000.
 *
 * SPDX-License-Identifier:	GPL-2.0+
 */

#include <common.h>
#include <command.h>
#include <i2c.h>
#include <rtc.h>
#include <pci.h>
#include <usb.h>
#include <part.h>
#include <bmp_layout.h>
#include <fsl_ddr.h>
#include <fsl_immap.h>
#include <linux/ctype.h>
#include <asm/io.h>
#include <asm/processor.h>

DECLARE_GLOBAL_DATA_PTR;

/*
 * Symbols of other objects used by this file. None of them has a
 * prototype in a shared header of 2014.04, so they are declared here.
 */

/* drivers/video/cfb_console.c: static inline in mainline, global in this tree */
extern void video_drawstring(int xx, int yy, unsigned char *s);
extern int video_display_bitmap(ulong bmp_image, int x, int y);
extern int video_get_screen_columns(void);

/* common/cmd_bmp.c */
extern bmp_image_t *gunzip_bmp(unsigned long addr, unsigned long *lenp,
			       void **alloc_addr);

/* common/cmd_usb.c: static in mainline, global in this tree */
extern char *usb_get_class_desc(unsigned char dclass);

/* common/cmd_sata.c, common/cmd_scsi.c (the latter static in mainline) */
extern block_dev_desc_t sata_dev_desc[CONFIG_SYS_SATA_MAX_DEVICE];
extern block_dev_desc_t scsi_dev_desc[CONFIG_SYS_SCSI_MAX_DEVICE];

/*
 * common/cmd_amigaboot.c (A-EON boot menu).
 *
 * amb_tile_background tiles the desktop picture over the screen; it returns 0/-1,
 * but the result is never used here, so it is declared void in this file.
 *
 *
 */
extern void amb_tile_background(void);
extern int do_amigabootmenu(cmd_tbl_t *cmdtp, int flag, int argc,
			    char * const argv[]);
extern int amb_textpos_x;		/* x of the left info column */
extern int amb_col2_opt_posx;		/* x of the right info column */
extern int amb_bgitems_x;		/* x of the menu/buttons */

extern const char version_string[];

/* Line counter of the PCI(e) list (lines at y = 50 + 16 * n, at most 8) */
static int pci_line;

/*
 * The BMP at addr, gunzipped to a fresh buffer when it is not a plain "BM" file;
 * 0 (with a message) when it is neither. The same static helper exists in
 * cmd_amigaboot.c and cmd_bootmenu.c.
 *
 *
 *
 */
static bmp_image_t *amb_check_bmp(ulong addr)
{
	bmp_image_t *bmp = (bmp_image_t *)addr;
	unsigned long len;

	if (!((bmp->header.signature[0] == 'B') &&
	      (bmp->header.signature[1] == 'M'))) {
		bmp = gunzip_bmp(addr, &len, NULL);
		if (!bmp)
			printf(" Not bmp - There is no valid bmp file at address 0x%lx\n",
			       addr);
	}
	return bmp;
}

/*
 * Draw the RTC date and time at the bottom of the left column (y = 472). The MCP79411
 * sits on I2C bus 3; stdout goes to the serial port only while the RTC is read so that
 * error messages of the driver do not land on the screen. The previous bus number is
 * formatted into the buffer and immediately overwritten (left-over code); the bus is
 * not restored.
 */
void sysinfo_show_date(void)
{
	char buf[128];
	struct rtc_time tm;
	int bus, ret;

	bus = i2c_get_bus_num();
	i2c_set_bus_num(3);
	run_command("setenv stdout serial", 0);
	ret = rtc_get(&tm);
	run_command("setenv stdout serial,vga", 0);
	if (ret)
		puts("## Get date failed\n");
	sprintf(buf, "%d", bus);
	sprintf(buf, "Date: %4d-%02d-%02d ", tm.tm_year, tm.tm_mon, tm.tm_mday);
	video_drawstring(amb_textpos_x + 5, 472, (unsigned char *)buf);
	sprintf(buf, "Time: %2d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
	video_drawstring(amb_textpos_x + 140, 472, (unsigned char *)buf);
}

/*
 * List the PCI functions of one bus in the right column, as `pci BUS` would (same
 * device/function walk as pciinfo() in cmd_pci.c). Bus 0 restarts the line counter;
 * at most 8 lines fit. Three device IDs are hidden whatever the vendor: 0x8092,
 * 0xe111, 0x8608 (on-board bridges such as a PLX PEX 8608 switch and a
 * Pericom PI7C9X111 PCIe-to-PCI bridge). Line format:
 * "BB.DD.FF VVVV DDDD <class name> SS" (subclass), cut to 46 characters.
 */
void sysinfo_pci_bus(int busnum, int short_listing)
{
	int device, function;
	unsigned char header_type;
	unsigned short vendor_id, vendor, dev_id;
	unsigned char class, subclass;
	pci_dev_t dev;
	char buf[64];

	run_command("setenv stdout serial", 0);
	if (busnum == 0)
		pci_line = 0;

	for (device = 0; device < PCI_MAX_PCI_DEVICES; device++) {
		header_type = 0;
		vendor_id = 0;
		for (function = 0; function < PCI_MAX_PCI_FUNCTIONS; function++) {
			/* not a multi-function device: skip the other functions */
			if (function && !(header_type & 0x80))
				break;

			dev = PCI_BDF(busnum, device, function);

			pci_read_config_word(dev, PCI_VENDOR_ID, &vendor_id);
			if (vendor_id == 0xffff || vendor_id == 0x0000)
				continue;

			if (!function)
				pci_read_config_byte(dev, PCI_HEADER_TYPE,
						     &header_type);

			if (short_listing && pci_line < 8) {
				pci_read_config_word(dev, PCI_VENDOR_ID, &vendor);
				pci_read_config_word(dev, PCI_DEVICE_ID, &dev_id);
				pci_read_config_byte(dev, PCI_CLASS_CODE, &class);
				pci_read_config_byte(dev, PCI_CLASS_SUB_CODE,
						     &subclass);
				if (dev_id == 0x8092 || dev_id == 0xe111 ||
				    dev_id == 0x8608)
					continue;
				sprintf(buf, "%02x.%02x.%02x %.4x %.4x %-16s %.2x",
					busnum, device, function, vendor, dev_id,
					pci_class_str(class), subclass);
				if (strlen(buf) > 46)
					buf[46] = '\0';
				video_drawstring(amb_col2_opt_posx + 15, pci_line * 16 + 50,
						 (unsigned char *)buf);
				pci_line++;
			}
		}
	}
	run_command("setenv stdout serial,vga", 0);
}

/*
 * Describe the DIMM of memory controller `dimm` (0 or 1) into buf (128 bytes):
 * "<n>Gb DDR<1|2|3> <16|32|64>-bit CL=<c>[.5] ECC <on|off>" or "Slot Empty".
 * Size from the SPD (fsl_ddr_compute, step GET_SPD only); type, bus width and ECC
 * from DDR_SDRAM_CFG, CAS latency from TIMING_CFG_1/3 of the controller in use.
 * DDR_SDRAM_CFG is read at 0xfe008110 (first controller; 0xfe008114, SDRAM_CFG_2,
 * when dimm == 1); if MEM_EN is clear there, the second controller (0xfe009000) is
 * used instead.
 */
void sysinfo_dimm(char *buf, int dimm)
{
	fsl_ddr_info_t info;
	char tmp[64];
	struct ccsr_ddr *ddr;
	u32 cfg;
	int caslat;
	unsigned long long cap;

	cfg = in_be32((u32 *)0xfe008110);
	if (dimm == 1)
		cfg = in_be32((u32 *)0xfe008114);
	if (!(cfg & SDRAM_CFG_MEM_EN)) {
		cfg = in_be32((u32 *)0xfe009110);
		ddr = (struct ccsr_ddr *)0xfe009000;
	} else {
		ddr = (struct ccsr_ddr *)0xfe008000;
	}

	/* keep the SPD driver's messages off the screen */
	run_command("setenv stdout serial", 0);
	fsl_ddr_compute(&info, STEP_GET_SPD, 1);
	run_command("setenv stdout serial,vga", 0);

	memset(buf, 0, 128);
	/* CONFIG_DIMM_SLOTS_PER_CTLR is 1: dimm n is the slot of controller n */
	cap = info.dimm_params[dimm][0].capacity;
	if (!cap) {
		sprintf(buf, "Slot Empty");
	} else {
		sprintf(buf, "%1ldGb", (ulong)(cap >> 30));
		strcat(buf, " DDR");
		switch ((cfg >> 24) & 7) {	/* SDRAM_TYPE */
		case SDRAM_TYPE_DDR1:
			strcat(buf, "1");
			break;
		case SDRAM_TYPE_DDR2:
			strcat(buf, "2");
			break;
		case SDRAM_TYPE_DDR3:
			strcat(buf, "3");
			break;
		default:
			strcat(buf, "?");
			break;
		}
		if (cfg & 0x80000)		/* DBW = 01 */
			strcat(buf, " 32-bit");
		else if (cfg & 0x100000)	/* DBW = 10 */
			strcat(buf, " 16-bit");
		else
			strcat(buf, " 64-bit");

		/*
		 * CASLAT of TIMING_CFG_1 plus EXT_CASLAT of TIMING_CFG_3, in half
		 * cycles (field value + 1)
		 */
		caslat = ((in_be32(&ddr->timing_cfg_1) >> 16) & 0xf) + 1;
		if (in_be32(&ddr->timing_cfg_3) & 0x1000)
			caslat += 16;
		sprintf(tmp, " CL=%d", caslat >> 1);
		strcat(buf, tmp);
		if (caslat & 1)
			strcat(buf, ".5");
		if (cfg & SDRAM_CFG_ECC_EN)
			strcat(buf, " ECC on");
		else
			strcat(buf, " ECC off");
	}
}

/*
 * Three lines about USB device `dev` in the USB box of the right column, slot `n`
 * (48 pixels per device, from y = 204): number/class/revision, the strings, and the
 * IDs. Each line is cut to 46 characters. Mirrors usb_display_desc() of cmd_usb.c.
 */
void sysinfo_usb_dev(struct usb_device *dev, int n)
{
	char buf[256];

	if (dev->descriptor.bDescriptorType != USB_DT_DEVICE)
		return;

	sprintf(buf, "%d: %s,  USB Revision %x.%x", dev->devnum,
		usb_get_class_desc(dev->config.if_desc[0].desc.bInterfaceClass),
		(dev->descriptor.bcdUSB >> 8) & 0xff,
		dev->descriptor.bcdUSB & 0xff);
	if (strlen(buf) > 46)
		buf[46] = '\0';
	video_drawstring(amb_col2_opt_posx + 15, n * 48 + 204, (unsigned char *)buf);

	if (strlen(dev->mf) || strlen(dev->prod) || strlen(dev->serial)) {
		sprintf(buf, "%s %s %s", dev->mf, dev->prod, dev->serial);
		if (strlen(buf) > 46)
			buf[46] = '\0';
		video_drawstring(amb_col2_opt_posx + 15, n * 48 + 220,
				 (unsigned char *)buf);
	}

	sprintf(buf, "Vendor: 0x%04x Prod 0x%04x Ver %d.%d",
		dev->descriptor.idVendor, dev->descriptor.idProduct,
		(dev->descriptor.bcdDevice >> 8) & 0xff,
		dev->descriptor.bcdDevice & 0xff);
	if (strlen(buf) > 46)
		buf[46] = '\0';
	video_drawstring(amb_col2_opt_posx + 15, n * 48 + 236, (unsigned char *)buf);
}

/* Collapse every run of white space in s into its first character, in place */
void sysinfo_squeeze_spaces(char *s)
{
	char *d = s, *p;

	while (*s) {
		*d = *s;
		d++;
		if (isspace(*s)) {
			/* leave s on the last blank of the run */
			p = s;
			while (isspace(*++p))
				s = p;
		}
		s++;
	}
	*d = '\0';
}

/*
 * Frame tiles: six small BMPs (8-pixel steps), 0x2000 bytes apart from 0x10033000, plain or gzipped:
 * 1 top-left corner, 2 right corner (also used bottom right), 3 bottom-left corner
 * (loaded but never drawn), 4 top/horizontal edge, 5 bottom edge, 6 vertical edge.
 */
#define FRAME_TILES	0x10033000
#define FRAME_TILE_SIZE	0x2000

/*
 * Draw a w x h frame at (x, y) with `title` centred in the top edge (the title is
 * drawn 8 pixels above y, over the edge). Shared with the boot menu.
 *
 *
 *
 *
 *
 *
 */
void sysinfo_draw_frame(int x, int y, int w, int h, char *title)
{
	void *dst = NULL;
	ulong len;
	bmp_image_t *bmp;
	ulong tl = FRAME_TILES, tr = FRAME_TILES, bl = FRAME_TILES;
	ulong top = FRAME_TILES, bottom = FRAME_TILES, side = FRAME_TILES;
	int i, n;

	for (n = 1; n <= 6; n++) {
		bmp = (bmp_image_t *)(FRAME_TILES + (n - 1) * FRAME_TILE_SIZE);
		if (!(bmp->header.signature[0] == 'B' &&
		      bmp->header.signature[1] == 'M')) {
			/* gunzips the first tile whatever n is */
			bmp = gunzip_bmp(FRAME_TILES, &len, &dst);
			if (!bmp) {
				printf(" Not bmp - There is no valid bmp file at the given address\n");
				return;
			}
		}
		switch (n) {
		case 1:
			tl = (ulong)bmp;
			break;
		case 2:
			tr = (ulong)bmp;
			break;
		case 3:
			bl = (ulong)bmp;
			break;
		case 4:
			top = (ulong)bmp;
			break;
		case 5:
			bottom = (ulong)bmp;
			break;
		case 6:
			side = (ulong)bmp;
			break;
		}
	}
	(void)bl;

	/* top edge with the title in the middle */
	video_display_bitmap(tl, x, y);
	n = (w - strlen(title) * 8) / 2;
	for (i = 2; i < n; i += 8)
		video_display_bitmap(top, x + i, y);
	video_drawstring(x + i, y - 8, (unsigned char *)title);
	for (i += strlen(title) * 8; i < w; i += 8)
		video_display_bitmap(top, x + i, y);
	video_display_bitmap(tr, x + w, y);

	/* sides */
	for (i = 2; i < h; i += 8) {
		video_display_bitmap(side, x, y + i);
		video_display_bitmap(side, x + w, y + i);
	}

	/* bottom edge */
	for (i = 2; i < w; i += 8)
		video_display_bitmap(bottom, x + i, y + h);
	video_display_bitmap(tr, x + w, y + h);
}

/* Logo and "back" button pictures */
#define SYSINFO_LOGO		0x10041000
#define SYSINFO_BACK		0x10029000
#define SYSINFO_BACK_PRESSED	0x10013000
#define SYSINFO_BACK_Y		570

/*
 * The system information screen. Left column: CPU, SATA, SCSI, memory, Ethernet,
 * firmware, clock; right column: PCI(e) and USB devices. The clock is redrawn until a
 * key arrives; 'b', 'B' or Return shows the pressed button for half a second, then
 * (as for a NUL key) the boot menu returns; other keys are ignored.
 */
void sysinfo_screen(cmd_tbl_t *cmdtp, int flag, int argc, char * const argv[])
{
	char line[128];
	char dimm[128];
	char type[64];
	char cpu[32];
	char core[32];
	struct usb_device *udev;
	u32 svr, pvr, ver, major, minor;
	ulong start;
	int i, n;
	char c;

	amb_tile_background();
	video_display_bitmap((ulong)amb_check_bmp(SYSINFO_LOGO),
			     (video_get_screen_columns() * 8 - 239) / 2, 10);

	/* CPU */
	sysinfo_draw_frame(amb_textpos_x, 40, 384, 64, " CPU ");
	/* gd->arch.cpu: the struct cpu_type of the SoC, whose name comes first ("P5020") */
	sprintf(cpu, "%s", (char *)gd->arch.cpu);
	svr = get_svr();
	sprintf(line, "Type: %s Rev: %d.%d Speed: %4ldMHz", cpu, SVR_MAJ(svr),
		SVR_MIN(svr), gd->bd->bi_intfreq / 1000000);
	video_drawstring(amb_textpos_x + 5, 48, (unsigned char *)line);

	pvr = get_pvr();
	ver = PVR_VER(pvr);
	major = PVR_MAJ(pvr);
	minor = PVR_MIN(pvr);
	switch (ver) {
	case PVR_VER_E500_V1:
	case PVR_VER_E500_V2:
		strcpy(core, "e500");
		break;
	case PVR_VER_E500MC:
		strcpy(core, "e500mc");
		break;
	case PVR_VER_E5500:
		strcpy(core, "e5500");
		break;
	case PVR_VER_E6500:
		strcpy(core, "e6500");
		break;
	default:
		strcpy(core, "Unknown");
		break;
	}
	sprintf(line, "Core1: %s Ver: %d.%d FSB: %3ldMHz", core, major, minor,
		gd->bd->bi_busfreq / 1000000);
	video_drawstring(amb_textpos_x + 5, 64, (unsigned char *)line);

	/* SATA and SCSI disks */
	sysinfo_draw_frame(amb_textpos_x, 120, 384, 96, " SATA Devices ");
	for (i = 0; i < CONFIG_SYS_SATA_MAX_DEVICE; i++) {
		if (sata_dev_desc[i].type == DEV_TYPE_UNKNOWN)
			continue;
		switch (sata_dev_desc[i].type & 0x1f) {
		case DEV_TYPE_HARDDISK:
			strcpy(type, "Hard Disk");
			break;
		case DEV_TYPE_CDROM:
			strcpy(type, "CD ROM");
			break;
		case DEV_TYPE_OPDISK:
			strcpy(type, "Optical Device");
			break;
		case DEV_TYPE_TAPE:
			strcpy(type, "Tape");
			break;
		default:
			sprintf(type, "# %02X #", sata_dev_desc[i].type & 0x1f);
			break;
		}
		if (!sata_dev_desc[i].lba)
			continue;
		sprintf(line, "SATA dev %d: Mod: %s Typ: %s", i,
			sata_dev_desc[i].product, type);
		sysinfo_squeeze_spaces(line);
		if (strlen(line) > 47)
			line[47] = '\0';
		video_drawstring(amb_textpos_x + 5, i * 16 + 130, (unsigned char *)line);
	}

	for (i = 0; i < CONFIG_SYS_SCSI_MAX_DEVICE; i++) {
		if (scsi_dev_desc[i].type == DEV_TYPE_UNKNOWN)
			continue;
		switch (scsi_dev_desc[i].type & 0x1f) {
		case DEV_TYPE_HARDDISK:
			strcpy(type, "Hard Disk");
			break;
		case DEV_TYPE_CDROM:
			strcpy(type, "CD ROM");
			break;
		case DEV_TYPE_OPDISK:
			strcpy(type, "Optical Device");
			break;
		case DEV_TYPE_TAPE:
			strcpy(type, "Tape");
			break;
		default:
			/* the SATA table, not the SCSI one */
			sprintf(type, "# %02X #", sata_dev_desc[i].type & 0x1f);
			break;
		}
		if (scsi_dev_desc[i].lba &&
		    scsi_dev_desc[i].type != DEV_TYPE_UNKNOWN) {
			sprintf(line, "SCSI dev %d: Mod: %s Typ: %s", i,
				scsi_dev_desc[i].product, type);
			video_drawstring(amb_textpos_x + 5, i * 16 + 162,
					 (unsigned char *)line);
		}
	}

	/* memory */
	sysinfo_draw_frame(amb_textpos_x, 230, 384, 96, " Memory ");
	sysinfo_dimm(dimm, 0);
	sprintf(line, "DIMM 0: %s", dimm);
	video_drawstring(amb_textpos_x + 5, 240, (unsigned char *)line);
	sysinfo_dimm(dimm, 1);
	sprintf(line, "DIMM 1: %s", dimm);
	video_drawstring(amb_textpos_x + 5, 272, (unsigned char *)line);

	/* Ethernet */
	sysinfo_draw_frame(amb_textpos_x, 338, 384, 80, " Ethernet ");
	sprintf(line, "MAC Address  : %s", getenv("ethaddr"));
	video_drawstring(amb_textpos_x + 5, 348, (unsigned char *)line);
	sprintf(line, "MAC Address 2: %s", getenv("eth1addr"));
	video_drawstring(amb_textpos_x + 5, 364, (unsigned char *)line);

	/*
	 * firmware: version_string of start.S cut to 29 characters, which leaves
	 * "Firmware: U-Boot 2014.04 (Oct" for this build
	 */
	sysinfo_draw_frame(amb_textpos_x, 430, 384, 64, " Miscelleneous ");
	sprintf(line, "Firmware: %s", version_string);
	line[29] = '\0';
	video_drawstring(amb_textpos_x + 5, 440, (unsigned char *)line);
	sprintf(line, "Vendor: %s", "A-EON Technology Ltd.");
	video_drawstring(amb_textpos_x + 5, 456, (unsigned char *)line);
	sysinfo_show_date();

	/* PCI(e) */
	sysinfo_draw_frame(amb_col2_opt_posx, 40, 384, 144, " PCI(e) Devices ");
	for (i = 0; i <= pci_last_busno(); i++)
		sysinfo_pci_bus(i, 1);

	/* USB: up to 7 devices, hubs left out */
	sysinfo_draw_frame(amb_col2_opt_posx, 198, 384, 360, " USB Devices ");
	for (i = 0, n = 0; n < 7; i++) {
		udev = usb_get_dev_index(i);
		if (!udev)
			break;
		if (udev->descriptor.bDeviceClass != USB_CLASS_HUB) {
			sysinfo_usb_dev(udev, n);
			n++;
		}
	}

	video_display_bitmap((ulong)amb_check_bmp(SYSINFO_BACK), amb_bgitems_x,
			     SYSINFO_BACK_Y);
	/* redraw the clock until a key arrives */
	while (!tstc()) {
		sysinfo_show_date();
		udelay(1);
	}
	while ((c = getc()) != 0) {
		if (c == 'b' || c == 'B' || c == '\r') {
			get_timer(0);
			start = get_timer(0);
			video_display_bitmap(SYSINFO_BACK_PRESSED, amb_bgitems_x,
					     SYSINFO_BACK_Y);
			while (get_timer(start) < 500)
				udelay(1);
			break;
		}
	}
	do_amigabootmenu(cmdtp, flag, argc, argv);
}

int do_sysinfo(cmd_tbl_t *cmdtp, int flag, int argc, char * const argv[])
{
	sysinfo_screen(cmdtp, flag, argc, argv);
	return 0;
}

U_BOOT_CMD(
	sysinfo, 2, 1, do_sysinfo,
	"AmigaONE System Information",
	"    - show AmigaONE System Information"
);
