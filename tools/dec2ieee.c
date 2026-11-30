/*-------------------------------------------------------------------------------------------------
 * File:        dec2ieee.c
 *
 * Description: Converts a decimal literal into an IEEE-754 binary64 bit pattern WITHOUT floating
 *              point, because QCC has no floating point while translating itself. C89 with 16-bit
 *              limbs whose products always fit into 32 bits. The same converter is used in
 *              qcc.lextab (tc_floatlit).
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-16| 0.10| Initial version                                                          | afoe
 * 26-11-29| 0.20| File and function headers, comments in English                           | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
typedef struct {
    int n;                      /* number of used limbs, 0 = value zero */
    unsigned long d[260]; /* base 2^16, least significant limb first.
                             260 limbs = 4160 bits, enough for 10^325
                             including room for shifting. */
} Big;

/* Intermediate values at file level instead of on the stack: each of these
 * structures is a good kilobyte in size, and the stack of a target module
 * is small. The converter is therefore not reentrant -- a compiler does not
 * need that. (The converter was written before QCC supported 'static' on
 * local variables.) */
static Big d2iCur, d2iRound, d2iMant, d2iDen, d2iNum, d2iQuot, d2iRem;

/*-------------------------------------------------------------------------------------------------
 * Function:    bigZero
 * Description: Set a big number to zero.
 * Parameter:   Big* a                                big number
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void bigZero(Big* a) { a->n = 0; }

/*-------------------------------------------------------------------------------------------------
 * Function:    bigTrim
 * Description: Drop leading zero limbs so that n counts only used limbs.
 * Parameter:   Big* a                                big number
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void bigTrim(Big* a) {
    while (a->n > 0 && a->d[a->n - 1] == 0UL) a->n--;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bigIsZero
 * Description: Check whether a big number is zero.
 * Parameter:   const Big* a                          big number
 * Return:      int                                   1 if zero
 *-------------------------------------------------------------------------------------------------*/
static int bigIsZero(const Big* a) { return a->n == 0; }

/*-------------------------------------------------------------------------------------------------
 * Function:    bigSetSmall
 * Description: Set a big number to a small value.
 * Parameter:   Big* a                                big number
 *              unsigned long v                       value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void bigSetSmall(Big* a, unsigned long v) {
    bigZero(a);
    while (v != 0UL && a->n < 260) {
        a->d[a->n++] = v & 0xFFFFUL;
        v >>= 16;
    }
}

/* a = a * d2iRound + add,  d2iRound and add below 2^16 */
/*-------------------------------------------------------------------------------------------------
 * Function:    bigMulAddSmall
 * Description: Compute a = a * d2iRound + add with factors below 2^16.
 * Parameter:   Big* a                                big number
 *              unsigned long d2iRound                factor below 2^16
 *              unsigned long add                     summand below 2^16
 * Return:      int                                   0 on overflow, 1 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int bigMulAddSmall(Big* a, unsigned long d2iRound, unsigned long add) {
    unsigned long carry = add;
    int i;
    for (i = 0; i < a->n; i++) {
        unsigned long t = a->d[i] * d2iRound + carry;
        a->d[i] = t & 0xFFFFUL;
        carry = t >> 16;
    }
    while (carry != 0UL) {
        if (a->n >= 260) return 0;      /* overflow */
        a->d[a->n++] = carry & 0xFFFFUL;
        carry >>= 16;
    }
    return 1;
}

/* Anzahl signifikanter Bits */
/*-------------------------------------------------------------------------------------------------
 * Function:    bigBitLen
 * Description: Return the number of significant bits.
 * Parameter:   const Big* a                          big number
 * Return:      long                                  bit length, 0 for zero
 *-------------------------------------------------------------------------------------------------*/
