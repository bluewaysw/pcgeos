/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * OpenSpellGEOS bounded-memory lexical lookup for PC/GEOS Ensemble.
 * All disk integers are decoded explicitly. One validated 1 KiB leaf, validated
 * index keys and pivot prefixes are cached per context. This C89 source is
 * tested on the host and compiled for the 16-bit target. The caller serializes use
 * and supplies a movable-memory-safe context and exact-read callback.
 * Helper functions use external object linkage for the supplied Watcom/glue
 * LPUBDEF compatibility; they are not additional exported GEOS APIs.
 */
/*
 * An OLRead offset addresses the unpacked lexicon. The 64-byte header leads
 * to one pivot per leaf, then front-coded leaves, then the value or rule
 * area. All three file kinds share the reader. Only an OLX2 spelling
 * dictionary has rule permissions to inspect when a key matches.
 *
 * The suggestion code keeps a small ranked list while searching lexical
 * neighbors, explicit edits and licensed surface forms. A dictionary probe
 * budget limits each expensive pass. When a clock is active, expiry
 * preserves the candidates already admitted for display.
 */
#include "openlex.h"

#if defined(__GEOS__) && !defined(OL_SUGGEST_CLOCK)
#include <geos.h>
#include <timer.h>
#define OL_SUGGEST_CLOCK() TimerGetCount()
#endif

#ifdef OL_SUGGEST_CLOCK
/* Use low-word modulo arithmetic across timer wrap. The search interval
 * is much shorter than one 16-bit cycle (about eighteen minutes). */
/*
 * The caller arms searchStarted and searchTicks. Once expiry is observed,
 * OL_TIME_UP keeps reporting it until the caller resets clockState. Builds
 * without a clock retain the lookup-count bounds.
 */
int OL_CALL olSearchExpired(OLContext *contextP)
{
    if ((unsigned short)((unsigned short)OL_SUGGEST_CLOCK() -
                         contextP->searchStarted) >= contextP->searchTicks) {
        contextP->clockState = OL_CLOCK_EXPIRED;
        return 1;
    }
    return 0;
}
#define OL_TIME_UP(c) ((c)->clockState != OL_CLOCK_IDLE && \
                       ((c)->clockState == OL_CLOCK_EXPIRED || olSearchExpired(c)))
#else
#define OL_TIME_UP(c) 0
#endif

/* Decode an unaligned little-endian word without depending on host layout. */
unsigned short OL_CALL olWord(const unsigned char *dataP)
{
    return (unsigned short)(dataP[0] | ((unsigned short)dataP[1] << 8));
}

/* Decode an unaligned little-endian double word, including on a 16-bit CPU. */
unsigned long OL_CALL olLong(const unsigned char *dataP)
{
    return (unsigned long)olWord(dataP) |
           ((unsigned long)olWord(dataP + 2) << 16);
}

/* Compare explicit-length GEOS strings in unsigned byte order. */
int OL_CALL olCompare(const unsigned char *leftP,
                             unsigned short leftLength,
                             const unsigned char *rightP,
                             unsigned short rightLength)
{
    unsigned short index;
    unsigned short count;

    count = leftLength < rightLength ? leftLength : rightLength;
    for (index = 0; index < count; ++index) {
        if (leftP[index] != rightP[index]) {
            return leftP[index] < rightP[index] ? -1 : 1;
        }
    }
    return leftLength < rightLength ? -1 : leftLength != rightLength;
}

/* Reject out-of-file ranges before handing an exact read to the platform. */
/*
 * During a timed search, expiry also returns 0 before issuing I/O. The
 * outer correction call checks clockState to distinguish this stop from
 * malformed data or a failed callback.
 */
int OL_CALL olReadRange(OLContext *contextP, unsigned long offset,
                               unsigned short count, unsigned char *bufferP)
{
    if (OL_TIME_UP(contextP)) {
        return 0;
    }
    if (offset > contextP->fileSize ||
        (unsigned long)count > contextP->fileSize - offset) {
        return 0;
    }
    return contextP->read(contextP->userP, offset, count, bufferP) == 1;
}

/* Validate the fixed geometry at open; bounded rule and set records are
 * checked before use, without reading the whole dictionary into memory. */
/*
 * The rule area starts exactly at blobOffset. Its two edge directories
 * delimit fixed-width records. The set directory begins immediately
 * afterward. Set zero must be empty and its final sentinel must account for
 * the remainder of the file. Interior buckets and sets are checked when
 * requested.
 */
int OL_CALL olOpenRules(OLContext *contextP)
{
    unsigned char bytes[8];
    unsigned long first;
    unsigned short suffixCount;
    unsigned short ruleBytes;

    if (contextP->ruleOffset != contextP->blobOffset ||
        contextP->setOffset < contextP->ruleOffset ||
        contextP->setOffset > contextP->fileSize ||
        !olReadRange(contextP, contextP->ruleOffset, 4, bytes) ||
        olWord(bytes + 2) != 0) {
        return 0;
    }
    contextP->ruleCount = olWord(bytes);
    ruleBytes = OL_RULE_BASE_BYTES + contextP->features;
    if (contextP->ruleCount > OL_RULE_LIMIT ||
        contextP->setOffset - contextP->ruleOffset !=
        OL_RULE_HEADER + (unsigned long)contextP->ruleCount * ruleBytes ||
        !olReadRange(contextP, contextP->ruleOffset + 514, 4, bytes)) {
        return 0;
    }
    suffixCount = olWord(bytes);
    if (suffixCount > contextP->ruleCount || olWord(bytes + 2) != suffixCount ||
        !olReadRange(contextP, contextP->ruleOffset + 1028, 2, bytes)) {
        return 0;
    }
    contextP->edgeRuleCount = olWord(bytes);
    if (contextP->edgeRuleCount < suffixCount ||
        contextP->edgeRuleCount > contextP->ruleCount ||
        (int)(contextP->ruleCount - contextP->edgeRuleCount) >
         (contextP->features ? OL_BUCKET_LIMIT : 0) ||
        !olReadRange(contextP, contextP->setOffset, 2, bytes)) {
        return 0;
    }
    contextP->setCount = olWord(bytes);
    first = 2 + 4 * ((unsigned long)contextP->setCount + 1);
    if (!contextP->setCount || contextP->setCount == 65535U ||
        first > contextP->fileSize - contextP->setOffset ||
        !olReadRange(contextP, contextP->setOffset + 2, 8, bytes) ||
        olLong(bytes) != first || olLong(bytes + 4) != first ||
        !olReadRange(contextP, contextP->setOffset + first - 4, 4, bytes) ||
        olLong(bytes) != contextP->fileSize - contextP->setOffset) {
        return 0;
    }
    return 1;
}

/* Validate nonempty keys and reject NUL/control bytes in disk and API keys. */
int OL_CALL olKeyValid(const unsigned char *keyP,
                              unsigned short length)
{
    unsigned short index;

    if (length == 0 || length > OL_KEY_MAX) {
        return 0;
    }
    for (index = 0; index < length; ++index) {
        if (keyP[index] < 32 || keyP[index] == 127) {
            return 0;
        }
    }
    return 1;
}

/* Cache validated, length-prefixed sparse-index keys. Long pivots use the
 * original full-width record on disk. */
int OL_CALL olIndex(OLContext *contextP, unsigned long blockNumber)
{
    unsigned short index;
    unsigned short bank;
    unsigned short group;
    unsigned short length;
    unsigned char *storedP;

    if (blockNumber >= contextP->indexCount) {
        return 0;
    }
    group = (unsigned short)blockNumber % (OL_INDEX_BANKS / OL_INDEX_WAYS);
    for (bank = group * OL_INDEX_WAYS; bank < (group + 1) * OL_INDEX_WAYS; ++bank) {
        if (blockNumber == contextP->indexBlock[bank]) {
            storedP = contextP->indexKey[bank];
            length = storedP[0];
            for (index = 0; index <= length; ++index) {
                contextP->index[index] = storedP[index];
            }
            return 1;
        }
    }
    if (!olReadRange(contextP, 64UL + blockNumber * OL_INDEX_SIZE,
                     OL_INDEX_SIZE, contextP->index) ||
        !olKeyValid(contextP->index + 1, contextP->index[0])) {
        return 0;
    }
    length = contextP->index[0];
    for (index = length + 1; index < OL_INDEX_SIZE; ++index) {
        if (contextP->index[index] != 0) {
            return 0;
        }
    }
    if (length <= OL_INDEX_KEY) {
        bank = group * OL_INDEX_WAYS + contextP->nextIndexBank[group];
        contextP->nextIndexBank[group] =
            (contextP->nextIndexBank[group] + 1) % OL_INDEX_WAYS;
        contextP->indexBlock[bank] = blockNumber;
        storedP = contextP->indexKey[bank];
        for (index = 0; index <= length; ++index) {
            storedP[index] = contextP->index[index];
        }
    }
    return 1;
}

/* Find the leaf with the greatest first key not greater than the query.
 * The half-open binary search avoids signed arithmetic and midpoint overflow. */
/*
 * A containing range in the optional leaf cache settles the search
 * immediately. For a query below the first disk pivot, select leaf zero so
 * its ordered scan can report a miss. Return 0 if a required pivot cannot
 * be read or validated.
 */
int OL_CALL olLocate(OLContext *contextP, const unsigned char *keyP,
                            unsigned short length, unsigned long *blockP)
{
    unsigned long low;
    unsigned long high;
    unsigned long middle;
    unsigned short cacheSlot;
    unsigned char *nodeP;
    int comparison;

    if (contextP->leavesP) {
        OLLeafCache *cacheP = contextP->leavesP;
        const unsigned char *firstP;
        const unsigned char *lastP;
        for (cacheSlot = 0; cacheSlot < OL_LEAF_SLOTS; ++cacheSlot) {
            if (!cacheP->tag[cacheSlot]) {
                continue;
            }
            firstP = cacheP->data[cacheSlot] + 8;
            lastP = cacheP->last[cacheSlot];
            if (keyP[0] >= firstP[0] && keyP[0] <= lastP[0] &&
                olCompare(firstP, firstP[-3], keyP, length) <= 0 &&
                olCompare(lastP, cacheP->lastLength[cacheSlot], keyP, length) >= 0) {
                *blockP = cacheP->tag[cacheSlot] - 1;
                return 1;
            }
        }
    }
    cacheSlot = 0;
    low = 0;
    high = contextP->indexCount;
    while (low < high) {
        middle = low + (high - low) / 2;
        nodeP = cacheSlot < OL_TOP_COUNT ? contextP->top[cacheSlot].record :
                                           (void *)0;
        comparison = 0;
        /* ATTENTION: a pivot slot stores only two validated key bytes.
         * Read the full record when the prefix does not decide ordering. */
        if (nodeP && nodeP[0]) {
            comparison = (int)nodeP[0] - keyP[0];
            if (!comparison && nodeP[1] && length >= 2) {
                comparison = (int)nodeP[1] - keyP[1];
            }
        }
        if (!comparison) {
            if (!olIndex(contextP, middle)) {
                return 0;
            }
            if (nodeP && !nodeP[0]) {
                nodeP[0] = contextP->index[1];
                nodeP[1] = contextP->index[0] > 1 ? contextP->index[2] : 0;
            }
            comparison = olCompare(contextP->index + 1, contextP->index[0], keyP, length);
        }
        if (comparison <= 0) {
            low = middle + 1;
            if (cacheSlot < OL_TOP_COUNT) {
                cacheSlot = cacheSlot * 2 + 2;
            }
        } else {
            high = middle;
            if (cacheSlot < OL_TOP_COUNT) {
                cacheSlot = cacheSlot * 2 + 1;
            }
        }
    }
    *blockP = low == 0 ? 0 : low - 1;
    return 1;
}

/* Reconstruct one front-coded key and identify its inline value or pointer.
 * A large value uses four bytes in the leaf, not its entire payload length. */
/*
 * Pass the preceding key length and current byte position by reference. On
 * success, context.key contains the new spelling, valuePositionP locates
 * its value field in this leaf, and positionP advances past the stored
 * representation. Payloads larger than OL_INLINE_MAX store an absolute blob
 * offset there.
 */
int OL_CALL olRecord(OLContext *contextP, unsigned short *positionP,
                            unsigned short *keyLengthP,
                            unsigned short *valueLengthP,
                            unsigned short *valuePositionP)
{
    unsigned short position;
    unsigned short prefix;
    unsigned short suffix;
    unsigned short storedLength;
    unsigned short index;

    position = *positionP;
    if (position > contextP->used || contextP->used - position < 4) {
        return 0;
    }
    prefix = contextP->block[position];
    suffix = contextP->block[position + 1];
    *valueLengthP = olWord(contextP->block + position + 2);
    position += 4;
    if (prefix > *keyLengthP || suffix == 0 ||
        prefix + suffix > OL_KEY_MAX || *valueLengthP > OL_VALUE_MAX) {
        return 0;
    }
    storedLength = *valueLengthP <= OL_INLINE_MAX ? *valueLengthP : 4;
    if (contextP->used - position < suffix + storedLength) {
        return 0;
    }
    /* While loading a leaf, the reused prefix is already valid and only
     * the new suffix can affect strict ordering against the preceding key. */
    if (contextP->cachedBlock == 0xffffffffUL &&
        (!olKeyValid(contextP->block + position, suffix) ||
         (prefix < *keyLengthP &&
          olCompare(contextP->key + prefix, *keyLengthP - prefix,
                    contextP->block + position, suffix) >= 0))) {
        return 0;
    }
    for (index = 0; index < suffix; ++index) {
        contextP->key[prefix + index] = contextP->block[position + index];
    }
    *keyLengthP = prefix + suffix;
    contextP->key[*keyLengthP] = 0;
    *valuePositionP = position + suffix;
    *positionP = position + suffix + storedLength;
    return 1;
}

#if defined(__WATCOMC__) && defined(__I86__)
/* Validate the common six-byte entry layout. DS:SI walks the leaf once.
 * ES:DI reconstructs the last decoded key. Keep the original key pointer,
 * the end pointer, the record count and the set limit in the stack frame. */
unsigned short olSpellLeaf16(const unsigned char *blockP, unsigned char *keyP,
                             unsigned short used, unsigned short count, unsigned short sets);
#pragma aux olSpellLeaf16 = \
    "push ds" "push bp" "mov bp, sp" "mov ds, dx" "cld" \
    "push di" "add cx, si" "push cx" "push bx" "push ax" \
    "add si, 4" "xor bx, bx" \
    "jmp sl_next" "sl_error:" "jmp sl_bad1" "sl_next:" \
    "mov ax, [bp-4]" "sub ax, si" "cmp ax, 4" "jb sl_error" \
    "lodsw" "xor cx, cx" "mov cl, ah" "xor ah, ah" "cmp ax, bx" "ja sl_error" \
    "jcxz sl_error" "sub bx, ax" "mov di, [bp-2]" "add di, ax" "add ax, cx" \
    "cmp ax, 64" "ja sl_error" "push ax" \
    "lodsw" "cmp ax, 6" "jne sl_error" \
    "mov ax, [bp-4]" "sub ax, si" "sub ax, 6" "jb sl_error" "cmp ax, cx" "jb sl_error" \
    "or bx, bx" "jz sl_copy" \
    "mov al, [si]" "cmp al, es:[di]" "ja sl_copy" "jb sl_bad1" \
    "push si" "push di" "push cx" "cmp cx, bx" "jbe sl_shared" "mov cx, bx" \
    "sl_shared:" "repe cmpsb" "jb sl_bad1" "ja sl_greater" \
    "pop cx" "cmp cx, bx" "jbe sl_bad1" "jmp sl_restore" \
    "sl_greater:" "pop cx" \
    "sl_restore:" "pop di" "pop si" \
    "sl_copy:" "lodsb" "cmp al, 32" "jb sl_bad1" "cmp al, 127" "je sl_bad1" \
    "stosb" "loop sl_copy" \
    "lodsb" "cmp al, 31" "ja sl_bad1" "mov dl, al" "and al, 3" \
    "dec al" "cmp al, 1" "ja sl_bad1" \
    "lodsw" "cmp ax, [bp-8]" "jae sl_bad1" "cmp byte ptr [si+2], 7" "ja sl_bad1" \
    "test dl, 8" "jz sl_flags_ok" "test dl, 14h" "jnz sl_bad1" \
    "or ax, [si]" "or al, [si+2]" "or ax, ax" "jnz sl_bad1" \
    "sl_flags_ok:" "add si, 3" "pop bx" "dec word ptr [bp-6]" "jz sl_finish" "jmp sl_next" \
    "sl_bad1:" "xor bx, bx" "jmp sl_return" \
    "sl_finish:" "cmp si, [bp-4]" "jne sl_bad1" \
    "sl_return:" "mov ax, bx" "mov sp, bp" "pop bp" "pop ds" \
    parm [dx si] [es di] [cx] [bx] [ax] value [ax] modify [ax bx cx dx si di];
