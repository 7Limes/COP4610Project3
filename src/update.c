#include "update.h"
#include "create.h"
#include "delete.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int in_data_region(const fat32_t *fs, uint32_t c)
{
    return c >= 2 && c - 2 < fs->total_clusters;
}

/* Stores in *next the cluster after c, allocating and linking a new one
 * if c is the last cluster of its chain. */
static int next_or_grow(fat32_t *fs, uint32_t c, uint32_t *next)
{
    uint32_t n = fat32_next_cluster(fs, c);
    if (n >= FAT32_EOC) {
        if (fat32_alloc_cluster(fs, &n) != 0)
            return -1;
        if (fat32_set_fat_entry(fs, c, n) != 0) {
            fat32_release_cluster(fs, n);
            return -1;
        }
    } else if (!in_data_region(fs, n)) {
        return -1;                    /* broken chain */
    }
    *next = n;
    return 0;
}

static void set_first_cluster(dentry_t *e, uint32_t cluster)
{
    e->DIR_FstClusHI = (uint16_t)(cluster >> 16);
    e->DIR_FstClusLO = (uint16_t)cluster;
}

/* Writes len bytes of data into the chain at first, starting at byte
 * offset, adding clusters to the end of the chain when it runs out. */
static int write_chain(fat32_t *fs, uint32_t first, uint32_t offset,
                       const char *data, uint32_t len)
{
    uint32_t cluster = first;
    for (uint32_t i = 0; i < offset / fs->cluster_size; i++)
        if (next_or_grow(fs, cluster, &cluster) != 0)
            return -1;

    uint32_t within = offset % fs->cluster_size;
    uint32_t written = 0;
    while (written < len) {
        uint32_t amount = fs->cluster_size - within;
        if (amount > len - written)
            amount = len - written;
        uint64_t pos = fat32_cluster_offset(fs, cluster) + within;
        if (fseek(fs->fp, (long)pos, SEEK_SET) != 0 ||
            fwrite(data + written, 1, amount, fs->fp) != amount)
            return -1;
        written += amount;
        within = 0;
        if (written < len && next_or_grow(fs, cluster, &cluster) != 0)
            return -1;
    }
    return fflush(fs->fp) == 0 ? 0 : -1;
}

