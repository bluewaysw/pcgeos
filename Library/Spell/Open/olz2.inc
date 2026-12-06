/*
 * SPDX-License-Identifier: Apache-2.0
 * Bounded random-access reader for the OLZ2 lexical storage wrapper.
 * Host and 16-bit target share bytewise decoding and no libc dependency.
 */
/*
 * olzOpen retains the logical header and checks the directory endpoints.
 * olzRead translates subsequent logical requests into physical extents as
 * needed. Equal physical and logical page lengths denote raw bytes. A
 * shorter extent is either an independent compressed stream or, in version
 * 2, a specially marked compact spelling leaf.
 *
 * Header and offset caches survive calls; transient decoding uses the two
 * page-sized arrays in the caller-owned context or writes a complete leaf
 * directly into the caller buffer. Return zero on failure. Only a fully
 * decoded page can become a cache hit.
 */
#include "olz2.h"

#define OLZ_OUTER_BYTES 16
#define OLZ_DIRECTORY (OLZ_OUTER_BYTES + OLZ_HEADER_BYTES)
#define OLZ_FILE_MAX 0x7fffffffUL
#define OLZ_COMPACT_LEAF 0x80000000UL
#define OLZ_NO_PAGE 0xffffffffUL
#define OLZ_LEAF_HEADER 4
#define OLZ_SPELL_VALUE 6
#define OLZ_SPELL_RECORD (OLZ_LEAF_HEADER + OLZ_SPELL_VALUE)

/* Private implementation symbols have object-file linkage for Watcom/Glue.
 * They are not GEOS library exports. */
/*
 * Read a little-endian 16-bit disk field from two available bytes. The input
 * may start at an odd address within a packed record.
 */
unsigned short OLZ_CALL olzWord(const unsigned char *bytesP)
{
    return bytesP[0] | ((unsigned short)bytesP[1] << 8);
}

/*
 * Read a little-endian 32-bit size or offset from four available bytes.
 * Widen the high half before shifting on 16-bit targets.
 */
unsigned long OLZ_CALL olzLong(const unsigned char *bytesP)
{
    return (unsigned long)olzWord(bytesP) |
           ((unsigned long)olzWord(bytesP + 2) << 16);
}

/*
 * Check the physical range against the size supplied at open, then ask the
 * caller to fill the entire destination. A short or failed read invalidates
 * the request.
 */
int OLZ_CALL olzRawRead(OLZContext *contextP, unsigned long offset,
                        unsigned short count, unsigned char *bufferP)
{
    return offset <= contextP->fileSize && count <= contextP->fileSize - offset &&
           contextP->read(contextP->userP, offset, count, bufferP) == 1;
}

/*
 * Count the directory pages for one logical region, including its short last
 * page. Each region rounds separately so a leaf read can start at its own
 * page boundary.
 */
unsigned long OLZ_CALL olzPages(unsigned long length)
{
    return (length >> OLZ_PAGE_SHIFT) + ((length & (OLZ_PAGE_BYTES - 1)) != 0);
}

/*
 * Initialize or reset caller storage from the actual physical file size.
 * Check the wrapper version, flags, inner kind and region extents before
 * deriving the directory size. The quick-index flag allows an optional
 * suffix on an OLX2 spelling file. Limit all packed reads to the stored
 * section length, even if the suffix is missing or invalid. Validate the
 * first and last directory offsets here, then validate intervening pairs
 * when reading pages. A failed open leaves version zero.
 */
