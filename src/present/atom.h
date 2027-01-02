/* atom.h - numbers several threads change or watch, for every compiler. next returns the value after adding one, swap the value before; pause eases a wait of well under a millisecond. */
#ifndef F117R_ATOM_H
#define F117R_ATOM_H
#ifdef _MSC_VER
#include <intrin.h>
typedef volatile long atom_int;
#define atom_next(p)      _InterlockedIncrement(p)
#define atom_get(p)       (*(p))          /* x86: a plain read of a volatile is an ordered one */
#define atom_set(p, v)    ((void)_InterlockedExchange((p), (v)))
#define atom_add64(p, v)  ((void)_InterlockedExchangeAdd64((volatile __int64 *)(p), (__int64)(v)))
#define atom_swap(p, v)   _InterlockedExchange((p), (v))
#if defined(_M_ARM64)
#define atom_pause()      __yield()
#else
#define atom_pause()      _mm_pause()
#endif
#else
typedef int atom_int;
#define atom_next(p)      __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define atom_get(p)       __atomic_load_n((p), __ATOMIC_SEQ_CST)
#define atom_set(p, v)    __atomic_store_n((p), (v), __ATOMIC_SEQ_CST)
#define atom_add64(p, v)  ((void)__atomic_fetch_add((p), (v), __ATOMIC_RELAXED))
#define atom_swap(p, v)   __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#if defined(__x86_64__) || defined(__i386__)
#define atom_pause()      __builtin_ia32_pause()
#elif defined(__aarch64__)
#define atom_pause()      __asm__ volatile("yield")
#else
#define atom_pause()      ((void)0)
#endif
#endif
#endif
