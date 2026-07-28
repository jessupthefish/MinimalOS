#ifndef FS_H
#define FS_H

#include <stdint.h>
#include <stddef.h>
#include "disk.h"

#define MAX_FILES 16
#define FILE_TABLE_SECTOR 100

//File entry
typedef struct {
    char name[32];
    uint32_t start_sector;
    uint32_t size_bytes;
} FileEntry;

//File table (defined once in kernel.c via fs_init)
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
int fs_init();
FileEntry* find_file(const char *name);
FILE* fopen(const char *filename, const char *mode);
size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
int fseek(FILE *stream, long offset, int whence);
long ftell(FILE *stream);
int fclose(FILE *stream);
void fs_list(void (*callback)(const char *name, uint32_t size));

#ifdef FS_IMPLEMENTATION

FileEntry file_table[MAX_FILES];
int num_files = 0;
FILE open_files[4];

int fs_init() {
    uint8_t buffer[512];
    disk_read_sector(FILE_TABLE_SECTOR, buffer);

    num_files = *(uint32_t*)buffer;

    if (num_files > MAX_FILES) {
        num_files = 0;
        return -1;
    }

    FileEntry *entries = (FileEntry*)(buffer + 4);
    for (int i = 0; i < num_files; i++) {
        file_table[i] = entries[i];
    }

    return 0;
}

FileEntry* find_file(const char *name) {
    for (int i = 0; i < num_files; i++) {
        const char *s1 = name;
        const char *s2 = file_table[i].name;
        int match = 1;

        while (*s1 && *s2) {
            if (*s1 != *s2) {
                match = 0;
                break;
            }
            s1++;
            s2++;
        }

        if (match && *s1 == *s2) {
            return &file_table[i];
        }
    }
    return NULL;
}

FILE* fopen(const char *filename, const char *mode) {
    (void)mode;

    FileEntry *entry = find_file(filename);
    if (!entry) {
        return NULL;
    }

    for (int i = 0; i < 4; i++) {
        if (!open_files[i].valid) {
            open_files[i].entry = entry;
            open_files[i].position = 0;
            open_files[i].valid = 1;
            return &open_files[i];
        }
    }

    return NULL;
}

size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream) {
    if (!stream || !stream->valid) {
        return 0;
    }

    uint32_t total_bytes = size * nmemb;
    uint32_t bytes_left = stream->entry->size_bytes - stream->position;

    if (total_bytes > bytes_left) {
        total_bytes = bytes_left;
    }

    uint32_t bytes_read = 0;
    uint8_t *dest = (uint8_t*)ptr;
    uint8_t sector_buffer[512];

    while (bytes_read < total_bytes) {
        uint32_t file_offset = stream->position + bytes_read;
        uint32_t sector = stream->entry->start_sector + (file_offset / 512);
        uint32_t offset_in_sector = file_offset % 512;
        uint32_t remaining = total_bytes - bytes_read;

        /* Fast path: sector-aligned with at least one whole sector to go.
         * Read straight into the caller's buffer, which skips both the bounce
         * buffer and the byte-at-a-time copy, and pulls up to 256 sectors per
         * ATA command instead of one. The model load is almost entirely this
         * path: 58 MB goes from ~118,800 commands to ~465. */
        if (offset_in_sector == 0 && remaining >= 512) {
            uint32_t whole = remaining / 512;
            uint8_t count;

            if (whole > 256) whole = 256;               /* one command's max */
            count = (whole == 256) ? 0 : (uint8_t)whole; /* 0 encodes 256 */

            if (disk_read_sectors(sector, count, dest + bytes_read) != 0)
                break;                                   /* drive error */

            bytes_read += whole * 512;
            continue;
        }

        /* Slow path: a partial sector at either end of the request. */
        disk_read_sector(sector, sector_buffer);

        uint32_t bytes_to_copy = 512 - offset_in_sector;
        if (bytes_to_copy > remaining) {
            bytes_to_copy = remaining;
        }

        for (uint32_t i = 0; i < bytes_to_copy; i++) {
            dest[bytes_read++] = sector_buffer[offset_in_sector + i];
        }
    }

    stream->position += bytes_read;
    return bytes_read / size;
}

int fseek(FILE *stream, long offset, int whence) {
    if (!stream || !stream->valid) {
        return -1;
    }

    if (whence == 0) {
        stream->position = offset;
    } else if (whence == 1) {
        stream->position += offset;
    } else if (whence == 2) {
        stream->position = stream->entry->size_bytes + offset;
    }

    return 0;
}

long ftell(FILE *stream) {
    if (!stream || !stream->valid) {
        return -1;
    }
    return stream->position;
}

int fclose(FILE *stream) {
    if (!stream || !stream->valid) {
        return -1;
    }
    stream->valid = 0;
    return 0;
}

void fs_list(void (*callback)(const char *name, uint32_t size)) {
    for (int i = 0; i < num_files; i++) {
        callback(file_table[i].name, file_table[i].size_bytes);
    }
}

#endif //FS_IMPLEMENTATION

#endif //FS_H
