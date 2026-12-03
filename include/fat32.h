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