#endif

#if defined(__WATCOMC__) && defined(__I86__)
/*
 * Copy exactly one validated leaf between distinct far buffers. The
 * assembly implementation moves 512 words. The portable implementation
 * below uses the same byte count and requires no C runtime.
 */
void olCopyLeaf(unsigned char *toP, const unsigned char *fromP);
#pragma aux olCopyLeaf = "push ds" "mov ds, dx" "mov cx, 512" "cld" \
                         "rep movsw" "pop ds" \
                         parm [es di] [dx si] modify [cx di si];
#else
void OL_CALL olCopyLeaf(unsigned char *toP, const unsigned char *fromP)
{
    unsigned short i;
    for (i = 0; i < OL_BLOCK_SIZE; ++i) {
        toP[i] = fromP[i];
    }
}
#endif

/* Read and validate an entire leaf before caching it. Validation includes
 * sorted keys, exact bounds, kind-specific compact values and blob ranges. */
/*
 * A cache hit restores the decoded last key and record limits together with
 * the block bytes. A new block becomes current only after its first key
 * agrees with its index record, its records are validated and its unused
 * tail is zero. A read or validation failure returns 0.
 */
int OL_CALL olLoad(OLContext *contextP, unsigned long blockNumber)
{
    unsigned short position;
    unsigned short keyLength;
    unsigned short valueLength;
    unsigned short valuePosition;
    unsigned short record;
    unsigned short index;
    unsigned long valueOffset;
    unsigned char flag;

    if (contextP->cachedBlock == blockNumber) {
        return 1;
    }
    if (contextP->leavesP) {
        unsigned short slot;
        for (slot = 0; slot < OL_LEAF_SLOTS; ++slot) {
            if (contextP->leavesP->tag[slot] == blockNumber + 1) {
                olCopyLeaf(contextP->block, contextP->leavesP->data[slot]);
                keyLength = contextP->leavesP->lastLength[slot];
                for (index = 0; index < keyLength; ++index) {
                    contextP->key[index] = contextP->previous[index] =
                        contextP->leavesP->last[slot][index];
                }
                contextP->key[keyLength] = 0;
                contextP->used = olWord(contextP->block);
                contextP->recordCount = olWord(contextP->block + 2);
                contextP->lastKeyLength = (unsigned char)keyLength;
                contextP->cachedBlock = blockNumber;
                return 1;
            }
        }
    }
    contextP->cachedBlock = 0xffffffffUL;
    if (!olIndex(contextP, blockNumber) ||
        !olReadRange(contextP,
                     contextP->dataOffset + blockNumber * OL_BLOCK_SIZE,
                     OL_BLOCK_SIZE, contextP->block)) {
        return 0;
    }
    contextP->used = olWord(contextP->block);
    contextP->recordCount = olWord(contextP->block + 2);
    if (contextP->used < 9 || contextP->used > OL_BLOCK_SIZE ||
        contextP->recordCount == 0 || contextP->recordCount > 204) {
        return 0;
    }
#if defined(__WATCOMC__) && defined(__I86__)
    /* Fixed-width spelling entries can be checked in a single traversal. */
    if (contextP->version == 2 && contextP->features) {
        keyLength = contextP->block[5];
        if (keyLength != contextP->index[0] || 8 + keyLength > contextP->used ||
            olCompare(contextP->block + 8, keyLength, contextP->index + 1, keyLength)) {
            return 0;
        }
        keyLength = olSpellLeaf16(contextP->block, contextP->key, contextP->used,
                                  contextP->recordCount, contextP->setCount);
        if (!keyLength) {
            return 0;
        }
        goto checkedRecords;
    }
#endif
    position = 4;
    keyLength = 0;
    for (record = 0; record < contextP->recordCount; ++record) {
        if (!olRecord(contextP, &position, &keyLength, &valueLength,
                      &valuePosition)) {
            return 0;
        }
        if (record == 0) {
            if (olCompare(contextP->key, keyLength, contextP->index + 1,
                          contextP->index[0]) != 0) {
                return 0;
            }
        }
        if (valueLength > OL_INLINE_MAX) {
            valueOffset = olLong(contextP->block + valuePosition);
            if (valueOffset < contextP->blobOffset ||
                valueOffset > contextP->fileSize ||
                valueLength > contextP->fileSize - valueOffset) {
                return 0;
            }
        }
        if (contextP->kind == OL_DICTIONARY) {
            if (valueLength != (contextP->version == 2 ?
                OL_ENTRY_BASE_BYTES + contextP->features : 1)) {
                return 0;
            }
            flag = contextP->block[valuePosition];
            if ((flag & 3) != OL_FOLD_CASE && (flag & 3) != OL_EXACT_CASE) {
                return 0;
            }
            if (contextP->version == 1 ? flag > 3 :
                (flag > 31 || olWord(contextP->block + valuePosition + 1) >=
                 contextP->setCount ||
                 (contextP->features && contextP->block[valuePosition + 5] > 7) ||
                 ((flag & OL_FORBIDDEN) && ((flag & (OL_STANDALONE | OL_NO_SUGGEST)) ||
                   olWord(contextP->block + valuePosition + 1) ||
                   contextP->block[valuePosition + 3] || contextP->block[valuePosition + 4] ||
                   (contextP->features && contextP->block[valuePosition + 5]))))) {
                return 0;
            }
        }
        if (contextP->kind == OL_HYPHENATION) {
            if (valueLength >= keyLength) {
                return 0;
            }
            for (index = 0; index < valueLength; ++index) {
                if (contextP->block[valuePosition + index] == 0 ||
                    contextP->block[valuePosition + index] >= keyLength ||
                    (index != 0 && contextP->block[valuePosition + index] <=
                     contextP->block[valuePosition + index - 1])) {
                    return 0;
                }
            }
        }
    }
    if (position != contextP->used) {
        return 0;
    }
#if defined(__WATCOMC__) && defined(__I86__)
checkedRecords:
#endif
    for (index = contextP->used; index < OL_BLOCK_SIZE; ++index) {
        if (contextP->block[index] != 0) {
            return 0;
        }
    }
    for (index = 0; index < keyLength; ++index) {
        contextP->previous[index] = contextP->key[index];
    }
    if (contextP->leavesP) {
        unsigned short slot = contextP->leavesP->next;
        contextP->leavesP->tag[slot] = blockNumber + 1;
        contextP->leavesP->lastLength[slot] = (unsigned char)keyLength;
        for (index = 0; index < keyLength; ++index) {
            contextP->leavesP->last[slot][index] = contextP->key[index];
        }
        olCopyLeaf(contextP->leavesP->data[slot], contextP->block);
        contextP->leavesP->next = (unsigned char)((slot + 1) % OL_LEAF_SLOTS);
    }
    contextP->lastKeyLength = (unsigned char)keyLength;
    contextP->cachedBlock = blockNumber;
    contextP->key[keyLength] = 0;
    return 1;
}

/* Initialize from the explicit 64-byte header. Maximum offsets are kept
 * below 2 GiB to match the target FilePos signed-offset interface. */
/*
 * Opening drops active cache references and leaves valid clear until all
 * header checks and the last-byte read (for nonempty data) succeed. OLX1
 * accepts each declared file kind. OLX2 here is a dictionary format, with
 * optional compound roles, anchored rules and a break character.
 */
int OL_CALL olOpen(OLContext *contextP, OLRead read, void *userP,
                   unsigned char expectedKind)
{
    unsigned short index;
    unsigned long entries;

    contextP->leavesP = (void *)0;
    contextP->valid = 0;
    contextP->version = 0;
    contextP->clockState = OL_CLOCK_IDLE;
    contextP->searchTicks = OL_SUGGEST_COLD_TICKS;
    contextP->cachedBlock = 0xffffffffUL;
    for (index = 0; index < OL_INDEX_BANKS / OL_INDEX_WAYS; ++index) {
        contextP->nextIndexBank[index] = 0;
    }
    for (index = 0; index < OL_INDEX_BANKS; ++index) {
        contextP->indexBlock[index] = 0xffffffffUL;
    }
    for (index = 0; index < OL_TOP_COUNT; ++index) {
        contextP->top[index].record[0] = 0;
    }
    contextP->read = read;
    contextP->userP = userP;
    if (expectedKind < OL_DICTIONARY || expectedKind > OL_HYPHENATION ||
        read(userP, 0, 64, contextP->block) != 1) {
        return -1;
    }
    contextP->version = contextP->block[5];
    contextP->features = contextP->block[7];
    if (contextP->block[0] != 'O' || contextP->block[1] != 'L' ||
        contextP->block[2] != 'X' ||
        (contextP->version != 1 &&
         (contextP->version != 2 || expectedKind != OL_DICTIONARY)) ||
        contextP->block[3] != '0' + contextP->version ||
        contextP->block[4] != expectedKind ||
        contextP->block[6] != OL_KEY_MAX ||
        contextP->features > (contextP->version == 2 ? OLX2_EXTENDED : 0) ||
        olWord(contextP->block + 8) != 64 ||
        olWord(contextP->block + 10) != OL_BLOCK_SIZE ||
        olLong(contextP->block + 20) != 64) {
        return -1;
    }
    contextP->compoundMin = contextP->features ? contextP->block[52] : 0;
    contextP->breakChar = contextP->features ? contextP->block[53] : 0;
    if ((contextP->compoundMin && contextP->compoundMin != 2 &&
         contextP->compoundMin != 3) ||
        (contextP->breakChar && contextP->breakChar != '-')) {
        return -1;
    }
    for (index = contextP->features ? 54 : contextP->version == 2 ? 52 : 44;
         index < 64; ++index) {
        if (contextP->block[index] != 0) {
            return -1;
        }
    }
    contextP->kind = expectedKind;
    entries = olLong(contextP->block + 12);
    contextP->indexCount = olLong(contextP->block + 16);
    contextP->dataOffset = olLong(contextP->block + 24);
    contextP->blobOffset = olLong(contextP->block + 28);
    contextP->fileSize = olLong(contextP->block + 32);
    contextP->ruleOffset = olLong(contextP->block + 44);
    contextP->setOffset = olLong(contextP->block + 48);
    if (contextP->indexCount > (0x7fffffffUL - 64) /
                               (OL_INDEX_SIZE + OL_BLOCK_SIZE) ||
        contextP->dataOffset != 64 + contextP->indexCount * OL_INDEX_SIZE ||
        contextP->blobOffset != contextP->dataOffset +
                                contextP->indexCount * OL_BLOCK_SIZE ||
        contextP->fileSize < contextP->blobOffset ||
        contextP->fileSize > 0x7fffffffUL ||
        entries < contextP->indexCount ||
        entries > contextP->indexCount * 204UL ||
        (contextP->indexCount == 0 &&
         (contextP->fileSize != 64 || contextP->version == 2))) {
        return -1;
    }
    if (contextP->version == 2 && !olOpenRules(contextP)) {
        return -1;
    }
    if (contextP->fileSize > 64 &&
        !olReadRange(contextP, contextP->fileSize - 1, 1, contextP->key)) {
        return -1;
    }
    contextP->valid = 1;
    return 1;
}

#if defined(__WATCOMC__) && defined(__I86__)
/* Search validated six-byte spelling records in place. Return the matching
 * record offset, the negative offset of its successor, or zero past the end.
 * DS:SI scans suffixes, ES:DI compares the matching range in the query. */
int olSpellSeek16(const unsigned char *blockP, const unsigned char *wordP,
                  unsigned short length, unsigned short used);
#pragma aux olSpellSeek16 = \
    "push ds" "push bp" "mov bp, sp" "mov ds, dx" "cld" \
    "push si" "push di" "add bx, si" "push bx" "push cx" \
    "add si, 4" "xor dx, dx" \
    "sk_record:" \
    "cmp si, [bp-6]" "jae sk_end" "mov bx, si" "lodsw" "add si, 2" \
    "xor cx, cx" "mov cl, ah" "xor ah, ah" "cmp ax, dx" "ja sk_skip" \
    "mov di, [bp-4]" "add di, ax" "mov dx, [bp-8]" "sub dx, ax" \
    "jz sk_miss" "cmp cx, dx" "jbe sk_compare" "mov cx, dx" \
    "sk_compare:" "repe cmpsb" "ja sk_miss" "jb sk_less" \
    "mov dx, di" "sub dx, [bp-4]" "cmp dx, [bp-8]" "jb sk_next" \
    "mov ax, si" "sub ax, bx" "sub ax, 4" "cmp al, [bx+1]" "je sk_hit" "jmp sk_miss" \
    "sk_less:" "mov dx, di" "sub dx, [bp-4]" "dec dx" \
    "sk_next:" "mov cl, [bx+1]" "xor ch, ch" "lea si, [bx+4]" \
    "sk_skip:" "add si, cx" "add si, 6" "jmp sk_record" \
    "sk_hit:" "mov ax, bx" "sub ax, [bp-2]" "jmp sk_return" \
    "sk_miss:" "mov ax, [bp-2]" "sub ax, bx" "jmp sk_return" \
    "sk_end:" "xor ax, ax" \
    "sk_return:" "mov sp, bp" "pop bp" "pop ds" \
    parm [dx si] [es di] [cx] [bx] value [ax] modify [ax bx cx dx si di];
#endif

/* Perform one exact lookup and copy the value only after checking capacity. */
/*
 * A miss in a nonempty lexicon saves the first greater key in the selected
 * leaf, or the last key if the query falls beyond it. The correction search
 * uses this neighbor as evidence for a retry. A hit sets lengthP before
 * testing capacity, allowing the caller to size its destination.
 */
int OL_CALL olFind(OLContext *contextP, const unsigned char *keyP,
                   unsigned short keyLength, unsigned char *valueP,
                   unsigned short capacity, unsigned short *lengthP)
{
    unsigned long blockNumber;
    unsigned short position;
    unsigned short common;
    unsigned short prefix;
    unsigned short suffix;
    unsigned short valueLength;
    unsigned short valuePosition;
    unsigned short record;
    unsigned short index;
    unsigned short matched;
    unsigned short limit;
    const unsigned char *nearestP;

    if (OL_TIME_UP(contextP)) {
        return -1;
    }
    *lengthP = 0;
    if (!contextP->valid || !olKeyValid(keyP, keyLength)) {
        return -1;
    }
    if (contextP->indexCount == 0) {
        return 0;
    }
    /* Nearby mutation probes commonly stay inside the current leaf. Its
     * first and last keys were validated by olLoad; this closed range can
     * answer both hits and misses without seeking through the index again. */
    if (contextP->cachedBlock == 0xffffffffUL ||
        olCompare(contextP->block + 8, contextP->block[5], keyP, keyLength) > 0 ||
        olCompare(contextP->previous, contextP->lastKeyLength, keyP, keyLength) < 0) {
        if (!olLocate(contextP, keyP, keyLength, &blockNumber) ||
            !olLoad(contextP, blockNumber)) {
            return -1;
        }
    }
#if defined(__WATCOMC__) && defined(__I86__)
    if (contextP->version == 2 && contextP->features) {
        int seek = olSpellSeek16(contextP->block, keyP, keyLength, contextP->used);
        if (!seek) {
            prefix = 0;
            suffix = contextP->lastKeyLength;
            nearestP = contextP->previous;
            goto missing;
        }
        position = (unsigned short)(seek > 0 ? seek : -seek);
        prefix = contextP->block[position];
        suffix = contextP->block[position + 1];
        if (seek < 0) {
            nearestP = contextP->block + position + 4;
            goto missing;
        }
        valueLength = OL_ENTRY_BYTES;
        valuePosition = position + 4 + suffix;
        goto found;
    }
#endif
    position = 4;
    common = 0;
    /* olLoad has already validated record sizes and sorted keys. Compare
     * the stored suffix directly, reusing the previous key's match length.
     * A longer shared prefix inherits the previous key's smaller mismatch. */
    for (record = 0; record < contextP->recordCount; ++record) {
        prefix = contextP->block[position];
        suffix = contextP->block[position + 1];
        valueLength = olWord(contextP->block + position + 2);
        position += 4;
        valuePosition = position + suffix;
        if (prefix <= common) {
            limit = keyLength - prefix;
            if (limit > suffix) {
                limit = suffix;
            }
            matched = 0;
            while (matched < limit &&
                   contextP->block[position + matched] == keyP[prefix + matched]) {
                ++matched;
            }
            common = prefix + matched;
            if (matched < suffix && (common == keyLength ||
                contextP->block[position + matched] > keyP[common])) {
                nearestP = contextP->block + position;
                goto missing;
            }
            if (matched == suffix && common == keyLength) {
                goto found;
            }
        }
        position = valuePosition +
                   (valueLength <= OL_INLINE_MAX ? valueLength : 4);
    }
    prefix = 0;
    suffix = contextP->lastKeyLength;
    nearestP = contextP->previous;

missing:
    /* Retry ranking uses the same nearest key that the full scan decoded. */
    for (index = 0; index < prefix; ++index) {
        contextP->key[index] = keyP[index];
    }
    for (index = 0; index < suffix; ++index) {
        contextP->key[prefix + index] = nearestP[index];
    }
    contextP->key[prefix + suffix] = 0;
    return 0;

found:
    /* Suggestion callers use the exact hit in the shared key buffer. */
    for (index = 0; index < keyLength; ++index) {
        contextP->key[index] = keyP[index];
    }
    contextP->key[keyLength] = 0;
    *lengthP = valueLength;
    if (valueLength > capacity) {
        return -2;
    }
    if (valueLength > OL_INLINE_MAX) {
        if (!olReadRange(contextP, olLong(contextP->block + valuePosition),
                         valueLength, valueP)) {
            return -1;
        }
    } else {
        for (index = 0; index < valueLength; ++index) {
            valueP[index] = contextP->block[valuePosition + index];
        }
    }
    return 1;
}

