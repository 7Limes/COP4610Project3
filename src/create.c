#include "create.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* A short FAT32 name is 8 characters plus an optional 3-character extension.
 * Our assignment usually uses names without extensions, but 8.3 names work. */
int fat32_make_short_name(const char *name, uint8_t out[11])
{
    size_t len = strlen(name);
    const char *dot = strchr(name, '.');
    size_t base = dot ? (size_t)(dot - name) : len;
    size_t ext = dot ? len - base - 1 : 0;

    if (base == 0 || base > 8 || ext > 3 || (dot && ext == 0))
        return -1;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return -1;

    memset(out, ' ', 11);
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)name[i];
        if (ch == '.' && i == base)
            continue;
        if (!isalnum(ch) && ch != '_' && ch != '-' && ch != '$' &&
            ch != '~' && ch != '!' && ch != '#' && ch != '%' &&
            ch != '&' && ch != '(' && ch != ')' && ch != '@' &&
            ch != '^' && ch != '`' && ch != '{' && ch != '}' &&
            ch != '\'')
            return -1;
        size_t pos = i < base ? i : 8 + i - base - 1;
        out[pos] = (uint8_t)toupper(ch);
    }
    return 0;
}

static int valid_cluster(const fat32_t *fs, uint32_t c)
{
    return c >= 2 && c - 2 < fs->total_clusters && c < fs->fat_entries;
}

/* Write an entry to every FAT copy (or to the selected FAT if mirroring is
 * disabled in BPB_ExtFlags). Keep the high four reserved bits intact. */
int fat32_set_fat_entry(fat32_t *fs, uint32_t cluster, uint32_t value)
{
    const bpb_t *b = &fs->bpb;
    unsigned first = 0;
    unsigned last = b->BPB_NumFATs;
    if (b->BPB_ExtFlags & 0x0080) {
        first = b->BPB_ExtFlags & 0x000F;
        last = first + 1;
        if (first >= b->BPB_NumFATs)
            return -1;
    }

    for (unsigned fat = first; fat < last; fat++) {
        uint64_t off = ((uint64_t)fs->first_fat_sector +
                        (uint64_t)fat * b->BPB_FATSz32) * b->BPB_BytsPerSec +
                       (uint64_t)cluster * sizeof(uint32_t);
        uint32_t old_value;
        if (fseek(fs->fp, (long)off, SEEK_SET) != 0 ||
            fread(&old_value, sizeof(old_value), 1, fs->fp) != 1)
            return -1;
        uint32_t new_value = (old_value & ~FAT32_MASK) | (value & FAT32_MASK);
        if (fseek(fs->fp, (long)off, SEEK_SET) != 0 ||
            fwrite(&new_value, sizeof(new_value), 1, fs->fp) != 1)
            return -1;
    }
    return fflush(fs->fp) == 0 ? 0 : -1;
}

/* FSInfo is advisory, but keeping its free-space count up to date makes
 * filesystem checks and later allocations more consistent. */
static void update_fsinfo(fat32_t *fs, int change, uint32_t next_cluster)
{
    const bpb_t *b = &fs->bpb;
    uint32_t sectors[2] = { b->BPB_FSInfo, b->BPB_FSInfo + b->BPB_BkBootSec };
    for (int k = 0; k < 2; k++) {
        uint32_t sec = sectors[k];
        if (sec == 0 || sec >= b->BPB_RsvdSecCnt || b->BPB_BytsPerSec < 512)
            continue;
        uint8_t buf[512];
        long off = (long)((uint64_t)sec * b->BPB_BytsPerSec);
        if (fseek(fs->fp, off, SEEK_SET) != 0 ||
            fread(buf, 1, sizeof(buf), fs->fp) != sizeof(buf))
            continue;
        uint32_t sig1, sig2, count;
        memcpy(&sig1, buf, 4);
        memcpy(&sig2, buf + 484, 4);
        memcpy(&count, buf + 488, 4);
        if (sig1 != 0x41615252 || sig2 != 0x61417272 ||
            buf[510] != 0x55 || buf[511] != 0xAA)
            continue;
        if (count != UINT32_MAX) {
            if (change < 0 && count > 0)
                count--;
            else if (change > 0 && count < fs->total_clusters)
                count++;
            memcpy(buf + 488, &count, 4);
        }
        memcpy(buf + 492, &next_cluster, 4);
        if (fseek(fs->fp, off, SEEK_SET) == 0)
            (void)fwrite(buf, 1, sizeof(buf), fs->fp);
    }
    (void)fflush(fs->fp);
}

static int zero_cluster(fat32_t *fs, uint32_t cluster)
{
    uint8_t zero[512] = {0};
    uint64_t off = fat32_cluster_offset(fs, cluster);
    if (fseek(fs->fp, (long)off, SEEK_SET) != 0)
        return -1;
    for (uint32_t left = fs->cluster_size; left > 0;) {
        size_t size = left < sizeof(zero) ? left : sizeof(zero);
        if (fwrite(zero, 1, size, fs->fp) != size)
            return -1;
        left -= (uint32_t)size;
    }
    return fflush(fs->fp) == 0 ? 0 : -1;
}

