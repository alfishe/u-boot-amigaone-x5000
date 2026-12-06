/*
 * AmigaOne boot options menu (command bootoptions).
 *
 * A-EON added this code to the AmigaOne X5000 U-Boot.
 *
 *
 *
 *
 * The menu is the mainline bootmenu (common/cmd_bootmenu.c, Pali Rohár) with fixed
 * entries, drawn with BMP pictures like amigabootmenu (common/cmd_amigaboot.c), with
 * letter shortcuts.
 *
 *
 *
 *
 *
 * SPDX-License-Identifier:	GPL-2.0+
 */

#include <common.h>
#include <command.h>
#include <menu.h>
#include <malloc.h>
#include <bmp_layout.h>
#include <linux/string.h>

/* common/cmd_bmp.c (CONFIG_VIDEO_BMP_GZIP) */
extern bmp_image_t *gunzip_bmp(unsigned long addr, unsigned long *lenp,
			       void **alloc_addr);
/* drivers/video/cfb_console.c */
extern int video_display_bitmap(ulong bmp_image, int x, int y);
extern int video_get_screen_columns(void);
/* common/cmd_amigaboot.c (A-EON): menu layout and background */
extern int amb_bgitems_x;		/* x of the menu items */
extern int amb_bg_opt_y;		/* y of menu item 0 */
extern int amb_winui_x;		/* x of the menu frame */
extern int amb_innerbox_yorg;		/* y of the menu frame */
extern int amb_tile_background(void);
/* common/cmd_startos.c (A-EON): window frame */
extern void sysinfo_draw_frame(int x, int y, int w, int h, char *title);

/* maximum menu entries (as in cmd_bootmenu.c) */
#define MAX_COUNT	99

/*
 * Boot options pictures, from the bank the PBL copies to RAM 0x10005000.
 * Entries 0..3 have their pictures upwards from
 * BOPT_BMP_ITEM / BOPT_BMP_ITEM_HI; entry 4 ("Back") has its own pair below them.
 */
#define BOPT_BMP_ITEM		0x10015000	/* entry n (0..3) normal: + n * 0x2000 */
#define BOPT_BMP_BACK		0x10013000	/* entry 4 normal */
#define BOPT_BMP_ITEM_HI	0x1002B000	/* entry n (0..3) highlighted: + n * 0x2000 */
#define BOPT_BMP_BACK_HI	0x10029000	/* entry 4 highlighted */
#define BOPT_BMP_TITLE		0x10043000	/* title picture, 239 pixels wide */
#define BOPT_BMP_STEP		0x2000
#define BOPT_BACK		4		/* number of the "Back" entry */
#define BOPT_ITEM_DY		30		/* vertical distance of the items */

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
 * A static copy of cmd_amigaboot.c's amb_check_bmp: return the BMP at addr,
 * gunzipping it if needed, or NULL with a message.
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

/* bootmenu_destroy for the boot options menu */
static void bootoptions_destroy(struct bootmenu_data *menu)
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

/* menu callback: entry as a picture, highlighted when active */
static int bootoptions_print_entry(void *data)
{
	struct bootmenu_entry *entry = data;
	bmp_image_t *bmp;
	ulong addr;
	unsigned short num = entry->num;
	int active = entry->menu->active;
	int reverse = (active == num);

	if (num == BOPT_BACK) {
		if (reverse)
			addr = BOPT_BMP_BACK_HI;
		else
			addr = BOPT_BMP_BACK;
	} else {
		if (reverse)
			addr = BOPT_BMP_ITEM_HI + active * BOPT_BMP_STEP;
		else
			addr = BOPT_BMP_ITEM + num * BOPT_BMP_STEP;
	}

	bmp = amb_check_bmp(addr);
	if (!bmp)
		return -1;
	video_display_bitmap((ulong)bmp, amb_bgitems_x,
			     amb_bg_opt_y + entry->num * BOPT_ITEM_DY);
	return 0;
}

/*
 * Key decoder: bootmenu_loop plus letter shortcuts, as amb_menu_key of
 * cmd_amigaboot.c. A selected entry blinks: the old one is redrawn normal, the new
 * one highlighted for 500 ms, then "normal" for 500 ms, then the background is tiled
 * over the menu.
 *
 *
 *
 *
 *
 *
 *
 */
