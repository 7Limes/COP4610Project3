#pragma once

#include <stdint.h>
#include <stdio.h>

/* BIOS Parameter Block as laid out in the first sector of a FAT32 volume.
 * Field names follow the Microsoft FAT32 specification. */
typedef struct __attribute__((packed)) {
    uint8_t  BS_jmpBoot[3];
    uint8_t  BS_OEMName[8];
    uint16_t BPB_BytsPerSec;
    uint8_t  BPB_SecPerClus;
    uint16_t BPB_RsvdSecCnt;
    uint8_t  BPB_NumFATs;
    uint16_t BPB_RootEntCnt;
    uint16_t BPB_TotSec16;
    uint8_t  BPB_Media;
    uint16_t BPB_FATSz16;
    uint16_t BPB_SecPerTrk;
    uint16_t BPB_NumHeads;
    uint32_t BPB_HiddSec;
    uint32_t BPB_TotSec32;
    /* FAT32 extended fields */
    uint32_t BPB_FATSz32;
    uint16_t BPB_ExtFlags;
    uint16_t BPB_FSVer;
    uint32_t BPB_RootClus;
    uint16_t BPB_FSInfo;
    uint16_t BPB_BkBootSec;
    uint8_t  BPB_Reserved[12];
    uint8_t  BS_DrvNum;
    uint8_t  BS_Reserved1;
    uint8_t  BS_BootSig;
    uint32_t BS_VolID;
    uint8_t  BS_VolLab[11];
    uint8_t  BS_FilSysType[8];
} bpb_t;

/* Directory entry (32 bytes). */
typedef struct __attribute__((packed)) {
    uint8_t  DIR_Name[11];
    uint8_t  DIR_Attr;
    uint8_t  DIR_NTRes;
    uint8_t  DIR_CrtTimeTenth;
    uint16_t DIR_CrtTime;
    uint16_t DIR_CrtDate;
    uint16_t DIR_LstAccDate;
    uint16_t DIR_FstClusHI;
    uint16_t DIR_WrtTime;
    uint16_t DIR_WrtDate;
    uint16_t DIR_FstClusLO;
    uint32_t DIR_FileSize;
} dentry_t;

/* State for a mounted image. */
typedef struct {
    FILE    *fp;
    char    *image_name;      /* basename of the image, used in the prompt */
    bpb_t    bpb;

    /* Derived layout values */
    uint64_t image_size;      /* bytes */
    uint32_t first_fat_sector;
    uint32_t first_data_sector;
    uint32_t data_sectors;
    uint32_t total_clusters;  /* clusters in the data region */
    uint32_t fat_entries;     /* 32-bit entries in one FAT */
    uint32_t cluster_size;    /* bytes per cluster */

    /* Navigation state */
    uint32_t cwd_cluster;
    char    *cwd_path;        /* "" for root, otherwise "DIR/SUBDIR" */
} fat32_t;

int  fat32_mount(fat32_t *fs, const char *path);
void fat32_unmount(fat32_t *fs);
void fat32_info(const fat32_t *fs);

/* Byte offset of the first sector of a data cluster. */
uint64_t fat32_cluster_offset(const fat32_t *fs, uint32_t cluster);

/* --- FAT / directory helpers --- */

#define ATTR_READ_ONLY 0x01
#define ATTR_HIDDEN    0x02
#define ATTR_SYSTEM    0x04
#define ATTR_VOLUME_ID 0x08
#define ATTR_DIRECTORY 0x10
#define ATTR_ARCHIVE   0x20
#define ATTR_LONG_NAME 0x0F

#define FAT32_EOC      0x0FFFFFF8   /* values >= this mark end of chain */
#define FAT32_MASK     0x0FFFFFFF

/* Next cluster in the chain, or a value >= FAT32_EOC at the end. */
uint32_t fat32_next_cluster(const fat32_t *fs, uint32_t cluster);

/* First data cluster stored in a directory entry. */
uint32_t fat32_entry_cluster(const dentry_t *e);

/* Turns an 8.3 name ("HELLO   TXT") into its display form ("HELLO.TXT").
 * out must hold at least 13 bytes. */
void fat32_format_name(const dentry_t *e, char out[13]);

/* Calls cb for each live short-name entry in the directory starting at
 * dir_cluster. This skips deleted, long-name and volume-label entries.
 * Returns 1 if cb stopped early (cb returned nonzero), 0 if the walk
 * finished, or -1 on I/O error. */
typedef int (*fat32_dir_cb)(const dentry_t *e, void *ctx);
int fat32_walk_dir(const fat32_t *fs, uint32_t dir_cluster,
                   fat32_dir_cb cb, void *ctx);

/* Looks up name (case-insensitive) in a directory. 0 if found, -1 if not. */
int fat32_find(const fat32_t *fs, uint32_t dir_cluster,
               const char *name, dentry_t *out);

/* Like fat32_find, but also gives the byte offset of the entry in the image
 * so it can be rewritten or deleted in place. 0 if found, -1 if not. */
int fat32_locate(const fat32_t *fs, uint32_t dir_cluster, const char *name,
                 dentry_t *out, uint64_t *where);

/* Cluster of a directory's parent (the root is its own parent). */
uint32_t fat32_parent_cluster(const fat32_t *fs, uint32_t dir_cluster);

/* --- commands --- */
void fat32_ls(const fat32_t *fs);
int  fat32_cd(fat32_t *fs, const char *path);
