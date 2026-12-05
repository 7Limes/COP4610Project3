#pragma once

#include "fat32.h"

#define FAT32_MAX_OPEN_FILES 10

/* Each file's offset and mode exist only while the utility is running. */
typedef struct {
    int used;
    char name[13];
    char mode[4];
    char *path;
    uint32_t dir_cluster;
    uint32_t first_cluster;
    uint32_t file_size;
    uint32_t offset;
} open_file_t;

typedef struct {
    open_file_t entries[FAT32_MAX_OPEN_FILES];
} open_files_t;

/* Open-table entry for name (case-insensitive) in directory dir, or NULL. */
open_file_t *fat32_find_open(open_files_t *table, uint32_t dir,
                             const char *name);

/* 1 if any file whose entry lives in directory dir is open. */
int fat32_dir_has_open(const open_files_t *table, uint32_t dir);

void fat32_close_all(open_files_t *table);
int fat32_open(fat32_t *fs, open_files_t *table,
               const char *name, const char *mode);
int fat32_close(fat32_t *fs, open_files_t *table, const char *name);
void fat32_lsof(const open_files_t *table);
int fat32_lseek(fat32_t *fs, open_files_t *table,
                const char *name, const char *offset);
int fat32_read(fat32_t *fs, open_files_t *table,
               const char *name, const char *size);
