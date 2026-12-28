/* Where a stack ends is Linux's own to tell. */
#define _GNU_SOURCE

#include "stack.h"

#if defined(__linux__)

#include <pthread.h>

const void *ludo_stack_low(void) {
    pthread_attr_t of;
    void *low = NULL;
    size_t size = 0;
    if (pthread_getattr_np(pthread_self(), &of) != 0) {
        return NULL;
    }
    const bool told = pthread_attr_getstack(&of, &low, &size) == 0;
    (void)pthread_attr_destroy(&of);
    return told ? low : NULL;
}

#else

const void *ludo_stack_low(void) { return NULL; }

#endif

#if defined(__wasm__)

/* The calls are on a stack of the engine's, which no program can measure: about 1 MB in a
   browser. So what is counted is what fills it. */
enum { NESTING_MAX = 1500 };

uintptr_t ludo_stack_end(const void *low) {
    (void)low;
    return 0;
}

bool ludo_stack_is_used_up(uintptr_t end, size_t nesting) {
    (void)end;
    return nesting > NESTING_MAX;
}

#else

/* The most that a run takes, and what it takes where the system does not say: half of the 1 MiB
   that Windows gives. A run never takes more than half of what there is, because one expression
   can be nested deeply without a call, and the host needs some too. */
enum { STACK_UNTOLD = 512 * 1024 };

/* ASan makes each frame of the interpreter several times as large, and a thousand calls are to fit
   there too. So a run gets all of a large stack there but one MiB. */
#if defined(__SANITIZE_ADDRESS__)
#define UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define UNDER_ASAN 1
#endif
#endif
#if defined(UNDER_ASAN)
enum { STACK = 7 * 1024 * 1024, STACK_LEFT = 1024 * 1024 };
#else
enum { STACK = 4 * 1024 * 1024, STACK_LEFT = STACK };
#endif

/* Not the address of a local: ASan keeps those elsewhere. */
#define HERE ((uintptr_t)__builtin_frame_address(0))

uintptr_t ludo_stack_end(const void *low) {
    const uintptr_t here = HERE;
    if (low == NULL) {
        return here - STACK_UNTOLD;
    }
    const uintptr_t all = here - (uintptr_t)low;
    const uintptr_t left = all / 2 < STACK_LEFT ? all / 2 : STACK_LEFT;
    return here - (all - left < STACK ? all - left : STACK);
}

bool ludo_stack_is_used_up(uintptr_t end, size_t nesting) {
    (void)nesting;
    return HERE < end;
}

#endif
