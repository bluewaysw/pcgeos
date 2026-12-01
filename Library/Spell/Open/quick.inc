/*
 * SPDX-License-Identifier: Apache-2.0
 * Optional frequency-ranked word-end index for OLX2 dictionaries. Each
 * bounded disk bucket contains front-coded strings or references into the
 * dictionary. The normal verifier checks the final spelling candidates.
 */
/*
 * A quick index nominates likely corrections using both ends of the typed
 * word. The on-disk header identifies an OQX version, bucket count,
 * dictionary sizes and index size. A table of 32-bit start offsets and a
 * final end offset delimit the buckets. Offsets are relative to the start
 * of the index, whether it is embedded or a separate QIX file. Morphology
 * and permissions in the selected dictionary decide what can be shown.
 *
 * The quick workspace holds one disk bucket and four ranked nominations.
 * Its discardable GEOS handle is separate from the open file and validated
 * index metadata. Ordinary dictionary search remains available if the
 * optional index cannot be used.
 */
#define OQ_PAGE 768
#define OQ_REFERENCE_PAGE 1536
#define OQ_ADAPTIVE 1
#define OQ_WIDE_PARITY 0x80000000UL
#define OQ_BEST 4
#define OQ_ORDER_BASE 8
#ifndef OQ_REFERENCE_RESERVE
#define OQ_REFERENCE_RESERVE 10
#endif

typedef struct {
    unsigned char previous[OL_KEY_MAX + 1];
    unsigned char word[OL_KEY_MAX + 1];
    unsigned char best[OQ_BEST][OL_KEY_MAX + 1];
    unsigned char lengths[OQ_BEST];
    unsigned short ranks[OQ_BEST];
    unsigned short count;
    unsigned char page[OQ_REFERENCE_PAGE];
} OpenQuick;

/* Initialization and cleanup already use CODE for dictionary file I/O.
 * Opening the optional index must not page in the suggestion search. */
#ifdef __WATCOMC__
#pragma code_seg("CODE")
#endif

/* The bucket is last so older indexes keep their smaller allocation. */
unsigned short OL_CALL oqWorkSize(unsigned short version)
{
    return offsetof(OpenQuick, page) + (version == 3 ? OQ_REFERENCE_PAGE : OQ_PAGE);
}

/*
 * Seek to an absolute QIX offset and fill the entire destination. Return
 * zero if either the seek or byte count differs from the request.
 */
int OL_CALL oqRead(FileHandle fileH, unsigned long offset, unsigned short count,
                   unsigned char *bufferP)
{
    return FilePos(fileH, offset, FILE_POS_START) == offset &&
           FileRead(fileH, bufferP, count, FALSE) == count;
}

/*
 * Release the index workspace. Close an owned standalone file here.
 * The enclosing dictionary owns the handle borrowed by an embedded index.
 */
void OL_CALL oqClose(OpenQuickIndex *indexP)
{
    if (indexP->fileH && !indexP->offset) FileClose(indexP->fileH, FALSE);
    if (indexP->workH) MemFree(indexP->workH);
}

/*
 * Validate an index within a known file extent and allocate its scratch
 * block. An embedded extent begins after the validated dictionary section.
 * Standalone files start at offset zero. Retain metadata only after success.
 */
int OL_CALL oqAttach(FileHandle fileH, unsigned long offset, unsigned long size,
                      unsigned long logical, unsigned long physical,
                      OpenQuickIndex *indexP)
{
    MemHandle quickH;
    unsigned long buckets;
    unsigned char header[24];

    if (size < sizeof(header) || size >= 0x80000000UL ||
        !oqRead(fileH, offset, sizeof(header), header) ||
        header[0] != 'O' || header[1] != 'Q' || header[2] != 'X' ||
        (header[3] != '2' &&
         (offset ? header[3] != '3' || olLong(header + 20) > OQ_ADAPTIVE : header[3] != '1')) ||
        olLong(header + 8) != logical || olLong(header + 12) != physical ||
        olLong(header + 16) != size) {
        return 0;
    }
    buckets = olLong(header + 4);
    if (buckets < 256 || buckets > 32768 || (buckets & (buckets - 1)) ||
        size < 28 + 4 * buckets) {
        return 0;
    }
    quickH = MemAllocSetOwner(GeodeGetCodeProcessHandle(), oqWorkSize(header[3] - '0'),
                              HF_DISCARDABLE | HF_SHARABLE, HAF_STANDARD);
    if (!quickH) return 0;
    indexP->fileH = fileH;
    indexP->workH = quickH;
    indexP->version = header[3] - '0';
    indexP->flags = header[3] == '3' ? header[20] : 0;
    indexP->mask = (unsigned short)(buckets - 1);
    indexP->offset = offset;
    indexP->fileSize = size;
    return 1;
}

