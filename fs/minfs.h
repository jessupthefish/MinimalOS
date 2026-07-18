#ifndef MINFS_H
#define MINFS_H

#include <stdint.h>
#include <stddef.h>

#define MINFS_TYPE_FILE 0
#define MINFS_TYPE_DIR  1

#define MINFS_MAX_NAME 27 // + 1 null terminator = 28-byte name field
#define MINFS_ROOT_INODE 1

typedef struct {
    uint32_t inode;
    uint8_t type;
    char name[MINFS_MAX_NAME + 1];
    uint32_t size;
} minfs_dirinfo_t;

// Mounts MinFS from its reserved disk region (see fs/minfs.c for the exact
// LBA range). Formats fresh (superblock + bitmap + inode table + empty
// root directory) if the superblock magic isn't found - first-boot
// experience needs no separate "mkfs" step.
int minfs_init(void);

// Directory operations, root-directory-only in this pass (no subdirectory
// traversal in the shell yet - see docs/PROGRESS.md for the scope note).
// Returns the new inode number, or 0 on failure (0 is never a valid inode -
// it's the fixed "table slot free" sentinel).
uint32_t minfs_create(uint32_t dir_inode, const char *name, uint8_t type);
int minfs_unlink(uint32_t dir_inode, const char *name);
uint32_t minfs_lookup(uint32_t dir_inode, const char *name);

// Lists dir_inode's entries via callback(name, inode, type, size) for each.
void minfs_readdir(uint32_t dir_inode, void (*callback)(const minfs_dirinfo_t *info));

// File I/O against a raw inode number (no FILE* handle table in this pass -
// callers pass the inode they got from minfs_lookup/minfs_create).
int minfs_read(uint32_t inode, uint32_t offset, void *buf, uint32_t len);
int minfs_write(uint32_t inode, uint32_t offset, const void *buf, uint32_t len);
uint32_t minfs_size(uint32_t inode);
uint8_t minfs_type(uint32_t inode); // MINFS_TYPE_FILE or MINFS_TYPE_DIR; MINFS_TYPE_FILE for an invalid inode

#endif
