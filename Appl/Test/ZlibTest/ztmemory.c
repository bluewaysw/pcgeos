/* Native regression tests for the phase-6 private memory backend.
 * The test app compiles the identical ZMEMORY.c, not new zlib exports.
 */
#include "ztinternal.h"
#include "../../../Library/Breadbox/zlib/zmemory.h"

/* Extra pending bytes as deflate passes them (ZD_TREE_BYTES, 4444). */
#define ZT_PENDING_EXTRA 4444U

/* Lock all allocated blocks of a work set; on failure none stays locked. */
static Boolean ZTLockWork(ZBlock *blocks)
{
    word i;
    for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
        if (blocks[i].size != 0 && zMemLockBlock(&blocks[i]) == Z_NULL) {
            zMemUnlockBlocks(blocks, i);
            return FALSE;
        }
    }
    return TRUE;
}

/* Expected block size for windowBits/memLevel, with the pending extra. */
static word ZTWorkSize(word i, int windowBits, int memLevel)
{
    if (i == ZMEM_WINDOW || i == ZMEM_PREV)
        return (word)(1U << (windowBits + 1));
    if (i == ZMEM_HEAD)
        return (word)(1U << (memLevel + 8));
    return (word)(1U << (memLevel + 8)) + ZT_PENDING_EXTRA;
}

typedef struct {
    word calls;
    word live;
    word failAt;
    word lastItems;
    word lastSize;
} ZTMemCounter;

voidpf _export ZTMemAlloc(voidpf opaque, uInt items, uInt size)
{
    ZTMemCounter *counter = (ZTMemCounter *)opaque;
    dword bytes = (dword)items * size;
    MemHandle handle;
    voidpf ptr;

    ++counter->calls;
    counter->lastItems = items;
    counter->lastSize = size;
    if (counter->calls == counter->failAt || bytes == 0 || bytes > 32768UL)
        return Z_NULL;
    handle = MemAlloc((word)bytes, HF_FIXED, HAF_STANDARD);
    if (handle == NullHandle)
        return Z_NULL;
    ptr = MemDeref(handle);
    memset(ptr, 0xA5, (word)bytes);
    ++counter->live;
    return ptr;
}

void _export ZTMemFree(voidpf opaque, voidpf ptr)
{
    ZTMemCounter *counter = (ZTMemCounter *)opaque;
    if (ptr != Z_NULL) {
        MemFree(MemPtrToHandle(ptr));
        --counter->live;
    }
}

static Boolean ZTNativeBlock(void)
{
    z_stream stream;
    ZMemory owner;
    ZBlock block;
    byte *ptr;
    Boolean ok = FALSE;

    memset(&stream, 0, sizeof(stream));
    memset(&block, 0, sizeof(block));
    zMemInit(&owner, &stream);
    if (!owner.nativeBlocks || stream.zalloc == Z_NULL || stream.zfree == Z_NULL)
        return FALSE;
    if (zMemAllocBlock(&owner, &block, 1, 32768U, TRUE) != Z_OK)
        return FALSE;
    if (block.handle == NullHandle || block.pointer != Z_NULL)
        goto done;
    if (MGI_LOCK_COUNT(MemGetInfo(block.handle, MGIT_FLAGS_AND_LOCK_COUNT)) != 0)
        goto done;
    ptr = (byte *)zMemLockBlock(&block);
    if (ptr == Z_NULL || ptr[0] != 0 || ptr[32767U] != 0)
        goto done;
    ptr[0] = 17;
    ptr[32767U] = 29;
    if (zMemLockBlock(&block) != Z_NULL)
        goto done;
    zMemUnlockBlock(&block);
    if (block.pointer != Z_NULL || block.locked ||
        MGI_LOCK_COUNT(MemGetInfo(block.handle, MGIT_FLAGS_AND_LOCK_COUNT)) != 0)
        goto done;
    ptr = (byte *)zMemLockBlock(&block);
    ok = (ptr != Z_NULL && ptr[0] == 17 && ptr[32767U] == 29);
done:
    zMemFreeBlock(&owner, &block);
    return ok && block.size == 0 && block.handle == NullHandle;
}