/* Direct SBCS case maps avoid resource calls for letters in spelling loops. */
static const unsigned char olFoldMap[256] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
    0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f,
    0x40, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f,
    0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f,
    0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f,
    0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f,
    0x8a, 0x8c, 0x8d, 0x8e, 0x96, 0x9a, 0x9f, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f,
    0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d, 0x9e, 0x9f,
    0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xbe, 0xbf,
    0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf,
    0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0x88, 0x8b, 0x9b, 0xcf, 0xcf,
    0xd0, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd8, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xde,
    0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0x89, 0x90, 0x87, 0x91, 0x8f, 0x92, 0x94, 0x95, 0x93, 0x97, 0x99,
    0xf0, 0x98, 0x9c, 0x9e, 0x9d, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff
};
static const unsigned char olUpperMap[256] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
    0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f,
    0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f,
    0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f,
    0x60, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f,
    0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f,
    0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0xe7, 0xcb, 0xe5, 0x80, 0xcc, 0x81, 0x82, 0x83, 0xe9,
    0xe6, 0xe8, 0xea, 0xed, 0xeb, 0xec, 0x84, 0xee, 0xf1, 0xef, 0x85, 0xcd, 0xf2, 0xf4, 0xf3, 0x86,
    0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf,
    0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xae, 0xaf,
    0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xce,
    0xd0, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd9, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xdf, 0xdf,
    0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef,
    0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff
};

/*
 * Return the single GEOS byte used by case-insensitive comparisons. The
 * external entry point and the local macro below use the same table.
 */
unsigned char OL_CALL olLower(unsigned char character)
{
    return olFoldMap[character];
}

/*
 * Return the uppercase GEOS byte used to form case probes. Bytes without an
 * uppercase mapping map to themselves.
 */
unsigned char OL_CALL olUpper(unsigned char character)
{
    return olUpperMap[character];
}

#define olLower(c) (olFoldMap[(unsigned char)(c)])
#define olUpper(c) (olUpperMap[(unsigned char)(c)])

#ifdef __WATCOMC__
/* Thesaurus and hyphenation use OpenLexCode without spelling rules. */
#pragma code_seg("OpenMorphCode")
#endif
#include "openmorph.inc"

#ifdef __WATCOMC__
/* Keep correction code out of the reader resource used by IH and ET. */
#pragma code_seg("OpenSuggestCode")
#endif

/* Compare GEOS byte spelling after simple case folding. Equal raw bytes
 * need no mapping: most matching letters in a candidate use that path. */
#define OL_SAME_LETTER(a, b) ((a) == (b) || olLower(a) == olLower(b))

/* Compare folded candidates for deduplication without expanding characters. */
int OL_CALL olSameFold(const unsigned char *leftP, unsigned short leftLength,
                       const unsigned char *rightP, unsigned short rightLength)
{
    unsigned short index;

    if (leftLength != rightLength) {
        return 0;
    }
    for (index = 0; index < leftLength; ++index) {
        if (!OL_SAME_LETTER(leftP[index], rightP[index])) {
            return 0;
        }
    }
    return 1;
}

/* Return zero or one for a match within one edit, and two otherwise. */
unsigned short OL_CALL olDistanceOne(const unsigned char *leftP, unsigned short left,
                                     const unsigned char *rightP, unsigned short right)
{
    if (left > right + 1 || right > left + 1) {
        return 2;
    }
    while (left && right && OL_SAME_LETTER(*leftP, *rightP)) {
        ++leftP;
        ++rightP;
        --left;
        --right;
    }
    while (left && right && OL_SAME_LETTER(leftP[left - 1], rightP[right - 1])) {
        --left;
        --right;
    }
    if (!left || !right) {
        return left + right;
    }
    if (left == right && (left == 1 || (left == 2 &&
        OL_SAME_LETTER(leftP[0], rightP[1]) && OL_SAME_LETTER(leftP[1], rightP[0])))) {
        return 1;
    }
    return 2;
}

/* At the first mismatch an optimal alignment starts with a replacement,
 * insertion, deletion or adjacent swap, followed by at most one edit.
 * A swap advances both pointers by two, preventing overlapping edits.
 * Return the optimal-string-alignment distance, saturated at three. */
unsigned short OL_CALL olDistance(const unsigned char *keyP,
                                  const unsigned char *wordP,
                                  unsigned short wordLength, unsigned short keyLength)
{
    unsigned short best;
    unsigned short distance;

    if (wordLength > keyLength + 2 || keyLength > wordLength + 2) {
        return 3;
    }
    while (wordLength && keyLength && OL_SAME_LETTER(*wordP, *keyP)) {
        ++wordP;
        ++keyP;
        --wordLength;
        --keyLength;
    }
    while (wordLength && keyLength && OL_SAME_LETTER(wordP[wordLength - 1], keyP[keyLength - 1])) {
        --wordLength;
        --keyLength;
    }
    if (!wordLength || !keyLength) {
        return wordLength + keyLength;
    }
    best = olDistanceOne(wordP + 1, wordLength - 1, keyP + 1, keyLength - 1);
    if (wordLength > 1 && keyLength > 1 &&
        OL_SAME_LETTER(wordP[0], keyP[1]) && OL_SAME_LETTER(wordP[1], keyP[0])) {
        distance = olDistanceOne(wordP + 2, wordLength - 2, keyP + 2, keyLength - 2);
        if (distance < best) {
            best = distance;
        }
    }
    if (best && wordLength <= keyLength) {
        distance = olDistanceOne(wordP, wordLength, keyP + 1, keyLength - 1);
        if (distance < best) {
            best = distance;
        }
    }
    if (best && keyLength <= wordLength) {
        distance = olDistanceOne(wordP + 1, wordLength - 1, keyP, keyLength);
        if (distance < best) {
            best = distance;
        }
    }
    return best + 1;
}

#undef OL_SAME_LETTER

/* Copy a bounded candidate including its terminator without libc or a stack
 * buffer. Every caller supplies a validated length no greater than 64. */
void OL_CALL olSuggestCopy(unsigned char *targetP,
                           const unsigned char *sourceP, unsigned short length)
{
    unsigned short index;

    for (index = 0; index < length; ++index) {
        targetP[index] = sourceP[index];
    }
    targetP[length] = 0;
}

/* Two-letter Latin spellings of single GEOS characters. */
static const unsigned char olJoinedForms[][3] = {
    {'s', 's', 0xa7}, {'a', 'e', 0x8a}, {'a', 'e', 0xbe},
    {'o', 'e', 0x9a}, {'o', 'e', 0xcf}, {'u', 'e', 0x9f}
};

/* A common two-letter spelling of a single encoded letter counts as one
 * edit for suggestions. Dictionary verification still checks exact forms. */
int OL_CALL olJoinedLetter(const unsigned char *longP,
                            const unsigned char *shortP,
                            unsigned short shortLength)
{
    unsigned short place;
    unsigned short form;
    unsigned char left;
    unsigned char right;
    unsigned char letter;

    for (place = 0; place < shortLength; ++place) {
        if (olLower(longP[place]) != olLower(shortP[place])) {
            break;
        }
    }
    if (place == shortLength) {
        return 0;
    }
    letter = olLower(shortP[place]);
    left = olLower(longP[place]);
    right = olLower(longP[place + 1]);

    for (form = 0; form < sizeof(olJoinedForms) / sizeof(olJoinedForms[0]); ++form) {
        if (left == olJoinedForms[form][0] && right == olJoinedForms[form][1] &&
            letter == olJoinedForms[form][2]) {
            ++place;
            return olSameFold(longP + place + 1, shortLength - place,
                              shortP + place, shortLength - place);
        }
    }
    return 0;
}

unsigned char OL_CALL olAccentBase(unsigned char character);

/* Collapse only single-letter equivalents for ranking, including a
 * joined spelling whose two Latin letters are the same. */
unsigned char OL_CALL olSuggestBase(unsigned char letter)
{
    unsigned short form;

    if (letter < 0x80) {
        return olLower(letter);
    }
    letter = olAccentBase(letter);
    if (letter < 0x80) {
        return letter;
    }
    for (form = 0; form < sizeof(olJoinedForms) / sizeof(olJoinedForms[0]); ++form) {
        if (letter == olJoinedForms[form][2] &&
            olJoinedForms[form][0] == olJoinedForms[form][1]) {
            return olJoinedForms[form][0];
        }
    }
    return letter;
}

/* Copy ASCII unchanged. The edit comparator already ignores its case. */
/*
 * Write exactly length bytes and report whether a non-ASCII letter changed
 * beyond ordinary case folding. The distance routine consumes explicit
 * lengths, so the temporary result needs no terminator.
 */
int OL_CALL olSuggestFoldBases(unsigned char *targetP,
                                const unsigned char *sourceP, unsigned short length)
{
    unsigned short index;
    unsigned char letter;
    unsigned char base;
    int changed;

    changed = 0;
    for (index = 0; index < length; ++index) {
        letter = sourceP[index];
        if (letter >= 0x80) {
            base = olSuggestBase(letter);
            changed |= base != olLower(letter);
            letter = base;
        }
        targetP[index] = letter;
    }
    return changed;
}

/* Prefer a preserved base letter within one edit tier. Store only the
 * result order in mutation[] after all generation is finished. */
/*
 * Score each retained word into a separate display order. Keep the original
 * per-word lengths and scores aligned. Once ranking is complete,
 * mutation[place] contains the source index for that display position.
 */
void OL_CALL olSuggestOrder(OLSuggestWorkspace *workspaceP,
                            const unsigned char *wordP, unsigned short wordLength)
{
    unsigned char ranks[OL_SUGGEST_MAX];
    unsigned short index;
    unsigned short place;
    unsigned short length;
    unsigned short distance;
    unsigned short baseDistance;
    unsigned short rank;
    unsigned char score;
    int wordChanged;
    int changed;

    if (workspaceP->count < 2) {
        workspaceP->mutation[0] = 0;
        return;
    }
    wordChanged = olSuggestFoldBases(workspaceP->folded, wordP, wordLength);
    for (index = 0; index < workspaceP->count; ++index) {
        score = workspaceP->scores[index];
        distance = score / 8;
        length = workspaceP->lengths[index];
        rank = distance * 32 + 4 + (score & 7);
        /* At equal distance prefer a stored or licensed form, then a pair
         * of fragments, then a word inferred from three or more parts. */
        if (workspaceP->compoundFlags[index]) {
            rank += workspaceP->compoundFlags[index] == OL_MORPH_PAIR ? 2 : 9;
        }
        /* Prefer keeping the last typed letter over replacing only it. */
        if (distance == 1 && length == wordLength &&
            olSuggestBase(wordP[length - 1]) !=
            olSuggestBase(workspaceP->words[index][length - 1]) &&
            olSameFold(wordP, length - 1, workspaceP->words[index], length - 1)) {
            rank += 2;
        }
        if (distance) {
            changed = olSuggestFoldBases(workspaceP->probe, workspaceP->words[index], length);
            if (changed || wordChanged) {
                baseDistance = olDistance(workspaceP->probe, workspaceP->folded,
                                          wordLength, length);
                /* A compound that only removes a typed diacritic has
                 * weaker evidence than a stored or inflected form. */
                if (distance == 1 && baseDistance == 0 && wordChanged && !changed &&
                    length == wordLength && workspaceP->compoundFlags[index]) {
                    rank += 3;
                } else if (baseDistance < distance) {
                    rank -= 2 * (distance - baseDistance);
                }
            }
        }
        place = index;
        while (place && ranks[place - 1] > rank) {
            workspaceP->mutation[place] = workspaceP->mutation[place - 1];
            ranks[place] = ranks[place - 1];
            --place;
        }
        workspaceP->mutation[place] = (unsigned char)index;
        ranks[place] = (unsigned char)rank;
    }
}

/* Prefer simple typing edits when equally close suggestions compete. */
unsigned short OL_CALL olSuggestLocalHint(const unsigned char *wordP,
                                  unsigned short wordLength,
                                  const unsigned char *keyP,
                                  unsigned short keyLength, unsigned short hint)
{
    unsigned short index;
    const unsigned char *longP;
    unsigned short longLength;
    unsigned char typed;
    unsigned char key;

    index = 0;
    while (index < wordLength && index < keyLength &&
           olLower(wordP[index]) == olLower(keyP[index])) {
        ++index;
    }
    if (wordLength == keyLength) {
        if (index == wordLength) {
            return hint;
        }
        typed = olLower(wordP[index]);
        key = olLower(keyP[index]);
        if (index + 1 < wordLength &&
            typed == olLower(keyP[index + 1]) &&
            key == olLower(wordP[index + 1])) {
            return 2;
        }
        if ((typed >= 0x80 || key >= 0x80) &&
            olAccentBase(typed) == olAccentBase(key)) {
            return 2;
        }
    } else {
        longP = wordLength > keyLength ? wordP : keyP;
        longLength = wordLength > keyLength ? wordLength : keyLength;
        /* The first differing character may come after a repeated letter. */
        if ((index && olLower(longP[index - 1]) == olLower(longP[index])) ||
            (index + 1 < longLength &&
             olLower(longP[index]) == olLower(longP[index + 1]))) {
            return 2;
        }
        /* A missing interior consonant can leave a common letter
         * sequence intact on both sides. Keep stronger edit hints. */
        if (keyLength > wordLength && index > 1 && index + 1 < wordLength && hint > 3) {
            key = olLower(longP[index]);
            if (key >= 0x80) {
                key = olAccentBase(key);
            }
            if (key >= 'a' && key <= 'z' &&
                key != 'a' && key != 'e' && key != 'i' &&
                key != 'o' && key != 'u' && key != 'y') {
                return 3;
            }
        }
    }
    return hint;
}

/* Compare the number of changed capitals in independently verified
 * spellings of the same folded candidate. All three lengths match. */
int OL_CALL olSuggestCaseDifference(const unsigned char *typedP,
                                    const unsigned char *newP,
                                    const unsigned char *oldP,
                                    unsigned short length)
{
    int difference;
    int typedUpper;
    unsigned short index;

    difference = 0;
    for (index = 0; index < length; ++index) {
        if (newP[index] != oldP[index]) {
            typedUpper = typedP[index] != olLower(typedP[index]);
            difference += (newP[index] != olLower(newP[index])) != typedUpper;
            difference -= (oldP[index] != olLower(oldP[index])) != typedUpper;
        }
    }
    return difference;
}

/* In exact score ties, preserve the typed initial capitalization. */
/*
 * Compare the retained word against context.key at equal numeric score. The
 * initial-case preference applies when compoundMin is enabled. Unsigned
 * lexical order resolves the remaining ties.
 */
int OL_CALL olSuggestEarlier(const OLContext *contextP,
                             const unsigned char *wordP,
                             const unsigned char *oldP, unsigned short oldLength,
                             unsigned short newLength)
{
    if (contextP->compoundMin &&
        (oldP[0] == olLower(oldP[0])) != (contextP->key[0] == olLower(contextP->key[0]))) {
        return (wordP[0] == olLower(wordP[0])) == (oldP[0] == olLower(oldP[0]));
    }
    return olCompare(oldP, oldLength, contextP->key, newLength) < 0;
}

/* Three nearby letters can arrive out of order. Use this as a tie-break
 * among verified two-edit candidates, after ordinary one-edit repairs. */
int OL_CALL olSuggestShortSwap(const unsigned char *wordP,
                                const unsigned char *keyP, unsigned short length)
{
    unsigned char left, middle, right;
    unsigned char a, b, c;

    while (length && (*wordP == *keyP || olLower(*wordP) == olLower(*keyP))) {
        ++wordP;
        ++keyP;
        --length;
    }
    if (length < 3) {
        return 0;
    }
    left = olLower(wordP[0]);
    middle = olLower(wordP[1]);
    right = olLower(wordP[2]);
    a = olLower(keyP[0]);
    b = olLower(keyP[1]);
    c = olLower(keyP[2]);
    if (!((a == right && ((b == middle && c == left) ||
                          (b == left && c == middle))) ||
          (a == middle && b == right && c == left))) {
        return 0;
    }
    return olSameFold(wordP + 3, length - 3, keyP + 3, length - 3);
}