int OLZ_CALL olzOpen(OLZContext *contextP, OLZRead read, void *userP,
                     unsigned long size)
{
    unsigned char *innerP;
    unsigned long payload;
    unsigned long packedSize;
    unsigned short index;
    unsigned char version;

    if (!contextP) {
        return 0;
    }
    contextP->version = 0;
    contextP->cachedPage = OLZ_NO_PAGE;
    contextP->directoryBase[0] = OLZ_NO_PAGE;
    contextP->directoryBase[1] = OLZ_NO_PAGE;
    contextP->read = read;
    contextP->userP = userP;
    contextP->fileSize = size;
    if (!read || size < OLZ_DIRECTORY + 4 || size > OLZ_FILE_MAX ||
        !olzRawRead(contextP, 0, OLZ_DIRECTORY, contextP->input)) {
        return 0;
    }
    packedSize = olzLong(contextP->input + 8);
    if (contextP->input[0] != 'O' || contextP->input[1] != 'L' ||
        contextP->input[2] != 'Z' || contextP->input[3] != '2' ||
        (contextP->input[4] != OLZ_VERSION_LEGACY &&
         contextP->input[4] != OLZ_VERSION_COMPACT) || contextP->input[5] != OLZ_PAGE_SHIFT ||
        contextP->input[6] > OLZ_FLAG_QUICK || contextP->input[7] != 0 ||
        packedSize < OLZ_DIRECTORY + 4 ||
        (contextP->input[6] ? packedSize > size : packedSize != size)) {
        return 0;
    }

    version = contextP->input[4];
    innerP = contextP->input + OLZ_OUTER_BYTES;
    contextP->virtualSize = olzLong(contextP->input + 12);
    contextP->dataOffset = olzLong(innerP + 24);
    contextP->blobOffset = olzLong(innerP + 28);
    if (innerP[0] != 'O' || innerP[1] != 'L' || innerP[2] != 'X' ||
        (innerP[3] != '1' && innerP[3] != '2') ||
        innerP[4] < 1 || innerP[4] > 3 ||
        (innerP[3] == '2' && innerP[4] != 1) ||
        (contextP->input[6] && innerP[3] != '2') ||
        innerP[5] != innerP[3] - '0' || olzWord(innerP + 8) != OLZ_HEADER_BYTES ||
        contextP->dataOffset < OLZ_HEADER_BYTES ||
        contextP->blobOffset < contextP->dataOffset ||
        contextP->virtualSize < contextP->blobOffset ||
        contextP->virtualSize > OLZ_FILE_MAX ||
        olzLong(innerP + 32) != contextP->virtualSize) {
        return 0;
    }
    for (index = 0; index < OLZ_HEADER_BYTES; ++index) {
        contextP->header[index] = innerP[index];
    }
    contextP->dataPage = olzPages(contextP->dataOffset - OLZ_HEADER_BYTES);
    contextP->blobPage = contextP->dataPage +
                         olzPages(contextP->blobOffset - contextP->dataOffset);
    contextP->pageCount = contextP->blobPage +
                         olzPages(contextP->virtualSize - contextP->blobOffset);
    size = packedSize;
    contextP->fileSize = size;
    if (contextP->pageCount > (size - OLZ_DIRECTORY - 4) / 4) {
        return 0;
    }
    payload = OLZ_DIRECTORY + 4 * (contextP->pageCount + 1);
    if (size - payload < contextP->pageCount ||
        !olzRawRead(contextP, OLZ_DIRECTORY, 4, contextP->input) ||
        olzLong(contextP->input) != payload ||
        !olzRawRead(contextP, payload - 4, 4, contextP->input) ||
        olzLong(contextP->input) != size) {
        return 0;
    }
    contextP->version = version;
    return 1;
}

/* Back references expand forwards even when their source and destination
 * overlap. Use the 8086 string instruction path on the native compiler. */
#if defined(__WATCOMC__) && defined(__I86__)
void olzCopyRun(unsigned char *destinationP, unsigned short distance,
                 unsigned short run);
#pragma aux olzCopyRun = \
    "push ds" "push es" "pop ds" "mov si, di" "sub si, dx" \
    "cld" "rep movsb" "pop ds" \
    parm [es di] [dx] [cx] modify exact [cx di si];