/*
 * Prefer the embedded index and reuse the already open dictionary handle.
 * Both readers seek before reading and run in the same spelling context.
 * If the embedded header cannot be used, try the matching DOS basename
 * with a QIX extension. Leave both handles zero if no index can be used.
 */
void OL_CALL oqOpen(const char *dictNameP, const OpenGeoFile *dictP,
                     OpenQuickIndex *indexP)
{
    FileHandle fileH;
    OLZContext *packedP;
    unsigned long size;
    unsigned long physical;
    char name[13];
    unsigned short i;

    indexP->fileH = 0;
    indexP->workH = 0;
    size = physical = FileSize(dictP->fileH);
    if (dictP->packedH) {
        packedP = (OLZContext *)MemLock(dictP->packedH);
        if (packedP) {
            physical = packedP->fileSize;
            MemUnlock(dictP->packedH);
        }
    }
    if (physical < size &&
        oqAttach(dictP->fileH, physical, size - physical,
                 dictP->lex.fileSize, physical, indexP)) {
        return;
    }
    if (!OpenGeoValidName(dictNameP)) return;
    for (i = 0; dictNameP[i] != '.'; ++i) {
        name[i] = dictNameP[i];
    }
    name[i++] = '.';
    name[i++] = 'Q';
    name[i++] = 'I';
    name[i++] = 'X';
    name[i] = 0;
    fileH = FileOpen(name, FILE_ACCESS_R | FILE_DENY_W);
    if (!fileH) return;
    if (oqAttach(fileH, 0, FileSize(fileH), dictP->lex.fileSize, physical, indexP)) {
        HandleModifyOwner(fileH, GeodeGetCodeProcessHandle());
    } else {
        FileClose(fileH, FALSE);
    }
}

#ifdef __WATCOMC__
#pragma code_seg("OpenSuggestCode")
#endif
#include "quickhash.inc"

/* Two neighboring missing or extra characters can be recovered when the
 * rest of a longer word matches. Short unrelated alternatives are deferred
 * to the ordinary ranking system. */
/*
 * Return one if the lengths differ by two and deleting a contiguous pair in
 * the longer word makes the folded byte sequences equal. A pair at either
 * end is permitted. The caller enforces the minimum query length for this
 * exception.
 */
int OL_CALL oqPairGap(const unsigned char *firstP, unsigned short first,
                      const unsigned char *secondP, unsigned short second)
{
    const unsigned char *longP;
    const unsigned char *shortP;
    unsigned short shortLength;
    unsigned short i;

    if (first == second + 2) {
        longP = firstP;
        shortP = secondP;
        shortLength = second;
    } else if (second == first + 2) {
        longP = secondP;
        shortP = firstP;
        shortLength = first;
    } else {
        return 0;
    }
    for (i = 0; i < shortLength && olLower(longP[i]) == olLower(shortP[i]); ++i) {
    }
    for (; i < shortLength; ++i) {
        if (olLower(longP[i + 2]) != olLower(shortP[i])) return 0;
    }
    return 1;
}

/*
 * Offer the spelling in q->word to the four-entry shortlist. Use edit
 * distance, frequency weight, and initial case to rank it. Case-only changes
 * and isolated adjacent-pair gaps in longer queries can qualify. Keep
 * original bucket order for equal ranks, drop duplicates, and leave
 * dictionary verification to the caller.
 */
