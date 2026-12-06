/*
 * A-EON: read-only ISO9660 (ECMA-119) filesystem for the generic fs layer
 * (fs/fs.c, FS_TYPE_ISO9660): ls, load, test -e on CD/DVD images and discs.
 *
 * Written by A-EON for the AmigaOne X5000 U-Boot.
 *
 *
 *
 * Only the primary volume descriptor (sector 16) and plain ISO9660 directory
 * records are used: no Joliet, no Rock Ridge. File names compare without regard
 * to case, and a name in the image matches when the requested name ends at its
 * ';' (version) or '.' (empty extension), e.g. "boot" finds "BOOT.;1".
 * Sectors are addressed in device blocks (the code assumes 2048-byte blocks).
 *
 * SPDX-License-Identifier:	GPL-2.0+
 */

#include <common.h>
#include <config.h>
#include <part.h>
#include <iso9660.h>
#include <linux/ctype.h>

/*
 * Current block device and partition, as in fs/fat/fat.c.
 *
 *
 *
 */
static block_dev_desc_t *cur_dev;
static disk_partition_t cur_part_info;

/*
 * Start of the primary volume descriptor: type 1, "CD001", version 1, unused 0.
 *
 *
 *
 *
 *
 */
static const char default_iso_vd[8] = "\001CD001\001";

#define ISO_PVD_SECTOR	16
#define ISO_PVD_ROOT	156	/* root directory record in the PVD */
#define ISO_MAXNAME	64

/* the little-endian half of a both-endian 32-bit field */
static inline u32 iso_le32(const u8 *p)
{
	return (p[3] << 24) | (p[2] << 16) | (p[1] << 8) | p[0];
}

/* read one device block of the partition */
static int iso_read_sector(unsigned long sector, void *buf)
{
	if (!cur_dev || !cur_dev->block_read)
		return -1;

	return cur_dev->block_read(cur_dev->dev, cur_part_info.start + sector,
				   1, buf);
}

/*
 * Look up one name in the directory at extent/size.
 * Returns 1 for a directory, 0 for a file (extent and size stored), -1 if not
 * found or on a read error. The scan stops at the first matching record, so a
 * shorter request matches any name that continues with ';' or '.' only there.
 * A zero record length ends the block: off is set to the block size, so the
 * record loop ends and the scan goes on with the next block.
 *
 * The requested name matches a record name that is equal to it without
 * regard to case, or that continues with ';' (version) or '.' (empty
 * extension) right where the requested name ends.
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
static int iso_find_entry(unsigned long extent, unsigned long size,
			  const char *name, unsigned long *ret_extent,
			  unsigned long *ret_size)
{
	ALLOC_CACHE_ALIGN_BUFFER(u8, buf, cur_dev->blksz);
	char fname[ISO_MAXNAME + 1];
	unsigned long pos, off;
	unsigned long ext, sz;
	unsigned int len, i;
	int j;
	u8 namelen;
	u8 *rec;

	pos = 0;
	goto ocond;
obody:					/* next directory block */
	if (iso_read_sector(extent, buf) == 1)
		goto init;
fail:
	barrier();
	return -1;
ibody:					/* next record */
	rec = buf + off;
	len = rec[0];
	if (!len) {
		off = cur_dev->blksz;
		goto icond;
	}
	namelen = rec[32];
	if (namelen > ISO_MAXNAME)
		namelen = ISO_MAXNAME;
	memcpy(fname, rec + 33, namelen);
	fname[namelen] = 0;
	ext = iso_le32(rec + 2);
	sz = iso_le32(rec + 10);
	if (unlikely(!fname[0]))
		goto next;
	i = 0;
	goto c;
b:					/* case-insensitive compare */
	j = tolower(fname[i]) != tolower(name[i]);
	i++;
	if (j)
		goto next;
c:
	if (fname[i])
		goto n;
m:					/* match */
	*ret_extent = ext;
	*ret_size = sz;
	return (rec[25] >> 1) & 1;
n:
	if (name[i])
		goto b;
	goto semi;
dot:					/* "NAME" matches "NAME.EXT" */
	if (likely(fname[i] == '.'))
		goto m;
	goto next;
init:
	off = 0;
icond:
	if (off < cur_dev->blksz)
		goto ibody;
	pos += cur_dev->blksz;
	extent++;
ocond:
	if (pos < size)
		goto obody;
	goto fail;
semi:					/* "NAME" matches "NAME;1" */
	if (fname[i] == ';')
		goto m;
	goto dot;
next:
	off += len;
	goto icond;
}

/*
 * Resolve a path from the root directory.
 * Returns 1 for a directory, 0 for a file, -1 if not found; extent and size
 * of the result are stored.
 */
