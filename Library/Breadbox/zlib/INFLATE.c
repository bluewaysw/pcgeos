/* PC/GEOS direct-output Inflate API and history management.
 * Original Inflate: Copyright (C) 1995-1998 Mark Adler.
 * Modified source; distribution terms see zlib.h.
 */
#include "zutil.h"
#include "zinflate.h"
#include <ec.h>

/* Smallest history block. The block doubles up to windowSize. */
#define ZI_MIN_HISTORY 1024U

/* Error text in dgroup: the stream message outlives this movable resource */
static char ziErrorMessage[] = "invalid zlib header or checksum";
static char ziDictMessage[] = "need dictionary";

/* Local copies of zMemLockBlock and zMemUnlockBlock with the same logic. */
/* A call into ZMEMORY is an interresource call; MemLock is a direct call. */
static voidpf lockBlock(ZBlock *block)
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

static void unlockBlock(ZBlock *block)
{
    if (!block->locked)
        return;
    if (block->handle != NullHandle) {
        block->pointer = Z_NULL;
        MemUnlock(block->handle);
    }
    block->locked = FALSE;
}

/* Check the stream and its state. The public ABI requires a stable */
/* state pointer. */
static Boolean validState(z_streamp z)
{
    return z != Z_NULL && z->state != Z_NULL &&
           z->zalloc != Z_NULL && z->zfree != Z_NULL;
}

/* Free the history and the dynamic table blocks */
static void releaseWork(ZInflate FAR *s)
{
    zMemFreeBlock(&s->owner, &s->window);
    zMemFreeBlock(&s->owner, &s->tables);
    zMemFreeBlock(&s->owner, &s->lengths);
}

/* Set the state and the stream counters to the start of a new stream */
static void resetState(z_streamp z, ZInflate FAR *s)
{
    s->mode = s->raw ? ZI_BLOCK : ZI_HEAD;
    s->windowSize = s->maxWindow;
    s->hold = 0;
    s->bits = 0;
    s->check = 1;
    s->expected = 0;
    s->history = s->writePos = 0;
    s->last = s->count = s->syncMark = s->syncForbidden = 0;
    s->skipCheck = 0;
    z->total_in = z->total_out = 0;
    z->adler = 1;
    z->msg = Z_NULL;
    z->data_type = Z_UNKNOWN;
}

/* Initialize a stream for inflate. A negative w means a raw stream */
/* without zlib header and trailer. */
int ZEXPORT inflateInit2_(z_streamp z, int w, const char *version,
                          int stream_size)
{
    ZMemory owner;
    ZInflate FAR *s;
    if (version == Z_NULL || version[0] != ZLIB_VERSION[0] ||
        stream_size != (int)sizeof(z_stream)) return Z_VERSION_ERROR;
    if (z == Z_NULL) return Z_STREAM_ERROR;
    z->msg = Z_NULL;
    z->state = Z_NULL;
    if ((w < 8 || w > 15) && (w > -8 || w < -15)) return Z_STREAM_ERROR;

    /* Allocate the state; the work blocks follow when they are necessary */
    zMemInit(&owner, z);
    s = (ZInflate FAR *)zMemAllocState(&owner, sizeof(ZInflate));
    if (s == Z_NULL) return Z_MEM_ERROR;
    s->owner = owner;
    s->raw = (Byte)(w < 0);
    if (w < 0) w = -w;
    s->maxWindow = (word)(1U << w);
    z->state = (struct internal_state FAR *)s;
    resetState(z, s);
    return Z_OK;
}

/* Initialize a stream for inflate with the largest window */
int ZEXPORT inflateInit_(z_streamp z, const char *version, int stream_size)
{
    /* Decode the complete Deflate format independently of encoder limits. */
    return inflateInit2_(z, DEF_WBITS, version, stream_size);
}

/* Start a new stream with the same parameters and free the work blocks */
int ZEXPORT inflateReset(z_streamp z)
{
    ZInflate FAR *s;
    if (!validState(z)) return Z_STREAM_ERROR;
    s = ZI_STATE(z);
    releaseWork(s);
    resetState(z, s);
    return Z_OK;
}

/* Free all memory of the stream */
int ZEXPORT inflateEnd(z_streamp z)
{
    ZInflate FAR *s;
    if (!validState(z)) return Z_STREAM_ERROR;
    s = ZI_STATE(z);
    releaseWork(s);
    z->state = Z_NULL;
    zMemFreeState(&s->owner, s);
    return Z_OK;
}

