#pragma once

#include "fat32.h"
#include "read.h"

/* Part 5: write text at an open file's offset, growing the file as needed. */
int fat32_write(fat32_t *fs, open_files_t *table,
                const char *name, const char *text);

/* Part 5: rename src, or move it into dst if dst is a directory in the cwd. */
int fat32_mv(fat32_t *fs, open_files_t *table,
             const char *src, const char *dst);