static int iso_lookup(const char *path, unsigned long *extent,
		      unsigned long *size)
{
	ALLOC_CACHE_ALIGN_BUFFER(u8, buf, cur_dev->blksz);
	const char *p;
	int len, ret;

	if (iso_read_sector(ISO_PVD_SECTOR, buf) != 1)
		return -1;

	*extent = iso_le32(buf + ISO_PVD_ROOT + 2);
	*size = iso_le32(buf + ISO_PVD_ROOT + 10);

	if (!path || !strlen(path))
		return 1;

	for (;;) {
		len = -1;
		for (p = path; *p; p++) {
			if (*p == '/' || *p == '\\') {
				len = p - path;
				break;
			}
		}
		if (len < 0) {
			if (!strlen(path))
				return 1;
			return iso_find_entry(*extent, *size, path, extent,
					      size);
		} else {
			char comp[ISO_MAXNAME];

			if (len > ISO_MAXNAME)
				return -1;
			/* NB: comp[64] is written for a 64-character component */
			memcpy(comp, path, len);
			comp[len] = 0;
			path += len + 1;
			if (len > 0) {
				ret = iso_find_entry(*extent, *size, comp,
						     extent, size);
				if (ret != 1)
					return ret;
			}
		}
	}
}

/* fstypes[].probe */
int iso9660_set_blk_dev(block_dev_desc_t *dev_desc, disk_partition_t *info)
{
	ALLOC_CACHE_ALIGN_BUFFER(u8, buf, dev_desc->blksz);

	cur_dev = dev_desc;
	cur_part_info = *info;

	/* read the primary volume descriptor and check its signature;
	 * on failure forget the device */
	if (iso_read_sector(ISO_PVD_SECTOR, buf) != 1) {
		cur_dev = NULL;
		return -1;
	}

	if (memcmp(buf, default_iso_vd, 8)) {
		printf("Failed to mount iso9660 filesystem\n");
		cur_dev = NULL;
		return -1;
	}

	printf("Mounted iso9660 filesystem\n");
	return 0;
}

/*
 * fstypes[].ls: one line per directory record (name,
 * extent, size), or one line for a file.
 */
int iso9660_ls(const char *dirname)
{
	unsigned long extent, size;
	int ret;

	ret = iso_lookup(dirname, &extent, &size);
	if (ret == 1) {
		ALLOC_CACHE_ALIGN_BUFFER(u8, buf, cur_dev->blksz);
		char fname[ISO_MAXNAME + 1];
		unsigned long start = extent, end = size;
		unsigned long pos, n, off;
		unsigned int len;
		u8 namelen;
		u8 *rec;

		for (pos = 0, n = 0; pos < end; pos += cur_dev->blksz, n++) {
			if (iso_read_sector(start + n, buf) != 1)
				return -1;

			for (off = 0; off < cur_dev->blksz; ) {
				rec = buf + off;
				len = rec[0];
				if (!len) {
					/* no more records in this block */
					off = cur_dev->blksz;
					continue;
				}
				off += len;

				namelen = rec[32];
				if (namelen > ISO_MAXNAME)
					namelen = ISO_MAXNAME;
				memcpy(fname, rec + 33, namelen);
				fname[namelen] = 0;

				printf("%-16s %4d %8d\n", fname,
				       iso_le32(rec + 2), iso_le32(rec + 10));
			}
		}
		return 0;
	}

	if (ret == 0) {
		printf("%s  %u %u\n", dirname, (unsigned int)extent,
		       (unsigned int)size);
		return 0;
	}

	printf("Path not found\n");
	return -1;
}

/*
 * fstypes[].exists. Returns 0 when the path exists (file or directory) and
 * -1 when it does not; fs_exists() hands that on unchanged, so "test -e" is
 * true for a missing path.
 */
int iso9660_exists(const char *filename)
{
	unsigned long extent, size;
	int ret;

	ret = iso_lookup(filename, &extent, &size);
	if (ret > 0)
		ret = 0;

	return ret;
}

/*
 * fstypes[].read. len 0 (or past the end) reads up to the
 * end of the file. Returns 0 (not the byte count) on success, -1 on error.
 */
int iso9660_read_file(const char *filename, void *buf, int offset, int len)
{
	unsigned long extent, size;
	int ret;

	ret = iso_lookup(filename, &extent, &size);
	if (ret == 1) {
		printf("Path is a directory\n");
		return -1;
	}

	if (ret == 0) {
		ALLOC_CACHE_ALIGN_BUFFER(u8, sect, cur_dev->blksz);
		unsigned long sector, n;
		int off;	/* offset within the current block */
		int err = 0;

		if (!len || len + offset > size)
			len = size - offset;

		/* start inside the first block */
		off = offset % cur_dev->blksz;
		sector = extent + offset / cur_dev->blksz;

		while (len > 0) {
			n = cur_dev->blksz - off;
			if (n > len)
				n = len;
			if (iso_read_sector(sector, sect) != 1) {
				/* read error */
				err = -1;
				break;
			}
			memcpy(buf, sect + off, n);
			len -= n;
			buf += n;
			sector++;
			off = 0;
		}
		return err;
	}

	printf("Path not found\n");
	return -1;
}

/* fstypes[].close */
void iso9660_close(void)
{
}