#else
void OLZ_CALL olzCopyRun(unsigned char *destinationP, unsigned short distance,
                        unsigned short run)
{
    const unsigned char *sourceP;

    sourceP = destinationP - distance;
    while (run--) {
        *destinationP++ = *sourceP++;
    }
}
#endif

/* Decode one independent token stream. Back references may overlap their
 * destination. The stream may use only already decoded bytes. */
/*
 * Legacy groups describe up to eight tokens, least significant flag first. A
 * set flag introduces a two-byte match and a clear flag introduces a
 * literal. Success requires the declared output length, exact packed
 * consumption and clear unused flag bits.
 */
int OLZ_CALL olzDecode(OLZContext *contextP, unsigned short packed,
                        unsigned short length, unsigned char *outputP)
{
    unsigned short read;
    unsigned short written;
    unsigned short flags;
    unsigned short bit;
    unsigned short token;
    unsigned short distance;
    unsigned short run;

    read = 0;
    written = 0;
    while (written < length) {
        if (read == packed) {
            return 0;
        }
        flags = contextP->input[read++];
        for (bit = 0; bit < 8 && written < length; ++bit, flags >>= 1) {
            if (flags & 1) {
                if (packed - read < 2) {
                    return 0;
                }
                token = olzWord(contextP->input + read);
                read += 2;
                distance = (token & (OLZ_PAGE_BYTES - 1)) + 1;
                run = (token >> OLZ_PAGE_SHIFT) + 3;
                if (distance > written || run > length - written) {
                    return 0;
                }
                olzCopyRun(outputP + written, distance, run);
                written += run;
            } else {
                if (read == packed) {
                    return 0;
                }
                outputP[written++] = contextP->input[read++];
            }
        }
        if (flags) {
            return 0;
        }
    }
    return read == packed;
}

/*
 * Zero an explicit run in a version-2 stream or restore the unused tail of a
 * spelling page. The caller checks that run fits the destination before
 * invoking either implementation.
 */
#if defined(__WATCOMC__) && defined(__I86__)
void olzZeroRun(unsigned char *destinationP, unsigned short run);
#pragma aux olzZeroRun = \
    "cld" "xor al, al" "rep stosb" \
    parm [es di] [cx] modify exact [ax cx di];
#else
void OLZ_CALL olzZeroRun(unsigned char *destinationP, unsigned short run)
{
    while (run--) {
        *destinationP++ = 0;
    }
}
#endif

#if defined(__WATCOMC__) && defined(__I86__)
/* Each register has one role in the token loop: DS:SI reads packed bytes,
 * ES:DI emits output, BX counts input bytes, and DX holds the flag group.
 * The stack holds remaining output length and the start of the output page.
 */
/*
 * Native implementation of olzDecodeCompact with a separate register calling
 * convention. Success consumes the whole input and fills exactly the
 * requested output. A zero result makes the partially written output
 * unusable.
 */
int olzDecodeCompact16(const unsigned char *inputP, unsigned short packed,
                       unsigned char *outputP, unsigned short length);
