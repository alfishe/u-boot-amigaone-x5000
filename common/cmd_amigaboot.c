/*
 * AmigaOne boot menu (amigabootmenu); boota and bootmorphos are in cmd_boota.c.
 *
 * A-EON added this code to the AmigaOne X5000 U-Boot.
 *
 *
 *
 *
 *
 *
 *
 *
 *
 * The menu is the mainline bootmenu (common/cmd_bootmenu.c, Pali Rohár) drawn with BMP
 * pictures on the cfb console instead of ANSI text: the same entry/menu structures, the
 * same create/destroy code, the same escape-sequence decoder, plus letter shortcuts, a
 * start-up animation and a remembered default entry. The entries are not read from
 * bootmenu_N variables but come from a fixed table (amb_get_option).
 *
 * SPDX-License-Identifier:	GPL-2.0+
 */

#include <common.h>
#include <command.h>
#include <malloc.h>
#include <menu.h>
#include <mmc.h>
#include <bmp_layout.h>
#include <usb.h>
#include <sata.h>
#include <scsi.h>
#include <linux/string.h>
#include <elf.h>

DECLARE_GLOBAL_DATA_PTR;

/* common/cmd_bmp.c (CONFIG_VIDEO_BMP_GZIP) */
extern bmp_image_t *gunzip_bmp(unsigned long addr, unsigned long *lenp,
			       void **alloc_addr);
/* drivers/video/cfb_console.c */
extern int video_display_bitmap(ulong bmp_image, int x, int y);
extern int video_get_screen_rows(void);
extern int video_get_screen_columns(void);
/*
 * drivers/video/cfb_console.c (A-EON): 1 while a VGA card drives the console;
 * drv_video_init clears it ("No VGA - Required for AmigaBoot").
 */
extern int emu_pci_vga_good;
/* common/cmd_startos.c: window frame of corner/edge tiles with a title */
extern void sysinfo_draw_frame(int x, int y, int w, int h, char *title);

/* maximum menu entries (as in cmd_bootmenu.c) */
#define MAX_COUNT	99

/* Picture bank loaded from the SD card (byte 0xA0000 -> RAM 0x10005000) */
#define AMB_BMP_TILE		0x10005000	/* background tile, 21x19 */
#define AMB_BMP_ITEM		0x10011000	/* item i normal: AMB_BMP_ITEM - i * 0x2000 */
#define AMB_BMP_ITEM_HI		0x10027000	/* item i highlighted: same stride */
#define AMB_BMP_TITLE		0x1003F000	/* "AmigaONE Early Startup Control" */
#define AMB_BMP_STEP		0x2000
#define AMB_ANIM_BASE		0x20000000	/* animation frame n at + n MiB */
#define AMB_ANIM_FRAMES		36
#define AMB_ITEM_DY		30		/* vertical distance of the menu items */

/*
 * Where the boot SD card keeps the pictures (512-byte blocks), and the command its
 * environment uses to load them: the menu bank and 64 MiB of the animation area, of
 * which the frames take AMB_ANIM_FRAMES MiB.
 */
#define AMB_CARD_BANK_BLK	0x500		/* card byte 0xA0000 */
#define AMB_CARD_BANK_BLKS	0x200		/* 256 KiB */
#define AMB_CARD_ANIM_BLK	0x10000		/* card byte 32 MiB: frame 0 */
#define AMB_FRAME_BLKS		0x800		/* 1 MiB per frame */
#define AMB_CARD_LOADBMPS	"mmc read 0x10005000 0x500 0x200; " \
				"mmc read 0x20000000 0x10000 0x20000"

/* amigabootmenu_animate (default 1): play the boot animation */
static int amb_animate(void)
{
	return getenv_ulong("amigabootmenu_animate", 10, 1) != 0;
}

struct bootmenu_entry {
	unsigned short int num;		/* unique number 0 .. MAX_COUNT */
	char key[3];			/* key identifier of number */
	char *title;			/* title of entry */
	char *command;			/* hush command of entry */
	struct bootmenu_data *menu;	/* this bootmenu */
	struct bootmenu_entry *next;	/* next menu entry (num+1) */
};

