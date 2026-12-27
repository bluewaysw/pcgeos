/* Resource-local bit reader. Only the two decoder modules include it: */
/* each gets its own near copy. */
#ifndef Z_INF_READ_H
#define Z_INF_READ_H

/* Get at least n bits into hold. It returns 0 if the input is empty. */
/* On success the requested bits are still in hold. Never pull more than */
/* needed. In particular a raw stream need not have an extra dummy byte. */
static int ziNeed(z_streamp z, ZInflate FAR *s, word n)
{
    while (s->bits < n) {
        if (!z->avail_in)
            return 0;
        s->hold |= (uLong)*z->next_in++ << s->bits;
        --z->avail_in;
        ++z->total_in;
        s->bits += 8;
    }
    return 1;
}

/* Remove n bits from hold */
#define ZI_DROP(s,n) do { (s)->hold >>= (n); (s)->bits -= (n); } while (0)

/* Read one code with a decoding table. It returns 0 if more input is */
/* necessary. A replicated root entry may already be decidable with fewer */
/* than root bits. Examine it before pulling input, and only consume a */
/* whole code. This also handles a subtable split across streaming calls. */
static int ziReadCode(z_streamp z, ZInflate FAR *s,
                      const ZInfCode FAR *table, Byte root,
                      ZInfCode FAR *result)
{
    word offset = 0;
    word drop = 0;
    word width = root;
    const ZInfCode FAR *entry;

    for (;;) {
        entry = table + offset +
                ((((word)s->hold) >> drop) & ZI_MASK(width));
        if (s->bits < drop + entry->bits) {
            if (!ziNeed(z, s, s->bits + 1))
                return 0;
            continue;
        }
        if (entry->op != 0 && entry->op < ZI_EXTRA) {
            drop += entry->bits;
            width = entry->op;
            offset = entry->value;
            continue;
        }
        *result = *entry;
        ZI_DROP(s, drop + entry->bits);
        return 1;
    }
}
#endif
