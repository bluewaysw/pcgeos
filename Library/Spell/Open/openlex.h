/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * OpenSpellGEOS lexical reader for PC/GEOS Ensemble and host verification.
 * The caller owns the context and performs all I/O. No heap allocation, libc
 * dependency, machine-endian structures, or 386 instructions are required.
 * See TechDocs/Markdown/OpenSpellGEOSFormat.md for the version 1 disk format.
 */
/*
 * olOpen and olFind operate on the logical lexicon seen by OLRead. OLX1
 * supplies exact records for all three file kinds. OLX2 spelling
 * dictionaries extend each key with permission metadata and add rule tables
 * after the leaves. A packed container supplies logical bytes through the
 * same callback.
 *
 * Use olMorphCheck to recognize an OLX2 surface word and olSuggestMorph to
 * propose repairs. olFind alone also returns entries intended only as stems
 * or compound fragments.
 */
#ifndef OPENLEX_H
#define OPENLEX_H

#ifdef __WATCOMC__
#define OL_CALL _pascal
#else
#define OL_CALL
#endif

#define OL_DICTIONARY 1
#define OL_THESAURUS 2
#define OL_HYPHENATION 3
#define OL_KEY_MAX 64
#define OL_VALUE_MAX 4096
#define OL_BLOCK_SIZE 1024
#define OL_INDEX_SIZE 65
#define OL_INDEX_KEY 27
#define OL_INDEX_BANKS 32
#define OL_INDEX_WAYS 4
#define OL_TOP_COUNT 127
#define OL_TOP_KEY_BYTES 2
#define OL_INLINE_MAX 96
/*
 * The low two bits select the case policy for a stored spelling. STANDALONE
 * admits the key as a whole word. FORBIDDEN blocks that spelling before
 * affix and compound checks. NO_SUGGEST suppresses a spelling in correction
 * lists while allowing it to participate in recognition.
 */
#define OL_FOLD_CASE 1
#define OL_EXACT_CASE 2
#define OL_STANDALONE 4
#define OL_FORBIDDEN 8
#define OL_NO_SUGGEST 16
/* Additional olMorphCheck result flags, never stored in lexical records. */
#define OL_MORPH_PAIR 32
#define OL_MORPH_MULTI 64
#define OL_MORPH_JOINS (OL_MORPH_PAIR | OL_MORPH_MULTI)
/*
 * OLX2 stores flags at byte 0, a little-endian rule-set number at bytes
 * 1-2, and reviewed left/right compound class masks at bytes 3-4. The
 * extended layout adds compound position bits at byte 5 and an anchor
 * offset to each rule. The feature byte selects the record widths for the
 * entire file.
 */
#define OLX2_EXTENDED 1
#define OL_ENTRY_BASE_BYTES 5
#define OL_ENTRY_BYTES 6
#define OL_COMPOUND_BEGIN 1
#define OL_COMPOUND_MIDDLE 2
#define OL_COMPOUND_END 4
#define OL_VERIFY_PROBES 48
#define OL_MORPH_PAGE 128
#define OL_MORPH_BANKS 4
#define OL_RULE_BASE_BYTES 24
#define OL_RULE_BYTES 25
#define OL_RULE_OFFSET_LIMIT 32
#define OL_RULE_HEADER 1030
#define OL_RULE_LIMIT 4096
#define OL_BUCKET_LIMIT 64
#define OL_SET_RULE_LIMIT 128
#define OL_MORPH_SUGGEST_STEMS 4
#define OL_SUGGEST_MAX 8
/*
 * These are cooperative search budgets in clock ticks. The adapter sets the
 * start tick and activates the clock. Search code checks elapsed time at
 * reads and periodically inside leaf scans. It can return suggestions
 * collected before expiry. A single outstanding read may finish after the
 * budget.
 */
#ifndef OL_SUGGEST_COLD_TICKS
#define OL_SUGGEST_COLD_TICKS 42
#endif
#ifndef OL_SUGGEST_TIME_LIMIT
#define OL_SUGGEST_TIME_LIMIT 58   /* GEOS ticks at 60 Hz. */
#endif
#define OL_CLOCK_IDLE 0
#define OL_CLOCK_SEARCH 1
#define OL_CLOCK_EXPIRED 2
#define OL_PREFIX_STANDALONE 128
#define OL_PREFIX_DISABLED 255
/*
 * Probe ceilings apply to particular search passes. A morphology candidate
 * may need several exact lookups to establish a stem or compound
 * permission. Scratch counters are reused as collection moves between
 * passes.
 */