struct bootmenu_data {
	int delay;			/* delay for autoboot */
	int active;			/* active menu entry */
	int count;			/* total count of menu entries */
	struct bootmenu_entry *first;	/* first menu entry */
};

enum bootmenu_key {
	KEY_NONE = 0,
	KEY_UP,
	KEY_DOWN,
	KEY_SELECT,
};

/*
 * Layout of the menu screens, shared with cmd_bootoptions.c (boot options) and
 * cmd_startos.c (sysinfo). The initial values are the 800x600 ones; the menu
 * recomputes them from the console size.
 *
 *
 *
 *
 *
 */
int amb_bgitems_x = 400;		/* x of the menu items */
int amb_bg_opt_y = 190;		/* y of menu item 0 */
int amb_winui_x = 300;		/* x of the menu frame */
int amb_innerbox_yorg = 240;		/* y of the menu frame */
int amb_col2_opt_posx = 405;		/* x of the right info column */
int amb_textpos_x = 5;		/* x of the left info column */

/* set once the start-up animation has run (first amigabootmenu call) */
int amb_gfx_open = 0;

/*
 * As bootmenu_destroy in cmd_bootmenu.c: free all entries and the menu data.
 *
 *
 *
 */
static void amb_menu_destroy(struct bootmenu_data *menu)
{
	struct bootmenu_entry *iter = menu->first;
	struct bootmenu_entry *next;

	while (iter) {
		next = iter->next;
		free(iter->title);
		free(iter->command);
		free(iter);
		iter = next;
	}
	free(menu);
}

/*
 * The BMP at addr, gunzipped to a fresh buffer when it is not a plain "BM" file;
 * 0 (with a message) when it is neither. cmd_bootoptions.c and cmd_startos.c hold
 * static copies of this function.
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

/* menu callback: draw entry data as a button, highlighted when it is the active one */
static int amb_print_entry(void *data)
{
	struct bootmenu_entry *entry = data;
	int active = entry->menu->active;
	bmp_image_t *bmp;
	ulong addr;

	if (active == entry->num)
		addr = AMB_BMP_ITEM_HI - active * AMB_BMP_STEP;
	else
		addr = AMB_BMP_ITEM - entry->num * AMB_BMP_STEP;

	bmp = amb_check_bmp(addr);
	if (!bmp)
		return -1;
	video_display_bitmap((ulong)bmp, amb_bgitems_x, amb_bg_opt_y + entry->num * AMB_ITEM_DY);
	return 0;
}

/*
 * Menu entry n as "title = command" (the role of bootmenu_getoption). Entry 0
 * also sets stdout for boota from amigaboot_quiet; asking for an entry past the
 * last one restores the screen console.
 */
char *amb_get_option(unsigned short int n)
{
	char *quiet;

	if (n > MAX_COUNT)
		return NULL;

	switch (n) {
	case 0:
		quiet = getenv("amigaboot_quiet");
		if (!quiet)
			run_command("setenv stdout serial", 0);
		else if (!strcmp(quiet, "Y") || !strcmp(quiet, "y"))
			run_command("setenv stdout serial", 0);
		else if (!strcmp(quiet, "N") || !strcmp(quiet, "n"))
			run_command("setenv stdout serial,vga", 0);
		return "Start AmigaOS = boota";
	case 1:
		return "Start MorphOS = setenv stdout serial,vga;bootmorphos";
	case 2:
		return "Start Linux = startlinux";
	case 3:
		return "Boot Options... = bootopt";
	case 4:
		return "System Info... = sysinfo";
	default:
		run_command("setenv stdout serial,vga", 0);
		return NULL;
	}
}

/* fill the screen with the background tile (a 1440x900 area in 18-pixel steps) */
int amb_tile_background(void)
{
	bmp_image_t *bmp = amb_check_bmp(AMB_BMP_TILE);
	int x, y;

	if (!bmp)
		return -1;

	for (x = 0; x < 1440; x += 18)
		for (y = 0; y < 900; y += 18)
			video_display_bitmap((ulong)bmp, x, y);
	return 0;
}

