/* libjpeg-turbo build number */
#define BUILD  "20261203"

/* How to hide global symbols. */
#define HIDDEN  __attribute__((visibility("hidden")))

/* Compiler's inline keyword */
#undef inline

/* How to obtain function inlining. */
#define INLINE  __inline__ __attribute__((always_inline))

/* How to obtain thread-local storage */
#define THREAD_LOCAL  __thread

/* Define to the full name of this package. */
#define PACKAGE_NAME  "libjpeg-turbo"

/* Version number of package */
#define VERSION  "3.2.1"

/* The size of `size_t', as computed by sizeof. */
/* Defined per ABI by Android.mk (-DSIZEOF_SIZE_T=4/8). */
//#define SIZEOF_SIZE_T  8

/* Define if your compiler has __builtin_ctzl() and sizeof(unsigned long) == sizeof(size_t). */
#define HAVE_BUILTIN_CTZL 1

#if defined(_MSC_VER) && defined(HAVE_INTRIN_H)
#if (SIZEOF_SIZE_T == 8)
#define HAVE_BITSCANFORWARD64
#elif (SIZEOF_SIZE_T == 4)
#define HAVE_BITSCANFORWARD
#endif
#endif

#if defined(__has_attribute)
#if __has_attribute(fallthrough)
#define FALLTHROUGH  __attribute__((fallthrough));
#else
#define FALLTHROUGH
#endif
#else
#define FALLTHROUGH
#endif

#ifndef BITS_IN_JSAMPLE
#define BITS_IN_JSAMPLE  8      /* use 8 or 12 */
#endif

/* The SIMD extensions are only implemented for 8-bit samples, so ignore the
   -DWITH_SIMD flag supplied by Android.mk in the 12/16-bit translation units
   (matches the behavior of the CMake-generated jconfigint.h upstream.) */
#if BITS_IN_JSAMPLE != 8
#undef WITH_SIMD
#endif

#if BITS_IN_JSAMPLE == 8

/* Support arithmetic encoding */
#define C_ARITH_CODING_SUPPORTED 1

/* Support arithmetic decoding */
#define D_ARITH_CODING_SUPPORTED 1

/* Use accelerated SIMD routines. */
/* Defined per ABI by Android.mk (-DWITH_SIMD=1). */

/* SIMD architecture, as selected by the target compiler. */
#if defined(__aarch64__)
#define SIMD_ARCHITECTURE  ARM64
#elif defined(__arm__)
#define SIMD_ARCHITECTURE  ARM
#elif defined(__x86_64__)
#define SIMD_ARCHITECTURE  X86_64
#elif defined(__i386__)
#define SIMD_ARCHITECTURE  I386
#else
#define SIMD_ARCHITECTURE  NONE
#endif

#endif
