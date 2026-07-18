#ifndef FS_H
#define FS_H

#include <stdint.h>
#include <stddef.h>

#define MAX_FILES 16
// Sector 100 used to be safely past the kernel when it loaded at 0x1000 with
// a 52-sector cap; now that the kernel loads at 1MB via boot/stage2.asm with
// room for up to 900 sectors (see the Makefile), the file table has to move
// further out so a growing kernel image can never collide with it on disk.
#define FILE_TABLE_SECTOR 1000

//File entry
typedef struct {
    char name[32];
    uint32_t start_sector;
    uint32_t size_bytes;
} FileEntry;

extern FileEntry file_table[MAX_FILES];
extern int num_files;

//File handle
typedef struct {
    FileEntry *entry;
    uint32_t position;
    int valid;
} FILE;

extern FILE open_files[4];

//Filesystem API
int fs_init(void);
FileEntry* find_file(const char *name);
FILE* fopen(const char *filename, const char *mode);
size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
int fseek(FILE *stream, long offset, int whence);
long ftell(FILE *stream);
int fclose(FILE *stream);
void fs_list(void (*callback)(const char *name, uint32_t size));

#endif