#pragma aux olzDecodeCompact16 = \
    "push ds" "mov ds, dx" "push bp" "mov bp, sp" \
    "push di" "push cx" "mov bx, ax" "cld" \
    "mov dx, 1" "or cx, cx" "jnz oc_group" "jmp oc_done" \
    "oc_bad_input:" "jmp oc_bad" \
    "oc_group:" \
    "or bx, bx" "jz oc_bad_input" "dec bx" "lodsb" "mov dl, al" "mov dh, 1" \
    "oc_next:" \
    "or bx, bx" "jz oc_bad_input" "dec bx" "lodsb" "test dl, 1" "jnz oc_match" \
    "stosb" "dec word ptr [bp-4]" "jmp oc_next_flag" \
    "oc_match:" \
    "xor ah, ah" "test al, 80h" "jnz oc_wide" "test al, 40h" "jnz oc_zero" \
    "mov cx, ax" "and ax, 1fh" "inc ax" \
    "shr cl, 1" "shr cl, 1" "shr cl, 1" "shr cl, 1" "shr cl, 1" "add cl, 3" \
    "jmp oc_copy" \
    "oc_wide:" \
    "or bx, bx" "jz oc_bad" "dec bx" "mov ah, [si]" "inc si" \
    "shl al, 1" "shr ax, 1" "mov cl, ah" "xor ch, ch" \
    "shr cl, 1" "shr cl, 1" "add cl, 3" "and ax, 3ffh" "inc ax" \
    "oc_copy:" \
    "cmp cx, [bp-4]" "ja oc_bad" "sub [bp-4], cx" \
    "push si" "mov si, di" "sub si, ax" "jb oc_bad" "cmp si, [bp-2]" "jb oc_bad" \
    "push ds" "push es" "pop ds" "rep movsb" "pop ds" "pop si" "jmp oc_next_flag" \
    "oc_zero:" \
    "and ax, 3fh" "add ax, 2" "mov cx, ax" \
    "cmp cx, [bp-4]" "ja oc_bad" "sub [bp-4], cx" "xor al, al" "rep stosb" \
    "oc_next_flag:" \
    "shr dx, 1" "cmp word ptr [bp-4], 0" "je oc_done" \
    "cmp dx, 1" "je oc_restart" "jmp oc_next" \
    "oc_restart:" "jmp oc_group" \
    "oc_done:" \
    "mov ax, dx" "dec ax" "test ax, dx" "jnz oc_bad" \
    "or bx, bx" "jne oc_bad" "mov ax, 1" "jmp oc_return" \
    "oc_bad:" "xor ax, ax" \
    "oc_return:" "mov sp, bp" "pop bp" "pop ds" \
    parm [dx si] [ax] [es di] [cx] value [ax] modify exact [ax bx cx dx si di];
#endif

/* Compact streams keep group flags and encode common matches in one byte. */
/*
 * Decode a version-2 stream into a caller-provided page or compact record
 * area. A set group bit selects a short match, a zero run, or a two-byte
 * wide match according to the token high bits. A clear bit copies a literal.
 * Each match must fit the remaining output and refer to available history.
 */
int OLZ_CALL olzDecodeCompact(const unsigned char *inputP, unsigned short packed,
                               unsigned short length, unsigned char *outputP)
{
#if defined(__WATCOMC__) && defined(__I86__)
    return olzDecodeCompact16(inputP, packed, outputP, length);
#else
    unsigned short read;
    unsigned short written;
    unsigned short flags;
    unsigned short bit;
    unsigned short token;
    unsigned short distance;
    unsigned short run;

    read = 0;
    written = 0;
    while (written < length) {
        if (read == packed) {
            return 0;
        }
        flags = inputP[read++];
        for (bit = 0; bit < 8 && written < length; ++bit, flags >>= 1) {
            if (read == packed) {
                return 0;
            }
            token = inputP[read++];
            if (!(flags & 1)) {
                outputP[written++] = (unsigned char)token;
            } else {
                if (token & 0x80) {
                    if (read == packed) {
                        return 0;
                    }
                    token = (token & 0x7f) |
                            ((unsigned short)inputP[read++] << 7);
                    distance = (token & (OLZ_PAGE_BYTES - 1)) + 1;
                    run = (token >> OLZ_PAGE_SHIFT) + 3;
                } else if (token & 0x40) {
                    distance = 0;
                    run = (token & 0x3f) + 2;
                } else {
                    distance = (token & 0x1f) + 1;
                    run = (token >> 5) + 3;
                }
                if (distance > written || run > length - written) {
                    return 0;
                }
                if (distance) {
                    olzCopyRun(outputP + written, distance, run);
                } else {
                    olzZeroRun(outputP + written, run);
                }
                written += run;
            }
        }
        if (flags) {
            return 0;
        }
    }
    return read == packed;
#endif
}

