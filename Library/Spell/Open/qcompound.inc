/*
 * SPDX-License-Identifier: Apache-2.0
 * Use an unchanged, authorized component to query the optional spelling
 * index for the other half. Commit only a complete, dictionary-verified
 * replacement. All scratch strings live in the already locked quick index.
 */
/*
 * The dictionary supplies the minimum part length, allowed positions, and
 * linking classes. Try the longest unchanged part first and spend index
 * probes on its opposite fragment. Results from this path replace an empty
 * whole-word quick list with at most one full spelling.
 *
 * oqJoined splices partP onto the retained side of typedP in q->word. Keep
 * the original initial case of a lower-case right fragment when replacing
 * it. Skip unchanged or oversized forms. Return one and set usedP (including
 * the terminator) only for a complete, suggestible spelling. Zero rejects a
 * candidate and -1 reports a dictionary verification error.
 */
int OL_CALL oqJoined(OpenQuick *q, OpenSpellContext *contextP,
                     const unsigned char *typedP, unsigned short length,
                     unsigned short split, int leftAnchor,
                     const unsigned char *partP, unsigned short partLength,
                     unsigned short *usedP)
{
    unsigned short budget;
    unsigned short n;
    unsigned short i;
    unsigned char flag;
    int result;

    n = leftAnchor ? split + partLength : partLength + length - split;
    if (n > OL_KEY_MAX) {
        return 0;
    }
    if (leftAnchor) {
        for (i = 0; i < split; ++i) {
            q->word[i] = typedP[i];
        }
        olSuggestCopy(q->word + split, partP, partLength);
        if (typedP[split] == olLower(typedP[split])) {
            q->word[split] = olLower(q->word[split]);
        }
    } else {
        olSuggestCopy(q->word, partP, partLength);
        olSuggestCopy(q->word + partLength, typedP + split, length - split);
    }
    if (olCompare(q->word, n, typedP, length) == 0) {
        return 0;
    }
    budget = OL_VERIFY_PROBES;
    result = olMorphCheck(&contextP->dictionary.lex, &contextP->morphology,
                          q->word, n, &budget, &flag);
    if (result == 1 && !(flag & OL_NO_SUGGEST)) {
        olSuggestCopy(contextP->suggestionWords, q->word, n);
        *usedP = n + 1;
        return 1;
    }
    return result < 0 ? -1 : 0;
}

/*
 * Try a dictionary-authorized component at either end. A shared budget of 32
 * covers anchor and linking-letter lookups; at most two eligible anchors
 * complete their search. For each, try up to three QIX candidates, eligible
 * links on a retained suffix, and up to two candidates from the dictionary
 * part search. Full-form verification has a separate per-candidate probe
 * bound.
 *
 * Return one after writing the first verified whole word, zero on exhaustion
 * or an unavailable bucket, and -1 on a dictionary/search failure. q is
 * already locked by oqSuggest, which also handles the elapsed-time fallback.
 */
int OL_CALL oqCompound(OpenQuick *q, const OpenQuickIndex *indexP, OpenSpellContext *contextP,
                       const unsigned char *typedP, unsigned short length,
                       unsigned short *usedP)
{
    OLContext *lexP;
    const unsigned char *fragmentP;
    const unsigned char *anchorP;
    unsigned char data[OL_ENTRY_BYTES];
    unsigned char other[OL_ENTRY_BYTES];
    unsigned short tries;
    unsigned short minimum;
    unsigned short anchor;
    unsigned short split;
    unsigned short fragLength;
    unsigned short band;
    unsigned short i;
    unsigned short j;
    unsigned short budget;
    int result;
    int left;

    lexP = &contextP->dictionary.lex;
    minimum = lexP->compoundMin;
    if (!minimum || length < minimum * 2 + 1) {
        return 0;
    }
    budget = 32;
    tries = 0;
    for (anchor = length - minimum; anchor >= minimum && budget; --anchor) {
        for (left = 1; left >= 0 && budget; --left) {
            split = left ? anchor : length - anchor;
            anchorP = left ? typedP : typedP + split;
            fragmentP = left ? typedP + split : typedP;
            fragLength = length - anchor;
            result = olMorphLookup(lexP, anchorP, anchor, &budget, data);
            if (result < 0) {
                return -1;
            }
            if (!result || (data[0] & (OL_FORBIDDEN | OL_NO_SUGGEST)) ||
                (!data[left ? 3 : 4] && !(data[5] & (left ? OL_COMPOUND_BEGIN : OL_COMPOUND_END)))) {
                continue;
            }
            q->count = 0;
            for (band = (fragLength - 1) / 3; band <= (fragLength + 1) / 3; ++band) {
                if (!oqBucket(q, indexP, contextP, fragmentP, fragLength, band, 0, (fragLength - 1) / 3) ||
                    !oqBucket(q, indexP, contextP, fragmentP, fragLength, band, 1, (fragLength - 1) / 3)) {
                    return 0;
                }
            }
            for (i = 0; i < q->count && i < 3; ++i) {
                result = oqJoined(q, contextP, typedP, length, split, left,
                                  q->best[i], q->lengths[i], usedP);
                if (result) {
                    return result;
                }
            }
            /* A suffix can identify a word opening that lost a linking
             * letter. Check its exact dictionary permissions before joining. */
            if (!left && length < OL_KEY_MAX) {
                for (j = 0; j < fragLength; ++j) {
                    q->previous[j] = fragmentP[j];
                }
                q->previous[fragLength + 1] = 0;
                for (i = 0; i < 10 && budget; ++i) {
                    q->previous[fragLength] = olInsertionLetters[i];
                    result = olMorphLookup(lexP, q->previous, fragLength + 1, &budget, other);
                    if (result < 0) {
                        return -1;
                    }
                    if (result && olSuggestComplement(lexP, data, other, 0)) {
                        result = oqJoined(q, contextP, typedP, length, split, 0,
                                          q->previous, fragLength + 1, usedP);
                        if (result) {
                            return result;
                        }
                    }
                }
            }
            /* The fast index contains only frequent surface words. A
             * dictionary may license other stems exclusively inside compounds.
             * Check adjacent leaves for these before leaving a verified join. */
            contextP->morphology.suggestCount = 0;
            if (!olSuggestPart(lexP, &contextP->suggestions, &contextP->morphology,
                               typedP, length, left ? split : 0, left ? length : split,
                               data, left, ICCORMAX, 1)) {
                return -1;
            }
            for (i = 0; i < contextP->morphology.suggestCount && i < 2; ++i) {
                unsigned short checkBudget = OL_VERIFY_PROBES;
                unsigned short n = contextP->morphology.suggestLengths[i];
                unsigned char flag;
                const unsigned char *wordP = contextP->morphology.suggestStems[i];
                result = olMorphCheck(lexP, &contextP->morphology, wordP, n,
                                      &checkBudget, &flag);
                if (result < 0) {
                    return -1;
                }
                if (result && !(flag & OL_NO_SUGGEST)) {
                    olSuggestCopy(contextP->suggestionWords, wordP, n);
                    *usedP = n + 1;
                    return 1;
                }
            }
            if (++tries == 2) {
                return 0;
            }
        }
    }
    return 0;
}