static struct bootmenu_data *bootmenu_create(int delay)
{
	unsigned short int i = 0;
	const char *option;
	struct bootmenu_data *menu;
	struct bootmenu_entry *iter = NULL;

	int len;
	char *sep;
	struct bootmenu_entry *entry;

	menu = malloc(sizeof(struct bootmenu_data));
	if (!menu)
		return NULL;

	menu->delay = delay;
	menu->active = 0;
	menu->first = NULL;

	while ((option = amb_get_option(i))) {
		sep = strchr(option, '=');
		if (!sep) {
			printf("Invalid amigabootmenu entry: %s\n", option);
			break;
		}

		entry = malloc(sizeof(struct bootmenu_entry));
		if (!entry)
			goto cleanup;

		len = sep-option;
		entry->title = malloc(len + 1);
		if (!entry->title) {
			free(entry);
			goto cleanup;
		}
		memcpy(entry->title, option, len);
		entry->title[len] = 0;

		len = strlen(sep + 1);
		entry->command = malloc(len + 1);
		if (!entry->command) {
			free(entry->title);
			free(entry);
			goto cleanup;
		}
		memcpy(entry->command, sep + 1, len);
		entry->command[len] = 0;

		sprintf(entry->key, "%d", i);

		entry->num = i;
		entry->menu = menu;
		entry->next = NULL;

		if (!iter)
			menu->first = entry;
		else
			iter->next = entry;

		iter = entry;
		++i;

		if (i == MAX_COUNT - 1)
			break;
	}

	/* Add U-Boot console entry at the end */
	if (i <= MAX_COUNT - 1) {
		entry = malloc(sizeof(struct bootmenu_entry));
		if (!entry)
			goto cleanup;

		entry->title = strdup("U-Boot Command Line");
		if (!entry->title) {
			free(entry);
			goto cleanup;
		}

		entry->command = strdup("");
		if (!entry->command) {
			free(entry->title);
			free(entry);
			goto cleanup;
		}

		sprintf(entry->key, "%d", i);

		entry->num = i;
		entry->menu = menu;
		entry->next = NULL;

		if (!iter)
			menu->first = entry;
		else
			iter->next = entry;

		iter = entry;
		++i;
	}

	menu->count = i;
	return menu;

cleanup:
	amb_menu_destroy(menu);
	return NULL;
}

/*
 * Key decoder and menu callback, defined below.
 *
 *
 *
 *
 */
static noinline void amb_menu_key(int *active, enum bootmenu_key *key, int *esc);
static char *amb_choice_entry(void *data);