/*
 * olzCopyBytes copies a contiguous span forward. olzMoveSuffix takes
 * pointers to the LAST bytes and copies backwards so an expanding record can
 * share its page with the packed source. The Watcom path restores the
 * forward direction before returning.
 */
#if defined(__WATCOMC__) && defined(__I86__)
void olzCopyBytes(unsigned char *destinationP, const unsigned char *sourceP,
                   unsigned short count);
#pragma aux olzCopyBytes = \
    "push ds" "mov ds, dx" "cld" "rep movsb" "pop ds" \
    parm [es di] [dx si] [cx] modify exact [cx di si];

void olzMoveSuffix(unsigned char *lastDestinationP,
                   const unsigned char *lastSourceP, unsigned short count);
#pragma aux olzMoveSuffix = \
    "push ds" "mov ds, dx" "std" "rep movsb" "cld" "pop ds" \
    parm [es di] [dx si] [cx] modify exact [cx di si];
#else
void OLZ_CALL olzCopyBytes(unsigned char *destinationP,
                           const unsigned char *sourceP, unsigned short count)
{
    while (count--) {
        *destinationP++ = *sourceP++;
    }
}

void OLZ_CALL olzMoveSuffix(unsigned char *lastDestinationP,
                            const unsigned char *lastSourceP, unsigned short count)
{
    while (count) {
        *lastDestinationP = *lastSourceP;
        if (!--count) {
            break;
        }
        --lastDestinationP;
        --lastSourceP;
    }
}
#endif

#if defined(__WATCOMC__) && defined(__I86__)
/* Restore runs of short spelling records with a one-byte permission set
 * and no explicit left/right linking classes. Leave other records for
 * the general decoder. ES:DI points to the page and DX:BX to three
 * counters (compact end, expanded end, remaining records). */
void olzRestoreSimple(unsigned char *bytesP, unsigned short *stateP);
#pragma aux olzRestoreSimple = \
    "push ds" "push bp" "mov bp, sp" "push bx" "push dx" "push di" \
    "mov ds, dx" "mov si, [bx]" "mov ax, [bx+2]" "mov cx, [bx+4]" \
    "add si, di" "jc os_early" "add di, ax" "jnc os_begin" "os_early:" "jmp os_leave" "os_begin:" \
    "push cx" "mov ax, es" "mov ds, ax" \
    "os_loop:" "mov ax, si" "sub ax, [bp-6]" "cmp ax, 8" "jb os_rare" \
    "mov dl, [si-1]" "cmp dl, 0f0h" "jae os_rare" \
    "mov cl, dl" "and cx, 15" "jz os_rare" "cmp cl, 15" "je os_rare" \
    "sub ax, 7" "cmp ax, cx" "jb os_rare" \
    "mov ax, di" "sub ax, si" "jb os_rare" "cmp ax, 7" "jb os_rare" \
    "mov ax, [si-3]" "test ax, 8080h" "jz os_regular" "os_rare:" "jmp os_stop" "os_regular:" \
    "xchg al, ah" "mov [di-5], ah" "mov dh, cl" \
    "shr dl, 1" "shr dl, 1" "shr dl, 1" "shr dl, 1" \
    "mov ah, al" "and al, 1" "inc al" "and ah, 14" "shl ah, 1" \
    "or al, ah" "mov [di-6], al" "mov al, [si-2]" \
    "shr al, 1" "shr al, 1" "shr al, 1" "shr al, 1" "mov [di-1], al" \
    "xor ax, ax" "mov [di-4], ax" "mov [di-2], al" \
    "sub si, 4" "sub di, 7" "std" "rep movsb" "cld" \
    "inc si" "sub di, 3" "mov [di], dx" "mov word ptr [di+2], 6" \
    "dec word ptr [bp-8]" "jz os_stop" "jmp os_loop" \
    "os_stop:" "sub si,[bp-6]" "sub di,[bp-6]" "mov ds,[bp-4]" \
    "mov bx,[bp-2]" "mov [bx],si" "mov [bx+2],di" "mov ax,[bp-8]" "mov [bx+4],ax" \
    "os_leave:" "mov sp,bp" "pop bp" "pop ds" \
    parm [es di] [dx bx] modify exact [ax bx cx dx si di];
