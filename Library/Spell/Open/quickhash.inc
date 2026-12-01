/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Disk bucket selection shared by word-end probes. The QIX writer and reader
 * must agree on folded byte values, direction, length band, hash width and
 * version. Changing any of these can hide valid nominations in a different
 * bucket.
 */
/* Length bands share neighboring word sizes. In OQX2 the ends of long
 * words are short enough to leave a two-letter gap in the middle. */
/*
 * Mix at most eight folded GEOS bytes from the chosen end and return an
 * unmasked 16-bit hash. band identifies a group of three lengths. The caller
 * masks the result by its power-of-two bucket count and verifies collisions
 * against decoded records.
 */
unsigned short OL_CALL oqHash(const unsigned char *wordP, unsigned short length,
                              unsigned short band, unsigned short reverse,
                              unsigned short version)
{
    unsigned short i;
    unsigned short hash;
    unsigned short endLength;

    endLength = 1 + (3 * band) / 2;
    if (version == 2 && band >= 3) {
        endLength = (3 * band - 2) / 2;
    }
    if (endLength > 8) endLength = 8;
    if (endLength > length) endLength = length;
    hash = (unsigned short)(band * 317 + reverse * 2003 + 97);
    for (i = 0; i < endLength; ++i) {
        hash = (unsigned short)(hash * 33 + olLower(wordP[reverse ? length - 1 - i : i]));
    }
    return (unsigned short)(hash ^ (hash >> 7));
}
