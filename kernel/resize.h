#pragma once
#include "viofs.h"
/* File systems inside a partition: recognising them, measuring them and changing their size.
 * Testable on the host (tools/resizetest.c). d always covers one partition: d->start is its first
 * sector on the disk, d->sectors its size. Nothing here touches the partition table. */
enum {
    FS_EMPTY,   /* only zeros at the start */
    FS_UNKNOWN, /* data, but nothing known */
    FS_VIOFS,
    FS_FAT32,
    FS_FAT16,
    FS_EXFAT,
    FS_NTFS,
    FS_BITLOCKER,
    FS_EXT2,
    FS_EXT3,
    FS_EXT4,
    FS_REISER,
    FS_BTRFS,
    FS_XFS,
    FS_SWAP,
    FS_HFSP,
    FS_APFS,
    FS_LUKS,
    FS_LVM,
    FS_ISO,
    FS_F2FS,
    FS_FAT12,
    FS_NFS /* number of kinds */
};
const char *fs_kind_name(int fs);
typedef struct {
    int fs;
    char label[40];  /* ASCII, '?' for other letters */
    int has_used;    /* used is known */
    uint64_t used;   /* bytes in use */
    uint64_t min;    /* smallest size in sectors it can be reduced to, 0 = cannot */
    uint64_t growmax; /* largest size in sectors it can be expanded to (with enough room) */
    int why;         /* RZ_...: why it cannot be reduced */
    int whyg;        /* RZ_...: why it cannot be expanded */
} fsinfo;
enum {
    RZ_OK,
    RZ_KIND,      /* not for this file system */
    RZ_DIRTY,     /* not cleanly shut down / needs a check */
    RZ_HIBER,     /* Windows is hibernated (fast startup) */
    RZ_BAD,       /* bad clusters are recorded */
    RZ_COMPLEX,   /* a structure this code does not handle (lists of attributes, ...) */
    RZ_MEM,       /* not enough memory */
    RZ_IO,        /* read error */
    RZ_FULL,      /* nothing to gain */
    RZ_DAMAGED,   /* inconsistent */
    RZ_LIMIT      /* the file system cannot be larger (table full) */
};
/* Kind and label: reads only a few sectors */
int fs_probe(const vfs_dev *d, fsinfo *o);
/* Also usage and the limits for reducing and expanding: may read the allocation tables */
int fs_measure(const vfs_dev *d, fsinfo *o);
/* Reduces the file system to n sectors (data beyond moves where the file system allows it) or
 * expands it to n sectors (d->sectors must already cover n). 0 or VE_... */
int fs_resize(const vfs_dev *d, int fs, uint64_t n, void (*prog)(uint64_t, uint64_t));