/* Replace the history block with a block of at least need bytes. */
/* While the block is smaller than windowSize, the ring did not wrap: */
/* the history is linear at offset 0 and writePos == history. */
static int growHistory(ZInflate FAR *s, word need)
{
    ZBlock larger;
    word size = ZI_MIN_HISTORY;

EC( EC_ERROR_IF(s->window.size >= s->windowSize || s->writePos != s->history, -1);)
    while (size < need) size <<= 1;
    if (size > s->windowSize) size = s->windowSize;
    /* zMemAllocBlock needs only an empty descriptor (size 0). */
    larger.size = 0;
    if (zMemAllocBlock(&s->owner, &larger, size, 1, FALSE) != Z_OK)
        return Z_MEM_ERROR;
    /* lockBlock sets locked only on success. */
    lockBlock(&larger);
    if (!larger.locked) goto fail;
    if (s->history) {
        if (!s->window.locked) lockBlock(&s->window);
        if (!s->window.locked) goto fail;
        zmemcpy(larger.pointer, s->window.pointer, s->history);
    }
    zMemFreeBlock(&s->owner, &s->window);
    /* Move the ownership; larger is not used after this. */
    s->window = larger;
    return Z_OK;
fail:
    zMemFreeBlock(&s->owner, &larger);
    return Z_MEM_ERROR;
}

/* Add count output bytes to the history ring. Store only the suffix */
/* needed for subsequent calls. Never lock a history block across a public */
/* call; even the first allocation is deferred. */
static int saveHistory(ZInflate FAR *s, const Bytef *out, word count)
{
    Bytef *window;
    word first;
    word need;
    int rc;
    if (!count) return Z_OK;
    /* Small streams need only as much history as they produced. */
    need = count >= s->windowSize - s->history ? s->windowSize :
           s->history + count;
    if (s->window.size < need) {
        rc = growHistory(s, need);
        if (rc != Z_OK) return rc;
    }

    /* The caller unlocks the block before it returns */
    window = s->window.locked ? (Bytef *)s->window.pointer :
             (Bytef *)lockBlock(&s->window);
    if (window == Z_NULL) return Z_MEM_ERROR;
    /* Keep the last windowSize bytes, or add the bytes to the ring */
    if (count >= s->windowSize) {
        zmemcpy(window, out + (count - s->windowSize), s->windowSize);
        s->writePos = 0;
        s->history = s->windowSize;
    } else {
        first = s->windowSize - s->writePos;
        if (first > count) first = count;
        zmemcpy(window + s->writePos, out, first);
        if (count > first) zmemcpy(window, out + first, count - first);
        s->writePos = (s->writePos + count) & (s->windowSize - 1);
        if (count >= s->windowSize - s->history) s->history = s->windowSize;
        else s->history += count;
    }
    return Z_OK;
}

/* Read the next input byte. The bit reader never speculatively consumes a */
/* whole trailing byte at EOB. Header and checksum bytes are therefore read */
/* directly from next_in. */
#define ZI_NEXT(z) (--(z)->avail_in, ++(z)->total_in, *(z)->next_in++)

/* Decompress as much data as possible into the output buffer */
int ZEXPORT inflate(z_streamp z, int flush)
{
    ZInflate FAR *s;
    Bytef *out;
    uInt initialIn, initialOut;
    word produced, header;
    Byte value;
    int rc = Z_OK;

    /* As zlib 1.1.x: only next_in must be set. next_out and the flush */
    /* value are not checked. */
    if (!validState(z) || z->next_in == Z_NULL) return Z_STREAM_ERROR;

    /* A finished or failed stream gives the same result again */
    s = ZI_STATE(z);
    if (s->mode == ZI_DONE) return Z_STREAM_END;
    if (s->mode == ZI_BAD || s->mode == ZI_SYNC) return Z_DATA_ERROR;
    if (s->mode == ZI_MEM) return Z_MEM_ERROR;
    if (s->mode == ZI_NEED_DICT) {
        /* As zlib 1.1.x: a call without inflateSetDictionary after */
        /* Z_NEED_DICT is an error. inflateSync can continue after it. */
        s->mode = ZI_BAD;
        z->msg = ziDictMessage;
        return Z_STREAM_ERROR;
    }
    initialIn = z->avail_in;
    initialOut = z->avail_out;
    out = z->next_out;

    /* Wrapper parsing is isolated from the symbol loop. */
    while (s->mode <= ZI_DICT_ID) {
        if (!z->avail_in) goto leave;
        value = ZI_NEXT(z);
        switch (s->mode) {
        case ZI_HEAD:
            if ((value & 15) != Z_DEFLATED || (value >> 4) > 7 ||
                (word)(1U << ((value >> 4) + 8)) > s->maxWindow) {
                s->syncForbidden = 1;
                goto bad;
            }
            s->header = value;
            s->windowSize = (word)(1U << ((value >> 4) + 8));
            s->mode = ZI_FLAG;
            break;
        case ZI_FLAG:
            header = ((word)s->header << 8) | value;
            if (header % 31U) { s->syncForbidden = 1; goto bad; }
            s->mode = value & PRESET_DICT ? ZI_DICT_ID : ZI_BLOCK;
            s->expected = 0;
            s->count = 0;
            break;
        case ZI_DICT_ID:
            s->expected = (s->expected << 8) | value;
            if (++s->count == 4) {
                z->adler = s->expected;
                s->mode = ZI_NEED_DICT;
                return Z_NEED_DICT;
            }
            break;
        default:
            return Z_STREAM_ERROR;
        }
    }

    /* Decode blocks, update the checksum and keep the history */
    if (s->mode < ZI_TRAILER) {
        /* Lock the tables block of dynamic blocks and the history window */
        /* once for the call: zInfDecode uses them without an interresource */
        /* lock call. A failed lock is tried again where the block is used. */
        lockBlock(&s->tables);
        lockBlock(&s->window);
        rc = zInfDecode(z, s);
        produced = (word)(initialOut - z->avail_out);
        z->total_out += produced;
        if (!s->raw && produced) {
            s->check = adler32(s->check, out, produced);
            z->adler = s->check;
        }
        if (rc == Z_DATA_ERROR) { s->mode = ZI_BAD; goto leave; }
        if (rc != Z_OK) goto leave;
        if (s->mode < ZI_TRAILER) {
            rc = saveHistory(s, out, produced);
            goto leave;
        }
        /* No history is required after the last block. */
        releaseWork(s);
    }

    /* Read and check the Adler-32 trailer */
    if (s->mode == ZI_TRAILER) {
        while (s->count < 4) {
            if (!z->avail_in) goto leave;
            s->expected = (s->expected << 8) | ZI_NEXT(z);
            ++s->count;
        }
        if (!s->skipCheck && s->expected != s->check) { s->syncForbidden = 1; goto bad; }
        s->mode = ZI_DONE;
    }
    if (s->mode == ZI_DONE) rc = Z_STREAM_END;
    goto leave;
bad:
    s->mode = ZI_BAD;
    z->msg = ziErrorMessage;
    rc = Z_DATA_ERROR;
leave:
    /* Never keep a block locked across the public call. After an error */
    /* the work blocks are not necessary any more. */
    if (s->window.locked) unlockBlock(&s->window);
    if (s->tables.locked) unlockBlock(&s->tables);
    if (rc == Z_MEM_ERROR) {
        s->mode = ZI_MEM;
        releaseWork(s);
    }
    if (rc == Z_DATA_ERROR) releaseWork(s);
    if (rc == Z_OK && (flush == Z_FINISH ||
        (initialIn == z->avail_in && initialOut == z->avail_out)))
        rc = Z_BUF_ERROR;
    return rc;
}