/* Only the repeated-span pass supplies this hint, after verifying the repair. */
#define OL_SUGGEST_REPEAT_HINT 8

/* Insert a decoded dictionary candidate into the best-eight list. Distance
 * always wins over the small mutation tie-break; raw lexical order settles
 * remaining ties deterministically. Scanning never stops merely because the
 * list is full, so a later one-edit correction can replace an earlier near miss. */
/*
 * The candidate is in context.key. Its caller establishes eligibility and
 * supplies any compound evidence. This routine removes folded duplicates,
 * chooses among verified case forms and keeps the eight lowest scores.
 * capacity limits each candidate including its NUL. olSuggestMorph later
 * enforces the total output size.
 */
void OL_CALL olSuggestOffer(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                            const unsigned char *wordP, unsigned short wordLength,
                            unsigned short keyLength, unsigned short hint,
                            unsigned short capacity, unsigned short compoundFlags)
{
    unsigned short distance;
    unsigned short score;
    unsigned short index;
    unsigned short position;
    int difference;
    unsigned short move;
    int identical;

    if (keyLength + 1 > capacity ||
        (hint != OL_SUGGEST_REPEAT_HINT &&
         (wordLength > keyLength + 2 || keyLength > wordLength + 2)) ||
        (contextP->version == 2 &&
         ((contextP->key[0] == contextP->breakChar && wordP[0] != contextP->breakChar) ||
          (contextP->key[keyLength - 1] == contextP->breakChar &&
           wordP[wordLength - 1] != contextP->breakChar))) ||
        (keyLength == wordLength && olCompare(contextP->key, keyLength, wordP, wordLength) == 0)) {
        return;
    }
    if (hint == OL_SUGGEST_REPEAT_HINT) {
        distance = 1;
        hint = 6;
    } else {
        distance = olDistance(contextP->key, wordP, wordLength, keyLength);
    }
    if (distance > 2) {
        return;
    }
    if (contextP->version == 2 && distance == 1 && hint > 2) {
        hint = olSuggestLocalHint(wordP, wordLength, contextP->key, keyLength, hint);
    }
    if (contextP->compoundMin && distance == 2 && hint >= 4 &&
        keyLength == wordLength && olSuggestShortSwap(wordP, contextP->key, keyLength)) {
        hint = 1;
    }
    if (contextP->version == 2 && distance == 2 && hint >= 4) {
        hint = 4 + 2 * (olLower(wordP[0]) != olLower(contextP->key[0])) +
                   (olLower(wordP[wordLength - 1]) != olLower(contextP->key[keyLength - 1]));
    }
    if (contextP->version == 2 && distance == 2 &&
        ((wordLength == keyLength + 1 && olJoinedLetter(wordP, contextP->key, keyLength)) ||
         (keyLength == wordLength + 1 && olJoinedLetter(contextP->key, wordP, wordLength)))) {
        distance = 1;
    }
    score = distance * 8 + hint;
    for (index = 0; index < workspaceP->count; ++index) {
        if (olSameFold(contextP->key, keyLength, workspaceP->words[index],
                       workspaceP->lengths[index])) {
            identical = olCompare(contextP->key, keyLength, workspaceP->words[index],
                                  keyLength) == 0;
            if (identical) {
                if (workspaceP->compoundFlags[index] < compoundFlags) {
                    compoundFlags = workspaceP->compoundFlags[index];
                } else {
                    workspaceP->compoundFlags[index] = (unsigned char)compoundFlags;
                }
            }
            if (contextP->version == 2 && keyLength == wordLength && !identical) {
                difference = olSuggestCaseDifference(wordP, contextP->key,
                                        workspaceP->words[index], keyLength);
                if (difference > 0 || (!difference && score >= workspaceP->scores[index])) {
                    return;
                }
                if (workspaceP->scores[index] < score) {
                    score = workspaceP->scores[index];
                }
            } else if (contextP->version == 2 &&
                keyLength &&
                olLower(contextP->key[0]) != olUpper(contextP->key[0]) &&
                olLower(wordP[0]) != olUpper(wordP[0]) &&
                contextP->key[0] != workspaceP->words[index][0]) {
                if ((contextP->key[0] != olLower(contextP->key[0])) !=
                    (wordP[0] != olLower(wordP[0]))) {
                    return;
                }
                score = workspaceP->scores[index] < score ?
                        workspaceP->scores[index] : score;
            } else if (score >= workspaceP->scores[index]) {
                return;
            }
            /* Remove a weaker duplicate before inserting its better score. */
            --workspaceP->count;
            for (move = index; move < workspaceP->count; ++move) {
                olSuggestCopy(workspaceP->words[move], workspaceP->words[move + 1],
                               workspaceP->lengths[move + 1]);
                workspaceP->lengths[move] = workspaceP->lengths[move + 1];
                workspaceP->scores[move] = workspaceP->scores[move + 1];
                workspaceP->compoundFlags[move] = workspaceP->compoundFlags[move + 1];
            }
            break;
        }
    }
    position = 0;
    while (position < workspaceP->count &&
           (workspaceP->scores[position] < score ||
            (workspaceP->scores[position] == score &&
             olSuggestEarlier(contextP, wordP, workspaceP->words[position],
                              workspaceP->lengths[position], keyLength)))) {
        ++position;
    }
    if (position == OL_SUGGEST_MAX) {
        return;
    }
    if (workspaceP->count < OL_SUGGEST_MAX) {
        ++workspaceP->count;
    }
    for (move = workspaceP->count - 1; move > position; --move) {
        olSuggestCopy(workspaceP->words[move], workspaceP->words[move - 1],
                       workspaceP->lengths[move - 1]);
        workspaceP->lengths[move] = workspaceP->lengths[move - 1];
        workspaceP->scores[move] = workspaceP->scores[move - 1];
        workspaceP->compoundFlags[move] = workspaceP->compoundFlags[move - 1];
    }
    olSuggestCopy(workspaceP->words[position], contextP->key, keyLength);
    workspaceP->lengths[position] = (unsigned char)keyLength;
    workspaceP->scores[position] = (unsigned char)score;
    workspaceP->compoundFlags[position] = (unsigned char)compoundFlags;
}

/* Remember the nearest rule-bearing keys for the separate generation pass.
 * The comparison uses the leading portion of the input so an ending absent
 * from the stored stem does not, by itself, use up the edit-distance budget. */
/*
 * The four saved slots also stage whole-word compound repairs with set
 * zero. For those candidates the distance is measured over the entire
 * input. The list uses a distance-and-length score independent of the final
 * suggestion score.
 */
void OL_CALL olSuggestStem(OLContext *contextP, OLMorphWorkspace *morphP,
                          const unsigned char *wordP, unsigned short wordLength,
                          unsigned short keyLength, unsigned short set)
{
    unsigned short index;
    unsigned short move;
    unsigned short distance;
    unsigned short score;
    unsigned short difference;
    unsigned short prefixLength;

    prefixLength = set && keyLength < wordLength ? keyLength : wordLength;
    difference = keyLength < wordLength ? wordLength - keyLength :
                                        keyLength - wordLength;
    if (difference > 8) {
        return;
    }
    distance = olDistance(contextP->key, wordP, prefixLength, keyLength);
    if (distance > 2) {
        return;
    }
    score = distance * 9 + difference;
    for (index = 0; index < morphP->suggestCount; ++index) {
        if (olCompare(contextP->key, keyLength, morphP->suggestStems[index],
                      morphP->suggestLengths[index]) == 0) {
            return;
        }
    }
    index = 0;
    while (index < morphP->suggestCount &&
           morphP->suggestScores[index] <= score) {
        ++index;
    }
    if (index == OL_MORPH_SUGGEST_STEMS) {
        return;
    }
    if (morphP->suggestCount < OL_MORPH_SUGGEST_STEMS) {
        ++morphP->suggestCount;
    }
    for (move = morphP->suggestCount - 1; move > index; --move) {
        olSuggestCopy(morphP->suggestStems[move],
                      morphP->suggestStems[move - 1],
                      morphP->suggestLengths[move - 1]);
        morphP->suggestLengths[move] = morphP->suggestLengths[move - 1];
        morphP->suggestSets[move] = morphP->suggestSets[move - 1];
        morphP->suggestScores[move] = morphP->suggestScores[move - 1];
    }
    olSuggestCopy(morphP->suggestStems[index], contextP->key, keyLength);
    morphP->suggestLengths[index] = (unsigned char)keyLength;
    morphP->suggestSets[index] = set;
    morphP->suggestScores[index] = (unsigned char)score;
}

/* olLoad validated the entire spelling leaf. Walk its front-coded keys with
 * the fixed metadata width already checked by the reader. A suggestion pass
 * keeps the leaf loaded and never accepts external record positions. */
static unsigned short OL_CALL olSuggestNext(OLContext *contextP, unsigned short *positionP,
                                             unsigned short *valueP)
{
    const unsigned char *recordP;
    unsigned char *keyP;
    unsigned short prefix;
    unsigned short suffix;
    unsigned short i;
    recordP = contextP->block + *positionP;
    prefix = recordP[0];
    suffix = recordP[1];
    keyP = contextP->key + prefix;
    for (i = 0; i < suffix; ++i) {
        keyP[i] = recordP[4 + i];
    }
    keyP[suffix] = 0;
    *valueP = *positionP + 4 + suffix;
    *positionP = *valueP + OL_ENTRY_BASE_BYTES + contextP->features;
    return prefix + suffix;
}

/* Examine four leaves around one lexical region while sharing the ranked list
 * across typed and folded searches. Prefix extensions such as hous -> house
 * receive a useful one-edit tie-break without claiming corpus frequencies. */
/*
 * queryP chooses the neighborhood while wordP supplies the original
 * spelling for scoring. In a timed morphology search, visit at most two
 * leaves per window. For OLX2, eligible rule-bearing entries can supply
 * stems even if the key itself is ineligible as a standalone suggestion.
 */
int OL_CALL olSuggestWindow(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                            OLMorphWorkspace *morphP,
                            const unsigned char *queryP,
                            const unsigned char *wordP, unsigned short wordLength,
                            unsigned short capacity)
{
    unsigned long blockNumber;
    unsigned long endBlock;
    unsigned short position;
    unsigned short keyLength;
    unsigned short valueLength;
    unsigned short valuePosition;
    unsigned short record;
    unsigned short hint;
    unsigned short set;
    unsigned char flags;

    if (!olLocate(contextP, queryP, wordLength, &blockNumber)) {
        return 0;
    }
    blockNumber = blockNumber == 0 ? 0 : blockNumber - 1;
    /* In a timed lookup, reserve work for repairs outside this lexical neighborhood. */
    endBlock = blockNumber + (morphP && contextP->clockState == OL_CLOCK_SEARCH ? 2 : 4);
    if (endBlock > contextP->indexCount) {
        endBlock = contextP->indexCount;
    }
    while (blockNumber < endBlock) {
        if (!olLoad(contextP, blockNumber)) {
            return 0;
        }
        position = 4;
        keyLength = 0;
        for (record = 0; record < contextP->recordCount; ++record) {
            if (!(record & 15) && OL_TIME_UP(contextP)) {
                return 0;
            }
            if (morphP) {
                keyLength = olSuggestNext(contextP, &position, &valuePosition);
            } else if (!olRecord(contextP, &position, &keyLength, &valueLength,
                                 &valuePosition)) {
                return 0;
            }
            if (morphP) {
                flags = contextP->block[valuePosition];
                if (flags & (OL_FORBIDDEN | OL_NO_SUGGEST)) {
                    continue;
                }
                set = olWord(contextP->block + valuePosition + 1);
                if (set != 0) {
                    olSuggestStem(contextP, morphP, wordP, wordLength,
                                  keyLength, set);
                }
                if (!(flags & OL_STANDALONE)) {
                    continue;
                }
            }
            hint = keyLength == wordLength + 1 &&
                   olSameFold(contextP->key, wordLength, wordP, wordLength) ? 1 : 5;
            olSuggestOffer(contextP, workspaceP, wordP, wordLength,
                            keyLength, hint, capacity, 0);
        }
        ++blockNumber;
    }
    return 1;
}

/* Once lexical windows have been searched, the folded and probe buffers
 * can hold two exact misses until nearby stems have been tried. */
/*
 * Here a larger score means stronger evidence for retrying a miss. Preserve
 * up to two distinct candidates, replacing the weaker slot only when the
 * new score improves it. These scores are independent of final suggestion
 * ranks.
 */
void OL_CALL olSuggestRemember(OLSuggestWorkspace *workspaceP,
                               const unsigned char *candidateP,
                               unsigned short length, unsigned short hint,
                               unsigned short score)
{
    unsigned short index;
    unsigned short worst;
    unsigned char *slotP;

    worst = 0;
    for (index = 0; index < OL_SUGGEST_RETRY_COUNT; ++index) {
        slotP = index ? workspaceP->probe : workspaceP->folded;
        if (workspaceP->retryLengths[index] &&
            olCompare(candidateP, length, slotP, workspaceP->retryLengths[index]) == 0) {
            return;
        }
        if (workspaceP->retryScores[index] < workspaceP->retryScores[worst]) {
            worst = index;
        }
    }
    if (score > workspaceP->retryScores[worst]) {
        slotP = worst ? workspaceP->probe : workspaceP->folded;
        olSuggestCopy(slotP, candidateP, length);
        workspaceP->retryLengths[worst] = (unsigned char)length;
        workspaceP->retryHints[worst] = (unsigned char)hint;
        workspaceP->retryScores[worst] = score;
    }
}

/* Validate a surface form under the same budget used for ordinary probes.
 * A successful morphology lookup may leave a stem in the reader's key buffer,
 * so keep the actual checked spelling for ranking and display. */
/*
 * Charge only the budget olMorphCheck consumes. A positive result can still
 * carry NO_SUGGEST and produce no display entry. Zero denotes a miss or no
 * remaining allowance and a negative result propagates an error.
 */
int OL_CALL olSuggestSurface(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                             OLMorphWorkspace *morphP,
                             const unsigned char *candidateP,
                             unsigned short length, const unsigned char *wordP,
                             unsigned short wordLength, unsigned short hint,
                             unsigned short capacity, unsigned short ceiling,
                             unsigned short perForm)
{
    unsigned char flag;
    unsigned short budget;
    int result;

    if (workspaceP->probes >= ceiling) {
        return 0;
    }
    budget = ceiling - workspaceP->probes;
    if (budget > perForm) {
        budget = perForm;
    }
    workspaceP->probes += budget;
    result = olMorphCheck(contextP, morphP, candidateP, length, &budget, &flag);
    workspaceP->probes -= budget;
    if (result == 1 && !(flag & OL_NO_SUGGEST)) {
        olSuggestCopy(contextP->key, candidateP, length);
        olSuggestOffer(contextP, workspaceP, wordP, wordLength, length, hint,
                       capacity, flag & OL_MORPH_JOINS);
    }
    return result;
}

/* ATTENTION: Form up to eight nearby alternatives for each of four stems.
 * There is no exhaustive expansion or second pass over the word list. */
int OL_CALL olSuggestDerived(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                             OLMorphWorkspace *morphP, const unsigned char *wordP,
                             unsigned short wordLength, unsigned short capacity)
{
    unsigned short index;
    unsigned short limit;
    unsigned short cursor;
    unsigned short length;
    int result;

    for (index = 0; index < morphP->suggestCount &&
                    workspaceP->probes < OL_SUGGEST_MORPH_PROBES / 2; ++index) {
        cursor = 0;
        for (limit = 0; limit < 8 &&
                       workspaceP->probes < OL_SUGGEST_MORPH_PROBES / 2; ++limit) {
            result = olMorphNext(contextP, morphP, morphP->suggestSets[index],
                                 morphP->suggestStems[index],
                                 morphP->suggestLengths[index], &cursor,
                                 workspaceP->mutation, &length);
            if (result < 0) {
                return 0;
            }
            if (!result) {
                break;
            }
            /* Score first to save dictionary reads for plausible corrections. */
            olSuggestCopy(contextP->key, workspaceP->mutation, length);
            if (olDistance(contextP->key, wordP, wordLength, length) <= 2 &&
                olCompare(contextP->key, length, wordP, wordLength) != 0 &&
                olSuggestSurface(contextP, workspaceP, morphP,
                                 workspaceP->mutation, length, wordP,
                                 wordLength, 4, capacity,
                                 OL_SUGGEST_MORPH_PROBES / 2,
                                 OL_SUGGEST_PROBES_PER_FORM) < 0) {
                return 0;
            }
        }
    }
    return 1;
}

