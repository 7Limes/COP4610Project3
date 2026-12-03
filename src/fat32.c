#include "fat32.h"

#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(bpb_t) == 90, "BPB must be 90 bytes");
_Static_assert(sizeof(dentry_t) == 32, "directory entry must be 32 bytes");

static char *dup_string(const char *s)
{
    char *d = malloc(strlen(s) + 1);
    if (d != NULL)
        strcpy(d, s);
    return d;
}

int fat32_mount(fat32_t *fs, const char *path)
{
    memset(fs, 0, sizeof(*fs));

    /* Opened read/write for later write commands; nothing is written here. */
    fs->fp = fopen(path, "rb+");
    if (fs->fp == NULL) {
        fprintf(stderr, "Error: %s does not exist or cannot be opened.\n", path);
        return -1;
    }

    if (fread(&fs->bpb, sizeof(bpb_t), 1, fs->fp) != 1) {
        fprintf(stderr, "Error: could not read boot sector of %s.\n", path);
        fat32_unmount(fs);
        return -1;
    }

    const bpb_t *b = &fs->bpb;
    if (b->BPB_BytsPerSec == 0 || b->BPB_SecPerClus == 0 ||
        b->BPB_FATSz32 == 0 || b->BPB_NumFATs == 0) {
        fprintf(stderr, "Error: %s is not a valid FAT32 image.\n", path);
        fat32_unmount(fs);
        return -1;
    }

    fseek(fs->fp, 0, SEEK_END);
    fs->image_size = (uint64_t)ftell(fs->fp);
    fseek(fs->fp, 0, SEEK_SET);

    fs->first_fat_sector  = b->BPB_RsvdSecCnt;
    fs->first_data_sector = b->BPB_RsvdSecCnt + b->BPB_NumFATs * b->BPB_FATSz32;
    fs->data_sectors      = b->BPB_TotSec32 - fs->first_data_sector;
    fs->total_clusters    = fs->data_sectors / b->BPB_SecPerClus;
    fs->fat_entries       = b->BPB_FATSz32 * b->BPB_BytsPerSec / 4;
    fs->cluster_size      = b->BPB_BytsPerSec * b->BPB_SecPerClus;

    const char *slash = strrchr(path, '/');
    fs->image_name  = dup_string(slash ? slash + 1 : path);
    fs->cwd_path    = dup_string("");
    fs->cwd_cluster = b->BPB_RootClus;

    if (fs->image_name == NULL || fs->cwd_path == NULL) {
        fprintf(stderr, "Error: out of memory.\n");
        fat32_unmount(fs);
        return -1;
    }
    return 0;
}

void fat32_unmount(fat32_t *fs)
{
    if (fs->fp != NULL)
        fclose(fs->fp);
    free(fs->image_name);
    free(fs->cwd_path);
    memset(fs, 0, sizeof(*fs));
}

void fat32_info(const fat32_t *fs)
{
    const bpb_t *b = &fs->bpb;
    printf("Position of root cluster: %u\n", b->BPB_RootClus);
    printf("Bytes per sector: %u\n", b->BPB_BytsPerSec);
    printf("Sectors per cluster: %u\n", b->BPB_SecPerClus);
    printf("Total # of clusters in data region: %u\n", fs->total_clusters);
    printf("# of entries in one FAT: %u\n", fs->fat_entries);
    printf("Size of image (in bytes): %llu\n", (unsigned long long)fs->image_size);
}

uint64_t fat32_cluster_offset(const fat32_t *fs, uint32_t cluster)
{
    uint64_t sector = fs->first_data_sector +
                      (uint64_t)(cluster - 2) * fs->bpb.BPB_SecPerClus;
    return sector * fs->bpb.BPB_BytsPerSec;
}