#define OL_SUGGEST_PROBES 48
#define OL_SUGGEST_EXACT_PROBES 96
#define OL_SUGGEST_MORPH_PROBES 48
#define OL_SUGGEST_PROBES_PER_FORM 8
#define OL_SUGGEST_RETRY_COUNT 2
#define OL_SUGGEST_RETRY_PROBES 48
#define OL_SUGGEST_COMPOUND_PROBES 64
#define OL_SUGGEST_COMPOUND_CHECKS 96
#define OL_SUGGEST_FRAGMENT_PROBES 16
#define OL_SUGGEST_CLOSE_SCORE 15
#define OL_SUGGEST_STRONG_SCORE 9

/* Read exactly count bytes at absolute offset; return one, or zero on error. */
typedef int (OL_CALL *OLRead)(void *userP, unsigned long offset,
                            unsigned short count, unsigned char *bufferP);

/*
 * Pivot slots correspond to nodes of the implicit binary search tree. Two
 * cached bytes can decide which half to search. Equal prefixes require the
 * complete index key, so truncation preserves lookup order.
 */
/* A fixed binary-search node cache; never an index-sized allocation. */
typedef struct {
    unsigned char record[OL_TOP_KEY_BYTES];
} OLIndexNode;

/* Optional per-dictionary handle holds a few fully validated spelling leaves. */
#define OL_LEAF_SLOTS 7
typedef struct {
    unsigned long tag[OL_LEAF_SLOTS];
    unsigned char lastLength[OL_LEAF_SLOTS];
    unsigned char last[OL_LEAF_SLOTS][OL_KEY_MAX];
    unsigned char data[OL_LEAF_SLOTS][OL_BLOCK_SIZE];
    unsigned char next;
} OLLeafCache;

/*
 * Keep the backing dictionary and callback valid for the lifetime of the
 * context. The active block, decoded key and nearest-key scratch can change
 * on any lookup. A caller attaching the optional leaf cache supplies
 * initialized storage for this dictionary and keeps it addressable during
 * use.
 */
/* Allocate outside the stack. One context is used serially by one caller. */
typedef struct {
    OLLeafCache *leavesP;
    OLRead read;
    void *userP;
    unsigned long fileSize;
    unsigned long indexCount;
    unsigned long dataOffset;
    unsigned long blobOffset;
    unsigned long ruleOffset;
    unsigned long setOffset;
    unsigned long cachedBlock;
    unsigned long indexBlock[OL_INDEX_BANKS];
    unsigned char nextIndexBank[OL_INDEX_BANKS / OL_INDEX_WAYS];
    unsigned short used;
    unsigned short recordCount;
    unsigned short ruleCount;
    unsigned short edgeRuleCount;
    unsigned short setCount;
    unsigned char kind;
    unsigned char version;
    unsigned char features;
    unsigned char compoundMin;
    unsigned char breakChar;
    unsigned char valid;
    unsigned char clockState;
    unsigned char searchTicks;
    unsigned short searchStarted;
    unsigned char lastKeyLength;
    unsigned char block[OL_BLOCK_SIZE];
    unsigned char index[OL_INDEX_SIZE];
    unsigned char key[OL_KEY_MAX + 1];
    unsigned char previous[OL_KEY_MAX + 1];
    unsigned char indexKey[OL_INDEX_BANKS][OL_INDEX_KEY + 1];
    OLIndexNode top[OL_TOP_COUNT];
} OLContext;

/* Keep this bounded even if compiler alignment or pointer defaults change. */
typedef char OLContextSizeCheck[(sizeof(OLContext) <= 3328) ? 1 : -1];

/*
 * The same workspace serves checking and correction. The page and edge
 * filters can persist across words in one dictionary. The per-search stem
 * list also holds proposed compound repairs. lastPrefix passes a possible
 * component boundary from a failed check to the correction search.
 */
/* Zero-initialize these rule windows for each opened dictionary. */
typedef struct {
    unsigned long pageOffset[OL_MORPH_BANKS];
    unsigned char nextPage;
    unsigned char page[OL_MORPH_BANKS][OL_MORPH_PAGE];
    unsigned short filterEdge[3];
    unsigned char filterPosition[128];
    unsigned char filterLetter[128];
    unsigned char stem[OL_KEY_MAX + 1];
    unsigned char folded[OL_KEY_MAX + 1];
    unsigned char suggestStems[OL_MORPH_SUGGEST_STEMS][OL_KEY_MAX + 1];
    unsigned short suggestSets[OL_MORPH_SUGGEST_STEMS];
    unsigned char suggestLengths[OL_MORPH_SUGGEST_STEMS];
    unsigned char suggestScores[OL_MORPH_SUGGEST_STEMS];
    unsigned char suggestCount;
    unsigned char lastPrefix;
} OLMorphWorkspace;

typedef char OLMorphSizeCheck[(sizeof(OLMorphWorkspace) <= 1224) ? 1 : -1];