/* Try one mutation. The OLX1 and OLX2 paths both count the actual lookups. */
int OL_CALL olSuggestTry(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                         OLMorphWorkspace *morphP,
                         const unsigned char *candidateP, unsigned short length,
                         const unsigned char *wordP, unsigned short wordLength,
                         unsigned short hint, unsigned short capacity)
{
    unsigned char flag;
    unsigned short valueLength;
    int result;

    if (morphP) {
        return olSuggestSurface(contextP, workspaceP, morphP, candidateP,
                                length, wordP, wordLength, hint, capacity,
                                OL_SUGGEST_MORPH_PROBES, OL_SUGGEST_PROBES_PER_FORM);
    }
    if (workspaceP->probes == OL_SUGGEST_PROBES) {
        return 0;
    }
    ++workspaceP->probes;
    result = olFind(contextP, candidateP, length, &flag, 1, &valueLength);
    if (result == 1) {
        olSuggestOffer(contextP, workspaceP, wordP, wordLength, length, hint, capacity, 0);
    }
    return result;
}

/* Probe one case form in a grouped pass: lowercase, typed, then titlecase.
 * Grouping avoids bouncing between distant uppercase/lowercase leaves for
 * every miss. Duplicate case forms cost no I/O; only dictionary hits qualify. */
int OL_CALL olSuggestProbe(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                           OLMorphWorkspace *morphP,
                           unsigned short length, const unsigned char *wordP,
                           unsigned short wordLength, unsigned short hint,
                           unsigned short capacity, unsigned short casePass)
{
    unsigned short index;

    for (index = 0; index < length; ++index) {
        workspaceP->probe[index] = olLower(workspaceP->mutation[index]);
    }
    workspaceP->probe[length] = 0;
    if (casePass == 1) {
        if (olCompare(workspaceP->mutation, length, workspaceP->probe, length) == 0) {
            return 1;
        }
        olSuggestCopy(workspaceP->probe, workspaceP->mutation, length);
    } else if (casePass == 2) {
        if (olUpper(workspaceP->probe[0]) == workspaceP->probe[0]) {
            return 1;
        }
        workspaceP->probe[0] = olUpper(workspaceP->probe[0]);
        if (olCompare(workspaceP->mutation, length, workspaceP->probe, length) == 0) {
            return 1;
        }
    }
    return olSuggestTry(contextP, workspaceP, morphP, workspaceP->probe, length,
                         wordP, wordLength, hint, capacity) >= 0;
}

/* Immutable accent bytes shared by equivalence checks and probe generation;
 * storing one copy avoids duplicate fixed data in the 16-bit library. */
static const unsigned char olAccents[] = {
    0x8a,0x8c,0x87,0x88,0x89,0x8b,0x8d,0x8e,0x8f,0x90,0x91,
    0x92,0x93,0x94,0x95,0x96,0x9a,0x97,0x98,0x99,0x9b,
    0x9f,0x9c,0x9d,0x9e,0xd8,0xde
};
static const unsigned char olAccentBases[] = "aaaaaaceeeeiiiinooooouuuuyy";

/* Return the basic Latin letter for the supported one-byte accent variants.
 * The equivalence is used to propose corrections, never to accept spelling. */
unsigned char OL_CALL olAccentBase(unsigned char character)
{
    unsigned short index;

    character = olLower(character);
    for (index = 0; index < sizeof(olAccents); ++index) {
        if (character == olAccents[index]) {
            return olAccentBases[index];
        }
    }
    return character;
}

/* Generate a small set of common one-edit mistakes, bounded by exact probes.
 * Deletions, transpositions and doubled-letter insertions cover typing errors;
 * accent substitutions bridge distant GEOS lexical regions such as a and ae
 * with dieresis. No generated string is returned without a dictionary hit. */
