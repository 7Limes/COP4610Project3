#include "delete.h"
#include "create.h"

#include <stdio.h>
#include <string.h>

static int in_data_region(const fat32_t *fs, uint32_t c)
{
    return c >= 2 && c - 2 < fs->total_clusters;
}

void fat32_free_chain(fat32_t *fs, uint32_t first)
{
    /* Walk from the head, remembering the next link before clearing each
     * FAT entry, so no cluster is left allocated but unreachable. The step
     * limit keeps a corrupt (looping) chain from hanging the shell. */
    uint32_t c = first;
    for (uint32_t steps = 0; in_data_region(fs, c) && steps < fs->total_clusters;
         steps++) {
        uint32_t next = fat32_next_cluster(fs, c);
        fat32_release_cluster(fs, c);
        c = next;
    }
}

/* Cluster number holding the byte at offset pos of the data region. */
static uint32_t cluster_of(const fat32_t *fs, uint64_t pos)
{
    uint64_t sector = pos / fs->bpb.BPB_BytsPerSec;
    return (uint32_t)((sector - fs->first_data_sector) / fs->bpb.BPB_SecPerClus) + 2;
}

/* 1 if there are no entries in use after the one at byte offset where. */
static int is_last_entry(const fat32_t *fs, uint64_t where)
{
    uint64_t next = where + sizeof(dentry_t);
    uint32_t cluster = cluster_of(fs, where);
    if (next >= fat32_cluster_offset(fs, cluster) + fs->cluster_size) {
        /* The next entry starts the following cluster of the directory. */
        uint32_t following = fat32_next_cluster(fs, cluster);
        if (!in_data_region(fs, following))
            return 1;
        next = fat32_cluster_offset(fs, following);
    }
    uint8_t first;
    if (fseek(fs->fp, (long)next, SEEK_SET) != 0 || fread(&first, 1, 1, fs->fp) != 1)
        return 0;
    return first == 0x00;
}

void fat32_drop_long_name(fat32_t *fs, uint64_t where)
{
    /* Long-name pieces sit directly before their short entry. Only those in
     * the same cluster are cleared; any in an earlier cluster are harmless,
     * since their checksum no longer matches a live entry. */
    uint64_t cluster_start = fat32_cluster_offset(fs, cluster_of(fs, where));
    const uint8_t deleted = 0xE5;
    for (uint64_t pos = where; pos > cluster_start;) {
        pos -= sizeof(dentry_t);
        dentry_t e;
        if (fseek(fs->fp, (long)pos, SEEK_SET) != 0 || fread(&e, sizeof(e), 1, fs->fp) != 1)
            break;
        if (e.DIR_Name[0] == 0xE5 || (e.DIR_Attr & 0x3F) != ATTR_LONG_NAME)
            break;
        if (fseek(fs->fp, (long)pos, SEEK_SET) != 0 || fwrite(&deleted, 1, 1, fs->fp) != 1)
            break;
    }
    (void)fflush(fs->fp);
}

int fat32_remove_entry(fat32_t *fs, uint64_t where)
{
    fat32_drop_long_name(fs, where);
    uint8_t marker = is_last_entry(fs, where) ? 0x00 : 0xE5;
    if (fseek(fs->fp, (long)where, SEEK_SET) != 0 || fwrite(&marker, 1, 1, fs->fp) != 1)
        return -1;
    return fflush(fs->fp) == 0 ? 0 : -1;
}

int fat32_rm(fat32_t *fs, open_files_t *table, const char *name)
{
    dentry_t entry;
    uint64_t where;
    if (fat32_locate(fs, fs->cwd_cluster, name, &entry, &where) != 0) {
        printf("Error: %s does not exist\n", name);
        return -1;
    }
    if (entry.DIR_Attr & ATTR_DIRECTORY) {
        printf("Error: %s is a directory (use rmdir)\n", name);
        return -1;
    }
    char canonical[13];
    fat32_format_name(&entry, canonical);
    if (fat32_find_open(table, fs->cwd_cluster, canonical) != NULL) {
        printf("Error: %s is open; close it first\n", name);
        return -1;
    }

    /* Reclaim the data before dropping the entry that points to it. */
    fat32_free_chain(fs, fat32_entry_cluster(&entry));
    if (fat32_remove_entry(fs, where) != 0) {
        printf("Error: failed to remove directory entry\n");
        return -1;
    }
    return 0;
}

/* Directory-walk callback: stops at the first entry other than "." / "..". */
static int non_dot_cb(const dentry_t *e, void *ctx)
{
    (void)ctx;
    char shown[13];
    fat32_format_name(e, shown);
    return strcmp(shown, ".") != 0 && strcmp(shown, "..") != 0;
}

int fat32_rmdir(fat32_t *fs, open_files_t *table, const char *name)
{
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        printf("Error: cannot remove %s\n", name);
        return -1;
    }

    dentry_t entry;
    uint64_t where;
    if (fat32_locate(fs, fs->cwd_cluster, name, &entry, &where) != 0) {
        printf("Error: %s does not exist\n", name);
        return -1;
    }
    if (!(entry.DIR_Attr & ATTR_DIRECTORY)) {
        printf("Error: %s is not a directory\n", name);
        return -1;
    }

    uint32_t dir = fat32_entry_cluster(&entry);
    if (!in_data_region(fs, dir) || dir == fs->bpb.BPB_RootClus) {
        printf("Error: %s has an invalid starting cluster\n", name);
        return -1;
    }

    int walk = fat32_walk_dir(fs, dir, non_dot_cb, NULL);
    if (walk < 0) {
        printf("Error: failed to read %s\n", name);
        return -1;
    }
    if (walk == 1) {
        printf("Error: %s is not empty\n", name);
        return -1;
    }
    if (fat32_dir_has_open(table, dir)) {
        printf("Error: a file in %s is open\n", name);
        return -1;
    }

    fat32_free_chain(fs, dir);
    if (fat32_remove_entry(fs, where) != 0) {
        printf("Error: failed to remove directory entry\n");
        return -1;
    }
    return 0;
}