#endif

/* Records expand towards the front, leaving the unconsumed compact records
 * below the write cursor. The normal OLX reader validates restored keys. */
/*
 * Expand a compact spelling leaf in one writable 1 KB page. size counts
 * available compact bytes. The leading words give the restored used length
 * and record count. Read each record from its trailing prefix/suffix lengths
 * through optional link classes and permission bytes, then emit its normal
 * OLX record and six-byte value. Return one only when both cursors finish at
 * the header; the unused page tail is then zero-filled.
 */
int OLZ_CALL olzRestoreLeaf(unsigned char *bytesP, unsigned short size)
{
    unsigned short used;
    unsigned short records;
    unsigned short out;
    unsigned short lengths;
    unsigned short suffix;
    unsigned short prefix;
    unsigned short meta;
    unsigned short set;
    unsigned short group;
    unsigned char left;
    unsigned char right;
    unsigned char *recordP;
#if defined(__WATCOMC__) && defined(__I86__)
    unsigned short state[3];
#endif

    if (size < 8 || size > OLZ_PAGE_BYTES) {
        return 0;
    }
    used = olzWord(bytesP);
    records = olzWord(bytesP + 2);
    if (used > OLZ_PAGE_BYTES || used <= size || !records || records > 204) {
        return 0;
    }
    out = used;
    while (records) {
#if defined(__WATCOMC__) && defined(__I86__)
        state[0] = size;
        state[1] = out;
        state[2] = records;
        olzRestoreSimple(bytesP, state);
        size = state[0];
        out = state[1];
        records = state[2];
        if (!records) {
            break;
        }
#endif
        --records;
        if (size < 8) {
            return 0;
        }
        lengths = bytesP[--size];
        suffix = lengths & 15;
        prefix = lengths >> 4;
        if (suffix == 15) {
            suffix = bytesP[--size];
            if (suffix < 15) {
                return 0;
            }
        }
        if (prefix == 15) {
            prefix = bytesP[--size];
            if (prefix < 15) {
                return 0;
            }
        }
        if (!suffix || prefix + suffix > 64 || size < OLZ_LEAF_HEADER + 2) {
            return 0;
        }
        meta = bytesP[--size];
        group = bytesP[--size];
        set = group & 127;
        if (group & 128) {
            if (size <= OLZ_LEAF_HEADER) {
                return 0;
            }
            group = bytesP[--size];
            set |= (group & 127) << 7;
            if (group & 128) {
                if (size <= OLZ_LEAF_HEADER) {
                    return 0;
                }
                group = bytesP[--size];
                if (!group || group > 3) {
                    return 0;
                }
                set |= group << 14;
            } else if (!group) {
                return 0;
            }
        }
        left = right = 0;
        if (meta & 128) {
            if (size < OLZ_LEAF_HEADER + 2) {
                return 0;
            }
            right = bytesP[--size];
            left = bytesP[--size];
            if (!left && !right) {
                return 0;
            }
        }
        if (size < OLZ_LEAF_HEADER + suffix ||
            out < OLZ_LEAF_HEADER + OLZ_SPELL_RECORD + suffix ||
            out - OLZ_SPELL_RECORD < size) {
            return 0;
        }
        olzMoveSuffix(bytesP + out - OLZ_SPELL_VALUE - 1,
                      bytesP + size - 1, suffix);
        size -= suffix;
        out -= OLZ_SPELL_RECORD + suffix;
        recordP = bytesP + out;
        recordP[0] = (unsigned char)prefix;
        recordP[1] = (unsigned char)suffix;
        recordP[2] = OLZ_SPELL_VALUE;
        recordP[3] = 0;
        recordP += OLZ_LEAF_HEADER + suffix;
        recordP[0] = (unsigned char)(((meta & 1) ? 2 : 1) | ((meta & 14) << 1));
        recordP[1] = (unsigned char)set;
        recordP[2] = (unsigned char)(set >> 8);
        recordP[3] = left;
        recordP[4] = right;
        recordP[5] = (unsigned char)((meta >> 4) & 7);
    }
    if (size != OLZ_LEAF_HEADER || out != OLZ_LEAF_HEADER) {
        return 0;
    }
    olzZeroRun(bytesP + used, OLZ_PAGE_BYTES - used);
    return 1;
}

