/*
 * SPDX-License-Identifier: Apache-2.0
 * OLX2 experimental morphology. The compiler validates language conditions
 * and grants each complete edge replacement to individual entries.
 */

/*
 * Rules and permission sets belong to the current OLX2 dictionary. Reverse
 * checking uses an input edge to find rules, reconstructs the putative
 * stored key, then looks up that key's permission set. Forward enumeration
 * begins with a particular key and its set. Both directions use the same
 * byte transformation.
 *
 * Budgets count dictionary probes, including fragment lookups. Rule and set
 * reads use separate fixed-size cache windows. Each fresh dictionary needs
 * a freshly initialized workspace so page tags and edge filters refer to
 * the same data as the lexicon context.
 */
/* Four rule windows align to the packed blob. Alternating rule and permission
 * reads can reuse their bytes without fetching across compressed pages. */
/*
 * Offsets are absolute in the logical lexicon. Reads may span windows,
 * including a short last page. A refill invalidates its old tag before
 * calling the reader. On an invalid range or failed read, return 0.
 * The caller must discard any partly copied bytes.
 */
int OL_CALL olMorphRead(OLContext *contextP, OLMorphWorkspace *workP,
                        unsigned long offset, unsigned short count,
                        unsigned char *outputP)
{
    unsigned long page;
    unsigned long available;
    unsigned short bank;
    unsigned short local;
    unsigned short amount;
    unsigned short index;

    if (offset < contextP->blobOffset || offset > contextP->fileSize ||
        count > contextP->fileSize - offset) {
        return 0;
    }
    while (count) {
        page = offset - (offset - contextP->blobOffset) % OL_MORPH_PAGE;
        for (bank = 0; bank < OL_MORPH_BANKS; ++bank) {
            if (workP->pageOffset[bank] == page) {
                break;
            }
        }
        if (bank == OL_MORPH_BANKS) {
            bank = workP->nextPage;
            workP->nextPage = (bank + 1) % OL_MORPH_BANKS;
            workP->pageOffset[bank] = 0;
            available = contextP->fileSize - page;
            amount = available < OL_MORPH_PAGE ?
                     (unsigned short)available : OL_MORPH_PAGE;
            if (!olReadRange(contextP, page, amount, workP->page[bank])) {
                return 0;
            }
            workP->pageOffset[bank] = page;
        }
        local = (unsigned short)(offset - page);
        amount = OL_MORPH_PAGE - local;
        if (amount > count) {
            amount = count;
        }
        for (index = 0; index < amount; ++index) {
            *outputP++ = workP->page[bank][local + index];
        }
        count -= amount;
        offset += amount;
    }
    return 1;
}

/* Return the bounded interval containing a set's sorted rule IDs. */
/*
 * The table holds offsets relative to setOffset and ends with a sentinel
 * offset. Subtract adjacent offsets to get an even byte length. Return 1
 * with the absolute start and number of 16-bit IDs, or 0 if bounds,
 * cardinality or I/O checks fail.
 */
int OL_CALL olMorphSet(OLContext *contextP, OLMorphWorkspace *workP,
                       unsigned short set, unsigned long *offsetP,
                       unsigned short *countP)
{
    unsigned char data[8];
    unsigned long first;
    unsigned long end;

    if (set >= contextP->setCount ||
        !olMorphRead(contextP, workP, contextP->setOffset + 2 + 4UL * set,
                     sizeof(data), data)) {
        return 0;
    }
    first = olLong(data);
    end = olLong(data + 4);
    if (first < 2 + 4 * ((unsigned long)contextP->setCount + 1) ||
        end > contextP->fileSize - contextP->setOffset || end < first ||
        ((end - first) & 1) || end - first > 2 * OL_SET_RULE_LIMIT) {
        return 0;
    }
    *offsetP = contextP->setOffset + first;
    *countP = (unsigned short)((end - first) / 2);
    return 1;
}

