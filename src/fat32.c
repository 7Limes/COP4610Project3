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

/* ------------------------------------------------------------------ */
/* FAT and directory helpers                                           */
/* ------------------------------------------------------------------ */

uint32_t fat32_next_cluster(const fat32_t *fs, uint32_t cluster)
{
    uint32_t value;
    uint64_t off = (uint64_t)fs->first_fat_sector * fs->bpb.BPB_BytsPerSec +
                   (uint64_t)cluster * 4;
    if (fseek(fs->fp, (long)off, SEEK_SET) != 0 ||
        fread(&value, sizeof(value), 1, fs->fp) != 1)
        return FAT32_EOC;
    return value & FAT32_MASK;
}

uint32_t fat32_entry_cluster(const dentry_t *e)
{
    return ((uint32_t)e->DIR_FstClusHI << 16) | e->DIR_FstClusLO;
}

void fat32_format_name(const dentry_t *e, char out[13])
{
    int n = 0;
    for (int i = 0; i < 8 && e->DIR_Name[i] != ' '; i++)
        out[n++] = (char)e->DIR_Name[i];
    /* 0x05 in the first byte stands for a real 0xE5 character */
    if (n > 0 && (uint8_t)out[0] == 0x05)
        out[0] = (char)0xE5;

    if (e->DIR_Name[8] != ' ') {
        out[n++] = '.';
        for (int i = 8; i < 11 && e->DIR_Name[i] != ' '; i++)
            out[n++] = (char)e->DIR_Name[i];
    }
    out[n] = '\0';
}

/* True for any valid cluster number in the data region. */
static int valid_cluster(const fat32_t *fs, uint32_t c)
{
    return c >= 2 && c < fs->total_clusters + 2;
}

int fat32_walk_dir(const fat32_t *fs, uint32_t dir_cluster,
                   fat32_dir_cb cb, void *ctx)
{
    uint8_t *buf = malloc(fs->cluster_size);
    if (buf == NULL)
        return -1;

    int result = 0;
    uint32_t c = dir_cluster;
    /* Stop after total_clusters steps so a corrupt (looping) chain
     * cannot hang the shell. */
    for (uint32_t steps = 0; valid_cluster(fs, c) && steps < fs->total_clusters;
         steps++, c = fat32_next_cluster(fs, c)) {
        if (fseek(fs->fp, (long)fat32_cluster_offset(fs, c), SEEK_SET) != 0 ||
            fread(buf, fs->cluster_size, 1, fs->fp) != 1) {
            result = -1;
            break;
        }

        for (uint32_t off = 0; off < fs->cluster_size; off += sizeof(dentry_t)) {
            const dentry_t *e = (const dentry_t *)(buf + off);
            if (e->DIR_Name[0] == 0x00)            /* no more entries */
                goto done;
            if (e->DIR_Name[0] == 0xE5)            /* deleted */
                continue;
            if ((e->DIR_Attr & 0x3F) == ATTR_LONG_NAME)
                continue;
            if (e->DIR_Attr & ATTR_VOLUME_ID)
                continue;
            if (cb(e, ctx) != 0) {
                result = 1;
                goto done;
            }
        }
    }
done:
    free(buf);
    return result;
}

static int name_equal_ci(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char ca = (*a >= 'a' && *a <= 'z') ? *a - 32 : *a;
        char cb = (*b >= 'a' && *b <= 'z') ? *b - 32 : *b;
        if (ca != cb)
            return 0;
    }
    return *a == *b;
}

struct find_ctx {
    const char *name;
    dentry_t   *out;
};

static int find_cb(const dentry_t *e, void *ctx)
{
    struct find_ctx *f = ctx;
    char name[13];
    fat32_format_name(e, name);
    if (name_equal_ci(name, f->name)) {
        *f->out = *e;
        return 1;
    }
    return 0;
}

int fat32_find(const fat32_t *fs, uint32_t dir_cluster,
               const char *name, dentry_t *out)
{
    struct find_ctx f = { name, out };
    return fat32_walk_dir(fs, dir_cluster, find_cb, &f) == 1 ? 0 : -1;
}