/*
 * Read one flagged extent into input. Its first word gives the compact leaf
 * size BEFORE expansion into OLX records. Copy a raw compact body or decode
 * a shorter version-2 token stream, then expand the result in place in the
 * caller-provided full page. Return zero if either stage fails.
 */
int OLZ_CALL olzLoadCompactLeaf(OLZContext *contextP, unsigned long start,
                                 unsigned short packed, unsigned char *outputP)
{
    unsigned short length;

    if (packed < 3 || !olzRawRead(contextP, start, packed, contextP->input)) {
        return 0;
    }
    length = olzWord(contextP->input);
    packed -= 2;
    if (length < 8 || length >= OLZ_PAGE_BYTES || packed > length) {
        return 0;
    }
    if (packed == length) {
        olzCopyBytes(outputP, contextP->input + 2, length);
    } else if (!olzDecodeCompact(contextP->input + 2, packed, length, outputP)) {
        return 0;
    }
    return olzRestoreLeaf(outputP, length);
}

/* Validate the two offsets of a page before reading even a raw extent. */
/*
 * Load one logical page of the supplied length. Consult separate directory
 * windows for index and data traffic and bounds-check adjacent physical
 * offsets. The version-2 high bit belongs to the page starting at that
 * offset and is masked from both members of the pair. Only a full OLX2
 * spelling leaf may have its compact flag set. Direct output leaves the
 * decoded cache available for other reads.
 */
int OLZ_CALL olzLoad(OLZContext *contextP, unsigned long page,
                      unsigned short length, unsigned char *outputP)
{
    unsigned long start;
    unsigned long end;
    unsigned long base;
    unsigned long count;
    unsigned short bank;
    unsigned short pages;
    unsigned char *directoryP;
    unsigned short packed;
    int compactLeaf;
    const unsigned char *offsetP;

    if (outputP == contextP->page) {
        if (contextP->cachedPage == page) {
            return 1;
        }
        contextP->cachedPage = OLZ_NO_PAGE;
    }
    if (page >= contextP->pageCount) {
        return 0;
    }
    /* Index and data reads often alternate. Keep a larger offset window
     * for lexical leaves and payloads without another page buffer. */
    bank = page >= contextP->dataPage;
    pages = bank ? OLZ_DATA_PAGES : OLZ_INDEX_PAGES;
    directoryP = bank ? contextP->dataDirectory : contextP->indexDirectory;
    base = page & ~(pages - 1UL);
    if (contextP->directoryBase[bank] != base) {
        contextP->directoryBase[bank] = OLZ_NO_PAGE;
        count = contextP->pageCount - base + 1;
        if (count > pages + 1UL) {
            count = pages + 1UL;
        }
        if (!olzRawRead(contextP, OLZ_DIRECTORY + 4 * base,
                        (unsigned short)(4 * count), directoryP)) {
            return 0;
        }
        contextP->directoryBase[bank] = base;
    }
    offsetP = directoryP + 4 * (unsigned short)(page - base);
    start = olzLong(offsetP);
    end = olzLong(offsetP + 4);
    compactLeaf = 0;
    if (contextP->version == OLZ_VERSION_COMPACT) {
        compactLeaf = (start & OLZ_COMPACT_LEAF) != 0;
        start &= OLZ_FILE_MAX;
        end &= OLZ_FILE_MAX;
    }
    if (start < OLZ_DIRECTORY + 4 * (contextP->pageCount + 1) ||
        end > contextP->fileSize || end <= start || end - start > length) {
        return 0;
    }
    packed = (unsigned short)(end - start);
    if (compactLeaf) {
        if (contextP->header[3] != '2' || page < contextP->dataPage ||
            page >= contextP->blobPage || length != OLZ_PAGE_BYTES ||
            packed >= length || !olzLoadCompactLeaf(contextP, start, packed, outputP)) {
            return 0;
        }
    } else if (packed == length) {
        if (!olzRawRead(contextP, start, length, outputP)) {
            return 0;
        }
    } else if (!olzRawRead(contextP, start, packed, contextP->input) ||
               !(contextP->version == OLZ_VERSION_COMPACT ?
                 olzDecodeCompact(contextP->input, packed, length, outputP) :
                 olzDecode(contextP, packed, length, outputP))) {
        return 0;
    }
    if (outputP == contextP->page) {
        contextP->cachedPage = page;
    }
    return 1;
}

