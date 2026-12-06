/*
 * AmigaOne startlinux command.
 *
 * A-EON added this command to the AmigaOne X5000 U-Boot. Each start command is
 * its own object (cmd_startlinux.c, cmd_startamigaos.c, cmd_startamigaclassic.c);
 * the system information screen is in cmd_startos.c.
 *
 *
 *
 *
 * SPDX-License-Identifier:	GPL-2.0+
 */

#include <common.h>
#include <command.h>

/* common/cmd_amigaboot.c; declared void as in cmd_startos.c */
extern void amb_tile_background(void);
extern int do_amigabootmenu(cmd_tbl_t *cmdtp, int flag, int argc,
			    char * const argv[]);
/* drivers/video/cfb_console.c: global in this tree */
extern void video_drawstring(int xx, int yy, unsigned char *s);

/* Screen message position */
#define START_MSG_X	160
#define START_MSG_Y	20

/*
 * startlinux: tile the desktop, print the banner, run the commands in $linuxboot
 * (run_command(NULL) if it is unset). If they return, wait for a key and go back to
 * the boot menu.
 */
int do_startlinux(cmd_tbl_t *cmdtp, int flag, int argc, char * const argv[])
{
	amb_tile_background();
	video_drawstring(START_MSG_X, START_MSG_Y,
			 (unsigned char *)"<<<<<< Linux running >>>>>>");
	run_command(getenv("linuxboot"), 0);
	getc();
	do_amigabootmenu(cmdtp, flag, argc, argv);
	return 0;
}

U_BOOT_CMD(
	startlinux, 2, 1, do_startlinux,
	"AmigaONE Start Linux",
	"    - start Linux"
);
