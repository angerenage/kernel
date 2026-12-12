#pragma once

#include <stdint.h>

/* Exact-width integer types use the corresponding formatter length modifier. */
#define PRId8 "hhd"
#define PRIi8 "hhi"
#define PRIo8 "hho"
#define PRIu8 "hhu"
#define PRIx8 "hhx"
#define PRIX8 "hhX"

#define PRId16 "hd"
#define PRIi16 "hi"
#define PRIo16 "ho"
#define PRIu16 "hu"
#define PRIx16 "hx"
#define PRIX16 "hX"

#if __SIZEOF_INT__ == 4
#define __LIBC_PRI32_PREFIX ""
#elif __SIZEOF_LONG__ == 4
#define __LIBC_PRI32_PREFIX "l"
#elif __SIZEOF_LONG_LONG__ == 4
#define __LIBC_PRI32_PREFIX "ll"
#else
#error "int32_t has no supported printf length modifier"
#endif

#if __SIZEOF_LONG__ == 8
#define __LIBC_PRI64_PREFIX "l"
#elif __SIZEOF_LONG_LONG__ == 8
#define __LIBC_PRI64_PREFIX "ll"
#else
#error "int64_t has no supported printf length modifier"
#endif

#if __SIZEOF_POINTER__ == __SIZEOF_INT__
#define __LIBC_PRIPTR_PREFIX ""
#elif __SIZEOF_POINTER__ == __SIZEOF_LONG__
#define __LIBC_PRIPTR_PREFIX "l"
#elif __SIZEOF_POINTER__ == __SIZEOF_LONG_LONG__
#define __LIBC_PRIPTR_PREFIX "ll"
#else
#error "intptr_t has no supported printf length modifier"
#endif

#define PRId32 __LIBC_PRI32_PREFIX "d"
#define PRIi32 __LIBC_PRI32_PREFIX "i"
#define PRIo32 __LIBC_PRI32_PREFIX "o"
#define PRIu32 __LIBC_PRI32_PREFIX "u"
#define PRIx32 __LIBC_PRI32_PREFIX "x"
#define PRIX32 __LIBC_PRI32_PREFIX "X"

#define PRId64 __LIBC_PRI64_PREFIX "d"
#define PRIi64 __LIBC_PRI64_PREFIX "i"
#define PRIo64 __LIBC_PRI64_PREFIX "o"
#define PRIu64 __LIBC_PRI64_PREFIX "u"
#define PRIx64 __LIBC_PRI64_PREFIX "x"
#define PRIX64 __LIBC_PRI64_PREFIX "X"

#define PRIdMAX "jd"
#define PRIiMAX "ji"
#define PRIoMAX "jo"
#define PRIuMAX "ju"
#define PRIxMAX "jx"
#define PRIXMAX "jX"

#define PRIdPTR __LIBC_PRIPTR_PREFIX "d"
#define PRIiPTR __LIBC_PRIPTR_PREFIX "i"
#define PRIoPTR __LIBC_PRIPTR_PREFIX "o"
#define PRIuPTR __LIBC_PRIPTR_PREFIX "u"
#define PRIxPTR __LIBC_PRIPTR_PREFIX "x"
#define PRIXPTR __LIBC_PRIPTR_PREFIX "X"
