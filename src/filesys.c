#include "fat32.h"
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
        } else {
            printf("Error: unknown command '%s'\n", cmd);
        }

        free_tokens(tokens);
    }

    fat32_unmount(&fs);
    return 0;
}
