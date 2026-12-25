/* Private PC/GEOS zlib memory interface. */
/* It is not part of CInclude/zlib.h or of the exported ABI. */
#ifndef Z_MEMORY_H
#define Z_MEMORY_H

#include <geos.h>
#include <heap.h>
#include <zlib.h>

/* Allocation owner of a stream. It is stable for the whole stream: */
/* do not change the callbacks after the init. */
typedef struct {
    alloc_func alloc;
    free_func release;
    voidpf opaque;
    Boolean nativeBlocks;
} ZMemory;

/* Descriptor of one work block. Set it to zero before the allocation. */
/* Size 0 means an empty block. For a native block the pointer is valid */
/* only while the block is locked; for a callback block it is the stable */
/* allocation address. Get the pointer only through zMemLockBlock(). */
/* A descriptor owns its block: never copy it by assignment. */
typedef struct {
    MemHandle handle;   /* native block, else NullHandle */
    voidpf pointer;     /* valid while locked (native) or always (callback) */
    word size;          /* bytes, 0 = empty */
    Boolean locked;
} ZBlock;

/* Set the missing default callbacks of the stream and fill the owner. */
/* A stream with a callback from the caller uses the callback backend, */
/* also if the caller gives a default callback explicitly. Copy the owner */
/* into the private stable state after the init. */
void zMemInit(ZMemory *owner, z_streamp stream);

/* The stream state is a stable pointer allocation (zero-filled) */
voidpf zMemAllocState(const ZMemory *owner, word size);
void zMemFreeState(const ZMemory *owner, voidpf state);

/* Single work blocks: native movable blocks or callback allocations */
int zMemAllocBlock(const ZMemory *owner, ZBlock *block,
                   uInt items, uInt itemSize, Boolean clear);
voidpf zMemLockBlock(ZBlock *block);
void zMemUnlockBlock(ZBlock *block);
void zMemFreeBlock(const ZMemory *owner, ZBlock *block);

/* Bit of block i in the mask of zMemLockBlocks */
#define ZMEM_MASK(i) ((word)(1U << (i)))

/* Lock the blocks i of an array with bit i set in mask. Empty and */
/* already locked blocks are skipped. It returns Z_OK or Z_MEM_ERROR; after */
/* an error some blocks can be locked: unlock them with zMemUnlockBlocks. */
/* One call replaces one call per block. */
int zMemLockBlocks(ZBlock *blocks, word mask);

/* Unlock or free count blocks of an array, from the end to the start */
void zMemUnlockBlocks(ZBlock *blocks, word count);
void zMemFreeBlocks(const ZMemory *owner, ZBlock *blocks, word count);

/* Index of each deflate work block in the block array */
#define ZMEM_WINDOW  0
#define ZMEM_PREV    1
#define ZMEM_HEAD    2
#define ZMEM_PENDING 3
#define ZMEM_DEFLATE_BLOCKS 4

/* Allocate the deflate work blocks: 16-bit Pos values, four bytes per */
/* symbol slot. */
/* The pending block gets pendingExtra more bytes (a multiple of 4) for */
/* codec data after the pending bytes, e.g. the deflate Huffman trees. */
/* Window and pending are mandatory, the prev/head hash pair is optional. */
/* windowBits 9..14 and memLevel 1..7 are validated by deflateInit2_. */
/* It allocates all requested blocks or none. The descriptors must be empty. */
/* The blocks are not zero-filled. */
int zMemAllocDeflateWork(const ZMemory *owner, ZBlock *blocks,
                         int windowBits, int memLevel, word pendingExtra,
                         Boolean hashes);

/* Copy the work blocks. On failure dest is empty and source is not changed. */
int zMemCopyDeflateWork(const ZMemory *owner, ZBlock *dest, ZBlock *source,
                        int windowBits, int memLevel, word pendingExtra);

/* Default callbacks of z_stream (stable pointers) */
voidpf zcalloc(voidpf opaque, uInt items, uInt size);
void zcfree(voidpf opaque, voidpf ptr);

#endif