static long bigBitLen(const Big* a) {
    unsigned long top;
    long bits;
    if (a->n == 0) return 0L;
    top = a->d[a->n - 1];
    bits = 0L;
    while (top != 0UL) { bits++; top >>= 1; }
    return (long)(a->n - 1) * 16L + bits;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bigGetBit
 * Description: Return one bit of a big number.
 * Parameter:   const Big* a                          big number
 *              long bit                              bit index
 * Return:      int                                   bit value
 *-------------------------------------------------------------------------------------------------*/
static int bigGetBit(const Big* a, long bit) {
    long limb = bit / 16L;
    if (bit < 0L || limb >= (long)a->n) return 0;
    return (int)((a->d[limb] >> (bit % 16L)) & 1UL);
}

/* Are there still set bits below bit `bit`? (sticky) */
/*-------------------------------------------------------------------------------------------------
 * Function:    bigAnyBitBelow
 * Description: Check whether any bit below the given position is set (sticky bit).
 * Parameter:   const Big* a                          big number
 *              long bit                              bit index
 * Return:      int                                   1 if a lower bit is set
 *-------------------------------------------------------------------------------------------------*/
static int bigAnyBitBelow(const Big* a, long bit) {
    long i;
    long limb = bit / 16L;
    int off = (int)(bit % 16L);
    for (i = 0L; i < limb && i < (long)a->n; i++)
        if (a->d[i] != 0UL) return 1;
    if (off > 0 && limb < (long)a->n) {
        unsigned long mask = (1UL << off) - 1UL;
        if ((a->d[limb] & mask) != 0UL) return 1;
    }
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bigShiftLeft
 * Description: Shift a big number left.
 * Parameter:   Big* a                                big number
 *              long bits                             shift count
 * Return:      int                                   0 on overflow, 1 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int bigShiftLeft(Big* a, long bits) {
    long limbShift = bits / 16L;
    int bitShift = (int)(bits % 16L);
    long i;
    if (bigIsZero(a) || bits <= 0L) return 1;
    if (a->n + limbShift + 1L > (long)260) return 0;
    if (limbShift > 0L) {
        for (i = (long)a->n - 1L; i >= 0L; i--) a->d[i + limbShift] = a->d[i];
        for (i = 0L; i < limbShift; i++) a->d[i] = 0UL;
        a->n += (int)limbShift;
    }
    if (bitShift > 0) {
        unsigned long carry = 0UL;
        for (i = limbShift; i < (long)a->n; i++) {
            unsigned long t = (a->d[i] << bitShift) | carry;
            a->d[i] = t & 0xFFFFUL;
            carry = t >> 16;
        }
        if (carry != 0UL) {
            if (a->n >= 260) return 0;
            a->d[a->n++] = carry;
        }
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bigShiftRight
 * Description: Shift a big number right.
 * Parameter:   Big* a                                big number
 *              long bits                             shift count
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void bigShiftRight(Big* a, long bits) {
    long limbShift = bits / 16L;
    int bitShift = (int)(bits % 16L);
    long i;
    if (bigIsZero(a) || bits <= 0L) return;
    if (limbShift >= (long)a->n) { bigZero(a); return; }
    if (limbShift > 0L) {
        for (i = 0L; i + limbShift < (long)a->n; i++) a->d[i] = a->d[i + limbShift];
        a->n -= (int)limbShift;
    }
    if (bitShift > 0) {
        for (i = 0L; i < (long)a->n; i++) {
            unsigned long lo = a->d[i] >> bitShift;
            unsigned long hi = (i + 1L < (long)a->n) ? a->d[i + 1L] : 0UL;
            a->d[i] = (lo | (hi << (16 - bitShift))) & 0xFFFFUL;
        }
    }
    bigTrim(a);
}

/* -1, 0, +1 */
/*-------------------------------------------------------------------------------------------------
 * Function:    bigCmp
 * Description: Compare two big numbers.
 * Parameter:   const Big* a                          first number
 *              const Big* b                          second number
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
static int bigCmp(const Big* a, const Big* b) {
    int i;
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    for (i = a->n - 1; i >= 0; i--)
        if (a->d[i] != b->d[i]) return a->d[i] < b->d[i] ? -1 : 1;
    return 0;
}

/* a -= b, requires a >= b */
/*-------------------------------------------------------------------------------------------------
 * Function:    bigSub
 * Description: Compute a -= b; requires a >= b.
 * Parameter:   Big* a                                minuend, receives the difference
 *              const Big* b                          subtrahend
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void bigSub(Big* a, const Big* b) {
    long borrow = 0L;
    int i;
    for (i = 0; i < a->n; i++) {
        long t = (long)a->d[i] - borrow - (i < b->n ? (long)b->d[i] : 0L);
        if (t < 0L) { t += 65536L; borrow = 1L; } else borrow = 0L;
        a->d[i] = (unsigned long)t;
    }
    bigTrim(a);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bigCopy
 * Description: Copy a big number.
 * Parameter:   Big* dst                              destination
 *              const Big* src                        source
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void bigCopy(Big* dst, const Big* src) {
    int i;
    dst->n = src->n;
    for (i = 0; i < src->n; i++) dst->d[i] = src->d[i];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bigSetPow10
 * Description: Set a big number to 10^e.
 * Parameter:   Big* a                                big number
 *              long e                                exponent
 * Return:      int                                   0 on overflow, 1 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int bigSetPow10(Big* a, long e) {
    long i;
    bigSetSmall(a, 1UL);
    for (i = 0L; i + 4L <= e; i += 4L)
        if (!bigMulAddSmall(a, 10000UL, 0UL)) return 0;
    for (; i < e; i++)
        if (!bigMulAddSmall(a, 10UL, 0UL)) return 0;
    return 1;
}

/* q = d2iNum / d2iDen, the remainder stays in d2iNum. Long division, bit by bit. */
/*-------------------------------------------------------------------------------------------------
 * Function:    bigDivMod
 * Description: Divide bit by bit: q = d2iNum / d2iDen, the remainder goes to d2iRem.
 * Parameter:   const Big* d2iNum                     numerator
 *              const Big* d2iDen                     denominator
 *              Big* q                                receives the quotient
 *              Big* d2iRem                           receives the remainder
 * Return:      int                                   0 on overflow, 1 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int bigDivMod(const Big* d2iNum, const Big* d2iDen, Big* q, Big* d2iRem) {
    long shift, i;
    if (bigIsZero(d2iDen)) return 0;
    bigZero(q);
    bigZero(&d2iCur);
    shift = bigBitLen(d2iNum) - 1L;
    if (shift < 0L) { bigZero(d2iRem); return 1; }
    q->n = (int)(shift / 16L) + 1;
    for (i = 0L; i < (long)q->n; i++) q->d[i] = 0UL;
    for (i = shift; i >= 0L; i--) {
        if (!bigShiftLeft(&d2iCur, 1L)) return 0;
        if (bigGetBit(d2iNum, i)) {
            if (d2iCur.n == 0) { d2iCur.n = 1; d2iCur.d[0] = 1UL; }
            else d2iCur.d[0] |= 1UL;
        }
        if (bigCmp(&d2iCur, d2iDen) >= 0) {
            bigSub(&d2iCur, d2iDen);
            q->d[i / 16L] |= (1UL << (i % 16L));
        }
    }
    bigTrim(q);
    bigCopy(d2iRem, &d2iCur);
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bigLimb
 * Description: Return limb i of a big number, 0 beyond the used limbs.
 * Parameter:   const Big* a                          big number
 *              int i                                 limb index
 * Return:      unsigned long                         limb value
 *-------------------------------------------------------------------------------------------------*/
static unsigned long bigLimb(const Big* a, int i) {
    return (i < a->n) ? a->d[i] : 0UL;
}

/* Rounds the value q * 2^e0 (plus a remainder, indicated by stickyIn) to
 * binary64 and returns the two 32-bit halves.
 *
 * Everything goes through the position `drop`: that many bits fall away at
 * the bottom. For normal numbers it follows from the bit length, for
 * denormal ones from the fixed smallest step 2^-1074 -- hence the maximum of
 * the two.
 */
/*-------------------------------------------------------------------------------------------------
 * Function:    roundToDouble
 * Description: Round the value q * 2^e0 (plus a remainder indicated by stickyIn) to binary64 and
 *              return its two 32-bit halves; ties go to even.
 * Parameter:   const Big* q                          mantissa
 *              long e0                               binary exponent
 *              int stickyIn                          1 if a non-zero remainder was cut off
 *              int neg                               1 for a negative value
 *              unsigned long* hi                     receives the upper half
 *              unsigned long* lo                     receives the lower half
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void roundToDouble(const Big* q, long e0, int stickyIn, int neg,
                          unsigned long* hi, unsigned long* lo) {
    long len, drop, exp2, biased;   /* 53 = mantissa bits of binary64 */
    int roundBit, sticky;
    unsigned long field_lo, field_hi;

    if (bigIsZero(q) && !stickyIn) {
        *hi = neg ? 0x80000000UL : 0UL;
        *lo = 0UL;
        return;
    }

    len = bigBitLen(q);
    drop = len - (long)53;
    if (drop < -1074L - e0) drop = -1074L - e0;   /* not below the smallest step */

    bigCopy(&d2iRound, q);
    if (drop <= 0L) {
        bigShiftLeft(&d2iRound, -drop);
        roundBit = 0;
        sticky = stickyIn;
    } else {
        roundBit = bigGetBit(q, drop - 1L);
        sticky = bigAnyBitBelow(q, drop - 1L) || stickyIn;
        bigShiftRight(&d2iRound, drop);
    }

    /* To the nearest number, at exactly half to the even one (ties-to-even) */
    if (roundBit && (sticky || (bigLimb(&d2iRound, 0) & 1UL))) {
        unsigned long carry = 1UL;
        int i = 0;
        while (carry != 0UL) {
            if (i >= d2iRound.n) d2iRound.d[d2iRound.n++] = 0UL;
            d2iRound.d[i] += carry;
            carry = d2iRound.d[i] >> 16;
            d2iRound.d[i] &= 0xFFFFUL;
            i++;
        }
    }

    /* If rounding up carries over one bit, the exponent shifts. */
    if (bigBitLen(&d2iRound) > (long)53) {
        bigShiftRight(&d2iRound, 1L);
        drop += 1L;
    }

    exp2 = e0 + drop;

    if (bigBitLen(&d2iRound) == (long)53) {
        biased = exp2 + 52L + 1023L;
    } else {
        biased = 0L;                 /* denormal: no implicit bit */
    }

    if (biased >= 2047L) {           /* overflow -> infinity */
        *hi = (neg ? 0x80000000UL : 0UL) | 0x7FF00000UL;
        *lo = 0UL;
        return;
    }

    field_lo = bigLimb(&d2iRound, 0) | (bigLimb(&d2iRound, 1) << 16);
    field_hi = (bigLimb(&d2iRound, 2) | ((bigLimb(&d2iRound, 3) & 0xFUL) << 16)) & 0xFFFFFUL;

    *lo = field_lo;
    *hi = (neg ? 0x80000000UL : 0UL)
        | ((unsigned long)(biased & 0x7FFL) << 20)
        | field_hi;
}

/* Converts the literal between start and end.
 * Returns: 1 = fine, 0 = not a valid floating-point literal.
 *
 * The big intermediate values deliberately live as static in the data area
 * and not on the stack: the stack of a target module is small, and five of
 * these structures would be a good six kilobytes.
 */

/*-------------------------------------------------------------------------------------------------
 * Function:    qccDecToDouble
 * Description: Convert the decimal literal between start and end into an IEEE-754 binary64 bit
 *              pattern using integer arithmetic only.
 * Parameter:   const char* start                     start of the literal
 *              const char* end                       end of the literal
 *              int neg                               1 for a negative value
 *              unsigned long* hi                     receives the upper half
 *              unsigned long* lo                     receives the lower half
 * Return:      int                                   1 on success, 0 for an invalid literal
 *-------------------------------------------------------------------------------------------------*/
int qccDecToDouble(const char* start, const char* end, int neg,
                   unsigned long* hi, unsigned long* lo) {
    const char* p = start;
    long decExp = 0L;
    long ndig = 0L;
    int seenDigit = 0, seenDot = 0, cut = 0;
    long e;

    bigSetSmall(&d2iMant, 0UL);

    while (p < end) {
        if (*p >= '0' && *p <= '9') {
            seenDigit = 1;
            if (ndig < 800) {
                if (!(bigIsZero(&d2iMant) && *p == '0')) {
                    if (!bigMulAddSmall(&d2iMant, 10UL, (unsigned long)(*p - '0'))) return 0;
                    ndig++;
                }
            } else {
                if (*p != '0') cut = 1;      /* truncated digits only as a remainder */
                decExp++;
            }
            if (seenDot) decExp--;
            p++;
        } else if (*p == '.' && !seenDot) {
            seenDot = 1;
            p++;
        } else break;
    }
    if (!seenDigit) return 0;

    if (p < end && (*p == 'e' || *p == 'E')) {
        int esign = 0;
        long ev = 0L;
        const char* q = p + 1;
        if (q < end && (*q == '+' || *q == '-')) { esign = (*q == '-'); q++; }
        if (q >= end || *q < '0' || *q > '9') return 0;
        while (q < end && *q >= '0' && *q <= '9') {
            if (ev < 100000L) ev = ev * 10L + (long)(*q - '0');
            q++;
        }
        decExp += esign ? -ev : ev;
        p = q;
    }
    while (p < end && (*p == 'f' || *p == 'F' || *p == 'l' || *p == 'L')) p++;
    if (p != end) return 0;

    if (bigIsZero(&d2iMant)) {
        *hi = neg ? 0x80000000UL : 0UL;
        *lo = 0UL;
        return 1;
    }

    /* Estimate roughly before computing: otherwise 10^E grows without bound */
    if (decExp + ndig > 330L) {
        *hi = (neg ? 0x80000000UL : 0UL) | 0x7FF00000UL;
        *lo = 0UL;
        return 1;
    }
    if (decExp + ndig < -360L) {
        *hi = neg ? 0x80000000UL : 0UL;
        *lo = 0UL;
        return 1;
    }

    if (decExp >= 0L) {
        /* Integer: mantissa times 10^E, then round */
        bigCopy(&d2iNum, &d2iMant);
        for (e = 0L; e < decExp; e++)
            if (!bigMulAddSmall(&d2iNum, 10UL, 0UL)) return 0;
        roundToDouble(&d2iNum, 0L, cut, neg, hi, lo);
    } else {
        /* Fraction: shift the numerator up far enough that the quotient has
         * well over 53 bits -- the division remainder becomes the sticky bit. */
        long s;
        if (!bigSetPow10(&d2iDen, -decExp)) return 0;
        bigCopy(&d2iNum, &d2iMant);
        s = 64L + bigBitLen(&d2iDen) - bigBitLen(&d2iNum);
        if (s < 0L) s = 0L;
        if (!bigShiftLeft(&d2iNum, s)) return 0;
        if (!bigDivMod(&d2iNum, &d2iDen, &d2iQuot, &d2iRem)) return 0;
        roundToDouble(&d2iQuot, -s, cut || !bigIsZero(&d2iRem), neg, hi, lo);
    }
    return 1;
}

