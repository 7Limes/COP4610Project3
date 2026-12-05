#include "read.h"

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int same_name(const char *a, const char *b)
{
    while (*a && *b) {
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b))
            return 0;
        a++;
        b++;
    }
    return *a == *b;
}

open_file_t *fat32_find_open(open_files_t *table, uint32_t dir,
                             const char *name)
{
    for (int i = 0; i < FAT32_MAX_OPEN_FILES; i++) {
        open_file_t *f = &table->entries[i];
        if (f->used && f->dir_cluster == dir && same_name(f->name, name))
            return f;
    }
    return NULL;
}

int fat32_dir_has_open(const open_files_t *table, uint32_t dir)
{
    for (int i = 0; i < FAT32_MAX_OPEN_FILES; i++)
        if (table->entries[i].used && table->entries[i].dir_cluster == dir)
            return 1;
    return 0;
}

static int get_number(const char *text, uint32_t *out)
{
    if (!text[0] || text[0] == '-')
        return -1;
    for (const char *p = text; *p; p++)
        if (!isdigit((unsigned char)*p))
            return -1;
    errno = 0;
    char *end;
    unsigned long long value = strtoull(text, &end, 10);
    if (errno != 0 || *end != '\0' || value > UINT32_MAX)
        return -1;
    *out = (uint32_t)value;
    return 0;
}

static char *copy_path(const fat32_t *fs, const char *name)
{
    size_t len = strlen(fs->cwd_path) + strlen(name) + 3;
    char *path = malloc(len);
    if (path == NULL)
        return NULL;
    if (fs->cwd_path[0] == '\0')
        snprintf(path, len, "/%s", name);
    else
        snprintf(path, len, "/%s/%s", fs->cwd_path, name);
    return path;
}

void fat32_close_all(open_files_t *table)
{
    for (int i = 0; i < FAT32_MAX_OPEN_FILES; i++) {
        free(table->entries[i].path);
        memset(&table->entries[i], 0, sizeof(table->entries[i]));
    }
}

int fat32_open(fat32_t *fs, open_files_t *table,
               const char *name, const char *mode)
{
    if (strcmp(mode, "-r") != 0 && strcmp(mode, "-w") != 0 &&
        strcmp(mode, "-rw") != 0 && strcmp(mode, "-wr") != 0) {
        printf("Error: invalid mode %s (use -r, -w, -rw, or -wr)\n", mode);
        return -1;
    }

    dentry_t entry;
    if (fat32_find(fs, fs->cwd_cluster, name, &entry) != 0) {
        printf("Error: %s does not exist\n", name);
        return -1;
    }
    if (entry.DIR_Attr & ATTR_DIRECTORY) {
        printf("Error: %s is a directory\n", name);
        return -1;
    }

    char canonical[13];
    fat32_format_name(&entry, canonical);
    if (fat32_find_open(table, fs->cwd_cluster, canonical)) {
        printf("Error: %s is already open\n", name);
        return -1;
    }

    int slot = -1;
    for (int i = 0; i < FAT32_MAX_OPEN_FILES; i++) {
        if (!table->entries[i].used) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        printf("Error: maximum of 10 opened files reached\n");
        return -1;
    }

    char *path = copy_path(fs, canonical);
    if (path == NULL) {
        printf("Error: out of memory\n");
        return -1;
    }

    open_file_t *f = &table->entries[slot];
    memset(f, 0, sizeof(*f));
    f->used = 1;
    strcpy(f->name, canonical);
    strcpy(f->mode, mode);
    f->path = path;
    f->dir_cluster = fs->cwd_cluster;
    f->first_cluster = fat32_entry_cluster(&entry);
    f->file_size = entry.DIR_FileSize;
    f->offset = 0;
    return 0;
}

int fat32_close(fat32_t *fs, open_files_t *table, const char *name)
{
    dentry_t entry;
    if (fat32_find(fs, fs->cwd_cluster, name, &entry) != 0) {
        printf("Error: %s does not exist\n", name);
        return -1;
    }
    char canonical[13];
    fat32_format_name(&entry, canonical);
    open_file_t *f = fat32_find_open(table, fs->cwd_cluster, canonical);
    if (f == NULL) {
        printf("Error: %s is not open\n", name);
        return -1;
    }
    free(f->path);
    memset(f, 0, sizeof(*f));
    return 0;
}

