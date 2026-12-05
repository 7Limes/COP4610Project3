#pragma once

#include "fat32.h"
#include "read.h"

/* Part 6: remove a file / an empty directory from the cwd and free its
 * clusters. Both refuse to touch anything that is currently open. */
int fat32_rm(fat32_t *fs, open_files_t *table, const char *name);
int fat32_rmdir(fat32_t *fs, open_files_t *table, const char *name);

/* --- helpers, shared with mv --- */

/* Frees every cluster in the chain starting at first (0 means no chain). */
void fat32_free_chain(fat32_t *fs, uint32_t first);

/* Deletes the long-name entries that belong to the short entry at where. */
void fat32_drop_long_name(fat32_t *fs, uint64_t where);

/* Marks the directory entry at byte offset where (and its long name) as
 * unused: 0x00 if it is the last entry in the directory, otherwise 0xE5. */
int fat32_remove_entry(fat32_t *fs, uint64_t where);