/*
 * Shows the boot menu; the first call also plays the boot animation: the 36 frames at
 * AMB_ANIM_BASE (1 MiB apart), one every 20 ms, until a key is pressed (menu with a
 * 10 s timeout), the timeout or cycle count expires (default entry) or a frame is not a
 * valid BMP (return).
 *
 * Without a pending key and with delay 0 the default entry
 * (amigabootmenu_default) runs without a menu; otherwise the menu is shown and an
 * OS entry chosen from it is saved as the new default.
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 */
static void amigabootmenu_show(int delay)
{
	void *choice;
	char *title = NULL;
	char *command = NULL;
	struct menu *menu;
	struct bootmenu_data *bootmenu;
	struct bootmenu_entry *iter;
	char *option, *sep;
	ulong start;
	bmp_image_t *bmp;
	ulong animate, cycles;
	ulong deadline;
	int cols, rows, x, pressed = 0;
	int def = 0;
	int frame;

	if (emu_pci_vga_good != 1)
		return;

	choice = NULL;
	start = get_timer(0);
	cols = video_get_screen_columns();
	rows = video_get_screen_rows();

	if (!amb_gfx_open) {
		/* first call: frame 0 of the animation, devices, then the animation */
		bmp = amb_check_bmp(AMB_ANIM_BASE);
		if (!bmp)
			return;
		x = (cols - 100) * 4;
		amb_textpos_x = x + 5;
		amb_col2_opt_posx = cols * 4 + 5;
		if (cols == 128 || cols == 100)
			video_display_bitmap((ulong)bmp, 0, 0);
		else
			video_display_bitmap((ulong)bmp, x, (rows * 15 - 600) / 2);

		usb_init();
		drv_usb_kbd_init();
		sata_initialize();
		scsi_init();

		def = getenv_ulong("amigabootmenu_default", 10, 0);
		deadline = getenv_ulong("amigabootmenu_timeout", 10, 0);
		animate = amb_animate();
		cycles = getenv_ulong("amigabootmenu_animcycles", 10, 10);
		/*
		 * End of the animation: a timeout in seconds wins over a cycle
		 * count; with neither, one cycle when animating, else 1 s.
		 */
		if (!animate)
			cycles = 0;
		if (!(cycles | deadline)) {
			deadline = 1;
			if (animate) {
				deadline = 0;
				cycles = 1;
			}
		}
		if (deadline) {
			deadline = get_timer(0) + deadline * 1000;
			cycles = 0;
		}

		/* boot animation */
		frame = 0;
		goto anim_cond;
anim_key:				/* key pressed: menu with a 10 s timeout */
		getc();
		delay = 10;
		pressed = 1;
		goto anim_done;
anim_body:
		if (animate) {
			bmp = amb_check_bmp(AMB_ANIM_BASE + (frame << 20));
			if (!bmp)
				return;
			if (cols == 128 || cols == 100)
				video_display_bitmap((ulong)bmp, 0, 0);
			else
				video_display_bitmap((ulong)bmp, x,
						     (rows * 15 - 600) / 2);
			if (++frame == AMB_ANIM_FRAMES) {
				if (cycles && !--cycles)
					goto anim_timeout;
				frame = 0;
			}
		}
		if (deadline && get_timer(0) >= deadline)
			goto anim_timeout;
		while (get_timer(start) < 20)
			udelay(1);
		start = get_timer(0);
anim_cond:
		if (!tstc())
			goto anim_body;
		goto anim_key;
anim_timeout:				/* no key: boot the default entry */
		pressed = 0;
		delay = 0;
anim_done:
		amb_gfx_open = 1;
	}

	/* a key pressed now still opens the menu */
	if (!pressed && tstc()) {
		getc();
		delay = 10;
		pressed = 1;
	}
	goto check_delay;

default_entry:
	/* delay 0: no menu, just run the default entry */
	{
		option = amb_get_option(def);
		if (!option) {
			printf("amigabootmenu option %u was not found\n", def);
			return;
		}
		sep = strchr(option, '=');
		if (!sep) {
			printf("amigabootmenu option %u is invalid\n", def);
			return;
		}
		amb_tile_background();
		run_command(sep + 1, 0);
		return;
	}

show_menu:
	bootmenu = bootmenu_create(delay);
	if (!bootmenu)
		return;

	menu = menu_create(NULL, bootmenu->delay, 1,
			   amb_print_entry,
			   amb_choice_entry, bootmenu);
	if (!menu) {
		amb_menu_destroy(bootmenu);
		return;
	}

	for (iter = bootmenu->first; iter; iter = iter->next) {
		if (!menu_item_add(menu, iter->key, iter))
			goto cleanup;
	}

	/* Default menu entry is always first */
	menu_default_set(menu, "0");

	amb_tile_background();
	amb_bg_opt_y = (rows * 15 - 170) / 2;
	amb_winui_x = cols * 4 - 125;
	amb_innerbox_yorg = (rows * 15 - 192) / 2;
	amb_bgitems_x = cols * 4 - 97;
	video_display_bitmap(AMB_BMP_TITLE, amb_winui_x, 5);
	sysinfo_draw_frame(amb_winui_x, amb_innerbox_yorg, 250, 192, "");

	if (menu_get_choice(menu, &choice)) {
		int os;

		iter = choice;
		title = strdup(iter->title);
		command = strdup(iter->command);

		/* remember the OS entries as the new default */
		os = -1;
		if (!strcmp(iter->title, "Start AmigaOS "))
			os = 0;
		else if (!strcmp(iter->title, "Start MorphOS "))
			os = 1;
		else if (!strcmp(iter->title, "Start Linux "))
			os = 2;
		if (os >= 0 && os != def) {
			setenv_ulong("amigabootmenu_default", os);
			saveenv();
		}
	}

cleanup:
	menu_destroy(menu);
	amb_menu_destroy(bootmenu);
	amb_tile_background();

	if (title && command) {
		free(title);
		run_command(command, 0);
		free(command);
	}
	return;

check_delay:
	if (pressed)
		goto show_menu;
	if (likely(delay == 0))
		goto default_entry;
	goto show_menu;
}

