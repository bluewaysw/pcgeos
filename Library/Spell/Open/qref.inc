/*
 * SPDX-License-Identifier: Apache-2.0
 * Resolve OQX3 quick index records against the selected OLX2 dictionary.
 *
 * References contain a leaf and row for a stored spelling. An optional
 * rule derives an authorized surface form from that spelling. Length,
 * direction and a folded letter signature eliminate many candidates
 * without touching their dictionary pages.
 */

/* Read the bounded little-endian base-128 field and advance the cursor.
 * Four bytes cover the largest page delta in a signed-size GEOS file. */
int OL_CALL oqUnsigned(const unsigned char *pageP, unsigned short limit,
                        unsigned short *atP, unsigned long *valueP)
{
    unsigned short shift;
    unsigned char byteValue;
    unsigned long value;

    value = 0;
    for (shift = 0; shift < 28 && *atP < limit; shift += 7) {
        byteValue = pageP[(*atP)++];
        value |= (unsigned long)(byteValue & 127) << shift;
        if (!(byteValue & 128)) {
            if (shift && !byteValue) return 0;
            *valueP = value;
            return 1;
        }
    }
    return 0;
}

/* XOR the same folded letter bits for the query and for indexed forms.
 * A replacement changes at most two bits, and an adjacent swap changes
 * none. An odd length difference requires exactly one changed bit.
 * The two-letter gap allowed by oqOffer changes zero or two bits. */
unsigned short OL_CALL oqParity(const unsigned char *wordP,
                                unsigned short length, unsigned short mask)
{
    unsigned short parity;

    parity = 0;
    while (length--) {
        parity ^= 1U << (olLower(*wordP++) & mask);
    }
    return parity;
}

/*
 * Decode a literal row or apply one authorized rule to its stem. The
 * quick search has a direct reference and only needs the records through
 * that row. Preserve an already validated leaf if it is the requested one.
 * Otherwise use the lexicon's block as exploratory scratch, never marking
 * it cached or updating the validated leaf cache. Normal spelling checks
 * therefore validate the final shortlisted words in the usual way.
 * readLeafP belongs to this one bucket, where no other reader uses block.
 */
unsigned short OL_CALL oqResolve(OpenQuick *q, OpenSpellContext *contextP,
                                 unsigned long leaf, unsigned short row,
                                 unsigned short ruleID, unsigned long *readLeafP)
{
    OLContext *lexP;
    unsigned char rule[OL_RULE_BYTES];
    unsigned short position;
    unsigned short length;
    unsigned short valueLength;
    unsigned short valueAt;

    lexP = &contextP->dictionary.lex;
    if (leaf >= lexP->indexCount) return 0;
    if (lexP->cachedBlock != leaf && *readLeafP != leaf) {
        lexP->cachedBlock = 0xffffffffUL;
        if (!olReadRange(lexP, lexP->dataOffset + leaf * OL_BLOCK_SIZE,
                         OL_BLOCK_SIZE, lexP->block)) return 0;
        lexP->used = olWord(lexP->block);
        lexP->recordCount = olWord(lexP->block + 2);
        if (lexP->used < 9 || lexP->used > OL_BLOCK_SIZE ||
            !lexP->recordCount || lexP->recordCount > 204) return 0;
        *readLeafP = leaf;
    }
    if (row >= lexP->recordCount) return 0;
    position = 4;
    length = 0;
    do {
        if (!olRecord(lexP, &position, &length, &valueLength, &valueAt)) return 0;
    } while (row--);
    if (valueLength != OL_ENTRY_BASE_BYTES + lexP->features ||
        (lexP->block[valueAt] & OL_FORBIDDEN)) return 0;
    if (ruleID == OL_RULE_LIMIT) {
        if (!(lexP->block[valueAt] & OL_STANDALONE)) return 0;
        olSuggestCopy(q->word, lexP->key, length);
        return length;
    }
    if (olMorphAllowed(lexP, &contextP->morphology,
                       olWord(lexP->block + valueAt + 1), ruleID) != 1 ||
        !olMorphRule(lexP, &contextP->morphology, ruleID, rule)) return 0;
    return olMorphTransform(lexP->key, length, rule, 0, q->word);
}

