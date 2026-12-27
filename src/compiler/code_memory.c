/* mmap's flags are not C11's or POSIX 2001's, and where a stack ends is Linux's own to tell. */
#define _GNU_SOURCE

#include "code_memory.h"

#if defined(__linux__) && defined(__x86_64__)

#include <pthread.h>
#include <string.h>
#include <sys/mman.h>

bool ludo_code_memory_supported(void) { return true; }

bool ludo_code_memory_make(const uint8_t *bytes, size_t size, code_memory *out) {
    *out = (code_memory){0};
    void *made = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (made == MAP_FAILED) {
        return false;
    }
    memcpy(made, bytes, size);
    *out = (code_memory){.bytes = made, .size = size};
    if (mprotect(made, size, PROT_READ | PROT_EXEC) != 0) {
        ludo_code_memory_free(out);
        return false;
    }
    return true;
}

void ludo_code_memory_free(code_memory *memory) {
    if (memory->bytes != NULL) {
        (void)munmap(memory->bytes, memory->size);
    }
    *memory = (code_memory){0};
}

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

bool ludo_code_memory_supported(void) { return false; }

bool ludo_code_memory_make(const uint8_t *bytes, size_t size, code_memory *out) {
    (void)bytes;
    (void)size;
    *out = (code_memory){0};
    return false;
}

void ludo_code_memory_free(code_memory *memory) { *memory = (code_memory){0}; }

const void *ludo_stack_low(void) { return NULL; }

#endif
