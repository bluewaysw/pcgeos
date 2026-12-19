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

void zMemUnlockBlocks(ZBlock *blocks, word count);
void zMemFreeBlocks(const ZMemory *owner, ZBlock *blocks, word count);

#define ZMEM_WINDOW  0
#define ZMEM_PREV    1
#define ZMEM_HEAD    2
#define ZMEM_PENDING 3
#define ZMEM_DEFLATE_BLOCKS 4

/* Encoder work set: 16-bit Pos, four bytes per symbol slot. */
/* The pending block gets pendingExtra more bytes (a multiple of 4) for */
/* codec data after the pending bytes, e.g. the deflate Huffman trees. */
/* Window and pending are mandatory, the prev/head hash pair is optional. */
/* windowBits 9..14 and memLevel 1..7 are validated by deflateInit2_. */
/* Allocates all requested blocks or none; descriptors must be empty. */
int zMemAllocDeflateWork(const ZMemory *owner, ZBlock *blocks,
                         int windowBits, int memLevel, word pendingExtra,
                         Boolean hashes);
/* Clone the work blocks; on failure dest is empty and source unchanged. */
int zMemCopyDeflateWork(const ZMemory *owner, ZBlock *dest, ZBlock *source,
                        int windowBits, int memLevel, word pendingExtra);

/* Stable pointer defaults, retained for the public z_stream callbacks. */
voidpf zcalloc(voidpf opaque, uInt items, uInt size);
void zcfree(voidpf opaque, voidpf ptr);

#endif
