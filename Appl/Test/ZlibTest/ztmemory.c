/* Native regression tests for the phase-6 private memory backend.
 * The test app compiles the identical ZMEMORY.c, not new zlib exports.
 */
#include "ztinternal.h"
#include "zmemory.h"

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
    if (zMemAllocDeflate(&owner, source, 12, 5) != Z_OK)
        goto done;
    if (zMemLockBlocks(source, ZMEM_DEFLATE_BLOCKS) != Z_OK)
        goto done;
    for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
        if (source[i].size != 8192U)
            goto done;
        memset(source[i].pointer, i + 1, source[i].size);
    }
    zMemUnlockBlocks(source, ZMEM_DEFLATE_BLOCKS);
    if (zMemCopyDeflate(&owner, dest, source, 12, 5) != Z_OK)
        goto done;
    if (zMemLockBlocks(dest, ZMEM_DEFLATE_BLOCKS) != Z_OK)
        goto done;
    for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
        byte *ptr = (byte *)dest[i].pointer;
        if (dest[i].handle == source[i].handle || source[i].locked ||
            ptr[0] != i + 1 || ptr[8191U] != i + 1)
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
    if (copy && zMemAllocDeflate(&owner, source, 10, 3) != Z_OK)
        return FALSE;
    for (n = 1; n <= ZMEM_DEFLATE_BLOCKS; ++n) {
        counter.calls = 0;
        counter.failAt = n;
        if (copy)
            result = zMemCopyDeflate(&owner, dest, source, 10, 3);
        else
            result = zMemAllocDeflate(&owner, dest, 10, 3);
        if (result != Z_MEM_ERROR || counter.live != (copy ? 4 : 0))
            ok = FALSE;
        for (i = 0; i < ZMEM_DEFLATE_BLOCKS; ++i) {
            if (dest[i].size != 0 || source[i].locked ||
                (copy && source[i].size != 2048U))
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
    word sizes[ZMEM_DEFLATE_BLOCKS];
    Boolean ok;

    ZTInitCustom(&owner, &stream, &counter);
    memset(&block, 0, sizeof(block));
    ok = zMemAllocBlock(&owner, &block, 0, 1, FALSE) == Z_MEM_ERROR &&
         zMemAllocBlock(&owner, &block, 32768U, 2, FALSE) == Z_MEM_ERROR &&
         zMemDeflateSizes(15, 7, sizes) == Z_STREAM_ERROR &&
         zMemDeflateSizes(12, 8, sizes) == Z_STREAM_ERROR &&
         zMemDeflateSizes(14, 7, sizes) == Z_OK &&
         sizes[0] == 32768U && sizes[3] == 32768U && counter.calls == 0;
    zMemFreeBlock(&owner, &block);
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
    ZTCheck("Zero/overflow sizes and profile limits", ZTInvalidSizes());
    ZTReport();
}