int fat32_write(fat32_t *fs, open_files_t *table,
                const char *name, const char *text)
{
    dentry_t entry;
    uint64_t where;
    if (fat32_locate(fs, fs->cwd_cluster, name, &entry, &where) != 0) {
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
    if (strchr(f->mode, 'w') == NULL) {
        printf("Error: %s is not open for writing\n", name);
        return -1;
    }

    size_t len = strlen(text);
    uint32_t size = entry.DIR_FileSize;
    if (f->offset > size)
        f->offset = size;
    if (len == 0)
        return 0;
    if (len > UINT32_MAX - f->offset) {
        printf("Error: write would exceed the maximum file size\n");
        return -1;
    }

    /* An empty file has no clusters yet; give it one and record it in the
     * entry right away so the new cluster is never left unreachable. */
    uint32_t first = fat32_entry_cluster(&entry);
    if (first == 0) {
        if (fat32_alloc_cluster(fs, &first) != 0) {
            printf("Error: no free cluster available\n");
            return -1;
        }
        set_first_cluster(&entry, first);
        if (fat32_save_entry(fs, where, &entry) != 0) {
            fat32_release_cluster(fs, first);
            printf("Error: could not update directory entry\n");
            return -1;
        }
    }

    if (write_chain(fs, first, f->offset, text, (uint32_t)len) != 0) {
        printf("Error: failed to write file data\n");
        return -1;
    }

    uint32_t end = f->offset + (uint32_t)len;
    if (end > size)
        entry.DIR_FileSize = end;
    entry.DIR_Attr |= ATTR_ARCHIVE;           /* file changed since backup */
    if (fat32_save_entry(fs, where, &entry) != 0) {
        printf("Error: could not update directory entry\n");
        return -1;
    }

    f->first_cluster = first;
    f->file_size = entry.DIR_FileSize;
    f->offset = end;
    return 0;
}

/* Copies entry into directory dest and, for a directory, points its ".."
 * at dest. The caller removes the old entry afterwards. */
static int move_entry(fat32_t *fs, const dentry_t *entry, uint32_t dest)
{
    uint64_t slot;
    if (fat32_find_free_slot(fs, dest, &slot) != 0 ||
        fat32_save_entry(fs, slot, entry) != 0)
        return -1;

    if (entry->DIR_Attr & ATTR_DIRECTORY) {
        dentry_t dotdot;
        uint64_t dotdot_at;
        uint32_t self = fat32_entry_cluster(entry);
        if (fat32_locate(fs, self, "..", &dotdot, &dotdot_at) == 0) {
            /* ".." holds 0, not the real cluster, when the parent is root */
            set_first_cluster(&dotdot, dest == fs->bpb.BPB_RootClus ? 0 : dest);
            if (fat32_save_entry(fs, dotdot_at, &dotdot) != 0)
                return -1;
        }
    }
    return 0;
}

/* Picks the directory that dst names for a move: ".", ".." or a directory
 * entry in the cwd. 1 if dst is a directory (stored in *dest), 0 if dst
 * does not exist (so mv is a rename), -1 after printing an error. */
static int resolve_destination(const fat32_t *fs, const char *dst, uint32_t *dest)
{
    const uint32_t root = fs->bpb.BPB_RootClus;
    if (strcmp(dst, ".") == 0) {
        *dest = fs->cwd_cluster;
        return 1;
    }
    if (strcmp(dst, "..") == 0) {
        if (fs->cwd_cluster == root) {
            printf("Error: the root directory has no parent\n");
            return -1;
        }
        *dest = fat32_parent_cluster(fs, fs->cwd_cluster);
        return 1;
    }

    dentry_t target;
    if (fat32_find(fs, fs->cwd_cluster, dst, &target) != 0)
        return 0;
    if (!(target.DIR_Attr & ATTR_DIRECTORY)) {
        printf("Error: %s is a file, not a directory\n", dst);
        return -1;
    }
    *dest = fat32_entry_cluster(&target);
    if (*dest == 0)
        *dest = root;
    return 1;
}

int fat32_mv(fat32_t *fs, open_files_t *table,
             const char *src, const char *dst)
{
    if (strcmp(src, ".") == 0 || strcmp(src, "..") == 0) {
        printf("Error: cannot move %s\n", src);
        return -1;
    }

    dentry_t entry;
    uint64_t where;
    if (fat32_locate(fs, fs->cwd_cluster, src, &entry, &where) != 0) {
        printf("Error: %s does not exist\n", src);
        return -1;
    }

    char canonical[13];
    fat32_format_name(&entry, canonical);
    int is_dir = (entry.DIR_Attr & ATTR_DIRECTORY) != 0;
    uint32_t self = fat32_entry_cluster(&entry);
    if (!is_dir && fat32_find_open(table, fs->cwd_cluster, canonical) != NULL) {
        printf("Error: %s is open; close it first\n", src);
        return -1;
    }
    if (is_dir && fat32_dir_has_open(table, self)) {
        printf("Error: a file in %s is open; close it first\n", src);
        return -1;
    }

    uint32_t dest;
    int kind = resolve_destination(fs, dst, &dest);
    if (kind < 0)
        return -1;

    if (kind == 0) {
        /* dst does not exist: rename the entry in place. */
        uint8_t short_name[11];
        if (fat32_make_short_name(dst, short_name) != 0) {
            printf("Error: invalid 8.3 name '%s'\n", dst);
            return -1;
        }
        memcpy(entry.DIR_Name, short_name, sizeof(entry.DIR_Name));
        if (fat32_save_entry(fs, where, &entry) != 0) {
            printf("Error: could not update directory entry\n");
            return -1;
        }
        fat32_drop_long_name(fs, where);      /* the old long name is stale */
        return 0;
    }

    if (dest == fs->cwd_cluster) {
        printf("Error: %s is already in that directory\n", src);
        return -1;
    }
    if (is_dir && dest == self) {
        printf("Error: cannot move %s into itself\n", src);
        return -1;
    }
    dentry_t clash;
    if (fat32_find(fs, dest, canonical, &clash) == 0) {
        printf("Error: %s already exists in %s\n", canonical, dst);
        return -1;
    }

    /* Add the new entry before removing the old one so the data is never
     * unreachable, even if a write fails partway. */
    if (move_entry(fs, &entry, dest) != 0) {
        printf("Error: could not move %s\n", src);
        return -1;
    }
    if (fat32_remove_entry(fs, where) != 0) {
        printf("Error: could not remove old entry for %s\n", src);
        return -1;
    }
    return 0;
}