/* Set the preset dictionary after inflate() returned Z_NEED_DICT */
int ZEXPORT inflateSetDictionary(z_streamp z, const Bytef *dictionary,
                                 uInt dictLength)
{
    ZInflate FAR *s;
    int rc;
    if (!validState(z) || (dictionary == Z_NULL && dictLength))
        return Z_STREAM_ERROR;
    s = ZI_STATE(z);
    if (s->mode != ZI_NEED_DICT) return Z_STREAM_ERROR;
    if (adler32(1UL, dictionary, dictLength) != s->expected)
        return Z_DATA_ERROR;
    rc = saveHistory(s, dictionary, (word)dictLength);
    if (s->window.locked) unlockBlock(&s->window);
    if (rc != Z_OK) return rc;
    s->check = z->adler = 1;
    s->mode = ZI_BLOCK;
    return Z_OK;
}

/* Skip input until the next full flush point (00 00 FF FF) */
int ZEXPORT inflateSync(z_streamp z)
{
    ZInflate FAR *s;
    uLong totalIn, totalOut;
    Byte value;
    if (!validState(z) || (z->next_in == Z_NULL && z->avail_in))
        return Z_STREAM_ERROR;
    s = ZI_STATE(z);
    if (s->syncForbidden) return Z_DATA_ERROR;
    /* The first call drops the bits of a partial byte */
    if (s->mode != ZI_SYNC) {
        s->hold >>= s->bits & 7;
        s->bits &= (word)~7U;
        s->syncMark = 0;
        s->mode = ZI_SYNC;
    }
    if (!z->avail_in && s->bits < 8) return Z_BUF_ERROR;
    while (s->syncMark < 4 && (s->bits >= 8 || z->avail_in)) {
        if (s->bits >= 8) {
            value = (Byte)s->hold;
            s->hold >>= 8;
            s->bits -= 8;
        } else value = ZI_NEXT(z);
        if (value == (s->syncMark < 2 ? 0 : 255)) ++s->syncMark;
        else if (value) s->syncMark = 0;
        else s->syncMark = 4 - s->syncMark;
    }
    if (s->syncMark != 4) return Z_DATA_ERROR;

    /* Continue with a new block, but keep the stream counters */
    totalIn = z->total_in;
    totalOut = z->total_out;
    releaseWork(s);
    resetState(z, s);
    z->total_in = totalIn;
    z->total_out = totalOut;
    s->mode = ZI_BLOCK;
    /* The checksum of the discarded prefix is no longer verifiable. */
    s->skipCheck = 1;
    return Z_OK;
}

/* Return 1 if inflate stopped at a sync point: in the header of a stored */
/* block, before its length, with no bits left in hold */
int ZEXPORT inflateSyncPoint(z_streamp z)
{
    ZInflate FAR *s;
    if (!validState(z)) return Z_STREAM_ERROR;
    s = ZI_STATE(z);
    return s->mode == ZI_STORED_LEN && s->bits == 0;
}