void fat32_lsof(const open_files_t *table)
{
    int any = 0;
    for (int i = 0; i < FAT32_MAX_OPEN_FILES; i++) {
        const open_file_t *f = &table->entries[i];
        if (!f->used)
            continue;
        if (!any)
            printf("Index  Name         Mode  Offset  Path\n");
        any = 1;
        printf("%-6d %-12s %-5s %-7u %s\n", i, f->name, f->mode,
               f->offset, f->path);
    }
    if (!any)
        printf("No files are open.\n");
}

int fat32_lseek(fat32_t *fs, open_files_t *table,
                const char *name, const char *offset)
{
    uint32_t pos;
    if (get_number(offset, &pos) != 0) {
        printf("Error: invalid offset\n");
        return -1;
    }
    dentry_t entry;
    if (fat32_find(fs, fs->cwd_cluster, name, &entry) != 0) {
        printf("Error: %s does not exist\n", name);
        return -1;
    }
    char canonical[13];
    fat32_format_name(&entry, canonical);
    open_file_t *f = fat32_find_open(table, fs->cwd_cluster, canonical);
    if (f == NULL) {
        printf("Error: %s is not open\n", name);
        return -1;
    }
    f->file_size = entry.DIR_FileSize;
    if (pos > f->file_size) {
        printf("Error: offset is larger than file size\n");
        return -1;
    }
    f->offset = pos;
    return 0;
}

int fat32_read(fat32_t *fs, open_files_t *table,
               const char *name, const char *size)
{
    uint32_t requested;
    if (get_number(size, &requested) != 0) {
        printf("Error: invalid read size\n");
        return -1;
    }
    dentry_t entry;
    if (fat32_find(fs, fs->cwd_cluster, name, &entry) != 0) {
        printf("Error: %s does not exist\n", name);
        return -1;
    }
    if (entry.DIR_Attr & ATTR_DIRECTORY) {
        printf("Error: %s is a directory\n", name);
        return -1;
    }
    char canonical[13];
    fat32_format_name(&entry, canonical);
    open_file_t *f = fat32_find_open(table, fs->cwd_cluster, canonical);
    if (f == NULL) {
        printf("Error: %s is not open\n", name);
        return -1;
    }
    if (strcmp(f->mode, "-w") == 0) {
        printf("Error: %s is not open for reading\n", name);
        return -1;
    }

    /* Read at most the bytes left in the file, even if SIZE is larger. */
    f->file_size = entry.DIR_FileSize;
    f->first_cluster = fat32_entry_cluster(&entry);
    if (f->offset > f->file_size)
        f->offset = f->file_size;
    uint32_t remaining = f->file_size - f->offset;
    if (requested < remaining)
        remaining = requested;
    if (remaining == 0) {
        putchar('\n');
        return 0;
    }

    uint32_t cluster = f->first_cluster;
    uint32_t skip = f->offset / fs->cluster_size;
    uint32_t within = f->offset % fs->cluster_size;
    for (uint32_t i = 0; i < skip; i++) {
        if (cluster < 2 || cluster - 2 >= fs->total_clusters ||
            cluster >= FAT32_EOC) {
            printf("Error: invalid cluster chain\n");
            return -1;
        }
        cluster = fat32_next_cluster(fs, cluster);
    }

    uint8_t buffer[4096];
    while (remaining > 0) {
        if (cluster < 2 || cluster - 2 >= fs->total_clusters ||
            cluster >= FAT32_EOC) {
            printf("\nError: invalid cluster chain\n");
            return -1;
        }
        uint32_t amount = fs->cluster_size - within;
        if (amount > remaining)
            amount = remaining;
        uint64_t pos = fat32_cluster_offset(fs, cluster) + within;
        if (fseek(fs->fp, (long)pos, SEEK_SET) != 0) {
            printf("\nError: failed to seek file data\n");
            return -1;
        }
        while (amount > 0) {
            size_t n = amount < sizeof(buffer) ? amount : sizeof(buffer);
            if (fread(buffer, 1, n, fs->fp) != n) {
                printf("\nError: failed to read file data\n");
                return -1;
            }
            (void)fwrite(buffer, 1, n, stdout);
            amount -= (uint32_t)n;
            remaining -= (uint32_t)n;
            f->offset += (uint32_t)n;
        }
        within = 0;
        if (remaining > 0)
            cluster = fat32_next_cluster(fs, cluster);
    }
    putchar('\n');
    return 0;
}
