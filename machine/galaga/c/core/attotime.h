/* MAME 0.242 attotime arithmetic (emu/attotime.{h,cpp}), SPEC-cport.md 4.9 C32.
 *
 * Time is (seconds, attoseconds); the scheduler, screen and timer code compute
 * with the same integer operations and truncations as MAME so that timeslice
 * boundaries and event times agree to the attosecond.
 */
#ifndef GALAGA_CORE_ATTOTIME_H
#define GALAGA_CORE_ATTOTIME_H

#include <stdint.h>

#define AT_PER_SEC 1000000000000000000LL     /* ATTOSECONDS_PER_SECOND */
#define AT_PER_SEC_SQRT 1000000000LL
#define AT_MAX_SECONDS 1000000000            /* ATTOTIME_MAX_SECONDS */

typedef struct {
    int32_t sec;
    int64_t as;
} AttoTime;

static inline AttoTime at_make(int32_t sec, int64_t as)
{
    AttoTime t;
    t.sec = sec;
    t.as = as;
    return t;
}

static inline AttoTime at_zero(void)
{
    return at_make(0, 0);
}

static inline AttoTime at_never(void)
{
    return at_make(AT_MAX_SECONDS, 0);
}

static inline int at_is_never(AttoTime t)
{
    return t.sec >= AT_MAX_SECONDS;
}

static inline AttoTime at_add(AttoTime a, AttoTime b)
{
    if (at_is_never(a) || at_is_never(b))
        return at_never();
    a.as += b.as;
    a.sec += b.sec;
    if (a.as >= AT_PER_SEC) {
        a.as -= AT_PER_SEC;
        a.sec++;
    }
    if (a.sec >= AT_MAX_SECONDS)
        return at_never();
    return a;
}

static inline AttoTime at_sub(AttoTime a, AttoTime b)
{
    if (at_is_never(a))
        return at_never();
    a.as -= b.as;
    a.sec -= b.sec;
    if (a.as < 0) {
        a.as += AT_PER_SEC;
        a.sec--;
    }
    return a;
}

static inline int at_lt(AttoTime a, AttoTime b)
{
    return a.sec < b.sec || (a.sec == b.sec && a.as < b.as);
}

static inline int at_le(AttoTime a, AttoTime b)
{
    return a.sec < b.sec || (a.sec == b.sec && a.as <= b.as);
}

static inline int at_eq(AttoTime a, AttoTime b)
{
    return a.sec == b.sec && a.as == b.as;
}

static inline int64_t at_hz_to_as(uint32_t hz)    /* HZ_TO_ATTOSECONDS */
{
    return AT_PER_SEC / (int64_t)hz;
}

static inline AttoTime at_from_hz(uint32_t hz)    /* attotime::from_hz(u32) */
{
    if (hz > 1)
        return at_make(0, at_hz_to_as(hz));
    return hz == 1 ? at_make(1, 0) : at_never();
}

/* attotime::as_attoseconds: exact within (-1 s, 1 s), saturated outside */
static inline int64_t at_as_attoseconds(AttoTime t)
{
    if (t.sec == 0)
        return t.as;
    if (t.sec == -1)
        return t.as - AT_PER_SEC;
    return t.sec > 0 ? AT_PER_SEC : -AT_PER_SEC;
}

/* attotime::operator/=(u32), including its rounding */
static inline AttoTime at_div(AttoTime t, uint32_t factor)
{
    uint32_t attolo, attohi, remainder, reshi, reslo;
    uint64_t temp;
    if (at_is_never(t))
        return at_never();
    if (factor == 0)
        return t;
    attohi = (uint32_t)((uint64_t)t.as / (uint64_t)AT_PER_SEC_SQRT);
    attolo = (uint32_t)((uint64_t)t.as % (uint64_t)AT_PER_SEC_SQRT);
    remainder = (uint32_t)((uint64_t)(uint32_t)t.sec % factor);
    t.sec = (int32_t)((uint64_t)(uint32_t)t.sec / factor);
    temp = (uint64_t)attohi + (uint64_t)remainder * (uint64_t)AT_PER_SEC_SQRT;
    reshi = (uint32_t)(temp / factor);
    remainder = (uint32_t)(temp % factor);
    temp = (uint64_t)attolo + (uint64_t)remainder * (uint64_t)AT_PER_SEC_SQRT;
    reslo = (uint32_t)(temp / factor);
    remainder = (uint32_t)(temp % factor);
    t.as = (int64_t)reslo + (int64_t)reshi * AT_PER_SEC_SQRT;
    if (remainder >= factor / 2) {
        if (++t.as >= AT_PER_SEC) {
            t.as = 0;
            t.sec++;
        }
    }
    return t;
}

#endif
