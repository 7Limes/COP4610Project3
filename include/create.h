#pragma once

#include "fat32.h"

/* Part 3: create a zero-length file or an empty directory in the cwd. */
int fat32_creat(fat32_t *fs, const char *name);
int fat32_mkdir(fat32_t *fs, const char *name);
