/* PC/GEOS zlib memory management, modernization phase 6.
 * Default pointer allocator derived from zutil.c, Copyright (C) 1995-1998
 * Jean-loup Gailly. For distribution terms see zlib.h. Modified for PC/GEOS.
 */
#include "zmemory.h"
#include <resource.h>
#include <ec.h>
#include <timer.h>
#include <Ansi/stdlib.h>
#include <Ansi/string.h>

/* GEOS heap allocations are segment-sized. Check before narrowing. */
#define ZMEM_MAX_BYTES 65535UL

/* Keep the existing default callback retry policy. Native movable blocks
 * below do not retry in a sleep loop; allocation failure is returned.
 */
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

void zcfree(voidpf opaque, voidpf ptr)
{
    (void)opaque;
    free(ptr);
}

/* Callbacks may live in movable code resources. Retain the existing cdecl
 * trampoline convention; a host test shim can exercise the direct calls.
 */
#ifdef __GEOS__
typedef voidpf (*ZAllocCall)(voidpf, voidpf, uInt, uInt);
typedef void (*ZFreeCall)(voidpf, voidpf, voidpf);
#endif

static voidpf callAlloc(const ZMemory *owner, uInt items, uInt size)
{
#ifdef __GEOS__
    return ((ZAllocCall)ProcCallFixedOrMovable_cdecl)(
        owner->alloc, owner->opaque, items, size);
#else
    return owner->alloc(owner->opaque, items, size);
#endif
}

static void callFree(const ZMemory *owner, voidpf ptr)
{
#ifdef __GEOS__
    ((ZFreeCall)ProcCallFixedOrMovable_cdecl)(
        owner->release, owner->opaque, ptr);
#else
    owner->release(owner->opaque, ptr);
#endif
}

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

void zMemFreeState(const ZMemory *owner, voidpf state)
{
    if (state != Z_NULL)
        callFree(owner, state);
}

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
        handle = MemAlloc((word)bytes, HF_SWAPABLE,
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

void zMemUnlockBlocks(ZBlock *blocks, word count)
{
    while (count != 0)
        zMemUnlockBlock(&blocks[--count]);
}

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

/* The deflate codec validates the parameters before the first call. */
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

static int allocDeflateBlocks(const ZMemory *owner, ZBlock *blocks,
                              int windowBits, int memLevel, word pendingExtra,
                              Boolean clear, Boolean hashes)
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
        /* Preserve the legacy callback count/size pairs. */
        itemSize = i == ZMEM_PENDING ? 4 : 2;
        result = zMemAllocBlock(owner, &blocks[i],
                                sizes[i] / itemSize, itemSize, clear);
        if (result != Z_OK) {
            zMemFreeBlocks(owner, blocks, i);
            return result;
        }
    }
    return Z_OK;
}

int zMemAllocDeflateWork(const ZMemory *owner, ZBlock *blocks,
                         int windowBits, int memLevel, word pendingExtra,
                         Boolean hashes)
{
    return allocDeflateBlocks(owner, blocks, windowBits, memLevel, pendingExtra,
                              TRUE, hashes);
}

int zMemCopyDeflateWork(const ZMemory *owner, ZBlock *dest, ZBlock *source,
                        int windowBits, int memLevel, word pendingExtra)
{
    word i;
    int result;

    /* Each byte is overwritten by copyBlock before publication. */
    result = allocDeflateBlocks(owner, dest, windowBits, memLevel, pendingExtra,
                                FALSE, source[ZMEM_HEAD].size != 0);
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