int fat32_locate(const fat32_t *fs, uint32_t dir_cluster, const char *name,
                 dentry_t *out, uint64_t *where)
{
    uint32_t c = dir_cluster;
    for (uint32_t steps = 0; valid_cluster(fs, c) && steps < fs->total_clusters;
         steps++, c = fat32_next_cluster(fs, c)) {
        uint64_t start = fat32_cluster_offset(fs, c);
        for (uint32_t off = 0; off < fs->cluster_size; off += sizeof(dentry_t)) {
            dentry_t e;
            if (fseek(fs->fp, (long)(start + off), SEEK_SET) != 0 ||
                fread(&e, sizeof(e), 1, fs->fp) != 1)
                return -1;
            if (e.DIR_Name[0] == 0x00)             /* no more entries */
                return -1;
            if (e.DIR_Name[0] == 0xE5 || (e.DIR_Attr & 0x3F) == ATTR_LONG_NAME ||
                (e.DIR_Attr & ATTR_VOLUME_ID))
                continue;
            char shown[13];
            fat32_format_name(&e, shown);
            if (name_equal_ci(shown, name)) {
                *out = e;
                *where = start + off;
                return 0;
            }
        }
    }
    return -1;
}

uint32_t fat32_parent_cluster(const fat32_t *fs, uint32_t dir_cluster)
{
    const uint32_t root = fs->bpb.BPB_RootClus;
    dentry_t parent;
    if (dir_cluster == root || fat32_find(fs, dir_cluster, "..", &parent) != 0)
        return root;
    uint32_t c = fat32_entry_cluster(&parent);
    return c == 0 ? root : c;     /* ".." stores 0 when the parent is the root */
}

/* ------------------------------------------------------------------ */
/* ls                                                                  */
/* ------------------------------------------------------------------ */

static int ls_cb(const dentry_t *e, void *ctx)
{
    (void)ctx;
    char name[13];
    fat32_format_name(e, name);
    printf("%s\n", name);
    return 0;
}

void fat32_ls(const fat32_t *fs)
{
    /* The FAT32 root directory has no "." and ".." entries on disk,
     * so print them here to keep ls the same in every directory. */
    if (fs->cwd_cluster == fs->bpb.BPB_RootClus)
        printf(".\n..\n");

    if (fat32_walk_dir(fs, fs->cwd_cluster, ls_cb, NULL) < 0)
        printf("Error: failed to read directory\n");
}

/* ------------------------------------------------------------------ */
/* cd                                                                  */
/* ------------------------------------------------------------------ */

/* Appends "/component" (or just "component" if path is empty). */
static char *path_push(char *path, const char *component)
{
    size_t len = strlen(path);
    char *p = realloc(path, len + strlen(component) + 2);
    if (p == NULL)
        return NULL;
    if (len > 0)
        p[len++] = '/';
    strcpy(p + len, component);
    return p;
}

/* Removes the last component of path, in place. */
static void path_pop(char *path)
{
    char *slash = strrchr(path, '/');
    if (slash != NULL)
        *slash = '\0';
    else
        path[0] = '\0';
}

int fat32_cd(fat32_t *fs, const char *path)
{
    const uint32_t root = fs->bpb.BPB_RootClus;

    /* Work on copies so a failure partway leaves the cwd unchanged. */
    uint32_t cluster = (path[0] == '/') ? root : fs->cwd_cluster;
    char *new_path   = dup_string((path[0] == '/') ? "" : fs->cwd_path);
    char *work       = dup_string(path);
    if (new_path == NULL || work == NULL) {
        printf("Error: out of memory\n");
        goto fail;
    }

    for (char *tok = strtok(work, "/"); tok != NULL; tok = strtok(NULL, "/")) {
        if (strcmp(tok, ".") == 0)
            continue;

        if (strcmp(tok, "..") == 0) {
            if (cluster == root)          /* ".." from the root stays at the root */
                continue;
            dentry_t parent;
            if (fat32_find(fs, cluster, "..", &parent) != 0) {
                printf("Error: directory has no parent entry\n");
                goto fail;
            }
            cluster = fat32_entry_cluster(&parent);
            if (cluster == 0)             /* 0 means the root directory */
                cluster = root;
            path_pop(new_path);
            continue;
        }

        dentry_t e;
        if (fat32_find(fs, cluster, tok, &e) != 0) {
            printf("Error: %s does not exist\n", tok);
            goto fail;
        }
        if (!(e.DIR_Attr & ATTR_DIRECTORY)) {
            printf("Error: %s is not a directory\n", tok);
            goto fail;
        }

        cluster = fat32_entry_cluster(&e);
        if (cluster == 0)
            cluster = root;

        char name[13];
        fat32_format_name(&e, name);      /* use the name as stored on disk */
        char *grown = path_push(new_path, name);
        if (grown == NULL) {
            printf("Error: out of memory\n");
            goto fail;
        }
        new_path = grown;
    }

    free(work);
    free(fs->cwd_path);
    fs->cwd_path    = new_path;
    fs->cwd_cluster = cluster;
    return 0;

fail:
    free(work);
    free(new_path);
    return -1;
}