static noinline void bootoptions_loop(int *active, enum bootmenu_key *key, int *esc)
{
	int c, old;
	ulong start, addr, hi;
	bmp_image_t *bmp;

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
	case 'h':
		*active = 0;
		*key = KEY_SELECT;
		break;
	case 'b':
		*active = 4;
		*key = KEY_SELECT;
		break;
	case 'o':
		*active = 1;
		*key = KEY_SELECT;
		break;
	case 'e':
		*active = 2;
		*key = KEY_SELECT;
		break;
	case 'm':
		*active = 3;
		*key = KEY_SELECT;
		break;
	}

	if (*key == KEY_SELECT) {
		start = get_timer(0);
		if (old == BOPT_BACK)
			addr = BOPT_BMP_BACK;
		else
			addr = BOPT_BMP_ITEM + old * BOPT_BMP_STEP;
		bmp = amb_check_bmp(addr);
		if (!bmp)
			return;
		video_display_bitmap((ulong)bmp, amb_bgitems_x, amb_bg_opt_y + old * BOPT_ITEM_DY);

		if (*active == BOPT_BACK)
			hi = BOPT_BMP_BACK_HI;
		else
			hi = BOPT_BMP_ITEM_HI + *active * BOPT_BMP_STEP;
		bmp = amb_check_bmp(hi);
		if (!bmp)
			return;
		video_display_bitmap((ulong)bmp, amb_bgitems_x,
				     amb_bg_opt_y + *active * BOPT_ITEM_DY);
		while (get_timer(start) < 500)
			udelay(1);

		/*
		 * A-EON bug: the "normal" picture of entries 0..3 is taken
		 * from the highlighted address plus the offset once more, i.e.
		 * BOPT_BMP_ITEM_HI + 2 * n * 0x2000, not BOPT_BMP_ITEM + n * 0x2000.
		 */
		if (*active == BOPT_BACK)
			addr = BOPT_BMP_BACK;
		else
			addr = hi + *active * BOPT_BMP_STEP;
		bmp = amb_check_bmp(addr);
		if (!bmp)
			return;
		video_display_bitmap((ulong)bmp, amb_bgitems_x,
				     amb_bg_opt_y + *active * BOPT_ITEM_DY);

		start = get_timer(0);
		while (get_timer(start) < 500)
			udelay(1);

		amb_tile_background();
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

/* menu callback: wait for keys until one moves the cursor or selects */
static char *bootoptions_choice_entry(void *data)
{
	struct bootmenu_data *menu = data;
	struct bootmenu_entry *iter;
	enum bootmenu_key key = KEY_NONE;
	int esc = 0;
	int i;

	while (1) {
		bootoptions_loop(&menu->active, &key, &esc);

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

/* entry n as "title = command" */
static char *bootoptions_getoption(unsigned short int n)
{
	if (n > MAX_COUNT)
		return NULL;

	switch (n) {
	case 0:
		return "Boot from Hard Disk = run harddiskboot";
	case 1:
		return "Boot from Optical = run opticalboot";
	case 2:
		return "Boot from Ethernet = run ethernetboot";
	case 3:
		return "Boot from Mass Storage = run massboot";
	case 4:
		return "Back to Main Boot Menu = ami";
	default:
		return NULL;
	}
}

/* bootmenu_create without the "U-Boot console" entry */
static struct bootmenu_data *bootoptions_create(int delay)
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

	while ((option = bootoptions_getoption(i))) {
		sep = strchr(option, '=');
		if (!sep) {
			printf("Invalid bootoptionsmenu entry: %s\n", option);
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

	menu->count = i;
	return menu;

cleanup:
	bootoptions_destroy(menu);
	return NULL;
}

/* bootmenu_show for the boot options */
static void bootoptions_show(int delay)
{
	void *choice = NULL;
	char *title = NULL;
	char *command = NULL;
	struct menu *menu;
	struct bootmenu_data *bootmenu;
	struct bootmenu_entry *iter;
	bmp_image_t *bmp;

	bootmenu = bootoptions_create(delay);
	if (!bootmenu)
		return;

	menu = menu_create(NULL, bootmenu->delay, 1,
			   bootoptions_print_entry,
			   bootoptions_choice_entry, bootmenu);
	if (!menu) {
		bootoptions_destroy(bootmenu);
		return;
	}

	for (iter = bootmenu->first; iter; iter = iter->next) {
		if (!menu_item_add(menu, iter->key, iter))
			goto cleanup;
	}

	/* Default menu entry is always first */
	menu_default_set(menu, "0");

	/* background, centred title picture, frame */
	amb_tile_background();
	bmp = amb_check_bmp(BOPT_BMP_TITLE);
	video_display_bitmap((ulong)bmp, (video_get_screen_columns() * 8 - 239) / 2, 10);
	sysinfo_draw_frame(amb_winui_x, amb_innerbox_yorg, 248, 160, "");

	if (menu_get_choice(menu, &choice)) {
		iter = choice;
		title = strdup(iter->title);
		command = strdup(iter->command);
	}

cleanup:
	menu_destroy(menu);
	bootoptions_destroy(bootmenu);

	if (title && command) {
		free(title);
		run_command(command, 0);
		free(command);
	}
}

int do_bootoptions(cmd_tbl_t *cmdtp, int flag, int argc, char *const argv[])
{
	bootoptions_show(10);
	return 0;
}

U_BOOT_CMD(
	bootoptions, 2, 1, do_bootoptions,
	"AmigaONE Boot Options",
	"    - show AmigaONE Boot Options"
);