static Boolean ZTNativeCopy(void)
{
    z_stream stream;
    ZMemory owner;
    ZBlock source[ZMEM_DEFLATE_BLOCKS];
    ZBlock dest[ZMEM_DEFLATE_BLOCKS];
    word i;
    Boolean ok = FALSE;

    memset(&stream, 0, sizeof(stream));
    memset(source, 0, sizeof(source));
    memset(dest, 0, sizeof(dest));
    zMemInit(&owner, &stream);
    if (zMemAllocDeflateWork(&owner, source, 12, 5, ZT_PENDING_EXTRA, TRUE) != Z_OK)
        goto done;
    if (!ZTLockWork(source))
        goto done;
    for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
        if (source[i].size != ZTWorkSize(i, 12, 5))
            goto done;
        memset(source[i].pointer, i + 1, source[i].size);
    }
    zMemUnlockBlocks(source, ZMEM_DEFLATE_BLOCKS);
    if (zMemCopyDeflateWork(&owner, dest, source, 12, 5, ZT_PENDING_EXTRA) != Z_OK)
        goto done;
    if (!ZTLockWork(dest))
        goto done;
    for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
        byte *ptr = (byte *)dest[i].pointer;
        if (dest[i].handle == source[i].handle || source[i].locked ||
            dest[i].size != source[i].size ||
            ptr[0] != i + 1 || ptr[dest[i].size - 1] != i + 1)
            goto done;
    }
    ok = TRUE;
done:
    zMemFreeBlocks(&owner, dest, ZMEM_DEFLATE_BLOCKS);
    zMemFreeBlocks(&owner, source, ZMEM_DEFLATE_BLOCKS);
    return ok;
}

static void ZTInitCustom(ZMemory *owner, z_stream *stream, ZTMemCounter *counter)
{
    memset(stream, 0, sizeof(*stream));
    memset(counter, 0, sizeof(*counter));
    stream->zalloc = ZTMemAlloc;
    stream->zfree = ZTMemFree;
    stream->opaque = counter;
    zMemInit(owner, stream);
}

static Boolean ZTCustomBlock(void)
{
    z_stream stream;
    ZMemory owner;
    ZBlock block;
    ZTMemCounter counter;
    byte *ptr;
    voidpf state;
    Boolean ok;

    ZTInitCustom(&owner, &stream, &counter);
    memset(&block, 0, sizeof(block));
    if (owner.nativeBlocks || owner.opaque != &counter)
        return FALSE;
    state = zMemAllocState(&owner, 64);
    if (state == Z_NULL)
        return FALSE;
    ok = ((byte *)state)[0] == 0 && ((byte *)state)[63] == 0;
    zMemFreeState(&owner, state);
    if (zMemAllocBlock(&owner, &block, 17, 3, TRUE) != Z_OK)
        return FALSE;
    ptr = (byte *)zMemLockBlock(&block);
    ok = ok && block.handle == NullHandle && block.size == 51 &&
         counter.lastItems == 17 && counter.lastSize == 3 &&
         ptr != Z_NULL && ptr[0] == 0 && ptr[50] == 0;
    zMemUnlockBlock(&block);
    zMemFreeBlock(&owner, &block);
    return ok && counter.live == 0 && counter.calls == 2;
}

static Boolean ZTCustomFailure(Boolean copy)
{
    z_stream stream;
    ZMemory owner;
    ZBlock source[ZMEM_DEFLATE_BLOCKS];
    ZBlock dest[ZMEM_DEFLATE_BLOCKS];
    ZTMemCounter counter;
    word n, i;
    int result;
    Boolean ok = TRUE;

    ZTInitCustom(&owner, &stream, &counter);
    memset(source, 0, sizeof(source));
    memset(dest, 0, sizeof(dest));
    if (copy && zMemAllocDeflateWork(&owner, source, 10, 3, ZT_PENDING_EXTRA,
                                     TRUE) != Z_OK)
        return FALSE;
    for (n = 1; n <= ZMEM_DEFLATE_BLOCKS; ++n) {
        counter.calls = 0;
        counter.failAt = n;
        if (copy)
            result = zMemCopyDeflateWork(&owner, dest, source, 10, 3,
                                         ZT_PENDING_EXTRA);
        else
            result = zMemAllocDeflateWork(&owner, dest, 10, 3,
                                          ZT_PENDING_EXTRA, TRUE);
        if (result != Z_MEM_ERROR || counter.live != (copy ? 4 : 0))
            ok = FALSE;
        for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
            if (dest[i].size != 0 || source[i].locked ||
                (copy && source[i].size != ZTWorkSize(i, 10, 3)))
                ok = FALSE;
        }
        zMemFreeBlocks(&owner, dest, ZMEM_DEFLATE_BLOCKS);
    }
    zMemFreeBlocks(&owner, source, ZMEM_DEFLATE_BLOCKS);
    return ok && counter.live == 0;
}

static Boolean ZTInvalidSizes(void)
{
    z_stream stream;
    ZMemory owner;
    ZBlock block;
    ZTMemCounter counter;
    Boolean ok;

    ZTInitCustom(&owner, &stream, &counter);
    memset(&block, 0, sizeof(block));
    ok = zMemAllocBlock(&owner, &block, 0, 1, FALSE) == Z_MEM_ERROR &&
         zMemAllocBlock(&owner, &block, 32768U, 2, FALSE) == Z_MEM_ERROR &&
         counter.calls == 0;
    zMemFreeBlock(&owner, &block);
    return ok;
}

