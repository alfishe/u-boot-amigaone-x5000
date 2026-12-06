/*
 * A-EON: ISO9660 filesystem for the generic fs layer (fs/iso9660/iso9660.c).
 *
 *
 * SPDX-License-Identifier:	GPL-2.0+
 */
#ifndef _ISO9660_H_
#define _ISO9660_H_

#include <part.h>

int iso9660_set_blk_dev(block_dev_desc_t *dev_desc, disk_partition_t *info);
int iso9660_ls(const char *dirname);
int iso9660_exists(const char *filename);
int iso9660_read_file(const char *filename, void *buf, int offset, int len);
void iso9660_close(void);

#endif /* _ISO9660_H_ */