/*
 * animload: load the menu pictures from the boot SD card (the current MMC device).
 * The animation frames are read only when the animation is on; otherwise frame 0
 * alone, which preboot ("bmp d") and the first menu call show.
 */
static int do_animload(cmd_tbl_t *cmdtp, int flag, int argc, char * const argv[])
{
	char cmd[64];
	ulong frames = amb_animate() ? AMB_ANIM_FRAMES : 1;

	sprintf(cmd, "mmc read 0x%x 0x%x 0x%x", AMB_BMP_TILE, AMB_CARD_BANK_BLK,
		AMB_CARD_BANK_BLKS);
	if (run_command(cmd, 0))
		return CMD_RET_FAILURE;
	sprintf(cmd, "mmc read 0x%x 0x%x 0x%lx", AMB_ANIM_BASE, AMB_CARD_ANIM_BLK,
		frames * AMB_FRAME_BLKS);
	return run_command(cmd, 0) ? CMD_RET_FAILURE : CMD_RET_SUCCESS;
}

/*
 * Called by main_loop before preboot. A card environment whose loadbmps is the
 * stock command gets animload instead (in RAM only; saveenv keeps it), so that
 * amigabootmenu_animate alone decides whether the frames are read.
 */
void amb_preboot_env(void)
{
	char *p = getenv("loadbmps");

	if (p && !strcmp(p, AMB_CARD_LOADBMPS))
		setenv("loadbmps", "animload");
}

int do_amigabootmenu(cmd_tbl_t *cmdtp, int flag, int argc, char * const argv[])
{
	char *delay_str = NULL;
	int delay = 10;

#if defined(CONFIG_BOOTDELAY) && (CONFIG_BOOTDELAY >= 0)
	delay = CONFIG_BOOTDELAY;
#endif

	if (argc >= 2)
		delay_str = argv[1];

	if (!delay_str)
		delay_str = getenv("amigabootmenu_delay");

	if (delay_str)
		delay = (int)simple_strtol(delay_str, NULL, 10);

	amigabootmenu_show(delay);
	return 0;
}

/*
 * Key decoder (bootmenu_loop of cmd_bootmenu.c) plus letter shortcuts. A selected
 * entry blinks: the old one is redrawn normal, the new one highlighted for 500 ms,
 * then normal for 500 ms, then the background is tiled over the menu.
 */