/*
 * Walk ordered OQX3 records within a validated bucket. Page deltas use
 * zigzag coding from the previous record, including filtered records.
 * A malformed reference aborts this quick search. Expiry stops loading
 * pages and leaves already decoded candidates available to the caller.
 */
int OL_CALL oqReferenceBucket(OpenQuick *q, OpenSpellContext *contextP,
                               const unsigned char *typedP,
                               unsigned short length, unsigned short band,
                               unsigned short reverse, unsigned short hash,
                               unsigned short mask, unsigned short limit,
                               int wide, unsigned short order)
{
    OLContext *lexP;
    unsigned long leaf;
    unsigned long readLeaf;
    unsigned long delta;
    unsigned long encoded;
    unsigned short parity;
    unsigned short recordParity;
    unsigned short different;
    unsigned short remaining;
    unsigned short distance;
    unsigned short parityMask;
    unsigned short at;
    unsigned short flags;
    unsigned short weight;
    unsigned short row;
    unsigned short rule;
    unsigned short n;
    unsigned short found;

    lexP = &contextP->dictionary.lex;
    parityMask = wide ? 15 : 7;
    parity = oqParity(typedP, length, parityMask);
    leaf = 0;
    readLeaf = 0xffffffffUL;
    at = 0;
    while (at < limit) {
        if (limit - at < 4 + wide) return 0;
        flags = q->page[at++];
        weight = q->page[at++];
        recordParity = q->page[at++];
        if (wide) recordParity |= (unsigned short)q->page[at++] << 8;
        row = q->page[at++];
        if (!oqUnsigned(q->page, limit, &at, &encoded)) return 0;
        delta = encoded >> 1;
        if (encoded & 1) {
            if (++delta > leaf) return 0;
            leaf -= delta;
        } else {
            if (delta >= lexP->indexCount - leaf) return 0;
            leaf += delta;
        }
        rule = OL_RULE_LIMIT;
        if (flags & 128) {
            if (!oqUnsigned(q->page, limit, &at, &encoded) ||
                encoded >= lexP->ruleCount) return 0;
            rule = (unsigned short)encoded;
        }
        n = (flags & 63) + 1;
        if (n < 2 || row >= 204) return 0;
        if (((flags >> 6) & 1) != reverse || n / 3 != band ||
            n > length + 2 || length > n + 2) continue;
        if ((n == length + 2 || length == n + 2) && length < 6) continue;
        different = parity ^ recordParity;
        remaining = different & (different - 1);
        if ((n ^ length) & 1) {
            if (!different || remaining) continue;
        } else if (different && (!remaining || (remaining & (remaining - 1)))) {
            continue;
        }
        /* Distance cannot be smaller than the length difference. With
         * the same length, a differing signature requires an edit. The
         * ranking never subtracts an initial-case penalty. */
        distance = n > length ? n - length : length - n;
        if (!distance && different) distance = 1;
        if (q->count == OQ_BEST &&
            (distance * 512 + 255 - weight) * OQ_ORDER_BASE + order >=
            q->ranks[OQ_BEST - 1]) continue;
        if (OL_TIME_UP(lexP)) return 1;
        found = oqResolve(q, contextP, leaf, row, rule, &readLeaf);
        if (!found) return lexP->clockState == OL_CLOCK_EXPIRED;
        if (found != n || oqParity(q->word, n, parityMask) != recordParity ||
            (oqHash(q->word, n, band, reverse, 2) & mask) != hash) return 0;
        oqOffer(q, typedP, length, n, weight, order);
    }
    return 1;
}