void OL_CALL oqOffer(OpenQuick *q, const unsigned char *typedP, unsigned short length,
                     unsigned short n, unsigned short weight, unsigned short order)
{
    unsigned short distance;
    unsigned short rank;
    unsigned short position;
    unsigned short i;

    distance = olDistance(q->word, typedP, length, n);
    if (distance > 2 || (!distance && olCompare(q->word, n, typedP, length) == 0)) return;
    if (distance == 2 && (length < 6 || !oqPairGap(q->word, n, typedP, length))) return;
    rank = distance * 512 + 255 - weight;
    if ((typedP[0] == olLower(typedP[0])) != (q->word[0] == olLower(q->word[0]))) {
        rank += 40;
    }
    rank = rank * OQ_ORDER_BASE + order;
    for (i = 0; i < q->count; ++i) {
        if (q->lengths[i] == n && olCompare(q->best[i], n, q->word, n) == 0) break;
    }
    if (i < q->count && (!order || q->ranks[i] <= rank)) return;
    for (position = 0; position < q->count && q->ranks[position] <= rank; ++position) {
    }
    if (position == OQ_BEST) return;
    if (i == q->count) {
        if (q->count < OQ_BEST) ++q->count;
        i = q->count - 1;
    }
    for (; i > position; --i) {
        q->ranks[i] = q->ranks[i - 1];
        q->lengths[i] = q->lengths[i - 1];
        olSuggestCopy(q->best[i], q->best[i - 1], q->lengths[i]);
    }
    q->ranks[position] = rank;
    q->lengths[position] = (unsigned char)n;
    olSuggestCopy(q->best[position], q->word, n);
}

#include "qref.inc"

/* Hash collisions and truncated buckets only affect what can be nominated.
 * Validate all offset arithmetic before accessing the directory or payload. */
/*
 * Decode one bucket into the existing shortlist. Records contain an
 * orientation bit and prefix length, suffix length, frequency weight and
 * suffix bytes. Keep the previous reconstructed key even for skipped records
 * because the next prefix refers to it. One means the bucket was read
 * successfully, including an empty bucket; zero requests ordinary search.
 */
int OL_CALL oqBucket(OpenQuick *q, const OpenQuickIndex *indexP, OpenSpellContext *contextP,
                     const unsigned char *typedP, unsigned short length,
                     unsigned short band, unsigned short reverse, unsigned short firstBand)
{
    unsigned long from;
    unsigned long to;
    unsigned short hash;
    unsigned short pos;
    unsigned short limit;
    unsigned short oldLength;
    unsigned short prefix;
    unsigned short suffix;
    unsigned short n;
    unsigned short i;
    unsigned short weight;
    unsigned short back;
    unsigned char offsets[8];
    int wide;

    if (indexP->version == 3 && OL_TIME_UP(&contextP->dictionary.lex)) return 1;
    hash = oqHash(typedP, length, band, reverse, indexP->version == 3 ? 2 : indexP->version) &
           indexP->mask;
    if (!oqRead(indexP->fileH, indexP->offset + 24 + ((unsigned long)hash << 2),
                8, offsets)) return 0;
    from = olLong(offsets);
    to = olLong(offsets + 4);
    wide = 0;
    /* Each start offset carries that bucket's width flag. The final
     * directory entry supplies an unflagged end, not another bucket. */
    if (indexP->flags & OQ_ADAPTIVE) {
        if (hash == indexP->mask && (to & OQ_WIDE_PARITY)) return 0;
        wide = (from & OQ_WIDE_PARITY) != 0;
        from &= ~OQ_WIDE_PARITY;
        to &= ~OQ_WIDE_PARITY;
    }
    if (from < 28 + 4 * ((unsigned long)indexP->mask + 1) || to < from ||
        to > indexP->fileSize ||
        to - from > (indexP->version == 3 ? OQ_REFERENCE_PAGE : OQ_PAGE)) return 0;
    limit = (unsigned short)(to - from);
    if (!limit) return 1;
    if (!oqRead(indexP->fileH, indexP->offset + from, limit, q->page)) return 0;
    if (indexP->version == 3) {
        return oqReferenceBucket(q, contextP, typedP, length, band, reverse, hash,
                                 indexP->mask, limit, wide, 1 + 2 * (band - firstBand) + reverse);
    }
    pos = oldLength = 0;
    while (pos < limit) {
        if (limit - pos < 3) return 0;
        prefix = q->page[pos++];
        back = prefix >> 7;
        prefix &= 127;
        suffix = q->page[pos++];
        weight = q->page[pos++];
        n = prefix + suffix;
        if (prefix > oldLength || suffix > limit - pos || !n || n > OL_KEY_MAX) return 0;
        for (i = 0; i < suffix; ++i) q->previous[prefix + i] = q->page[pos + i];
        pos += suffix;
        oldLength = n;
        if (back != reverse || n / 3 != band || n > length + 2 || length > n + 2) continue;
        for (i = 0; i < n; ++i) q->word[i] = q->previous[reverse ? n - 1 - i : i];
        q->word[n] = 0;
        if (!olKeyValid(q->word, n)) return 0;
        oqOffer(q, typedP, length, n, weight, 0);
    }
    return 1;
}

