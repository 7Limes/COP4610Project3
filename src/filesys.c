#include "fat32.h"
#include "create.h"
#include "read.h"
#include "lexer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_prompt(const fat32_t *fs)
{
    if (fs->cwd_path[0] == '\0')
        printf("%s/> ", fs->image_name);
    else
        printf("%s/%s/> ", fs->image_name, fs->cwd_path);
    fflush(stdout);
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s [FAT32 IMAGE]\n", argv[0]);
        return 1;
    }

    fat32_t fs;
    if (fat32_mount(&fs, argv[1]) != 0)
        return 1;

    open_files_t opened = {0};

    while (1) {
        print_prompt(&fs);

        char *input = get_input();
        if (input[0] == '\0' && feof(stdin)) {   /* Ctrl-D / end of input */
            free(input);
            printf("\n");
            break;
        }

        tokenlist *tokens = get_tokens(input);
        free(input);

        if (tokens->size == 0) {
            free_tokens(tokens);
            continue;
        }

        const char *cmd = tokens->items[0];
        if (strcmp(cmd, "exit") == 0) {
            free_tokens(tokens);
            break;
        } else if (strcmp(cmd, "info") == 0) {
            fat32_info(&fs);
        } else if (strcmp(cmd, "ls") == 0) {
            fat32_ls(&fs);
        } else if (strcmp(cmd, "cd") == 0) {
            if (tokens->size != 2)
                printf("Usage: cd [DIRNAME]\n");
            else
                fat32_cd(&fs, tokens->items[1]);
        } else if (strcmp(cmd, "creat") == 0) {
            if (tokens->size != 2)
                printf("Usage: creat [FILENAME]\n");
            else
                fat32_creat(&fs, tokens->items[1]);
        } else if (strcmp(cmd, "mkdir") == 0) {
            if (tokens->size != 2)
                printf("Usage: mkdir [DIRNAME]\n");
            else
                fat32_mkdir(&fs, tokens->items[1]);
        } else if (strcmp(cmd, "open") == 0) {
            if (tokens->size != 3)
                printf("Usage: open [FILENAME] [FLAGS]\n");
            else
                fat32_open(&fs, &opened, tokens->items[1], tokens->items[2]);
        } else if (strcmp(cmd, "close") == 0) {
            if (tokens->size != 2)
                printf("Usage: close [FILENAME]\n");
            else
                fat32_close(&fs, &opened, tokens->items[1]);
        } else if (strcmp(cmd, "lsof") == 0) {
            if (tokens->size != 1)
                printf("Usage: lsof\n");
            else
                fat32_lsof(&opened);
        } else if (strcmp(cmd, "lseek") == 0) {
            if (tokens->size != 3)
                printf("Usage: lseek [FILENAME] [OFFSET]\n");
            else
                fat32_lseek(&fs, &opened, tokens->items[1], tokens->items[2]);
        } else if (strcmp(cmd, "read") == 0) {
            if (tokens->size != 3)
                printf("Usage: read [FILENAME] [SIZE]\n");
            else
                fat32_read(&fs, &opened, tokens->items[1], tokens->items[2]);
        } else {
            printf("Error: unknown command '%s'\n", cmd);
        }

        free_tokens(tokens);
    }

    fat32_close_all(&opened);
    fat32_unmount(&fs);
    return 0;
}
