#include "fs.h"
#include "../drivers/disk.h"

FileEntry file_table[MAX_FILES];
int num_files = 0;
FILE open_files[4];

int fs_init(void) {
    uint8_t buffer[512];
    if (disk_read_sector(FILE_TABLE_SECTOR, buffer) != 0) {
        num_files = 0;
        return -1;
    }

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

    // find-a-free-slot-then-claim-it is a classic check-then-act race once
    // two tasks can both be inside fopen() (post-Phase-7 preemption) - guard
    // it so a slot can't be claimed by two callers at once.
    asm volatile("cli");
    for (int i = 0; i < 4; i++) {
        if (!open_files[i].valid) {
            open_files[i].entry = entry;
            open_files[i].position = 0;
            open_files[i].valid = 1;
            asm volatile("sti");
            return &open_files[i];
        }
    }
    asm volatile("sti");

    return NULL;
}

size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream) {
    if (!stream || !stream->valid) {
        return 0;
    }

    if (stream->position >= stream->entry->size_bytes) {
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

        if (disk_read_sector(sector, sector_buffer) != 0) {
            break; // disk error: stop and return what's been read so far
        }

        uint32_t bytes_to_copy = 512 - offset_in_sector;
        if (bytes_to_copy > (total_bytes - bytes_read)) {
            bytes_to_copy = total_bytes - bytes_read;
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

    long new_position;
    if (whence == 0) {
        new_position = offset;
    } else if (whence == 1) {
        new_position = (long)stream->position + offset;
    } else if (whence == 2) {
        new_position = (long)stream->entry->size_bytes + offset;
    } else {
        return -1;
    }

    if (new_position < 0 || new_position > (long)stream->entry->size_bytes) {
        return -1;
    }

    stream->position = (uint32_t)new_position;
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
