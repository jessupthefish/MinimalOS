#include "minfs.h"
#include "../drivers/disk.h"
#include "../lib/string.h"

// MinFS occupies a fixed disk region well clear of the existing bundled
// read-only assets (test.txt/stories15m.bin/tokenizer.bin, which stay on
// the flat file-table mechanism in fs/fs.c unchanged - migrating them into
// MinFS too was scoped out this pass, see docs/PROGRESS.md). tokenizer.bin
// ends around LBA 120848; MinFS starts at 140000 with a big margin, and its
// 60000-sector span (140000-200000) stays comfortably inside the 100MB
// (204800-sector) disk image.
#define MINFS_START_LBA      140000
#define MINFS_TOTAL_SECTORS  60000
#define MINFS_MAGIC          0x4D494E46 // "MINF"
#define MINFS_INODE_MAGIC    0x494E4F44 // "INOD"

typedef struct {
    uint32_t magic;
    uint32_t total_blocks;
    uint32_t bitmap_start;      // relative sector
    uint32_t bitmap_sectors;
    uint32_t inode_table_start; // relative sector
    uint32_t inode_count;
    uint32_t data_start;        // relative sector
    uint32_t root_inode;
} minfs_superblock_t;

// 64 bytes - 8 inodes per 512-byte sector exactly. Every field is uint32_t
// so there's no implicit compiler padding to account for.
typedef struct {
    uint32_t magic;   // 0 = free slot, MINFS_INODE_MAGIC = in use
    uint32_t type;
    uint32_t size;    // bytes
    uint32_t direct[12];
    uint32_t indirect; // single indirect block, 0 = unused
} minfs_inode_t;

// 36 bytes. Directories are regular files whose data is a packed array of
// these - "directories as files" falls out of reusing minfs_read/write.
typedef struct {
    uint32_t inode; // 0 = free/unused slot
    uint32_t type;
    char name[MINFS_MAX_NAME + 1];
} minfs_dirent_t;

static minfs_superblock_t sb;

// Both cached fully in memory (16KB each) for simplicity and speed - block
// allocation and inode lookups would otherwise mean a disk round-trip per
// bit/entry checked. Write-through: the in-memory copy and the one on-disk
// sector it maps to are updated together on every mutation, so a crash
// mid-operation loses at most the operation in flight, not prior state.
static uint8_t bitmap_cache[32 * 512];
static minfs_inode_t inode_cache[256];

static void block_read(uint32_t block, void *buf) {
    disk_read_sector(MINFS_START_LBA + sb.data_start + block, buf);
}

static void block_write(uint32_t block, const void *buf) {
    disk_write_sector(MINFS_START_LBA + sb.data_start + block, buf);
}

static void inode_flush(uint32_t inum) {
    uint32_t per_sector = 512 / sizeof(minfs_inode_t);
    uint32_t sector = inum / per_sector;
    disk_write_sector(MINFS_START_LBA + sb.inode_table_start + sector,
                       &inode_cache[sector * per_sector]);
}

static void bitmap_flush(uint32_t byte_idx) {
    uint32_t sector = byte_idx / 512;
    disk_write_sector(MINFS_START_LBA + sb.bitmap_start + sector,
                       &bitmap_cache[sector * 512]);
}

// Block 0 is deliberately never allocated, so a stored pointer value of 0
// unambiguously means "not allocated yet" - avoids off-by-one bookkeeping
// that a "block+1" convention would need everywhere else.
static uint32_t alloc_block(void) {
    for (uint32_t i = 1; i < sb.total_blocks; i++) {
        uint32_t byte_idx = i / 8;
        uint32_t bit_idx = i % 8;
        if (!((bitmap_cache[byte_idx] >> bit_idx) & 1)) {
            bitmap_cache[byte_idx] |= (uint8_t)(1 << bit_idx);
            bitmap_flush(byte_idx);
            return i;
        }
    }
    return 0; // out of space
}

static void free_block(uint32_t block) {
    if (block == 0) return;
    uint32_t byte_idx = block / 8;
    uint32_t bit_idx = block % 8;
    bitmap_cache[byte_idx] &= (uint8_t)~(1 << bit_idx);
    bitmap_flush(byte_idx);
}

static uint32_t alloc_inode(void) {
    for (uint32_t i = 1; i < sb.inode_count; i++) { // 0 reserved/unused
        if (inode_cache[i].magic != MINFS_INODE_MAGIC) {
            return i;
        }
    }
    return 0;
}