/* Largest profile without hashes: window 32 KiB and pending with extra. */
static Boolean ZTSparseProfile(void)
{
    z_stream stream;
    ZMemory owner;
    ZBlock blocks[ZMEM_DEFLATE_BLOCKS];
    Boolean ok;

    memset(&stream, 0, sizeof(stream));
    memset(blocks, 0, sizeof(blocks));
    zMemInit(&owner, &stream);
    if (zMemAllocDeflateWork(&owner, blocks, 14, 7, ZT_PENDING_EXTRA, FALSE) != Z_OK)
        return FALSE;
    ok = blocks[ZMEM_WINDOW].size == 32768U &&
         blocks[ZMEM_PREV].size == 0 && blocks[ZMEM_HEAD].size == 0 &&
         blocks[ZMEM_PENDING].size == 32768U + ZT_PENDING_EXTRA &&
         ZTLockWork(blocks);
    zMemFreeBlocks(&owner, blocks, ZMEM_DEFLATE_BLOCKS);
    return ok;
}

/* zMemLockBlocks: only masked blocks, skip locked and empty blocks. */
static Boolean ZTMaskLock(void)
{
    z_stream stream;
    ZMemory owner;
    ZBlock blocks[ZMEM_DEFLATE_BLOCKS];
    word i;
    Boolean ok = FALSE;

    memset(&stream, 0, sizeof(stream));
    memset(blocks, 0, sizeof(blocks));
    zMemInit(&owner, &stream);
    if (zMemAllocDeflateWork(&owner, blocks, 10, 3, ZT_PENDING_EXTRA, TRUE) != Z_OK)
        return FALSE;
    if (zMemLockBlocks(blocks,
                       ZMEM_MASK(ZMEM_PENDING) | ZMEM_MASK(ZMEM_HEAD)) != Z_OK)
        goto done;
    if (!blocks[ZMEM_PENDING].locked || !blocks[ZMEM_HEAD].locked ||
        blocks[ZMEM_WINDOW].locked || blocks[ZMEM_PREV].locked ||
        blocks[ZMEM_WINDOW].pointer != Z_NULL)
        goto done;
    /* A second call adds the other blocks; locked ones keep one lock */
    if (zMemLockBlocks(blocks, 0x000f) != Z_OK)
        goto done;
    for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
        if (!blocks[i].locked || blocks[i].pointer == Z_NULL ||
            MGI_LOCK_COUNT(MemGetInfo(blocks[i].handle,
                                      MGIT_FLAGS_AND_LOCK_COUNT)) != 1)
            goto done;
    }
    zMemUnlockBlocks(blocks, ZMEM_DEFLATE_BLOCKS);
    for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
        if (blocks[i].locked ||
            MGI_LOCK_COUNT(MemGetInfo(blocks[i].handle,
                                      MGIT_FLAGS_AND_LOCK_COUNT)) != 0)
            goto done;
    }
    /* Empty blocks (no hash arrays) are skipped */
    zMemFreeBlocks(&owner, blocks, ZMEM_DEFLATE_BLOCKS);
    if (zMemAllocDeflateWork(&owner, blocks, 10, 3, ZT_PENDING_EXTRA, FALSE) != Z_OK)
        return FALSE;
    ok = zMemLockBlocks(blocks, 0x000f) == Z_OK &&
         blocks[ZMEM_WINDOW].locked && blocks[ZMEM_PENDING].locked &&
         !blocks[ZMEM_PREV].locked && !blocks[ZMEM_HEAD].locked;
done:
    zMemFreeBlocks(&owner, blocks, ZMEM_DEFLATE_BLOCKS);
    return ok;
}

void ZTDoMemoryTests(void)
{
    ZTLogF("Phase 6: private memory backend (native GEOS test)");
    ZTCheck("32 KiB movable window / lock lifecycle", ZTNativeBlock());
    ZTCheck("Balanced profile / independent block copy", ZTNativeCopy());
    ZTCheck("Custom allocator / stable state / zero init", ZTCustomBlock());
    ZTCheck("Allocation failure at each of four blocks", ZTCustomFailure(FALSE));
    ZTCheck("Copy failure at each of four blocks", ZTCustomFailure(TRUE));
    ZTCheck("Zero/overflow block sizes", ZTInvalidSizes());
    ZTCheck("Sparse 14/7 profile / pending extra bytes", ZTSparseProfile());
    ZTCheck("Mask lock / skip locked and empty blocks", ZTMaskLock());
    ZTReport();
}
