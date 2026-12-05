#pragma once

#include "fat32.h"

/* Part 3: create a zero-length file or an empty directory in the cwd. */
int fat32_creat(fat32_t *fs, const char *name);
int fat32_mkdir(fat32_t *fs, const char *name);

/* --- allocation helpers, shared with the update and delete commands --- */

/* Converts "NAME" or "NAME.EXT" to the 11-byte on-disk form. -1 if invalid. */
int fat32_make_short_name(const char *name, uint8_t out[11]);

/* Sets a cluster's FAT entry in every active FAT copy. */
int fat32_set_fat_entry(fat32_t *fs, uint32_t cluster, uint32_t value);

/* Finds a free cluster, zeroes it and marks it end-of-chain. */
int fat32_alloc_cluster(fat32_t *fs, uint32_t *out);

/* Marks one cluster free in the FAT and in FSInfo. */
void fat32_release_cluster(fat32_t *fs, uint32_t cluster);

/* Byte offset of an unused 32-byte entry in a directory, growing it if full. */
int fat32_find_free_slot(fat32_t *fs, uint32_t dir_cluster, uint64_t *slot);

/* Writes a directory entry at a byte offset in the image. */
int fat32_save_entry(fat32_t *fs, uint64_t where, const dentry_t *entry);