/*
 * Read one little-endian rule ID at an absolute offset within a set.
 * Callers first validate the set interval. Return 1 only if the read
 * succeeds and the ID indexes this dictionary's rule table.
 */
int OL_CALL olMorphID(OLContext *contextP, OLMorphWorkspace *workP,
                      unsigned long offset, unsigned short *idP)
{
    unsigned char data[2];

    if (!olMorphRead(contextP, workP, offset, 2, data)) {
        return 0;
    }
    *idP = olWord(data);
    return *idP < contextP->ruleCount;
}

/*
 * Binary-search the stored key's sorted list of rule IDs. Return 1 when the
 * set grants this rule, 0 for set zero or an absent ID, and -1 for
 * unreadable or invalid set data. A matching affix alone grants no
 * permission.
 */
int OL_CALL olMorphAllowed(OLContext *contextP, OLMorphWorkspace *workP,
                           unsigned short set, unsigned short rule)
{
    unsigned long offset;
    unsigned short low;
    unsigned short high;
    unsigned short middle;
    unsigned short id;

    if (!set) {
        return 0;
    }
    if (!olMorphSet(contextP, workP, set, &offset, &high)) {
        return -1;
    }
    low = 0;
    while (low < high) {
        middle = low + (high - low) / 2;
        if (!olMorphID(contextP, workP, offset + 2UL * middle, &id)) {
            return -1;
        }
        if (id == rule) {
            return 1;
        }
        if (id < rule) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return 0;
}

/* A record is four lengths followed by four fixed-width GEOS byte fields. */
/*
 * The four fields hold the removed prefix, added prefix, removed suffix and
 * added suffix. Fixed slots have zero padding. The extended record adds the
 * prefix anchor offset after these slots. In the base layout this reader
 * synthesizes a zero anchor. Supply OL_RULE_BYTES of output storage.
 */
int OL_CALL olMorphRule(OLContext *contextP, OLMorphWorkspace *workP,
                        unsigned short id, unsigned char *ruleP)
{
    unsigned short index;
    unsigned short field;
    unsigned short size;
    unsigned short offset;
    unsigned short bytes;

    bytes = OL_RULE_BASE_BYTES + contextP->features;
    ruleP[OL_RULE_BASE_BYTES] = 0;
    if (id >= contextP->ruleCount ||
        !olMorphRead(contextP, workP, contextP->ruleOffset + OL_RULE_HEADER +
                     (unsigned long)id * bytes, bytes, ruleP) ||
        (!ruleP[1] && !ruleP[3]) ||
        ruleP[OL_RULE_BASE_BYTES] > OL_RULE_OFFSET_LIMIT ||
        (ruleP[OL_RULE_BASE_BYTES] && !ruleP[0] && !ruleP[1])) {
        return 0;
    }
    offset = 4;
    for (field = 0; field < 4; ++field) {
        size = (field & 1) ? 6 : 4;
        if (ruleP[field] > size ||
            (ruleP[field] && !olKeyValid(ruleP + offset, ruleP[field]))) {
            return 0;
        }
        for (index = ruleP[field]; index < size; ++index) {
            if (ruleP[offset + index]) {
                return 0;
            }
        }
        offset += size;
    }
    return 1;
}

/* Match both edges, preserve the entire middle, and replace both edges.
 * This routine also runs backward when checking an apparent inflection. */
/*
 * Use reverse=0 for stem to surface and 1 for surface to stem. Preserve the
 * bytes before the anchor and between the two matched edges. Supply
 * distinct input and OL_KEY_MAX+1 output storage. A positive return is the
 * output byte length, with NUL appended. Zero means no usable nonempty
 * result.
 */
unsigned short OL_CALL olMorphTransform(const unsigned char *wordP,
                            unsigned short length, const unsigned char *ruleP,
                            int reverse, unsigned char *outputP)
{
    unsigned short prefix;
    unsigned short suffix;
    unsigned short addPrefix;
    unsigned short addSuffix;
    unsigned short middle;
    unsigned short index;
    unsigned short result;
    unsigned short anchor;
    const unsigned char *addPrefixP;
    const unsigned char *addSuffixP;

    prefix = ruleP[reverse];
    suffix = ruleP[2 + reverse];
    addPrefix = ruleP[1 - reverse];
    addSuffix = ruleP[3 - reverse];
    addPrefixP = ruleP + (reverse ? 4 : 8);
    addSuffixP = ruleP + (reverse ? 14 : 18);
    anchor = ruleP[OL_RULE_BASE_BYTES];
    if (anchor + prefix + suffix > length ||
        olCompare(wordP + anchor, prefix, ruleP + (reverse ? 8 : 4), prefix) ||
        olCompare(wordP + length - suffix, suffix,
                  ruleP + (reverse ? 18 : 14), suffix)) {
        return 0;
    }
    middle = length - anchor - prefix - suffix;
    if (anchor + middle + addPrefix + addSuffix > OL_KEY_MAX) {
        return 0;
    }
    result = 0;
    for (index = 0; index < anchor; ++index) {
        outputP[result++] = wordP[index];
    }
    for (index = 0; index < addPrefix; ++index) {
        outputP[result++] = addPrefixP[index];
    }
    for (index = 0; index < middle; ++index) {
        outputP[result++] = wordP[anchor + prefix + index];
    }
    for (index = 0; index < addSuffix; ++index) {
        outputP[result++] = addSuffixP[index];
    }
    outputP[result] = 0;
    return result;
}

/*
 * Enumerate set members in stored order using a zero-based caller cursor.
 * On reading a valid rule, advance the cursor and apply it to the indexed
 * key. Exhaustion returns 0. A bad rule or a failed application returns -1
 * because the compiler licensed this specific key.
 */
int OL_CALL olMorphNext(OLContext *contextP, OLMorphWorkspace *workspaceP,
                       unsigned short set, const unsigned char *keyP,
                       unsigned short length, unsigned short *cursorP,
                       unsigned char *outputP, unsigned short *lengthP)
{
    unsigned long offset;
    unsigned short count;
    unsigned short id;
    unsigned char rule[OL_RULE_BYTES];

    if (!set) {
        return 0;
    }
    if (contextP->version != 2 ||
        !olMorphSet(contextP, workspaceP, set, &offset, &count)) {
        return -1;
    }
    if (*cursorP >= count) {
        return 0;
    }
    if (!olMorphID(contextP, workspaceP, offset + 2UL * *cursorP, &id) ||
        !olMorphRule(contextP, workspaceP, id, rule)) {
        return -1;
    }
    ++*cursorP;
    *lengthP = olMorphTransform(keyP, length, rule, 0, outputP);
    /* An authorized transformation must be applicable to its indexed key. */
    return *lengthP ? 1 : -1;
}

/*
 * Spend one remaining dictionary probe on an exact key and return olFind's
 * result. Zero budget is treated as a miss. The caller supplies
 * OL_ENTRY_BYTES of storage. Clear the extension byte so base-format
 * entries can share the compound-role code, and reject a hit with an
 * unexpected value length.
 */
int OL_CALL olMorphLookup(OLContext *contextP, const unsigned char *wordP,
                          unsigned short length, unsigned short *budgetP,
                          unsigned char *metadataP)
{
    unsigned short size;
    int result;

    if (!*budgetP) {
        return 0;
    }
    --*budgetP;
    metadataP[5] = 0;
    result = olFind(contextP, wordP, length, metadataP, OL_ENTRY_BYTES, &size);
    return result == 1 && size != OL_ENTRY_BASE_BYTES + contextP->features ?
           -1 : result;
}

/* Match only rules selected by one input edge. Each successful derivation
 * requires a complete reverse match and a license from the exact stem. */
/*
 * The three candidate ranges use the final surface byte, the initial
 * surface byte, and anchored interior prefix rules. A cached byte test
 * skips rules that cannot match. An accepted stem must also satisfy the
 * case policy when checking a folded input. Return 1 with inherited flags,
 * 0 when search ends without a licensed stem, or -1 on a data or read
 * error.
 */
int OL_CALL olMorphAffixes(OLContext *contextP, OLMorphWorkspace *workP,
                           const unsigned char *wordP, unsigned short length,
                           int folded, unsigned short *budgetP,
                           unsigned char *flagP)
{
    unsigned char rule[OL_RULE_BYTES];
    unsigned char data[OL_ENTRY_BYTES];
    unsigned short group;
    unsigned short edge;
    unsigned short first;
    unsigned short end;
    unsigned short id;
    unsigned short size;
    unsigned short allowed;
    unsigned short slot;
    unsigned short slots;
    unsigned short position;
    unsigned char *positionsP;
    unsigned char *lettersP;
    int result;

    edge = 0;
    for (group = 0; group < 3 && *budgetP; ++group) {
        if (group == 2) {
            first = contextP->edgeRuleCount;
            end = contextP->ruleCount;
        } else {
            edge = wordP[group ? 0 : length - 1];
            if (!olMorphRead(contextP, workP, contextP->ruleOffset + 2 +
                             (group ? 514 : 0) + 2 * edge, 4, data)) {
                return -1;
            }
            first = olWord(data);
            end = olWord(data + 2);
        }
        if (end > contextP->ruleCount || end < first ||
            end - first > OL_BUCKET_LIMIT ||
            (group < 2 && end > contextP->edgeRuleCount)) {
            return -1;
        }
        slots = group ? 32 : 64;
        positionsP = workP->filterPosition + (group ? 32 + 32 * group : 0);
        lettersP = workP->filterLetter + (positionsP - workP->filterPosition);
        if (workP->filterEdge[group] != (group == 2 ? 1 : edge + 1)) {
            for (slot = 0; slot < slots; ++slot) {
                positionsP[slot] = 0;
            }
            workP->filterEdge[group] = group == 2 ? 1 : edge + 1;
        }
        for (id = first; id < end && *budgetP; ++id) {
            slot = id - first;
            if (slot < slots && (position = positionsP[slot]) != 0) {
                if (position & 128) {
                    position &= 127;
                    if (position > length || wordP[length - position] != lettersP[slot]) {
                        continue;
                    }
                } else if (position > length || wordP[position - 1] != lettersP[slot]) {
                    continue;
                }
            }
            if (!olMorphRule(contextP, workP, id, rule) ||
                (group == 0 && (!rule[3] || rule[17 + rule[3]] != edge)) ||
                (group == 1 && (rule[3] || rule[8] != edge ||
                                 rule[OL_RULE_BASE_BYTES])) ||
                (group == 2 && (rule[3] || !rule[OL_RULE_BASE_BYTES]))) {
                return -1;
            }
            if (slot < slots && !positionsP[slot]) {
                if (rule[1]) {
                    positionsP[slot] = (unsigned char)(1 + rule[OL_RULE_BASE_BYTES]);
                    lettersP[slot] = rule[8];
                } else if (rule[3] > 1) {
                    positionsP[slot] = (unsigned char)(128 + rule[3]);
                    lettersP[slot] = rule[18];
                }
            }
            size = olMorphTransform(wordP, length, rule, 1, workP->stem);
            if (!size) {
                continue;
            }
            result = olMorphLookup(contextP, workP->stem, size, budgetP, data);
            if (result < 0) {
                return -1;
            }
            if (result == 1 && !(data[0] & OL_FORBIDDEN) &&
                (!folded || (data[0] & OL_FOLD_CASE))) {
                allowed = olWord(data + 1);
                result = olMorphAllowed(contextP, workP, allowed, id);
                if (result) {
                    *flagP = data[0] & (3 | OL_NO_SUGGEST);
                    return result;
                }
            }
        }
    }
    return 0;
}

/* Whole fragments encode their own spelling and any linking letters. The
 * legacy reviewed pairs use matching class bits. Extended dictionaries may
 * also give fragments beginning, middle and end permissions. */
/*
 * Try split points down to the configured minimum component length (three
 * for class-only pairing). Read exact fragment records from left to right.
 * A hit returns the result kind and propagates NO_SUGGEST from any
 * constituent. A failed search can leave lastPrefix as a hint for a later
 * repair.
 */
int OL_CALL olMorphCompound(OLContext *contextP, OLMorphWorkspace *workspaceP,
                             const unsigned char *wordP,
                             unsigned short length, unsigned short *budgetP,
                             unsigned char *flagP)
{
    unsigned char left[OL_ENTRY_BYTES];
    unsigned char right[OL_ENTRY_BYTES];
    unsigned char middle[OL_ENTRY_BYTES];
    unsigned short minimum;
    unsigned short index;
    unsigned short end;
    int result;

    minimum = contextP->compoundMin ? contextP->compoundMin : 3;
    for (index = minimum; index + minimum <= length && *budgetP; ++index) {
        result = olMorphLookup(contextP, wordP, index, budgetP, left);
        if (result < 0) {
            return -1;
        }
        if (!result) {
            continue;
        }
        if (!left[3] && (!contextP->compoundMin || !(left[5] & OL_COMPOUND_BEGIN))) {
            /* A standalone opening can need a linking letter before a valid
             * ending. Retain the longest such opening as a search hint. */
            if (workspaceP->lastPrefix != OL_PREFIX_DISABLED &&
                (left[0] & (OL_STANDALONE | OL_FORBIDDEN | OL_NO_SUGGEST)) == OL_STANDALONE) {
                workspaceP->lastPrefix = (unsigned char)(OL_PREFIX_STANDALONE + index);
            }
            continue;
        }
        if (workspaceP->lastPrefix != OL_PREFIX_DISABLED &&
            !(left[0] & (OL_NO_SUGGEST | OL_FORBIDDEN))) {
            workspaceP->lastPrefix = (unsigned char)index;
        }
        result = olMorphLookup(contextP, wordP + index, length - index,
                               budgetP, right);
        if (result < 0) {
            return -1;
        }
        if (result && ((left[3] & right[4]) || (contextP->compoundMin &&
                       (left[5] & OL_COMPOUND_BEGIN) &&
                       (right[5] & OL_COMPOUND_END)))) {
            *flagP = OL_EXACT_CASE | OL_MORPH_PAIR |
                     ((left[0] | right[0]) & OL_NO_SUGGEST);
            return 1;
        }
        /* ATTENTION: At most three components are searched. Each middle or
         * end probe shares the same operation budget as ordinary affixes. */
        if (contextP->compoundMin && (left[5] & OL_COMPOUND_BEGIN)) {
            for (end = index + minimum; end + minimum <= length && *budgetP; ++end) {
                result = olMorphLookup(contextP, wordP + index, end - index,
                                       budgetP, middle);
                if (result < 0) {
                    return -1;
                }
                if (!result || !(middle[5] & OL_COMPOUND_MIDDLE)) {
                    continue;
                }
                result = olMorphLookup(contextP, wordP + end, length - end,
                                       budgetP, right);
                if (result < 0) {
                    return -1;
                }
                if (result && (right[5] & OL_COMPOUND_END)) {
                    *flagP = OL_EXACT_CASE | OL_MORPH_MULTI |
                        ((left[0] | middle[0] | right[0]) & OL_NO_SUGGEST);
                    return 1;
                }
            }
        }
    }
    return 0;
}

#define OL_MORPH_DENIED 2

/*
 * Check the typed key before its permitted lowercase form, then licensed
 * affixes and finally compounds. Fold only title-case or all-uppercase
 * input. An exact prohibition returns the internal DENIED status so the
 * public checker can reject the whole input without retrying it as
 * separated words.
 */
int OL_CALL olMorphCheckWord(OLContext *contextP, OLMorphWorkspace *workspaceP,
                            const unsigned char *keyP, unsigned short length,
                            unsigned short *budgetP, unsigned char *flagP)
{
    unsigned char value[OL_ENTRY_BYTES];
    unsigned char letter;
    unsigned short index;
    int upper;
    int title;
    int different;
    int result;

    result = olMorphLookup(contextP, keyP, length, budgetP, value);
    if (result < 0) {
        return -1;
    }
    if (result == 1 && (value[0] & (OL_STANDALONE | OL_FORBIDDEN))) {
        *flagP = value[0] & (3 | OL_NO_SUGGEST);
        return value[0] & OL_STANDALONE ? 1 : OL_MORPH_DENIED;
    }
    different = 0;
    upper = 1;
    title = 1;
    for (index = 0; index < length; ++index) {
        letter = olLower(keyP[index]);
        workspaceP->folded[index] = letter;
        if (letter != keyP[index]) {
            different = 1;
            if (index) {
                title = 0;
            }
        } else if (letter != olUpper(letter)) {
            upper = 0;
        }
    }
    different = different && (upper || title);
    if (different) {
        result = olMorphLookup(contextP, workspaceP->folded, length, budgetP, value);
        if (result < 0) {
            return -1;
        }
        if (result == 1 && (value[0] & OL_FOLD_CASE) &&
            (value[0] & (OL_STANDALONE | OL_FORBIDDEN))) {
            *flagP = value[0] & (3 | OL_NO_SUGGEST);
            return value[0] & OL_STANDALONE ? 1 : OL_MORPH_DENIED;
        }
    }
    if (contextP->ruleCount) {
        result = olMorphAffixes(contextP, workspaceP, keyP, length, 0, budgetP, flagP);
        if (!result && different) {
            result = olMorphAffixes(contextP, workspaceP, workspaceP->folded,
                                    length, 1, budgetP, flagP);
        }
        if (result) {
            return result;
        }
    }
    return olMorphCompound(contextP, workspaceP, keyP, length, budgetP, flagP);
}

/* Apply the selected dictionary's break character to separately valid
 * words. Exact prohibitions take precedence and no recursive break search
 * is needed. At most four fragments share the original lookup budget. */
/*
 * The caller supplies the remaining exact-lookup allowance and receives
 * unused probes. A recognized break-separated word takes exact case and
 * inherits NO_SUGGEST from its parts. Return 1 only for a recognized
 * spelling, 0 for a miss, and -1 for invalid input, malformed data or a
 * failed read.
 */
int OL_CALL olMorphCheck(OLContext *contextP, OLMorphWorkspace *workspaceP,
                        const unsigned char *keyP, unsigned short length,
                        unsigned short *budgetP, unsigned char *flagP)
{
    unsigned short start;
    unsigned short end;
    unsigned short parts;
    unsigned char partFlag;
    unsigned char flags;
    int result;

    if (contextP->version != 2 || !olKeyValid(keyP, length)) {
        return -1;
    }
    result = olMorphCheckWord(contextP, workspaceP, keyP, length, budgetP, flagP);
    if (result || !contextP->breakChar || !*budgetP) {
        return result == OL_MORPH_DENIED ? 0 : result;
    }
    for (end = 0; end < length; ++end) {
        if (keyP[end] == contextP->breakChar) {
            break;
        }
    }
    if (end == length) {
        return 0;
    }
    start = 0;
    parts = 0;
    flags = OL_EXACT_CASE;
    for (;;) {
        if (end == start || ++parts > 4 || !*budgetP) {
            return 0;
        }
        result = olMorphCheckWord(contextP, workspaceP, keyP + start,
                                  end - start, budgetP, &partFlag);
        if (result != 1) {
            return result < 0 ? result : 0;
        }
        flags |= partFlag & OL_NO_SUGGEST;
        if (end == length) {
            *flagP = flags | (parts == 2 ? OL_MORPH_PAIR : OL_MORPH_MULTI);
            return 1;
        }
        start = ++end;
        while (end < length && keyP[end] != contextP->breakChar) {
            ++end;
        }
    }
}