/* Positive indicates verified output, zero requests ordinary fallback and
 * a negative result preserves an I/O error in the selected spelling DCT. */
#include "qcompound.inc"

/*
 * Try index nominations for the nearby length bands. Each candidate receives
 * its own OL_VERIFY_PROBES dictionary budget. In a clocked cold search only
 * the first verification bypasses elapsed-time checks, so loading the index
 * cannot consume its chance to verify a correction. Disk latency is outside
 * the probe bound.
 *
 * Write accepted words as NUL-terminated strings into suggestionWords. After
 * locking scratch, restore the saved morphology prefix, unlock the block and
 * report the byte count on every exit. Early returns before the lock leave
 * usedP untouched. Positive means suggestions, zero requests fallback, and a
 * negative dictionary error propagates unless the search clock expired.
 */
int OL_CALL oqSuggest(const OpenQuickIndex *indexP, OpenSpellContext *contextP,
                      const unsigned char *typedP, unsigned short length,
                      unsigned short *usedP)
{
    OpenQuick *q;
    unsigned short band;
    unsigned short firstBand;
    unsigned short lastBand;
    unsigned short nextBand;
    unsigned short sameBand;
    unsigned short i;
    unsigned short n;
    unsigned short budget;
    unsigned short used;
    unsigned short radius;
    unsigned char flag;
    unsigned char prefix;
#ifdef OL_SUGGEST_CLOCK
    unsigned char clockState;
    unsigned char searchTicks;
    int bypass;
#endif
    int complete;
    int result;

    if (!indexP->workH || length < 2 || length > OL_KEY_MAX) return 0;
    q = (OpenQuick *)OpenGeoRecallScratch(indexP->workH, oqWorkSize(indexP->version));
    if (!q) return 0;
    q->count = used = 0;
    result = 0;
    prefix = contextP->morphology.lastPrefix;
    radius = length >= 6 ? 2 : 1;
#ifdef OL_SUGGEST_CLOCK
    searchTicks = contextP->dictionary.lex.searchTicks;
    if (indexP->version == 3 && searchTicks > OQ_REFERENCE_RESERVE) {
        contextP->dictionary.lex.searchTicks = searchTicks - OQ_REFERENCE_RESERVE;
    }
#endif
    firstBand = (length - radius) / 3;
    lastBand = (length + radius) / 3;
    sameBand = length / 3;
    complete = 1;
    for (band = firstBand; band <= lastBand; ++band) {
        nextBand = band;
        /* Reference reads are expensive. Prefer close lengths and longer
         * repairs before shorter ones, but keep baseline tie ordering. */
        if (indexP->version == 3) {
            nextBand = band == firstBand ? sameBand :
                       (band == lastBand && sameBand > firstBand ? firstBand : lastBand);
        }
        if (!oqBucket(q, indexP, contextP, typedP, length, nextBand, 0, firstBand) ||
            !oqBucket(q, indexP, contextP, typedP, length, nextBand, 1, firstBand)) {
            complete = 0;
            break;
        }
        if (indexP->version == 3 && contextP->dictionary.lex.clockState == OL_CLOCK_EXPIRED) break;
    }
#ifdef OL_SUGGEST_CLOCK
    /* When the reference scan has no candidate, allow the normal lookup
     * to spend any time remaining under the original deadline. */
    if (contextP->dictionary.lex.searchTicks != searchTicks) {
        contextP->dictionary.lex.searchTicks = searchTicks;
        if (contextP->dictionary.lex.clockState == OL_CLOCK_EXPIRED &&
            (!complete || !q->count)) {
            contextP->dictionary.lex.clockState = OL_CLOCK_SEARCH;
        }
    }
#endif
    if (!complete) goto done;
    for (i = 0; i < q->count; ++i) {
        n = q->lengths[i];
        budget = OL_VERIFY_PROBES;
#ifdef OL_SUGGEST_CLOCK
        /* Keep the best decoded reference even if reading its leaf
         * expired the clock. Cold spelling uses the same bounded check. */
        clockState = contextP->dictionary.lex.clockState;
        bypass = !i && (contextP->dictionary.lex.searchTicks == OL_SUGGEST_COLD_TICKS ||
                        (indexP->version == 3 && clockState == OL_CLOCK_EXPIRED));
        if (bypass) contextP->dictionary.lex.clockState = OL_CLOCK_IDLE;
#endif
        result = olMorphCheck(&contextP->dictionary.lex, &contextP->morphology,
                              q->best[i], n, &budget, &flag);
#ifdef OL_SUGGEST_CLOCK
        if (bypass) contextP->dictionary.lex.clockState = clockState;
#endif
        if (result < 0) {
            if (contextP->dictionary.lex.clockState == OL_CLOCK_EXPIRED) {
                result = used != 0;
            }
            goto done;
        }
        if (result && !(flag & OL_NO_SUGGEST) && used + n + 1 <= ICCORMAX) {
            olSuggestCopy(contextP->suggestionWords + used, q->best[i], n);
            used += n + 1;
        }
    }
    if (!used) {
        result = oqCompound(q, indexP, contextP, typedP, length, &used);
        if (result < 0 && contextP->dictionary.lex.clockState != OL_CLOCK_EXPIRED) {
            goto done;
        }
    }
    result = used != 0;
done:
    contextP->morphology.lastPrefix = prefix;
    MemUnlock(indexP->workH);
    *usedP = used;
    return result;
}
/* Keep indexed answers while using the remaining part of a short interval
 * for missing alternatives. The adapter's unused output buffer is scratch
 * until the final list is copied to the public ICBuff. */
