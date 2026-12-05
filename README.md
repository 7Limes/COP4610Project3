# FAT32 File System Utility

A shell-like utility for mounting a FAT32 disk image and navigating, creating, reading, writing, and deleting its files and directories.

## Group Members
- **Miles Burkart**
- **Chamee Nernginn**
- **Upi Shanker**

## Division of Labor

### Part 1: Mounting the Image
- **Responsibilities**: Loading and mounting the image from the FAT32 image file
- **Assigned to**: Miles

### Part 2: Navigation
- **Responsibilities**: Implement `cd` and `ls` commands
- **Assigned to**: Miles

### Part 3: Create
- **Responsibilities**: Implement `mkdir` and `creat` commands
- **Assigned to**: Chamee

### Part 4: Read
- **Responsibilities**: Implement `open`, `close`, `lsof`, `lseek`, and `read` commands
- **Assigned to**: Chamee

### Part 5: Update
- **Responsibilities**: Implement `write` and `mv` commands
- **Assigned to**: Upi

### Part 6: Delete
- **Responsibilities**: Implement `rm` and `rmdir` commands
- **Assigned to**: Upi

## File Listing
```
filesys/
│
├── src/
│ ├── create.c
│ ├── delete.c
│ ├── fat32.c
│ ├── filesys.c
│ ├── lexer.c
│ ├── read.c
│ └── update.c
│
├── include/
│ ├── create.h
│ ├── delete.h
│ ├── fat32.h
│ ├── lexer.h
│ ├── read.h
│ └── update.h
│
├── README.md
└── Makefile
```
## How to Compile & Execute

### Requirements

- **Compiler**: `gcc`

### Compilation
```bash
make
```
This will build the executable at `bin/filesys`

### Execution
```bash
make run
```
This will run the program.
