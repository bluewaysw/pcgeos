/* Private PC/GEOS zlib memory interface, modernization phase 6.
 * Not part of CInclude/zlib.h or the exported ABI.
 */
#ifndef Z_MEMORY_H
#define Z_MEMORY_H

#include <geos.h>
#include <heap.h>
#include <zlib.h>

/* Owner is stable for the whole stream. Do not change callbacks after init. */
typedef struct {
    alloc_func alloc;
    free_func release;
    voidpf opaque;
    Boolean nativeBlocks;
} ZMemory;

/* Zero-initialize before allocation. Size == 0 denotes an empty block.
 * For native blocks pointer is valid only while locked; for callback blocks
 * it is the stable allocation address. Access only through zMemLockBlock().
 * Descriptors are owning objects: never copy them by assignment.
 */
typedef struct {
    MemHandle handle;
    voidpf pointer;
    word size;
    Boolean locked;
} ZBlock;

/* Preserve the legacy default-callback and opaque rules. A stream with any
 * supplied callback uses the callback backend, even if a default is supplied
 * explicitly. Copy the owner into the private stable state after init.
 */
void zMemInit(ZMemory *owner, z_streamp stream);
voidpf zMemAllocState(const ZMemory *owner, word size);
void zMemFreeState(const ZMemory *owner, voidpf state);

int zMemAllocBlock(const ZMemory *owner, ZBlock *block,
                   uInt items, uInt itemSize, Boolean clear);
voidpf zMemLockBlock(ZBlock *block);
void zMemUnlockBlock(ZBlock *block);
void zMemFreeBlock(const ZMemory *owner, ZBlock *block);

/* Transactional acquisition of views; on failure no acquired lock remains.
 * The caller may use blocks[i].pointer only after success, until unlock.
 * Each descriptor must be allocated and unlocked before entry.
 */
int zMemLockBlocks(ZBlock *blocks, word count);
void zMemUnlockBlocks(ZBlock *blocks, word count);
void zMemFreeBlocks(const ZMemory *owner, ZBlock *blocks, word count);
/* Copy between already allocated, distinct, unlocked equal-sized blocks. */
int zMemCopyBlock(ZBlock *dest, ZBlock *source);

#define ZMEM_WINDOW  0
#define ZMEM_PREV    1
#define ZMEM_HEAD    2
#define ZMEM_PENDING 3
#define ZMEM_DEFLATE_BLOCKS 4

/* Classic deflate overlay, 16-bit Pos and four bytes per symbol slot.
 * Raw/wrapped mode is handled by the codec; pass positive windowBits here.
 * Allocates all four blocks or none; descriptors must initially be empty.
 */
int zMemDeflateSizes(int windowBits, int memLevel, word *sizes);
int zMemAllocDeflate(const ZMemory *owner, ZBlock *blocks,
                     int windowBits, int memLevel);
/* Clone only the four work blocks. State/pending offsets remain codec-owned.
 * On failure destination descriptors are empty and source is unchanged.
 */
int zMemCopyDeflate(const ZMemory *owner, ZBlock *dest, ZBlock *source,
                    int windowBits, int memLevel);

/* Sparse encoder work set: window/pending mandatory, hash pair optional.
 * These helpers leave the phase-6 all-four-block interface unchanged. */
int zMemAllocDeflateWork(const ZMemory *owner, ZBlock *blocks,
                         int windowBits, int memLevel, Boolean hashes);
int zMemCopyDeflateWork(const ZMemory *owner, ZBlock *dest, ZBlock *source,
                        int windowBits, int memLevel);

/* Stable pointer defaults, retained for the public z_stream callbacks. */
voidpf zcalloc(voidpf opaque, uInt items, uInt size);
void zcfree(voidpf opaque, voidpf ptr);

#endif
