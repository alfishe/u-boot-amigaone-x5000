/*
 * AmigaOne startamigaclassic command.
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

/* startamigaclassic: banner, key, back to the menu (nothing is started) */
int do_startamigaclassic(cmd_tbl_t *cmdtp, int flag, int argc, char * const argv[])
{
	amb_tile_background();
	video_drawstring(START_MSG_X, START_MSG_Y,
			 (unsigned char *)"<<<<<< Amiga Classic running >>>>>>");
	getc();
	do_amigabootmenu(cmdtp, flag, argc, argv);
	return 0;
}

U_BOOT_CMD(
	startamigaclassic, 2, 1, do_startamigaclassic,
	"AmigaONE Start Amiga Classic",
	"    - start Amiga Classic"
);