// Returns the data block number for the n-th block of inode, allocating it
// (and any indirect block needed to address it) if allocate is set and it
// doesn't exist yet. Returns 0 if not found/not allocated/beyond max size.
static uint32_t inode_get_block(minfs_inode_t *inode, uint32_t n, int allocate) {
    if (n < 12) {
        if (inode->direct[n] == 0 && allocate) {
            inode->direct[n] = alloc_block();
        }
        return inode->direct[n];
    }

    n -= 12;
    if (n >= 128) {
        return 0; // beyond max file size (12 + 128 blocks = ~70KB)
    }

    if (inode->indirect == 0) {
        if (!allocate) {
            return 0;
        }
        inode->indirect = alloc_block();
        if (inode->indirect == 0) {
            return 0;
        }
        uint32_t zero_buf[128];
        memset(zero_buf, 0, sizeof(zero_buf));
        block_write(inode->indirect, zero_buf);
    }

    uint32_t indirect_buf[128];
    block_read(inode->indirect, indirect_buf);
    if (indirect_buf[n] == 0 && allocate) {
        indirect_buf[n] = alloc_block();
        block_write(inode->indirect, indirect_buf);
    }
    return indirect_buf[n];
}

static void format(void) {
    sb.magic = MINFS_MAGIC;
    sb.bitmap_start = 1;
    sb.bitmap_sectors = 32;
    sb.inode_table_start = 33;
    sb.inode_count = 256;
    sb.data_start = 65;
    sb.total_blocks = MINFS_TOTAL_SECTORS - sb.data_start;
    sb.root_inode = MINFS_ROOT_INODE;

    memset(bitmap_cache, 0, sizeof(bitmap_cache));
    memset(inode_cache, 0, sizeof(inode_cache));

    uint8_t sb_buf[512];
    memset(sb_buf, 0, sizeof(sb_buf));
    memcpy(sb_buf, &sb, sizeof(sb));
    disk_write_sector(MINFS_START_LBA, sb_buf);

    for (uint32_t s = 0; s < sb.bitmap_sectors; s++) {
        disk_write_sector(MINFS_START_LBA + sb.bitmap_start + s, &bitmap_cache[s * 512]);
    }

    uint32_t per_sector = 512 / sizeof(minfs_inode_t);
    uint32_t inode_sectors = sb.inode_count / per_sector;
    for (uint32_t s = 0; s < inode_sectors; s++) {
        disk_write_sector(MINFS_START_LBA + sb.inode_table_start + s,
                           &inode_cache[s * per_sector]);
    }

    inode_cache[MINFS_ROOT_INODE].magic = MINFS_INODE_MAGIC;
    inode_cache[MINFS_ROOT_INODE].type = MINFS_TYPE_DIR;
    inode_cache[MINFS_ROOT_INODE].size = 0;
    inode_flush(MINFS_ROOT_INODE);
}

int minfs_init(void) {
    uint8_t sb_buf[512];
    disk_read_sector(MINFS_START_LBA, sb_buf);
    memcpy(&sb, sb_buf, sizeof(sb));

    if (sb.magic != MINFS_MAGIC) {
        format();
        return 1; // formatted fresh
    }

    for (uint32_t s = 0; s < sb.bitmap_sectors; s++) {
        disk_read_sector(MINFS_START_LBA + sb.bitmap_start + s, &bitmap_cache[s * 512]);
    }

    uint32_t per_sector = 512 / sizeof(minfs_inode_t);
    uint32_t inode_sectors = sb.inode_count / per_sector;
    for (uint32_t s = 0; s < inode_sectors; s++) {
        disk_read_sector(MINFS_START_LBA + sb.inode_table_start + s,
                          &inode_cache[s * per_sector]);
    }
    return 0; // mounted existing
}

int minfs_read(uint32_t inum, uint32_t offset, void *buf, uint32_t len) {
    if (inum == 0 || inum >= sb.inode_count) {
        return -1;
    }
    minfs_inode_t *inode = &inode_cache[inum];
    if (inode->magic != MINFS_INODE_MAGIC) {
        return -1;
    }
    if (offset >= inode->size) {
        return 0;
    }
    if (offset + len > inode->size) {
        len = inode->size - offset;
    }

    uint8_t *dest = (uint8_t*)buf;
    uint32_t done = 0;
    while (done < len) {
        uint32_t pos = offset + done;
        uint32_t block = inode_get_block(inode, pos / 512, 0);
        uint32_t block_off = pos % 512;
        uint8_t block_buf[512];
        if (block == 0) {
            memset(block_buf, 0, sizeof(block_buf)); // sparse region
        } else {
            block_read(block, block_buf);
        }
        uint32_t chunk = 512 - block_off;
        if (chunk > len - done) {
            chunk = len - done;
        }
        memcpy(dest + done, block_buf + block_off, chunk);
        done += chunk;
    }
    return (int)done;
}

int minfs_write(uint32_t inum, uint32_t offset, const void *buf, uint32_t len) {
    if (inum == 0 || inum >= sb.inode_count) {
        return -1;
    }
    minfs_inode_t *inode = &inode_cache[inum];
    if (inode->magic != MINFS_INODE_MAGIC) {
        return -1;
    }

    const uint8_t *src = (const uint8_t*)buf;
    uint32_t done = 0;
    while (done < len) {
        uint32_t pos = offset + done;
        uint32_t block = inode_get_block(inode, pos / 512, 1);
        if (block == 0) {
            break; // out of space, or beyond max file size
        }
        uint32_t block_off = pos % 512;
        uint32_t chunk = 512 - block_off;
        if (chunk > len - done) {
            chunk = len - done;
        }
        uint8_t block_buf[512];
        if (block_off != 0 || chunk < 512) {
            block_read(block, block_buf); // partial write: keep existing bytes
        }
        memcpy(block_buf + block_off, src + done, chunk);
        block_write(block, block_buf);
        done += chunk;
    }

    if (offset + done > inode->size) {
        inode->size = offset + done;
    }
    inode_flush(inum);
    return (int)done;
}