/*
 * Map one logical byte range across header, index, leaf and blob boundaries.
 * The request length is 16-bit but the absolute offset is 32-bit. Partial
 * pages use the context cache; an uncached whole leaf can decode directly
 * into the destination. The caller discards all requested bytes on a zero
 * result, including any prefix copied before a later page failed.
 */
int OLZ_CALL olzRead(void *userP, unsigned long offset,
                     unsigned short count, unsigned char *bufferP)
{
    OLZContext *contextP;
    const unsigned char *sourceP;
    unsigned long relative;
    unsigned long end;
    unsigned long page;
    unsigned long available;
    unsigned short local;
    unsigned short length;
    unsigned short amount;

    contextP = (OLZContext *)userP;
    if (!contextP || !contextP->version || offset > contextP->virtualSize ||
        count > contextP->virtualSize - offset || (!bufferP && count)) {
        return 0;
    }
    while (count) {
        if (offset < OLZ_HEADER_BYTES) {
            sourceP = contextP->header + (unsigned short)offset;
            amount = OLZ_HEADER_BYTES - (unsigned short)offset;
        } else {
            if (offset < contextP->dataOffset) {
                relative = offset - OLZ_HEADER_BYTES;
                end = contextP->dataOffset;
                page = 0;
            } else if (offset < contextP->blobOffset) {
                relative = offset - contextP->dataOffset;
                end = contextP->blobOffset;
                page = contextP->dataPage;
            } else {
                relative = offset - contextP->blobOffset;
                end = contextP->virtualSize;
                page = contextP->blobPage;
            }
            local = (unsigned short)(relative & (OLZ_PAGE_BYTES - 1));
            available = end - offset + local;
            length = available < OLZ_PAGE_BYTES ? (unsigned short)available :
                                                  OLZ_PAGE_BYTES;
            page += relative >> OLZ_PAGE_SHIFT;
            /* A whole leaf can decode directly into the caller's leaf
             * buffer. Keep the decoded page cache for partial reads. */
            if (!local && count >= OLZ_PAGE_BYTES &&
                length == OLZ_PAGE_BYTES && page >= contextP->dataPage &&
                page < contextP->blobPage && page != contextP->cachedPage) {
                if (!olzLoad(contextP, page, length, bufferP)) {
                    return 0;
                }
                count -= OLZ_PAGE_BYTES;
                offset += OLZ_PAGE_BYTES;
                bufferP += OLZ_PAGE_BYTES;
                continue;
            }
            if (!olzLoad(contextP, page, length, contextP->page)) {
                return 0;
            }
            sourceP = contextP->page + local;
            amount = length - local;
        }
        if (amount > count) {
            amount = count;
        }
        olzCopyBytes(bufferP, sourceP, amount);
        bufferP += amount;
        offset += amount;
        count -= amount;
    }
    return 1;
}