/* Find an unused data cluster, clear its contents, and mark it end-of-chain. */
int fat32_alloc_cluster(fat32_t *fs, uint32_t *out)
{
    for (uint32_t c = 2; valid_cluster(fs, c); c++) {
        uint64_t off = (uint64_t)fs->first_fat_sector * fs->bpb.BPB_BytsPerSec +
                       (uint64_t)c * 4;
        uint32_t value;
        if (fseek(fs->fp, (long)off, SEEK_SET) != 0 ||
            fread(&value, sizeof(value), 1, fs->fp) != 1)
            return -1;
        if ((value & FAT32_MASK) != 0)
            continue;
        if (zero_cluster(fs, c) != 0 || fat32_set_fat_entry(fs, c, FAT32_EOC) != 0)
            return -1;
        update_fsinfo(fs, -1, c + 1);
        *out = c;
        return 0;
    }
    return -1;
}

void fat32_release_cluster(fat32_t *fs, uint32_t cluster)
{
    if (fat32_set_fat_entry(fs, cluster, 0) == 0)
        update_fsinfo(fs, +1, cluster);
}

/* Find a deleted or unused directory entry; grow the parent directory if
 * all of its existing clusters are full. */
int fat32_find_free_slot(fat32_t *fs, uint32_t dir_cluster, uint64_t *slot)
{
    uint32_t c = dir_cluster;
    for (uint32_t steps = 0; steps < fs->total_clusters; steps++) {
        if (!valid_cluster(fs, c))
            return -1;
        uint64_t start = fat32_cluster_offset(fs, c);
        for (uint32_t pos = 0; pos < fs->cluster_size; pos += sizeof(dentry_t)) {
            uint8_t first;
            if (fseek(fs->fp, (long)(start + pos), SEEK_SET) != 0 ||
                fread(&first, 1, 1, fs->fp) != 1)
                return -1;
            if (first == 0xE5 || first == 0x00) {
                *slot = start + pos;
                return 0;
            }
        }
        uint32_t next = fat32_next_cluster(fs, c);
        if (next >= FAT32_EOC) {
            uint32_t fresh;
            if (fat32_alloc_cluster(fs, &fresh) != 0)
                return -1;
            if (fat32_set_fat_entry(fs, c, fresh) != 0) {
                fat32_release_cluster(fs, fresh);
                return -1;
            }
            *slot = fat32_cluster_offset(fs, fresh);
            return 0;
        }
        if (next == 0 || next == 1)
            return -1;
        c = next;
    }
    return -1;
}

int fat32_save_entry(fat32_t *fs, uint64_t where, const dentry_t *entry)
{
    if (fseek(fs->fp, (long)where, SEEK_SET) != 0 ||
        fwrite(entry, sizeof(*entry), 1, fs->fp) != 1)
        return -1;
    return fflush(fs->fp) == 0 ? 0 : -1;
}

static int create_entry(fat32_t *fs, const char *name, int is_dir)
{
    uint8_t short_name[11];
    if (fat32_make_short_name(name, short_name) != 0) {
        printf("Error: invalid 8.3 name '%s'\n", name);
        return -1;
    }

    dentry_t existing;
    if (fat32_find(fs, fs->cwd_cluster, name, &existing) == 0) {
        printf("Error: %s already exists\n", name);
        return -1;
    }

    uint32_t fresh = 0;
    if (is_dir) {
        if (fat32_alloc_cluster(fs, &fresh) != 0) {
            printf("Error: no free cluster available for directory\n");
            return -1;
        }

        /* A new directory contains '.' and '..' as its first two entries. */
        dentry_t dot = {0};
        dentry_t dotdot = {0};
        memset(dot.DIR_Name, ' ', 11);
        memset(dotdot.DIR_Name, ' ', 11);
        dot.DIR_Name[0] = '.';
        dotdot.DIR_Name[0] = '.';
        dotdot.DIR_Name[1] = '.';
        dot.DIR_Attr = ATTR_DIRECTORY;
        dotdot.DIR_Attr = ATTR_DIRECTORY;
        dot.DIR_FstClusHI = (uint16_t)(fresh >> 16);
        dot.DIR_FstClusLO = (uint16_t)fresh;
        uint32_t parent = fs->cwd_cluster == fs->bpb.BPB_RootClus
                          ? 0 : fs->cwd_cluster;
        dotdot.DIR_FstClusHI = (uint16_t)(parent >> 16);
        dotdot.DIR_FstClusLO = (uint16_t)parent;
        uint64_t start = fat32_cluster_offset(fs, fresh);
        if (fat32_save_entry(fs, start, &dot) != 0 ||
            fat32_save_entry(fs, start + sizeof(dot), &dotdot) != 0) {
            fat32_release_cluster(fs, fresh);
            printf("Error: failed to initialize directory\n");
            return -1;
        }
    }

    uint64_t slot;
    if (fat32_find_free_slot(fs, fs->cwd_cluster, &slot) != 0) {
        if (fresh)
            fat32_release_cluster(fs, fresh);
        printf("Error: could not find space in current directory\n");
        return -1;
    }

    dentry_t e = {0};
    memcpy(e.DIR_Name, short_name, sizeof(e.DIR_Name));
    e.DIR_Attr = is_dir ? ATTR_DIRECTORY : ATTR_ARCHIVE;
    e.DIR_FstClusHI = (uint16_t)(fresh >> 16);
    e.DIR_FstClusLO = (uint16_t)fresh;
    e.DIR_FileSize = 0;
    if (fat32_save_entry(fs, slot, &e) != 0) {
        if (fresh)
            fat32_release_cluster(fs, fresh);
        printf("Error: could not write directory entry\n");
        return -1;
    }
    return 0;
}

int fat32_creat(fat32_t *fs, const char *name)
{
    return create_entry(fs, name, 0);
}

int fat32_mkdir(fat32_t *fs, const char *name)
{
    return create_entry(fs, name, 1);
}