uint32_t minfs_size(uint32_t inode) {
    if (inode == 0 || inode >= sb.inode_count) {
        return 0;
    }
    return inode_cache[inode].size;
}

uint8_t minfs_type(uint32_t inode) {
    if (inode == 0 || inode >= sb.inode_count) {
        return MINFS_TYPE_FILE;
    }
    return (uint8_t)inode_cache[inode].type;
}

uint32_t minfs_lookup(uint32_t dir_inode, const char *name) {
    minfs_inode_t *dir = &inode_cache[dir_inode];
    uint32_t count = dir->size / sizeof(minfs_dirent_t);
    for (uint32_t e = 0; e < count; e++) {
        minfs_dirent_t entry;
        minfs_read(dir_inode, e * sizeof(entry), &entry, sizeof(entry));
        if (entry.inode != 0 && strcmp(entry.name, name) == 0) {
            return entry.inode;
        }
    }
    return 0;
}

uint32_t minfs_create(uint32_t dir_inode, const char *name, uint8_t type) {
    if (minfs_lookup(dir_inode, name) != 0) {
        return 0; // already exists
    }

    uint32_t new_inum = alloc_inode();
    if (new_inum == 0) {
        return 0;
    }

    inode_cache[new_inum].magic = MINFS_INODE_MAGIC;
    inode_cache[new_inum].type = type;
    inode_cache[new_inum].size = 0;
    memset(inode_cache[new_inum].direct, 0, sizeof(inode_cache[new_inum].direct));
    inode_cache[new_inum].indirect = 0;
    inode_flush(new_inum);

    minfs_dirent_t entry;
    entry.inode = new_inum;
    entry.type = type;
    strncpy(entry.name, name, MINFS_MAX_NAME);
    entry.name[MINFS_MAX_NAME] = '\0';

    minfs_inode_t *dir = &inode_cache[dir_inode];
    uint32_t count = dir->size / sizeof(entry);
    uint32_t slot = count; // default: append at end

    for (uint32_t e = 0; e < count; e++) {
        minfs_dirent_t existing;
        minfs_read(dir_inode, e * sizeof(entry), &existing, sizeof(entry));
        if (existing.inode == 0) {
            slot = e; // reuse a slot left behind by a prior unlink
            break;
        }
    }

    minfs_write(dir_inode, slot * sizeof(entry), &entry, sizeof(entry));
    return new_inum;
}

int minfs_unlink(uint32_t dir_inode, const char *name) {
    minfs_inode_t *dir = &inode_cache[dir_inode];
    uint32_t count = dir->size / sizeof(minfs_dirent_t);

    for (uint32_t e = 0; e < count; e++) {
        minfs_dirent_t entry;
        minfs_read(dir_inode, e * sizeof(entry), &entry, sizeof(entry));
        if (entry.inode == 0 || strcmp(entry.name, name) != 0) {
            continue;
        }

        minfs_inode_t *target = &inode_cache[entry.inode];
        for (int d = 0; d < 12; d++) {
            if (target->direct[d]) {
                free_block(target->direct[d]);
                target->direct[d] = 0;
            }
        }
        if (target->indirect) {
            uint32_t indirect_buf[128];
            block_read(target->indirect, indirect_buf);
            for (int i = 0; i < 128; i++) {
                if (indirect_buf[i]) {
                    free_block(indirect_buf[i]);
                }
            }
            free_block(target->indirect);
            target->indirect = 0;
        }
        target->magic = 0;
        target->size = 0;
        inode_flush(entry.inode);

        entry.inode = 0;
        minfs_write(dir_inode, e * sizeof(entry), &entry, sizeof(entry));
        return 0;
    }
    return -1;
}

void minfs_readdir(uint32_t dir_inode, void (*callback)(const minfs_dirinfo_t *info)) {
    minfs_inode_t *dir = &inode_cache[dir_inode];
    uint32_t count = dir->size / sizeof(minfs_dirent_t);

    for (uint32_t e = 0; e < count; e++) {
        minfs_dirent_t entry;
        minfs_read(dir_inode, e * sizeof(entry), &entry, sizeof(entry));
        if (entry.inode == 0) {
            continue;
        }
        minfs_dirinfo_t info;
        info.inode = entry.inode;
        info.type = (uint8_t)entry.type;
        strncpy(info.name, entry.name, MINFS_MAX_NAME);
        info.name[MINFS_MAX_NAME] = '\0';
        info.size = inode_cache[entry.inode].size;
        callback(&info);
    }
}