int OL_CALL olSuggestMutations(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                               OLMorphWorkspace *morphP,
                               const unsigned char *wordP,
                               unsigned short wordLength, unsigned short capacity,
                               unsigned short casePass)
{
    unsigned short position;
    unsigned short index;
    unsigned short variant;
    unsigned short hint;
    unsigned char letter;
    unsigned char replacement;

    for (position = 0; position < wordLength &&
                       workspaceP->probes < (morphP ? OL_SUGGEST_MORPH_PROBES :
                                                      OL_SUGGEST_PROBES); ++position) {
        if (wordLength > 1 && (position == 0 ||
            olLower(wordP[position]) != olLower(wordP[position - 1]))) {
            for (index = 0; index < wordLength - 1; ++index) {
                workspaceP->mutation[index] = wordP[index < position ? index : index + 1];
            }
            workspaceP->mutation[wordLength - 1] = 0;
            letter = olAccentBase(wordP[position]);
            /* An extra doubled letter or interior vowel is a useful generic
             * typo tie-break, not a claim about the word's corpus frequency. */
            hint = position + 1 < wordLength &&
                   olLower(wordP[position]) == olLower(wordP[position + 1]) ? 1 :
                   (position > 0 && position + 1 < wordLength &&
                    (letter == 'a' || letter == 'e' || letter == 'i' ||
                     letter == 'o' || letter == 'u')) ? 2 : 3;
            if (!olSuggestProbe(contextP, workspaceP, morphP, wordLength - 1,
                                 wordP, wordLength, hint, capacity, casePass)) {
                return 0;
            }
        }
        if (position + 1 < wordLength &&
            olLower(wordP[position]) != olLower(wordP[position + 1])) {
            olSuggestCopy(workspaceP->mutation, wordP, wordLength);
            workspaceP->mutation[position] = wordP[position + 1];
            workspaceP->mutation[position + 1] = wordP[position];
            if (!olSuggestProbe(contextP, workspaceP, morphP, wordLength,
                                 wordP, wordLength, 4, capacity, casePass)) {
                return 0;
            }
        }
        if (wordLength < OL_KEY_MAX && (position == 0 ||
            olLower(wordP[position]) != olLower(wordP[position - 1]))) {
            for (index = 0; index <= wordLength; ++index) {
                workspaceP->mutation[index] = wordP[index <= position ? index : index - 1];
            }
            workspaceP->mutation[wordLength + 1] = 0;
            if (!olSuggestProbe(contextP, workspaceP, morphP, wordLength + 1,
                                 wordP, wordLength, 1, capacity, casePass)) {
                return 0;
            }
        }
        letter = olLower(wordP[position]);
        for (variant = 0; variant <= sizeof(olAccents) &&
                          workspaceP->probes < (morphP ? OL_SUGGEST_MORPH_PROBES :
                                                         OL_SUGGEST_PROBES); ++variant) {
            replacement = variant < sizeof(olAccents) ? olAccents[variant] : olAccentBase(letter);
            if (replacement != letter && olAccentBase(replacement) == olAccentBase(letter)) {
                olSuggestCopy(workspaceP->mutation, wordP, wordLength);
                workspaceP->mutation[position] = wordP[position] != letter ?
                                                olUpper(replacement) : replacement;
                if (!olSuggestProbe(contextP, workspaceP, morphP, wordLength,
                                     wordP, wordLength, 0, capacity, casePass)) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

/* Check a real standalone spelling without trying unrelated reverse rules.
 * All exact candidates are canonical, so keep their actual case for display. */
/*
 * Count one exact probe. An eligible standalone hit can enter the display
 * list directly. For a miss or an eligible fragment, the shared key permits
 * a retry score based on bytes still matching past the edit. Forbidden and
 * suppressed hits cannot nominate retries.
 */
int OL_CALL olSuggestExact(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                           const unsigned char *wordP, unsigned short wordLength,
                           unsigned short length, unsigned short hint,
                           unsigned short capacity)
{
    unsigned char data[OL_ENTRY_BYTES];
    unsigned short size;
    unsigned short common;
    unsigned short changed;
    int result;

    ++workspaceP->probes;
    result = olFind(contextP, workspaceP->mutation, length, data, sizeof(data), &size);
    if (result < 0 || (result && size != OL_ENTRY_BASE_BYTES + contextP->features)) {
        return 0;
    }
    if (result && (data[0] & (OL_STANDALONE | OL_FORBIDDEN | OL_NO_SUGGEST)) ==
                   OL_STANDALONE) {
        olSuggestOffer(contextP, workspaceP, wordP, wordLength, length, hint, capacity, 0);
    } else if (!result || !(data[0] & (OL_FORBIDDEN | OL_NO_SUGGEST))) {
        /* Look for evidence after the edit in the closest decoded key.
         * This often identifies a compound or a flexion before it is checked. */
        common = 0;
        while (common < length && workspaceP->mutation[common] == contextP->key[common]) {
            ++common;
        }
        changed = 0;
        while (changed < common && changed < wordLength &&
               workspaceP->mutation[changed] == wordP[changed]) {
            ++changed;
        }
        /* Removing an adjacent duplicate is a strong candidate even
         * when the nearby index key has a different inflected ending.
         * This priority exceeds the prefix-evidence range (64 + 4*64). */
        if (hint == 1 && length + 1 == wordLength) {
            olSuggestRemember(workspaceP, workspaceP->mutation, length, hint,
                              (6 * OL_KEY_MAX + 16) + common);
        } else if (common >= 4 && changed < common) {
            olSuggestRemember(workspaceP, workspaceP->mutation, length, hint,
                              common + 4 * (common - changed) + 4 - hint);
        }
    }
    return 1;
}

/*
 * Recheck the two saved candidates in descending order of retry evidence.
 * Give each up to half a fresh retry allowance to establish a licensed
 * surface spelling. Empty slots and ordinary misses complete normally.
 * Return 0 on a verifier error.
 */
int OL_CALL olSuggestRetry(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                            OLMorphWorkspace *morphP, const unsigned char *wordP,
                            unsigned short wordLength, unsigned short capacity)
{
    unsigned short index;
    unsigned short best;
    unsigned short pass;

    workspaceP->probes = 0;
    best = workspaceP->retryScores[1] > workspaceP->retryScores[0] ? 1 : 0;
    for (pass = 0; pass < OL_SUGGEST_RETRY_COUNT; ++pass) {
        index = pass ? 1 - best : best;
        if (workspaceP->retryLengths[index] &&
            olSuggestSurface(contextP, workspaceP, morphP,
                             index ? workspaceP->probe : workspaceP->folded,
                             workspaceP->retryLengths[index], wordP, wordLength,
                             workspaceP->retryHints[index], capacity,
                             OL_SUGGEST_RETRY_PROBES, OL_SUGGEST_RETRY_PROBES / 2) < 0) {
            return 0;
        }
    }
    return 1;
}

static const unsigned char olInsertionLetters[] = "aeiounsrtlcdgmphbfvywkjxzq";

/*
 * Build a trial spelling with letter inserted at the zero-based position.
 * length is the result length, one longer than the input. The caller
 * provides space for those bytes and passes the explicit length to lookup.
 * This helper omits the terminator.
 */
void OL_CALL olSuggestInsert(OLSuggestWorkspace *workspaceP, const unsigned char *wordP,
                             unsigned short length, unsigned short position,
                             unsigned char letter)
{
    unsigned short index;

    for (index = 0; index < length; ++index) {
        workspaceP->mutation[index] = index == position ? letter :
                                   wordP[index < position ? index : index - 1];
    }
}

/* ATTENTION: the four edit groups share a fixed limit on exact probes.
 * The later broad insertion group cannot starve the common local edits.
 * Wider character sets and exhaustive insertion would need an edit index. */
int OL_CALL olSuggestExactEdits(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                                OLMorphWorkspace *morphP,
                                const unsigned char *wordP, unsigned short wordLength,
                                unsigned short capacity)
{
    unsigned short position;
    unsigned short index;
    unsigned short variant;
    unsigned short length;
    unsigned short hint;
    unsigned char letter;
    unsigned char replacement;

    for (position = 0; position < wordLength && workspaceP->probes < 48; ++position) {
        if (position + 1 < wordLength &&
            olLower(wordP[position]) != olLower(wordP[position + 1])) {
            olSuggestCopy(workspaceP->mutation, wordP, wordLength);
            workspaceP->mutation[position] = wordP[position + 1];
            workspaceP->mutation[position + 1] = wordP[position];
            if (!olSuggestExact(contextP, workspaceP, wordP, wordLength,
                                wordLength, 4, capacity)) {
                return 0;
            }
        }
        if (wordLength > 1 && (position == 0 || wordP[position] != wordP[position - 1])) {
            length = wordLength - 1;
            for (index = 0; index < length; ++index) {
                workspaceP->mutation[index] = wordP[index < position ? index : index + 1];
            }
            hint = position + 1 < wordLength && wordP[position] == wordP[position + 1] ? 1 : 3;
            if (!olSuggestExact(contextP, workspaceP, wordP, wordLength,
                                length, hint, capacity)) {
                return 0;
            }
        }
        if (wordLength < OL_KEY_MAX &&
            (position == 0 || wordP[position] != wordP[position - 1])) {
            length = wordLength + 1;
            for (index = 0; index < length; ++index) {
                workspaceP->mutation[index] = wordP[index <= position ? index : index - 1];
            }
            if (!olSuggestExact(contextP, workspaceP, wordP, wordLength,
                                length, 1, capacity)) {
                return 0;
            }
        }
    }
    /* On a first correction, test the best nearby stems before searching
     * unrelated letter insertions. Preserve the exact-edit probe budget. */
    if (contextP->clockState == OL_CLOCK_SEARCH &&
        contextP->searchTicks == OL_SUGGEST_COLD_TICKS && !workspaceP->count &&
        (workspaceP->retryLengths[0] || workspaceP->retryLengths[1])) {
        index = workspaceP->probes;
        if (!olSuggestRetry(contextP, workspaceP, morphP, wordP, wordLength, capacity)) {
            return 0;
        }
        workspaceP->probes = index;
        if (workspaceP->count && workspaceP->scores[0] <= OL_SUGGEST_STRONG_SCORE) {
            return 1;
        }
    }
    for (position = 0; position < wordLength && workspaceP->probes < 80; ++position) {
        letter = olLower(wordP[position]);
        for (variant = 0; variant <= sizeof(olAccents) && workspaceP->probes < 80; ++variant) {
            replacement = variant < sizeof(olAccents) ? olAccents[variant] : olAccentBase(letter);
            if (replacement == letter || olAccentBase(replacement) != olAccentBase(letter)) {
                continue;
            }
            olSuggestCopy(workspaceP->mutation, wordP, wordLength);
            workspaceP->mutation[position] = wordP[position] == letter ?
                                                 replacement : olUpper(replacement);
            if (!olSuggestExact(contextP, workspaceP, wordP, wordLength,
                                wordLength, 0, capacity)) {
                return 0;
            }
        }
    }
    if (wordLength < OL_KEY_MAX && (!workspaceP->count ||
        workspaceP->scores[0] > OL_SUGGEST_CLOSE_SCORE)) {
        for (variant = 0; variant < sizeof(olInsertionLetters) - 1 &&
                          workspaceP->probes < OL_SUGGEST_EXACT_PROBES; ++variant) {
            for (position = wordLength; position &&
                        workspaceP->probes < OL_SUGGEST_EXACT_PROBES; --position) {
                if (olInsertionLetters[variant] == wordP[position - 1] ||
                    (position < wordLength && olInsertionLetters[variant] == wordP[position])) {
                    continue;
                }
                length = wordLength + 1;
                olSuggestInsert(workspaceP, wordP, length, position, olInsertionLetters[variant]);
                if (!olSuggestExact(contextP, workspaceP, wordP, wordLength,
                                    length, 3, capacity)) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

/*
 * Check whether the proposed fragment can occupy the side opposite the
 * fixed anchor. A reviewed pair needs overlapping class bits. An extended
 * pair can match complementary endpoint roles instead. A null anchor
 * requests a permitted middle fragment. Reject forbidden and suppressed
 * candidates.
 */
int OL_CALL olSuggestComplement(const OLContext *contextP, const unsigned char *anchorP,
                                const unsigned char *otherP, int leftAnchor)
{
    unsigned char fixedRole;
    unsigned char changedRole;

    if (!anchorP) {
        return (otherP[5] & OL_COMPOUND_MIDDLE) &&
                !(otherP[0] & (OL_FORBIDDEN | OL_NO_SUGGEST));
    }
    fixedRole = leftAnchor ? OL_COMPOUND_BEGIN : OL_COMPOUND_END;
    changedRole = leftAnchor ? OL_COMPOUND_END : OL_COMPOUND_BEGIN;
    return !(otherP[0] & (OL_FORBIDDEN | OL_NO_SUGGEST)) &&
           ((anchorP[leftAnchor ? 3 : 4] & otherP[leftAnchor ? 4 : 3]) ||
            (contextP->compoundMin && (anchorP[5] & fixedRole) &&
             (otherP[5] & changedRole)));
}

/*
 * Replace the half-open input slice [start,end) with the decoded fragment
 * in context.key. Stage the whole spelling for later verification, then
 * restore the decoded fragment so the caller can continue a front-coded
 * leaf scan. Callers bound the assembled length before entry.
 */
void OL_CALL olSuggestJoin(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                           OLMorphWorkspace *morphP, const unsigned char *wordP,
                           unsigned short wordLength, unsigned short start,
                           unsigned short end, unsigned short keyLength)
{
    unsigned short index;

    olSuggestCopy(workspaceP->probe, contextP->key, keyLength);
    for (index = 0; index < start; ++index) {
        contextP->key[index] = wordP[index];
    }
    olSuggestCopy(contextP->key + start, workspaceP->probe, keyLength);
    olSuggestCopy(contextP->key + start + keyLength, wordP + end, wordLength - end);
    olSuggestStem(contextP, morphP, wordP, wordLength,
                  start + keyLength + wordLength - end, 0);
    olSuggestCopy(contextP->key, workspaceP->probe, keyLength);
}

/* Use the longest unchanged part to limit edits to the damaged part.
 * Try swaps, doubled letters, accent changes and short rotations.
 * The inserted-letter pass has a separate lookup budget. */
int OL_CALL olSuggestFragmentEdits(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                                   OLMorphWorkspace *morphP, const unsigned char *wordP,
                                   unsigned short wordLength, unsigned short start,
                                   unsigned short end, const unsigned char *anchorP,
                                   int leftAnchor, unsigned short capacity)
{
    const unsigned char *queryP;
    unsigned short partLength;
    unsigned short index;
    unsigned short position;
    unsigned short variant;
    unsigned short pass;
    unsigned short length;
    unsigned short budget;
    unsigned short reserved;
    unsigned short attempts;
    unsigned char letter;
    unsigned char replacement;
    unsigned char value[OL_ENTRY_BYTES];
    int result;

    queryP = wordP + start;
    partLength = end - start;
    budget = OL_SUGGEST_FRAGMENT_PROBES;
    reserved = partLength < 5 ? 8 : 5;
    for (pass = 0; pass < 3 && budget > reserved; ++pass) {
        for (position = 0; position < partLength && budget > reserved; ++position) {
            length = partLength;
            if (pass == 0) {
                if (position > 0 && queryP[position] == queryP[position - 1]) {
                    length = partLength - 1;
                    for (index = 0; index < length; ++index) {
                        workspaceP->mutation[index] = queryP[index < position ? index : index + 1];
                    }
                } else {
                    if (position + 1 >= partLength || queryP[position] == queryP[position + 1]) {
                        continue;
                    }
                    olSuggestCopy(workspaceP->mutation, queryP, partLength);
                    workspaceP->mutation[position] = queryP[position + 1];
                    workspaceP->mutation[position + 1] = queryP[position];
                }
            } else if (pass == 1) {
                letter = olLower(queryP[position]);
                replacement = olAccentBase(letter);
                for (variant = 0; replacement == letter && variant < sizeof(olAccents);
                     ++variant) {
                    if (olAccentBase(olAccents[variant]) == letter) {
                        replacement = olAccents[variant];
                    }
                }
                if (replacement == letter) {
                    continue;
                }
                olSuggestCopy(workspaceP->mutation, queryP, partLength);
                workspaceP->mutation[position] = queryP[position] == letter ?
                                                     replacement : olUpper(replacement);
            } else {
                if (position >= 2 || position + 2 >= partLength ||
                    queryP[position] == queryP[position + 1] ||
                    queryP[position + 1] == queryP[position + 2]) {
                    continue;
                }
                olSuggestCopy(workspaceP->mutation, queryP, partLength);
                workspaceP->mutation[position] = queryP[position + 2];
                workspaceP->mutation[position + 1] = queryP[position];
                workspaceP->mutation[position + 2] = queryP[position + 1];
            }
            result = olMorphLookup(contextP, workspaceP->mutation, length, &budget, value);
            if (result < 0) {
                return 0;
            }
            if (result && olSuggestComplement(contextP, anchorP, value, leftAnchor)) {
                olSuggestJoin(contextP, workspaceP, morphP, wordP, wordLength,
                              start, end, length);
            }
        }
    }
    /* ATTENTION: Preserve the ordinary insertion pass, then try at most
     * four boundary positions and 18 probes when there are fewer than two
     * equal-length one-edit repairs. Broader search needs an index. */
    for (pass = 0; pass < 2 && wordLength < OL_KEY_MAX; ++pass) {
        if (pass && morphP->suggestCount > 1 && morphP->suggestScores[1] < 10) {
            break;
        }
        budget = pass ? 18 : OL_SUGGEST_FRAGMENT_PROBES;
        for (variant = 0; variant < sizeof(olInsertionLetters) - 1 && budget; ++variant) {
            if (pass && (variant >= 4 || variant >= partLength)) {
                break;
            }
            attempts = pass ? 5 : partLength;
            for (index = 0; index < attempts && budget; ++index) {
                position = pass ? (leftAnchor ? variant : partLength - variant) :
                                  partLength - index;
                letter = olInsertionLetters[pass ? 5 + index : variant];
                if ((position && letter == queryP[position - 1]) ||
                    (position < partLength && letter == queryP[position])) {
                    continue;
                }
                olSuggestInsert(workspaceP, queryP, partLength + 1, position, letter);
                result = olMorphLookup(contextP, workspaceP->mutation, partLength + 1,
                                       &budget, value);
                if (result < 0) {
                    return 0;
                }
                if (result && olSuggestComplement(contextP, anchorP, value, leftAnchor)) {
                    olSuggestJoin(contextP, workspaceP, morphP, wordP, wordLength,
                                  start, end, partLength + 1);
                }
            }
        }
    }
    /* An early edit can place the correct short fragment outside the
     * lexical window. The nearest four stored stems may all be the wrong
     * length. Check complementary fragment hits against the whole word
     * before offering them alongside the existing candidates. */
    if (partLength >= 3 &&
        (!workspaceP->count || workspaceP->scores[0] > OL_SUGGEST_STRONG_SCORE)) {
        budget = 30;
        workspaceP->probes = 0;
        for (pass = 0; pass < 4 && budget; ++pass) {
            if (!pass) {
                /* Drop a single extra byte. */
                attempts = partLength < 8 ? partLength : 8;
            } else if (pass == 1) {
                /* At a doubled seam, restore the next fragment's initial. */
                attempts = start && queryP[0] == wordP[start - 1] ? 14 : 0;
            } else if (pass == 2) {
                /* The ordinary insertion loop starts with five vowels.
                 * Cover consonants in the middle of short fragments. */
                attempts = partLength <= 5 && wordLength < OL_KEY_MAX ? 12 : 0;
            } else {
                /* One letter of a double may be mistyped. */
                attempts = partLength <= 7 ? 2 * partLength : 0;
            }
            for (variant = 0; variant < attempts && budget &&
                              workspaceP->probes < OL_VERIFY_PROBES; ++variant) {
                length = partLength;
                if (!pass) {
                    if (variant && queryP[variant] == queryP[variant - 1]) {
                        continue;
                    }
                    --length;
                    olSuggestCopy(workspaceP->mutation, queryP, variant);
                    olSuggestCopy(workspaceP->mutation + variant,
                                  queryP + variant + 1, length - variant);
                } else if (pass == 2) {
                    position = (partLength + 1) / 2;
                    letter = olInsertionLetters[5 + variant];
                    if (letter == queryP[position - 1] || letter == queryP[position]) {
                        continue;
                    }
                    ++length;
                    olSuggestInsert(workspaceP, queryP, length, position, letter);
                } else {
                    if (pass == 1) {
                        position = 0;
                        letter = olInsertionLetters[variant];
                    } else {
                        position = variant / 2;
                        if ((!(variant & 1) && !position) ||
                            ((variant & 1) && position + 1 == partLength)) {
                            continue;
                        }
                        letter = queryP[variant & 1 ? position + 1 : position - 1];
                    }
                    if (letter == queryP[position]) {
                        continue;
                    }
                    olSuggestCopy(workspaceP->mutation, queryP, length);
                    workspaceP->mutation[position] = letter;
                }
                result = olMorphLookup(contextP, workspaceP->mutation, length,
                                       &budget, value);
                if (result < 0) {
                    return 0;
                }
                if (result && olSuggestComplement(contextP, anchorP, value, leftAnchor)) {
                    olSuggestCopy(workspaceP->probe, wordP, start);
                    olSuggestCopy(workspaceP->probe + start, workspaceP->mutation, length);
                    olSuggestCopy(workspaceP->probe + start + length,
                                  wordP + end, wordLength - end);
                    if (olSuggestSurface(contextP, workspaceP, morphP, workspaceP->probe,
                                         wordLength - partLength + length, wordP, wordLength,
                                         4, capacity, OL_VERIFY_PROBES, OL_VERIFY_PROBES) < 0) {
                        return 0;
                    }
                }
            }
        }
    }
    return 1;
}


/* Search two adjacent leaves for the damaged fragment. Extend the window
 * by one leaf per side while no anchor has found a close repair. */
/*
 * windowOnly limits this call to lexical neighbors. In full mode,
 * fragment-specific edits can nominate additional candidates after the
 * scan. A nominated spelling may still be rejected by full-word
 * verification.
 */
int OL_CALL olSuggestPart(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                          OLMorphWorkspace *morphP, const unsigned char *wordP,
                          unsigned short wordLength, unsigned short start,
                          unsigned short end, const unsigned char *anchorP,
                          int leftAnchor, unsigned short capacity, int windowOnly)
{
    const unsigned char *queryP;
    unsigned long blockNumber;
    unsigned long firstBlock;
    unsigned short slot;
    unsigned short position;
    unsigned short record;
    unsigned short keyLength;
    unsigned short valuePosition;
    unsigned short partLength;

    queryP = wordP + start;
    partLength = end - start;
    if (!olLocate(contextP, queryP, partLength, &blockNumber)) {
        return 0;
    }
    firstBlock = blockNumber;
    for (slot = 0; slot < (windowOnly ? 2 : 4); ++slot) {
        if (slot >= 2 && morphP->suggestCount && morphP->suggestScores[0] <= 10) {
            break;
        }
        if (slot == 3) {
            if (firstBlock == 0) {
                break;
            }
            blockNumber = firstBlock - 1;
        } else {
            blockNumber = firstBlock + slot;
            if (blockNumber >= contextP->indexCount) {
                continue;
            }
        }
        if (!olLoad(contextP, blockNumber)) {
            return 0;
        }
        position = 4;
        keyLength = 0;
        for (record = 0; record < contextP->recordCount; ++record) {
            if (!(record & 15) && OL_TIME_UP(contextP)) {
                return 0;
            }
            keyLength = olSuggestNext(contextP, &position, &valuePosition);
            if (!olSuggestComplement(contextP, anchorP, contextP->block + valuePosition,
                                     leftAnchor) ||
                keyLength + wordLength - partLength > OL_KEY_MAX ||
                olCompare(contextP->key, keyLength, queryP, partLength) == 0 ||
                olDistance(contextP->key, queryP, partLength, keyLength) > 2) {
                continue;
            }
            olSuggestJoin(contextP, workspaceP, morphP, wordP, wordLength,
                          start, end, keyLength);
        }
    }
    if (windowOnly) {
        return 1;
    }
    return olSuggestFragmentEdits(contextP, workspaceP, morphP, wordP, wordLength,
                                  start, end, anchorP, leftAnchor, capacity);
}

/* When both parts are wrong solely because the crossing letters swapped,
 * neither is available as an anchor. Probe the shorter side first. */
int OL_CALL olSuggestCrossing(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                              OLMorphWorkspace *morphP, const unsigned char *wordP,
                              unsigned short wordLength, unsigned short split,
                              unsigned short *budgetP)
{
    unsigned char anchor[OL_ENTRY_BYTES];
    unsigned char other[OL_ENTRY_BYTES];
    unsigned short remainder;
    int leftAnchor;
    int result;

    if (wordP[split - 1] == wordP[split]) {
        return 1;
    }
    remainder = wordLength - split;
    leftAnchor = split <= remainder;
    olSuggestCopy(workspaceP->mutation, wordP, wordLength);
    workspaceP->mutation[split - 1] = wordP[split];
    workspaceP->mutation[split] = wordP[split - 1];
    result = olMorphLookup(contextP, workspaceP->mutation + (leftAnchor ? 0 : split),
                           leftAnchor ? split : remainder, budgetP, anchor);
    if (result <= 0) {
        return result == 0;
    }
    if ((anchor[0] & (OL_FORBIDDEN | OL_NO_SUGGEST)) ||
        (!anchor[leftAnchor ? 3 : 4] && !(contextP->compoundMin &&
          (anchor[5] & (leftAnchor ? OL_COMPOUND_BEGIN : OL_COMPOUND_END))))) {
        return 1;
    }
    result = olMorphLookup(contextP, workspaceP->mutation + (leftAnchor ? split : 0),
                           leftAnchor ? remainder : split, budgetP, other);
    if (result == 1 && olSuggestComplement(contextP, anchor, other, leftAnchor)) {
        olSuggestCopy(contextP->key, workspaceP->mutation, wordLength);
        olSuggestStem(contextP, morphP, wordP, wordLength, wordLength, 0);
    }
    return result >= 0;
}

/* Find an unchanged second part next to an end part already present as
 * typed. Search one such pair per side. A synthetic anchor selects ordinary
 * three-part role matching and cannot match a reviewed two-part class. */
int OL_CALL olSuggestMiddleAnchor(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                                 OLMorphWorkspace *morphP, const unsigned char *wordP,
                                 unsigned short wordLength, unsigned short split,
                                 int leftAnchor, unsigned short *budgetP, unsigned short capacity)
{
    unsigned char value[OL_ENTRY_BYTES];
    unsigned char combined[OL_ENTRY_BYTES] = {0};
    unsigned short minimum;
    unsigned short end;
    unsigned short start;
    unsigned short limit;
    int result;

    minimum = contextP->compoundMin;
    limit = leftAnchor ? wordLength - split : split;
    if (limit < 2 * minimum) {
        return 1;
    }
    for (end = limit - minimum; end >= minimum && *budgetP; --end) {
        start = leftAnchor ? split : split - end;
        result = olMorphLookup(contextP, wordP + start, end, budgetP, value);
        if (result < 0) {
            return 0;
        }
        if (result && (value[5] & OL_COMPOUND_MIDDLE) &&
            !(value[0] & (OL_FORBIDDEN | OL_NO_SUGGEST))) {
            combined[5] = leftAnchor ? OL_COMPOUND_BEGIN : OL_COMPOUND_END;
            return olSuggestPart(contextP, workspaceP, morphP, wordP, wordLength,
                                 leftAnchor ? split + end : 0,
                                 leftAnchor ? wordLength : start, combined, leftAnchor, capacity, 0);
        }
    }
    return 1;
}

/* Validate assembled forms against the ordinary verifier so that a
 * whole-word prohibition still takes precedence. */
/*
 * Use at most two eligible anchors on each side. If these yield no close
 * repair, try transpositions across a split and role-licensed three-part
 * repairs. Reuse the four stem slots for assembled words and budget their
 * final verification separately from the anchor probes.
 */
int OL_CALL olSuggestCompounds(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                               OLMorphWorkspace *morphP, const unsigned char *wordP,
                               unsigned short wordLength, unsigned short capacity)
{
    unsigned char anchor[OL_ENTRY_BYTES];
    unsigned short minimum;
    unsigned short partLength;
    unsigned short split;
    unsigned short side;
    unsigned short count;
    unsigned short budget;
    unsigned short index;
    unsigned short middle[2] = {0};
    int result;

    minimum = contextP->compoundMin ? contextP->compoundMin : 3;
    if (wordLength < 2 * minimum) {
        return 1;
    }
    morphP->suggestCount = 0;
    budget = OL_SUGGEST_COMPOUND_PROBES;
    for (side = 0; side < 2; ++side) {
        count = 0;
        for (partLength = wordLength - minimum; partLength >= minimum &&
                    budget && count < 2; --partLength) {
            split = side ? wordLength - partLength : partLength;
            result = olMorphLookup(contextP, wordP + (side ? split : 0),
                                    partLength, &budget, anchor);
            if (result < 0) {
                return 0;
            }
            if (!result || (anchor[0] & (OL_FORBIDDEN | OL_NO_SUGGEST)) ||
                (!anchor[side ? 4 : 3] && !(contextP->compoundMin &&
                  (anchor[5] & (side ? OL_COMPOUND_END : OL_COMPOUND_BEGIN))))) {
                continue;
            }
            if (!olSuggestPart(contextP, workspaceP, morphP, wordP, wordLength,
                               side ? 0 : split, side ? split : wordLength,
                               anchor, !side, capacity, 0)) {
                return 0;
            }
            if (!middle[side] && contextP->compoundMin &&
                wordLength - partLength >= 2 * minimum &&
                (anchor[5] & (side ? OL_COMPOUND_END : OL_COMPOUND_BEGIN))) {
                middle[side] = split;
            }
            ++count;
        }
    }
    if (!morphP->suggestCount || morphP->suggestScores[0] > 10) {
        budget = 16;
        for (split = minimum; split + minimum <= wordLength && budget; ++split) {
            if (!olSuggestCrossing(contextP, workspaceP, morphP, wordP, wordLength,
                                   split, &budget)) {
                return 0;
            }
        }
    }
    if (!morphP->suggestCount || morphP->suggestScores[0] > 10) {
        budget = 12;
        for (side = 0; side < 2; ++side) {
            if (middle[side] && !olSuggestMiddleAnchor(contextP, workspaceP, morphP,
                                                        wordP, wordLength, middle[side],
                                                        !side, &budget, capacity)) {
                return 0;
            }
        }
    }
    /* Two valid outside parts can bound a damaged middle part. */
    if ((!morphP->suggestCount || morphP->suggestScores[0] > 10) &&
        middle[0] && middle[1] >= middle[0] + minimum &&
        !olSuggestPart(contextP, workspaceP, morphP, wordP, wordLength,
                       middle[0], middle[1], (void *)0, 1, capacity, 0)) {
        return 0;
    }
    workspaceP->probes = 0;
    for (index = 0; index < morphP->suggestCount; ++index) {
        if (olSuggestSurface(contextP, workspaceP, morphP,
                             morphP->suggestStems[index], morphP->suggestLengths[index],
                             wordP, wordLength, 4, capacity,
                             OL_SUGGEST_COMPOUND_CHECKS, OL_VERIFY_PROBES) < 0) {
            return 0;
        }
    }
    return 1;
}

/* Preserve an initial capital in the first close lowercase result
 * when the typed word has no internal capitals. */
int OL_CALL olSuggestInitialCase(OLContext *contextP,
                                 OLSuggestWorkspace *workspaceP,
                                 OLMorphWorkspace *morphP,
                                 const unsigned char *wordP,
                                 unsigned short wordLength)
{
    unsigned short index;
    unsigned short length;
    unsigned short budget;
    unsigned char flag;
    int checked;
    unsigned char *candidateP;

    candidateP = workspaceP->words[0];
    length = workspaceP->lengths[0];
    if (workspaceP->scores[0] / 8 != 1 ||
        olUpper(candidateP[0]) == candidateP[0] ||
        olLower(wordP[0]) == wordP[0]) {
        return 1;
    }
    for (index = 0; index < length; ++index) {
        if (candidateP[index] != olLower(candidateP[index])) {
            return 1;
        }
    }
    for (index = 1; index < wordLength; ++index) {
        if (wordP[index] != olLower(wordP[index])) {
            return 1;
        }
    }
    olSuggestCopy(workspaceP->probe, candidateP, length);
    workspaceP->probe[0] = olUpper(candidateP[0]);
    budget = OL_SUGGEST_PROBES_PER_FORM;
    checked = olMorphCheck(contextP, morphP, workspaceP->probe, length, &budget, &flag);
    if (checked == 1 && !(flag & OL_NO_SUGGEST)) {
        candidateP[0] = workspaceP->probe[0];
        workspaceP->compoundFlags[0] = flag & OL_MORPH_JOINS;
    }
    return checked >= 0;
}

/* A change in the first letter's case can tie a lowercase typo to a
 * proper name. Keep that case correction, but also test adjacent swaps
 * in the original case within a small shared budget. */
int OL_CALL olSuggestCaseAlternates(OLContext *contextP,
                                     OLSuggestWorkspace *workspaceP,
                                     OLMorphWorkspace *morphP,
                                     const unsigned char *wordP,
                                     unsigned short wordLength,
                                     unsigned short capacity)
{
    unsigned short index;

    if (wordLength < 3 || workspaceP->scores[0] >= 8 ||
        olUpper(wordP[0]) == wordP[0] ||
        workspaceP->words[0][0] != olUpper(wordP[0])) {
        return 1;
    }
    workspaceP->probes = 0;
    olSuggestCopy(workspaceP->mutation, wordP, wordLength);
    for (index = 0; index + 1 < wordLength && workspaceP->probes < 16; ++index) {
        if (wordP[index] == wordP[index + 1]) {
            continue;
        }
        workspaceP->mutation[index] = wordP[index + 1];
        workspaceP->mutation[index + 1] = wordP[index];
        if (olSuggestSurface(contextP, workspaceP, morphP, workspaceP->mutation,
                             wordLength, wordP, wordLength, 4, capacity,
                             16, 4) < 0) {
            return 0;
        }
        workspaceP->mutation[index] = wordP[index];
        workspaceP->mutation[index + 1] = wordP[index + 1];
    }
    return 1;
}

/* Try both directions of the Latin spellings used by the ranker. A close
 * edit can coexist with a valid encoded spelling, so allow a small probe
 * budget for those alternatives even when the list is already strong. */
int OL_CALL olSuggestJoined(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                             OLMorphWorkspace *morphP, const unsigned char *wordP,
                             unsigned short wordLength, unsigned short capacity,
                             int repeatedOnly)
{
    unsigned short pass;
    unsigned short step;
    unsigned short index;
    unsigned short variant;
    unsigned short tried;
    unsigned short length;
    unsigned short perForm;
    unsigned short sourceBytes;
    unsigned short replacementBytes;
    unsigned char left;
    unsigned char right;
    unsigned char letter;

    workspaceP->probes = 0;
    perForm = workspaceP->count && workspaceP->scores[0] <=
              OL_SUGGEST_STRONG_SCORE ? OL_SUGGEST_PROBES_PER_FORM : 20;
    if (repeatedOnly) {
        perForm = OL_VERIFY_PROBES;
    }
    for (pass = 0; pass < 2; ++pass) {
        tried = 0;
        for (step = 0; step < wordLength && tried < 2 &&
                       workspaceP->probes < 2 * perForm; ++step) {
            /* Give a later encoded character a chance before probing
             * possible digraphs near the beginning of a long word. */
            index = pass ? step : wordLength - 1 - step;
            left = olLower(wordP[index]);
            if (pass ? left != 's' && left != 'a' && left != 'o' && left != 'u' :
                       left < 0x80 || wordLength == OL_KEY_MAX) {
                continue;
            }
            right = index + 1 < wordLength ? olLower(wordP[index + 1]) : 0;
            sourceBytes = pass ? 2 : 1;
            replacementBytes = pass ? 1 : 2;
            for (variant = 0; variant < sizeof(olJoinedForms) / sizeof(olJoinedForms[0]) &&
                              tried < 2; ++variant) {
                if (repeatedOnly && olJoinedForms[variant][0] != olJoinedForms[variant][1]) {
                    continue;
                }
                if (pass ? left != olJoinedForms[variant][0] || right != olJoinedForms[variant][1] :
                           left != olJoinedForms[variant][2]) {
                    continue;
                }
                olSuggestCopy(workspaceP->mutation, wordP, index);
                letter = olJoinedForms[variant][pass ? 2 : 0];
                workspaceP->mutation[index] = wordP[index] == left ? letter : olUpper(letter);
                if (!pass) {
                    letter = olJoinedForms[variant][1];
                    workspaceP->mutation[index + 1] =
                        right && wordP[index] != left && wordP[index + 1] != right ?
                        olUpper(letter) : letter;
                }
                olSuggestCopy(workspaceP->mutation + index + replacementBytes,
                              wordP + index + sourceBytes, wordLength - index - sourceBytes);
                length = wordLength - sourceBytes + replacementBytes;
                ++tried;
                if (olSuggestSurface(contextP, workspaceP, morphP, workspaceP->mutation,
                                     length, wordP, wordLength, 0, capacity,
                                     2 * perForm, perForm) < 0) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

/* A near miss may show the right accent with a different ending. Reuse
 * that letter without the unrelated edit. On an empty list, give a
 * lowercase initial vowel a chance in accented title case. */
int OL_CALL olSuggestAccented(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                               OLMorphWorkspace *morphP, const unsigned char *wordP,
                               unsigned short wordLength, unsigned short capacity)
{
    unsigned short index;
    unsigned char letter;
    unsigned char typed;
    int result;

    workspaceP->probes = 0;
    if (workspaceP->count) {
        if (workspaceP->lengths[0] != wordLength || workspaceP->scores[0] < 8) {
            return 1;
        }
        for (index = 0; index < wordLength && workspaceP->probes < 16; ++index) {
            if (wordP[index] == workspaceP->words[0][index]) {
                continue;
            }
            typed = olLower(wordP[index]);
            letter = olLower(workspaceP->words[0][index]);
            if (letter < 0x80 || typed == letter || olAccentBase(letter) != typed) {
                continue;
            }
            olSuggestCopy(workspaceP->mutation, wordP, wordLength);
            workspaceP->mutation[index] = wordP[index] == typed ? letter : olUpper(letter);
            result = olSuggestSurface(contextP, workspaceP, morphP, workspaceP->mutation,
                                       wordLength, wordP, wordLength, 0, capacity, 16, 8);
            if (result) {
                return result > 0;
            }
        }
    } else if (wordP[0] >= 'a' && wordP[0] <= 'z') {
        olSuggestCopy(workspaceP->mutation, wordP, wordLength);
        for (index = 0; index < sizeof(olAccents) && workspaceP->probes < 20; ++index) {
            letter = olAccents[index];
            if (olAccentBases[index] != wordP[0] || olUpper(letter) == letter) {
                continue;
            }
            workspaceP->mutation[0] = olUpper(letter);
            result = olSuggestSurface(contextP, workspaceP, morphP, workspaceP->mutation,
                                       wordLength, wordP, wordLength, 0, capacity, 20, 16);
            if (result) {
                return result > 0;
            }
        }
    }
    return 1;
}

/* Two surplus keystrokes can double separate letters.
 * Try the end first, where one doubled letter may accompany a stray key.
 * Each candidate must pass the ordinary full-word verifier. */
int OL_CALL olSuggestDropPair(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                              OLMorphWorkspace *morphP, const unsigned char *wordP,
                              unsigned short length, unsigned short left,
                              unsigned short right, unsigned short capacity)
{
    unsigned short index;
    unsigned short used;

    used = 0;
    for (index = 0; index < length; ++index) {
        if (index != left && index != right) {
            workspaceP->mutation[used++] = wordP[index];
        }
    }
    return olSuggestSurface(contextP, workspaceP, morphP, workspaceP->mutation,
                            used, wordP, length, 1, capacity,
                            2 * OL_VERIFY_PROBES, OL_VERIFY_PROBES) >= 0;
}

/*
 * For a word of at least four bytes, scan backward for two excess
 * keystrokes. Try a suspect final pair and up to three deletion pairs in
 * total, sharing a verification allowance. Finding no candidate is
 * successful completion.
 */
int OL_CALL olSuggestDoubleKeys(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                              OLMorphWorkspace *morphP, const unsigned char *wordP,
                              unsigned short length, unsigned short capacity)
{
    unsigned short index;
    unsigned short previous;
    unsigned short attempts;

    previous = length;
    attempts = 0;
    workspaceP->probes = 0;
    for (index = length - 1; index && attempts < 3; --index) {
        if (index == length - 1 && (wordP[index] == wordP[index - 1] ||
                                    wordP[index - 1] == wordP[index - 2])) {
            ++attempts;
            if (!olSuggestDropPair(contextP, workspaceP, morphP, wordP, length,
                                   index - 1, index, capacity)) {
                return 0;
            }
        }
        if (wordP[index] == wordP[index - 1]) {
            if (previous != length && previous != index + 1 && attempts < 3) {
                ++attempts;
                if (!olSuggestDropPair(contextP, workspaceP, morphP, wordP, length,
                                       index, previous, capacity)) {
                    return 0;
                }
            }
            if (previous == length) {
                previous = index;
            }
        }
    }
    return 1;
}


/* A short sequence may have been typed twice. Removing one copy is one
 * typing slip. Check the resulting spelling before admitting the repair. */
int OL_CALL olSuggestRepeated(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                              OLMorphWorkspace *morphP, const unsigned char *wordP,
                              unsigned short wordLength, unsigned short capacity)
{
    unsigned short width;
    unsigned short start;

    workspaceP->probes = 0;
    for (width = 2; width <= 4; ++width) {
        for (start = 0; start + 2 * width <= wordLength; ++start) {
            if (workspaceP->probes >= OL_VERIFY_PROBES) {
                return 1;
            }
            /* A shifted match in a periodic run gives the same repair. */
            if (wordP[start] != wordP[start + width] ||
                (start && wordP[start - 1] == wordP[start + width - 1])) {
                continue;
            }
            if (olCompare(wordP + start + 1, width - 1,
                          wordP + start + width + 1, width - 1)) {
                continue;
            }
            olSuggestCopy(workspaceP->mutation, wordP, start);
            olSuggestCopy(workspaceP->mutation + start, wordP + start + width,
                          wordLength - start - width);
            if (olSuggestSurface(contextP, workspaceP, morphP, workspaceP->mutation,
                                 wordLength - width, wordP, wordLength,
                                 OL_SUGGEST_REPEAT_HINT, capacity,
                                 OL_VERIFY_PROBES, OL_VERIFY_PROBES) < 0) {
                return 0;
            }
        }
    }
    return 1;
}

/* Omitted letters often repeat a nearby keystroke. The fragment belongs to
 * an already checked prefix. Only a licensed suffix can nominate a repair. */
int OL_CALL olSuggestFragmentRepeat(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                                    OLMorphWorkspace *morphP, const unsigned char *wordP,
                                    unsigned short length, unsigned short split,
                                    const unsigned char *anchorP)
{
    const unsigned char *suffixP;
    unsigned char metadata[OL_ENTRY_BYTES];
    unsigned short partLength;
    unsigned short gap;
    unsigned short index;
    unsigned short position;
    unsigned short budget;
    int result;

    if (length == OL_KEY_MAX) {
        return 1;
    }
    suffixP = wordP + split;
    partLength = length - split;
    budget = 18;
    for (gap = 0; gap <= 2 && budget; ++gap) {
        for (index = partLength; index > gap && budget; --index) {
            position = index - gap - 1;
            if (position && suffixP[position - 1] == suffixP[index - 1]) {
                continue;
            }
            olSuggestInsert(workspaceP, suffixP, partLength + 1, position, suffixP[index - 1]);
            result = olMorphLookup(contextP, workspaceP->mutation, partLength + 1,
                                    &budget, metadata);
            if (result < 0) {
                return 0;
            }
            if (result && olSuggestComplement(contextP, anchorP, metadata, 1)) {
                olSuggestJoin(contextP, workspaceP, morphP, wordP, length, split, length, partLength + 1);
                return 1;
            }
        }
    }
    return 1;
}

/* A licensed opening points to a possibly damaged ending. A standalone
 * opening can instead need a linking letter before a licensed ending.
 * Only ordinary whole-word verification may admit either correction. */
/*
 * Consume the saved boundary and disable further prefix recording during
 * this work. Depending on the hint, verify an intact beginning or ending
 * and repair the other side. Recheck up to two staged reconstructions using
 * whole-word permissions before adding them to the list.
 */
int OL_CALL olSuggestPreviousPrefix(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                                   OLMorphWorkspace *morphP, const unsigned char *wordP,
                                   unsigned short wordLength, unsigned short capacity)
{
    unsigned char anchor[OL_ENTRY_BYTES];
    unsigned short split;
    unsigned short budget;
    unsigned short index;
    int result;
    int standalone;
    standalone = morphP->lastPrefix >= OL_PREFIX_STANDALONE;
    split = morphP->lastPrefix & (OL_PREFIX_STANDALONE - 1);
    morphP->lastPrefix = OL_PREFIX_DISABLED;
    /* A damaged opening often leaves an intact word ending. Try at most
     * six possible endings before the broader lexical search. */
    if ((!split || standalone) && contextP->compoundMin && wordLength >= 7) {
        unsigned short minimum;
        unsigned short offset;
        unsigned short next;
        minimum = contextP->compoundMin < 3 ? 3 : contextP->compoundMin;
        offset = split < wordLength && wordLength - split >= minimum ? split : 0;
        split = 0;
        budget = 6;
        for (next = minimum; next + minimum <= wordLength && budget; ++next) {
            if (!offset) {
                offset = next;
            }
            result = olMorphLookup(contextP, wordP + offset, wordLength - offset, &budget, anchor);
            if (result < 0) {
                return 0;
            }
            if (result && !(anchor[0] & (OL_FORBIDDEN | OL_NO_SUGGEST)) &&
                (anchor[4] || (anchor[5] & OL_COMPOUND_END))) {
                standalone = 1;
                split = offset;
                break;
            }
            offset = 0;
        }
    }
    if (!split || split >= wordLength ||
        (standalone && (split < 4 || wordLength - split < 4))) {
        return 1;
    }
    budget = 1;
    /* A shared lexical prefix ending exactly at a licensed opening can
     * indicate a double letter lost where the two components meet. */
    if (!standalone && split >= 3 && wordLength - split >= 3 && wordLength < OL_KEY_MAX &&
        contextP->searchTicks == OL_SUGGEST_COLD_TICKS) {
        unsigned short size;
        result = olFind(contextP, wordP, wordLength, anchor, sizeof(anchor), &size);
        if (result < 0) {
            return 0;
        }
        if (!result && wordP[split] != contextP->key[split] &&
            !olCompare(wordP, split, contextP->key, split)) {
            olSuggestInsert(workspaceP, wordP, wordLength + 1, split, wordP[split - 1]);
            workspaceP->probes = 0;
            result = olSuggestSurface(contextP, workspaceP, morphP, workspaceP->mutation,
                                      wordLength + 1, wordP, wordLength, 1, capacity,
                                      OL_VERIFY_PROBES, OL_VERIFY_PROBES);
            workspaceP->probes = 0;
            if (result != 0) {
                return result > 0;
            }
        }
    }
    if (standalone) {
        result = olMorphLookup(contextP, wordP + split, wordLength - split, &budget, anchor);
        if (result <= 0 || (anchor[0] & (OL_NO_SUGGEST | OL_FORBIDDEN)) ||
            (!anchor[4] && !(contextP->compoundMin && (anchor[5] & OL_COMPOUND_END)))) {
            return result >= 0;
        }
        if (!olSuggestFragmentEdits(contextP, workspaceP, morphP, wordP, wordLength,
                                    0, split, anchor, 0, capacity) ||
            ((!morphP->suggestCount || morphP->suggestScores[0] > 10) &&
             !olSuggestPart(contextP, workspaceP, morphP, wordP, wordLength,
                            0, split, anchor, 0, capacity, 1))) {
            return 0;
        }
    } else {
        result = olMorphLookup(contextP, wordP, split, &budget, anchor);
        if (result <= 0 || (anchor[0] & (OL_NO_SUGGEST | OL_FORBIDDEN)) ||
            (!anchor[3] && !(contextP->compoundMin && (anchor[5] & OL_COMPOUND_BEGIN)))) {
            return result >= 0;
        }
        if (contextP->searchTicks == OL_SUGGEST_COLD_TICKS &&
            !olSuggestFragmentRepeat(contextP, workspaceP, morphP, wordP, wordLength, split, anchor)) {
            return 0;
        }
        if ((!morphP->suggestCount || morphP->suggestScores[0] > 10) &&
            !olSuggestFragmentEdits(contextP, workspaceP, morphP, wordP, wordLength,
                                   split, wordLength, anchor, 1, capacity)) {
            return 0;
        }
        if ((!morphP->suggestCount || morphP->suggestScores[0] > 10) &&
            !olSuggestPart(contextP, workspaceP, morphP, wordP, wordLength,
                           split, wordLength, anchor, 1, capacity, 1)) {
            return 0;
        }

    }
    for (index = 0; index < morphP->suggestCount && index < 2; ++index) {
        workspaceP->probes = 0;
        if (olSuggestSurface(contextP, workspaceP, morphP, morphP->suggestStems[index],
                             morphP->suggestLengths[index], wordP, wordLength, 4, capacity,
                             OL_VERIFY_PROBES, OL_VERIFY_PROBES) < 0) {
            return 0;
        }
    }
    workspaceP->probes = 0;
    morphP->suggestCount = 0;
    return 1;
}

/* An accidental run is cheap to repair even when the complete spelling is
 * a compound or an inflection. Try two distinct runs, from right to left.
 * At a repeated final key also try completing its double. */
/*
 * Called for timed OLX2 searches on words at least five bytes long. When
 * run repairs leave the list empty, test adjacent swaps near the end and
 * retry the strongest promising miss through morphology. Reset the probe
 * counter for the following collection pass.
 */
int OL_CALL olSuggestEarlyRuns(OLContext *contextP, OLSuggestWorkspace *workspaceP,
                               OLMorphWorkspace *morphP, const unsigned char *wordP,
                               unsigned short length, unsigned short capacity)
{
    unsigned short i;
    unsigned short attempts;

    attempts = 0;
    for (i = length - 1; i && attempts < 2; --i) {
        if (wordP[i] != wordP[i - 1]) {
            continue;
        }
        ++attempts;
        workspaceP->probes = 0;
        if (!olSuggestDropPair(contextP, workspaceP, morphP, wordP, length,
                               i, length, capacity)) {
            return 0;
        }
        --i;
        if (i && wordP[i] == wordP[i - 1]) {
            if (!olSuggestDropPair(contextP, workspaceP, morphP, wordP, length,
                                   i, i - 1, capacity)) {
                return 0;
            }
            --i;
        }
        if (!i) {
            break;
        }
    }
    if (length < OL_KEY_MAX && wordP[length - 1] != wordP[length - 2] &&
        (wordP[length - 1] == wordP[length - 3] || wordP[length - 1] == wordP[length - 4])) {
        olSuggestCopy(workspaceP->mutation, wordP, length);
        workspaceP->mutation[length] = wordP[length - 1];
        workspaceP->mutation[length + 1] = 0;
        workspaceP->probes = 0;
        if (olSuggestSurface(contextP, workspaceP, morphP, workspaceP->mutation,
                             length + 1, wordP, length, 1, capacity,
                             OL_VERIFY_PROBES, OL_VERIFY_PROBES) < 0) {
            return 0;
        }
    }
    if (!workspaceP->count) {
        workspaceP->retryLengths[0] = workspaceP->retryLengths[1] = 0;
        workspaceP->retryScores[0] = workspaceP->retryScores[1] = 0;
        olSuggestCopy(workspaceP->mutation, wordP, length);
        for (i = length - 1; i && length - i <= 4; --i) {
            if (wordP[i] == wordP[i - 1]) continue;
            workspaceP->mutation[i] = wordP[i - 1];
            workspaceP->mutation[i - 1] = wordP[i];
            if (!olSuggestExact(contextP, workspaceP, wordP, length, length, 1, capacity)) {
                return 0;
            }
            workspaceP->mutation[i] = wordP[i];
            workspaceP->mutation[i - 1] = wordP[i - 1];
        }
        i = workspaceP->retryScores[1] > workspaceP->retryScores[0];
        workspaceP->probes = 0;
        if (!workspaceP->count && workspaceP->retryLengths[i] &&
            workspaceP->retryScores[i] >= length + 4 &&
            olSuggestSurface(contextP, workspaceP, morphP,
                             i ? workspaceP->probe : workspaceP->folded,
                             length, wordP, length, 1, capacity,
                             OL_VERIFY_PROBES, OL_VERIFY_PROBES) < 0) {
            return 0;
        }
    }
    workspaceP->probes = 0;
    return 1;
}

/* Return a jointly ranked, bounded correction list in canonical dictionary
 * spelling. Both formats scan up to eight nearby leaves. OLX1 performs its
 * original 48 exact probes. OLX2 stages separately capped exact, morphology
 * and compound passes. ATTENTION: search is not exhaustive; a compact
 * correction index would be needed for exhaustive one-edit recall. */
/*
 * This is the orchestration step. A strong result can skip costlier edit
 * and compound searches. Timed OLX2 searches can first reuse a split hint
 * from the failed spelling check. The workspace retains admitted results
 * even if a later operation stops the search. No output bytes are written
 * here.
 */
int OL_CALL olSuggestCollect(OLContext *contextP, const unsigned char *wordP,
                           unsigned short wordLength, unsigned short capacity,
                           OLSuggestWorkspace *workspaceP,
                           OLMorphWorkspace *morphP)
{
    unsigned short index;
    unsigned short casePass;
    workspaceP->count = 0;
    workspaceP->probes = 0;
    if (!contextP->valid || contextP->kind != OL_DICTIONARY ||
        (contextP->version == 2) != (morphP != (void *)0) ||
        !olKeyValid(wordP, wordLength)) {
        return -1;
    }
    if (contextP->indexCount == 0 || capacity == 0) {
        return 1;
    }
    if (morphP) {
        morphP->suggestCount = 0;
        if (contextP->clockState == OL_CLOCK_SEARCH && wordLength >= 5) {
            unsigned char savedPrefix = morphP->lastPrefix;
            int ok;
            morphP->lastPrefix = OL_PREFIX_DISABLED;
            ok = olSuggestJoined(contextP, workspaceP, morphP, wordP, wordLength, capacity, 1) &&
                 olSuggestEarlyRuns(contextP, workspaceP, morphP, wordP, wordLength, capacity);
            morphP->lastPrefix = savedPrefix;
            if (!ok) {
                return -1;
            }
        }
        if (contextP->clockState == OL_CLOCK_SEARCH &&
            morphP->lastPrefix != OL_PREFIX_DISABLED &&
            !olSuggestPreviousPrefix(contextP, workspaceP, morphP, wordP, wordLength, capacity)) {
            return -1;
        }
    }
    for (index = 0; index < wordLength; ++index) {
        workspaceP->folded[index] = olLower(wordP[index]);
    }
    workspaceP->folded[wordLength] = 0;
    if (!olSuggestWindow(contextP, workspaceP, morphP, wordP, wordP,
                         wordLength, capacity)) {
        return -1;
    }
    /* For lowercase input, an OLX2 title-case window can find stems stored
     * with an initial capital. The two-window limit remains the same. */
    if (morphP && olCompare(wordP, wordLength, workspaceP->folded,
                            wordLength) == 0) {
        workspaceP->folded[0] = olUpper(workspaceP->folded[0]);
    }
    if (olCompare(wordP, wordLength, workspaceP->folded, wordLength) != 0 &&
        !olSuggestWindow(contextP, workspaceP, morphP, workspaceP->folded,
                         wordP, wordLength, capacity)) {
        return -1;
    }
    if (morphP && wordLength >= 3 &&
        (!workspaceP->count || workspaceP->scores[0] >= 8) &&
        !olSuggestJoined(contextP, workspaceP, morphP, wordP, wordLength, capacity, 0)) {
        return -1;
    }
    workspaceP->probes = 0;
    if (morphP && (!workspaceP->count || workspaceP->scores[0] > OL_SUGGEST_STRONG_SCORE)) {
        workspaceP->retryLengths[0] = workspaceP->retryLengths[1] = 0;
        workspaceP->retryScores[0] = workspaceP->retryScores[1] = 0;
        if (!olSuggestExactEdits(contextP, workspaceP, morphP, wordP, wordLength, capacity)) {
            return -1;
        }
        if (!workspaceP->count || workspaceP->scores[0] > OL_SUGGEST_STRONG_SCORE) {
            workspaceP->probes = 0;
            if ((!workspaceP->count || workspaceP->scores[0] > OL_SUGGEST_CLOSE_SCORE) &&
                !olSuggestRetry(contextP, workspaceP, morphP, wordP, wordLength, capacity)) {
                return -1;
            }
            workspaceP->probes = 0;
            if ((!workspaceP->count || workspaceP->scores[0] != OL_SUGGEST_STRONG_SCORE) &&
                (!olSuggestDerived(contextP, workspaceP, morphP, wordP, wordLength, capacity) ||
                 !olSuggestCompounds(contextP, workspaceP, morphP, wordP, wordLength, capacity))) {
                return -1;
            }
            workspaceP->probes = 0;
        }
    }
    for (index = 0; index < 3 &&
                    (!morphP || !workspaceP->count ||
                     workspaceP->scores[0] > OL_SUGGEST_CLOSE_SCORE) &&
                    workspaceP->probes < (morphP ? OL_SUGGEST_MORPH_PROBES :
                                                    OL_SUGGEST_PROBES); ++index) {
        /* OLX2 reverse checks can spend several probes on one candidate;
         * try the typed case before other case forms. */
        casePass = morphP && index < 2 ? 1 - index : index;
        if (!olSuggestMutations(contextP, workspaceP, morphP, wordP,
                                wordLength, capacity, casePass)) {
            return -1;
        }
    }
    /* Verify this lowercase compound in title case within one normal
     * spelling-check budget. */
    if (morphP && contextP->compoundMin &&
        wordLength >= 2 * contextP->compoundMin &&
        (!workspaceP->count || workspaceP->scores[0] > OL_SUGGEST_STRONG_SCORE) &&
        wordP[0] == olLower(wordP[0]) && wordP[0] != olUpper(wordP[0])) {
        for (index = 1; index < wordLength; ++index) {
            if (wordP[index] != olLower(wordP[index])) {
                break;
            }
        }
        if (index == wordLength) {
            olSuggestCopy(workspaceP->mutation, wordP, wordLength);
            workspaceP->mutation[0] = olUpper(wordP[0]);
            workspaceP->probes = 0;
            if (olSuggestSurface(contextP, workspaceP, morphP, workspaceP->mutation,
                                 wordLength, wordP, wordLength, 0, capacity,
                                 OL_VERIFY_PROBES, OL_VERIFY_PROBES) < 0) {
                return -1;
            }
        }
    }
    if (morphP && wordLength >= 3 &&
        !olSuggestAccented(contextP, workspaceP, morphP, wordP, wordLength, capacity)) {
        return -1;
    }
    if (morphP && wordLength >= 4 && (!workspaceP->count || workspaceP->scores[0] >= 8) &&
        !olSuggestDoubleKeys(contextP, workspaceP, morphP, wordP, wordLength, capacity)) {
        return -1;
    }
    if (morphP && wordLength >= 4 &&
        !olSuggestRepeated(contextP, workspaceP, morphP, wordP, wordLength, capacity)) {
        return -1;
    }
    if (!workspaceP->count) {
        return 1;
    }
    if (morphP && contextP->compoundMin &&
        !olSuggestInitialCase(contextP, workspaceP, morphP, wordP, wordLength)) {
        return -1;
    }
    if (morphP && contextP->compoundMin &&
        !olSuggestCaseAlternates(contextP, workspaceP, morphP, wordP,
                                 wordLength, capacity)) {
        return -1;
    }
    return 1;
}

/*
 * Collect and serialize complete NUL-terminated suggestions into outputP.
 * OLX1 retains only its best distance tier. OLX2 orders within tiers and
 * can append two verified alternatives from the next tier under the
 * conditions below. Skip entries that exceed remaining capacity. lengthP
 * counts all bytes written, including terminators.
 *
 * A timed stop can return a useful partial list with status 1. An unrelated
 * collection error returns -1 with length zero. An empty list is a
 * successful result.
 */
int OL_CALL olSuggestMorph(OLContext *contextP, const unsigned char *wordP,
                           unsigned short wordLength, unsigned char *outputP,
                           unsigned short capacity, unsigned short *lengthP,
                           OLSuggestWorkspace *workspaceP, OLMorphWorkspace *morphP)
{
    unsigned short index;
    unsigned short length;
    unsigned short bestDistance;
    unsigned short distance;
    unsigned short extra;
    unsigned short place;

    *lengthP = 0;
    /* At expiry only candidates already admitted to the list are usable.
     * A read/format failure with the clock still running is a real error. */
    if (olSuggestCollect(contextP, wordP, wordLength, capacity, workspaceP,
                         morphP) < 0 && contextP->clockState != OL_CLOCK_EXPIRED) {
        return -1;
    }
    if (!workspaceP->count) {
        return 1;
    }
    if (morphP) {
        olSuggestOrder(workspaceP, wordP, wordLength);
    }
    bestDistance = workspaceP->scores[0] / 8;
    /* Allow up to two verified alternatives from the next edit tier.
     * When a compound dictionary suggests a case-only change,
     * retain a few one-edit alternatives behind it. */
    extra = morphP && (bestDistance == 1 ||
                       (!bestDistance && contextP->compoundMin)) ? 2 : 0;
    for (place = 0; place < workspaceP->count; ++place) {
        index = morphP ? workspaceP->mutation[place] : place;
        distance = workspaceP->scores[index] / 8;
        length = workspaceP->lengths[index];
        if (distance != bestDistance) {
            if (!extra || distance != bestDistance + 1) {
                break;
            }
            /* A looser choice should still look like a complete word. */
            if (workspaceP->words[index][0] == '-' ||
                workspaceP->words[index][length - 1] == '-') {
                continue;
            }
        }
        if (length + 1 <= capacity - *lengthP) {
            olSuggestCopy(outputP + *lengthP, workspaceP->words[index], length);
            *lengthP += length + 1;
            if (distance != bestDistance) {
                --extra;
            }
        }
    }
    return 1;
}

/*
 * OLX1 spelling entry point. Passing a null morphology workspace selects
 * direct dictionary candidates and the best-distance output policy. Use
 * olSuggestMorph with the dictionary workspace for an OLX2 input.
 */
int OL_CALL olSuggest(OLContext *contextP, const unsigned char *wordP,
                      unsigned short wordLength, unsigned char *outputP,
                      unsigned short capacity, unsigned short *lengthP,
                      OLSuggestWorkspace *workspaceP)
{
    return olSuggestMorph(contextP, wordP, wordLength, outputP, capacity,
                          lengthP, workspaceP, (void *)0);
}

#ifdef __WATCOMC__
#pragma code_seg("OpenLexCode")
#endif