/*
 * Merge verified morphology results into an existing indexed list. The
 * adapter lends its alternate-list buffer for extra results. A cold result
 * with matching initial case can return immediately; other active searches
 * limit refinement to at most 34 search ticks. Respect the original search
 * budget and output bounds. The first extra result may move ahead if it
 * restores initial case at equal or smaller distance. Return one on success
 * or a skipped refinement, or -1 on a search error.
 */
int OL_CALL oqRefine(ICBuff *bufferP, OpenSpellContext *contextP,
                     const unsigned char *typedP, unsigned short length,
                     unsigned short *usedP)
{
    OLContext *lexP;
    unsigned char *outputP;
    unsigned char *extraP;
    unsigned short extraLength;
    unsigned short from;
    unsigned short n;
    unsigned short at;
    unsigned short count;
    unsigned short used;
    unsigned short initial;
    unsigned short i;
    unsigned char ticks;
    int prefer;
    int result;

    lexP = &contextP->dictionary.lex;
    outputP = contextP->suggestionWords;
    extraP = (unsigned char *)bufferP->ICB_altList;
    if (!*usedP || lexP->clockState != OL_CLOCK_SEARCH) {
        return 1;
    }
    ticks = lexP->searchTicks;
    /* A first indexed correction can be painted immediately. Preserve a
     * short chance to repair case when an indexed suggestion changes it. */
    if (ticks == OL_SUGGEST_COLD_TICKS &&
        (outputP[0] == olLower(outputP[0])) == (typedP[0] == olLower(typedP[0]))) {
        return 1;
    }
    if (lexP->searchTicks > 34) {
        lexP->searchTicks = 34;
    }
    result = olSuggestMorph(lexP, typedP, length, extraP, ICCORMAX, &extraLength,
                            &contextP->suggestions, &contextP->morphology);
    if (lexP->clockState == OL_CLOCK_EXPIRED && lexP->searchTicks < ticks) {
        lexP->clockState = OL_CLOCK_SEARCH;
    }
    lexP->searchTicks = ticks;
    if (result < 0) {
        return -1;
    }
    used = *usedP;
    initial = OpenGeoLength(outputP, used);
    count = 0;
    for (i = 0; i < used; ++i) {
        if (!outputP[i]) ++count;
    }
    for (from = 0; from < extraLength && count < OL_SUGGEST_MAX; from += n + 1) {
        n = OpenGeoLength(extraP + from, extraLength - from);
        if (n + 1 > ICCORMAX - used) continue;
        for (at = 0; at < used; at += OpenGeoLength(outputP + at, used - at) + 1) {
            if (!OpenWordCompare(outputP + at, extraP + from)) break;
        }
        if (at != used) continue;
        prefer = !from && (outputP[0] == olLower(outputP[0])) !=
                          (typedP[0] == olLower(typedP[0])) &&
                          (extraP[0] == olLower(extraP[0])) ==
                          (typedP[0] == olLower(typedP[0])) &&
                  olDistance(extraP, typedP, length, n) <=
                  olDistance(outputP, typedP, length, initial);
        if (prefer) {
            for (i = used; i; --i) {
                outputP[i + n] = outputP[i - 1];
            }
            at = 0;
        }
        olSuggestCopy(outputP + at, extraP + from, n);
        used += n + 1;
        ++count;
    }
    *usedP = used;
    return 1;
}