/*
 * Each retained word has its length, score and compound evidence at the
 * same index. Later passes reuse the three scratch strings for trial words,
 * retry slots and final output order. Keep the query and output buffers
 * independent of this workspace.
 */
/* Only the spelling adapter allocates this workspace; IH/ET do not need it. */
typedef struct {
    unsigned char words[OL_SUGGEST_MAX][OL_KEY_MAX + 1];
    unsigned char lengths[OL_SUGGEST_MAX];
    unsigned char scores[OL_SUGGEST_MAX];
    unsigned char compoundFlags[OL_SUGGEST_MAX];
    unsigned char count;
    unsigned char folded[OL_KEY_MAX + 1];
    unsigned char mutation[OL_KEY_MAX + 1];
    unsigned char probe[OL_KEY_MAX + 1];
    unsigned char retryLengths[OL_SUGGEST_RETRY_COUNT];
    unsigned char retryHints[OL_SUGGEST_RETRY_COUNT];
    unsigned short retryScores[OL_SUGGEST_RETRY_COUNT];
    unsigned short probes;
} OLSuggestWorkspace;

typedef char OLSuggestSizeCheck[(sizeof(OLSuggestWorkspace) <= 768) ? 1 : -1];

/* Initialize a context and validate the header. Return one or -1 on error. */
int OL_CALL olOpen(OLContext *contextP, OLRead read, void *userP,
                   unsigned char expectedKind);

/* Exact byte lookup: 1 found, 0 missing, -1 malformed/I/O, -2 buffer too small.
 * lengthP is set to the full value length on found and buffer-too-small.
 * keyP and valueP must not alias context storage. No terminator is appended. */
int OL_CALL olFind(OLContext *contextP, const unsigned char *keyP,
                   unsigned short keyLength, unsigned char *valueP,
                   unsigned short capacity, unsigned short *lengthP);

/*
 * Return 1 with case and suggestion flags for a recognized spelling, 0 for
 * a miss (including a spent budget), or -1 for an invalid key, format or
 * read failure. The remaining budget is returned through budgetP. Read
 * flagP only on success.
 */
/* Check OLX2 surface spelling. Budget counts every underlying word lookup. */
int OL_CALL olMorphCheck(OLContext *contextP, OLMorphWorkspace *workspaceP,
                        const unsigned char *keyP, unsigned short length,
                        unsigned short *budgetP, unsigned char *flagP);

/*
 * Start cursorP at zero and preserve it across calls for the same key and
 * set. Supply OL_KEY_MAX+1 writable bytes. Return 1 with a NUL-terminated
 * form and its byte length excluding NUL, 0 at the end, or -1 for a
 * malformed or unreadable rule or an inapplicable licensed transformation.
 */
/* Generate the next complete transformation licensed for a stored key. */
int OL_CALL olMorphNext(OLContext *contextP, OLMorphWorkspace *workspaceP,
                       unsigned short set, const unsigned char *keyP,
                       unsigned short length, unsigned short *cursorP,
                       unsigned char *outputP, unsigned short *lengthP);

/* Rank up to eight canonical dictionary words across typed/folded searches.
 * Scan up to eight nearby leaves, plus 48 exact lookup probes; distance one
 * outranks distance two; only the best available distance tier is returned.
 * The caller owns a separate, serially used workspace.
 * lengthP includes each output NUL. Return one or -1 on malformed data/I/O.
 * ATTENTION: bounded search is not exhaustive. The adapter applies display
 * case only after checking each candidate's dictionary case flag. */
int OL_CALL olSuggest(OLContext *contextP, const unsigned char *wordP,
                      unsigned short wordLength, unsigned char *outputP,
                      unsigned short capacity, unsigned short *lengthP,
                      OLSuggestWorkspace *workspaceP);

/*
 * Pass a morphology workspace for an OLX2 dictionary and a null pointer for
 * OLX1. On success, lengthP counts the bytes of complete NUL-terminated
 * suggestions that fit, including each terminator. Zero bytes is a valid
 * result. An expired search can return its partial list. Other collection
 * errors return -1 with length zero.
 *
 * OLX2 may include up to two alternatives from the next distance tier
 * behind one-edit results, or behind a case-only result when compoundMin is
 * enabled.
 */
int OL_CALL olSuggestMorph(OLContext *contextP, const unsigned char *wordP,
                           unsigned short wordLength, unsigned char *outputP,
                           unsigned short capacity, unsigned short *lengthP,
                           OLSuggestWorkspace *workspaceP,
                           OLMorphWorkspace *morphP);

/* Lowercase one SBCS GEOS character without locale or Unicode expansion. */
unsigned char OL_CALL olLower(unsigned char character);

/* Uppercase one SBCS GEOS character using the inverse one-byte case map. */
unsigned char OL_CALL olUpper(unsigned char character);

#endif
