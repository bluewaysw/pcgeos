/* PC/GEOS zlib memory management.
 * Default pointer allocator derived from zutil.c, Copyright (C) 1995-1998
 * Jean-loup Gailly. For distribution terms see zlib.h. Modified for PC/GEOS.
 */
#include "zmemory.h"
#include <resource.h>
#include <ec.h>
#include <timer.h>
#include <Ansi/stdlib.h>
#include <Ansi/string.h>

/* A GEOS heap block is at most one segment. Check before narrowing. */
#define ZMEM_MAX_BYTES 65535UL

/* Default allocation callback of z_stream. It makes up to 10 tries with a */
/* short sleep between them, as zlib 1.1.x. The native movable blocks below */
/* do not retry, they return the allocation error. */
voidpf zcalloc(voidpf opaque, uInt items, uInt size)
{
    unsigned retries = 10;
    voidpf mem;

    (void)opaque;
    if ((uLong)items * (uLong)size > ZMEM_MAX_BYTES)
        return Z_NULL;
    do {
        mem = (voidpf)calloc(items, size);
        if (mem != Z_NULL)
            return mem;
        if (--retries != 0)
            TimerSleep(30);
    } while (retries != 0);
    return Z_NULL;
}

/* Default free callback of z_stream */
void zcfree(voidpf opaque, voidpf ptr)
{
    (void)opaque;
    free(ptr);
}

/* The callbacks can be in movable code resources: call them through the */
/* cdecl trampoline. A host test calls them directly. */
#ifdef __GEOS__
typedef voidpf (*ZAllocCall)(voidpf, voidpf, uInt, uInt);
typedef void (*ZFreeCall)(voidpf, voidpf, voidpf);
#endif

/* Call the allocation callback of the owner */
static voidpf callAlloc(const ZMemory *owner, uInt items, uInt size)
{
#ifdef __GEOS__
    return ((ZAllocCall)ProcCallFixedOrMovable_cdecl)(
        owner->alloc, owner->opaque, items, size);
#else
    return owner->alloc(owner->opaque, items, size);
#endif
}

/* Call the free callback of the owner */
static void callFree(const ZMemory *owner, voidpf ptr)
{
#ifdef __GEOS__
    ((ZFreeCall)ProcCallFixedOrMovable_cdecl)(
        owner->release, owner->opaque, ptr);
#else
    owner->release(owner->opaque, ptr);
#endif
}

/* Set the default callbacks in the stream if necessary and fill the owner. */
/* Native blocks are used only if the caller gave no callback. */
void zMemInit(ZMemory *owner, z_streamp stream)
{
    owner->nativeBlocks = (stream->zalloc == Z_NULL &&
                           stream->zfree == Z_NULL);
    if (stream->zalloc == Z_NULL) {
        stream->zalloc = zcalloc;
        stream->opaque = Z_NULL;
    }
    if (stream->zfree == Z_NULL)
        stream->zfree = zcfree;
    owner->alloc = stream->zalloc;
    owner->release = stream->zfree;
    owner->opaque = stream->opaque;
}

/* Allocate the zero-filled stream state through the callback */
voidpf zMemAllocState(const ZMemory *owner, word size)
{
    voidpf ptr;

    if (size == 0)
        return Z_NULL;
    ptr = callAlloc(owner, 1, size);
    /* A client callback need not return zero-filled storage. */
    if (ptr != Z_NULL && !owner->nativeBlocks)
        memset(ptr, 0, size);
    return ptr;
}

/* Free the stream state. NULL is permitted. */
void zMemFreeState(const ZMemory *owner, voidpf state)
{
    if (state != Z_NULL)
        callFree(owner, state);
}

/* Allocate one work block of items * itemSize bytes into an empty */
/* descriptor. The block is not locked after the call. */
int zMemAllocBlock(const ZMemory *owner, ZBlock *block,
                   uInt items, uInt itemSize, Boolean clear)
{
    uLong bytes;
    MemHandle handle;
    voidpf ptr;

    if (block->size != 0)
        return Z_STREAM_ERROR;
    bytes = (uLong)items * (uLong)itemSize;
    if (bytes == 0 || bytes > ZMEM_MAX_BYTES)
        return Z_MEM_ERROR;

    if (owner->nativeBlocks) {
        /* No HAF_NO_ERR: allocation errors must reach the caller. */
        /* Sharable as the malloc blocks of zlib 1.1.x: a thread of another */
        /* process can use the stream. */
        handle = MemAlloc((word)bytes, HF_SWAPABLE | HF_SHARABLE,
                          clear ? HAF_ZERO_INIT : HAF_STANDARD);
        if (handle == NullHandle)
            return Z_MEM_ERROR;
        block->handle = handle;
        block->pointer = Z_NULL;
    } else {
        ptr = callAlloc(owner, items, itemSize);
        if (ptr == Z_NULL)
            return Z_MEM_ERROR;
        if (clear)
            memset(ptr, 0, (word)bytes);
        block->handle = NullHandle;
        block->pointer = ptr;
    }
    block->size = (word)bytes;
    block->locked = FALSE;
    return Z_OK;
}

/* Lock a block and return its pointer. It returns NULL for an empty or */
/* already locked block, and if MemLock fails. */
voidpf zMemLockBlock(ZBlock *block)
{
    if (block->size == 0 || block->locked)
        return Z_NULL;
    if (block->handle != NullHandle) {
        block->pointer = MemLock(block->handle);
        if (block->pointer == Z_NULL)
            return Z_NULL;
    }
    block->locked = TRUE;
    return block->pointer;
}