static noinline void amb_menu_key(int *active, enum bootmenu_key *key, int *esc)
{
	int c, old;
	ulong start;

	while (!tstc())
		mdelay(10);

	c = getc();

	switch (*esc) {
	case 0:
		/* First char of ANSI escape sequence '\e' */
		if (c == '\e') {
			*esc = 1;
			*key = KEY_NONE;
		}
		break;
	case 1:
		/* Second char of ANSI '[' */
		if (c == '[') {
			*esc = 2;
			*key = KEY_NONE;
		} else {
			*esc = 0;
		}
		break;
	case 2:
	case 3:
		/* Third char of ANSI (number '1') - optional */
		if (*esc == 2 && c == '1') {
			*esc = 3;
			*key = KEY_NONE;
			break;
		}

		*esc = 0;

		/* ANSI 'A' - key up was pressed */
		if (c == 'A')
			*key = KEY_UP;
		/* ANSI 'B' - key down was pressed */
		else if (c == 'B')
			*key = KEY_DOWN;
		/* other key was pressed */
		else
			*key = KEY_NONE;

		break;
	}

	/* letter shortcuts select an entry directly */
	old = *active;
	switch (c) {
	case 'a':
		*active = 0;
		*key = KEY_SELECT;
		break;
	case 'b':
		*active = 3;
		*key = KEY_SELECT;
		break;
	case 'c':
		*active = 1;
		*key = KEY_SELECT;
		break;
	case 'l':
		*active = 2;
		*key = KEY_SELECT;
		break;
	case 'm':
		*active = 5;
		*key = KEY_SELECT;
		break;
	case 's':
		*active = 4;
		*key = KEY_SELECT;
		break;
	}

	if (*key == KEY_SELECT) {
		void *alloc = NULL;
		unsigned long len;
		bmp_image_t *bmp;

		start = get_timer(0);
		bmp = amb_check_bmp(AMB_BMP_ITEM - old * AMB_BMP_STEP);
		if (!bmp)
			return;
		video_display_bitmap((ulong)bmp, amb_bgitems_x, amb_bg_opt_y + old * AMB_ITEM_DY);

		bmp = (bmp_image_t *)(AMB_BMP_ITEM_HI - *active * AMB_BMP_STEP);
		if (!((bmp->header.signature[0] == 'B') &&
		      (bmp->header.signature[1] == 'M'))) {
			bmp = gunzip_bmp(AMB_BMP_ITEM_HI, &len, &alloc);
			if (!bmp) {
				printf(" Not bmp - There is no valid bmp file at the given address\n");
				return;
			}
		}
		video_display_bitmap((ulong)bmp, amb_bgitems_x,
				     amb_bg_opt_y + *active * AMB_ITEM_DY);
		while (get_timer(start) < 500)
			udelay(1);

		start = get_timer(0);
		bmp = amb_check_bmp(AMB_BMP_ITEM - *active * AMB_BMP_STEP);
		if (!bmp)
			return;
		video_display_bitmap((ulong)bmp, amb_bgitems_x,
				     amb_bg_opt_y + *active * AMB_ITEM_DY);
		while (get_timer(start) < 500)
			udelay(1);

		if (amb_tile_background() < 0)
			return;
	}

	/* enter key was pressed */
	if (c == '\r')
		*key = KEY_SELECT;
	/* Ctrl-N, n, N: down */
	else if (c == 0x0e || c == 'n' || c == 'N')
		*key = KEY_DOWN;
	/* Ctrl-P, p, P: up */
	else if (c == 0x10 || c == 'p' || c == 'P')
		*key = KEY_UP;
}

/* menu callback: wait for keys until one moves the cursor or selects an entry */
static char *amb_choice_entry(void *data)
{
	struct bootmenu_data *menu = data;
	struct bootmenu_entry *iter;
	enum bootmenu_key key = KEY_NONE;
	int esc = 0;
	int i;

	while (1) {
		amb_menu_key(&menu->active, &key, &esc);

		switch (key) {
		case KEY_UP:
			if (menu->active > 0)
				--menu->active;
			/* no menu key selected, regenerate menu */
			return NULL;
		case KEY_DOWN:
			if (menu->active < menu->count - 1)
				++menu->active;
			/* no menu key selected, regenerate menu */
			return NULL;
		case KEY_SELECT:
			iter = menu->first;
			for (i = 0; i < menu->active; ++i)
				iter = iter->next;
			return iter->key;
		default:
			break;
		}
	}

	/* never happens */
	return NULL;
}

U_BOOT_CMD(
	animload, 1, 0, do_animload,
	"load the boot menu pictures from the SD card",
	"\n"
	"    - menu pictures, and the animation frames if amigabootmenu_animate\n"
	"      is not 0 (otherwise frame 0 only)"
);

U_BOOT_CMD(
	amigabootmenu, 2, 1, do_amigabootmenu,
	"AmigaONE Boot Menu",
	"[delay]\n"
	"    - show Graphical AmigaONE boot menu with autoboot delay"
);