/* Unlock a block. An unlocked block is ignored. */
void zMemUnlockBlock(ZBlock *block)
{
    if (!block->locked)
        return;
    if (block->handle != NullHandle) {
        block->pointer = Z_NULL;
        MemUnlock(block->handle);
    }
    block->locked = FALSE;
}

/* Free a block (also a locked one) and empty the descriptor */
void zMemFreeBlock(const ZMemory *owner, ZBlock *block)
{
    if (block->size == 0)
        return;
    zMemUnlockBlock(block);
    if (block->handle != NullHandle)
        MemFree(block->handle);
    else
        callFree(owner, block->pointer);
    block->handle = NullHandle;
    block->pointer = Z_NULL;
    block->size = 0;
    block->locked = FALSE;
}

/* Lock the blocks of an array that are in mask, allocated and not yet */
/* locked. On failure the caller unlocks the blocks (zMemUnlockBlocks). */
int zMemLockBlocks(ZBlock *blocks, word mask)
{
    EC_ERROR_IF(blocks == Z_NULL, -1);
    /* Pointer and mask walk: smaller than indexed access under -d2 */
    for (; mask != 0; ++blocks, mask >>= 1) {
        if ((mask & 1) && blocks->size != 0 && !blocks->locked &&
            zMemLockBlock(blocks) == Z_NULL)
            return Z_MEM_ERROR;
    }
    return Z_OK;
}

/* Unlock count blocks of an array */
void zMemUnlockBlocks(ZBlock *blocks, word count)
{
    while (count != 0)
        zMemUnlockBlock(&blocks[--count]);
}

/* Free count blocks of an array */
void zMemFreeBlocks(const ZMemory *owner, ZBlock *blocks, word count)
{
    while (count != 0)
        zMemFreeBlock(owner, &blocks[--count]);
}

/* Copy between allocated, distinct, unlocked blocks of equal size. */
static int copyBlock(ZBlock *dest, ZBlock *source)
{
    voidpf from;
    voidpf to;

    EC_ERROR_IF(dest == source || source->size == 0 ||
                dest->size != source->size || dest->locked || source->locked, -1);
    from = zMemLockBlock(source);
    if (from == Z_NULL)
        return Z_MEM_ERROR;
    to = zMemLockBlock(dest);
    if (to == Z_NULL) {
        zMemUnlockBlock(source);
        return Z_MEM_ERROR;
    }
    memcpy(to, from, source->size);
    zMemUnlockBlock(dest);
    zMemUnlockBlock(source);
    return Z_OK;
}

/* Calculate the size of each deflate work block. The deflate codec */
/* validates the parameters before the first call. */
static void deflateSizes(int windowBits, int memLevel, word pendingExtra,
                         word *sizes)
{
    EC_ERROR_IF(windowBits < 9 || windowBits > 14 || memLevel < 1 || memLevel > 7, -1);
    EC_ERROR_IF((pendingExtra & 3) != 0 || pendingExtra > 32767U, -1);
    sizes[ZMEM_WINDOW] = sizes[ZMEM_PREV] = (word)(1UL << (windowBits + 1));
    sizes[ZMEM_HEAD] = sizes[ZMEM_PENDING] = (word)(1UL << (memLevel + 8));
    /* The codec keeps more data (the Huffman trees) after the pending bytes. */
    sizes[ZMEM_PENDING] += pendingExtra;
}

/* Allocate the deflate work blocks, all or none. No zero fill: the codec */
/* clears the hash heads and writes each other byte before it reads it. */
int zMemAllocDeflateWork(const ZMemory *owner, ZBlock *blocks,
                         int windowBits, int memLevel, word pendingExtra,
                         Boolean hashes)
{
    word sizes[ZMEM_DEFLATE_BLOCKS];
    word i;
    int result;
    uInt itemSize;

    deflateSizes(windowBits, memLevel, pendingExtra, sizes);
    for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
        EC_ERROR_IF(blocks[i].size != 0, -1);
        if (!hashes && (i == ZMEM_PREV || i == ZMEM_HEAD))
            continue;
        /* The callback sees the same count and size as in zlib 1.1.x. */
        itemSize = i == ZMEM_PENDING ? 4 : 2;
        result = zMemAllocBlock(owner, &blocks[i],
                                sizes[i] / itemSize, itemSize, FALSE);
        if (result != Z_OK) {
            zMemFreeBlocks(owner, blocks, i);
            return result;
        }
    }
    return Z_OK;
}

/* Copy the deflate work blocks of source into new blocks in dest */
int zMemCopyDeflateWork(const ZMemory *owner, ZBlock *dest, ZBlock *source,
                        int windowBits, int memLevel, word pendingExtra)
{
    word i;
    int result;

    /* copyBlock overwrites each byte before use */
    result = zMemAllocDeflateWork(owner, dest, windowBits, memLevel,
                                  pendingExtra, source[ZMEM_HEAD].size != 0);
    if (result != Z_OK)
        return result;
    for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
        if (source[i].size == 0) continue;
        result = copyBlock(&dest[i], &source[i]);
        if (result != Z_OK) {
            zMemFreeBlocks(owner, dest, ZMEM_DEFLATE_BLOCKS);
            return result;
        }
    }
    return Z_OK;
}
