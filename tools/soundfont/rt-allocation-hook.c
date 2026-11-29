// SPDX-License-Identifier: GPL-3.0-or-later
// Linux/glibc-only test interposer. Never link or preload into released Studio.
#include <stddef.h>
#include <stdint.h>

extern void* __libc_malloc(size_t);
extern void* __libc_calloc(size_t, size_t);
extern void* __libc_realloc(void*, size_t);
extern void __libc_free(void*);
static _Thread_local int tracking;
static _Thread_local uint64_t allocations, deallocations;

void studio_rt_begin(void) { allocations = deallocations = 0; tracking = 1; }
void studio_rt_end(uint64_t* allocated, uint64_t* freed)
{
    tracking = 0;
    *allocated = allocations;
    *freed = deallocations;
}
void* malloc(size_t bytes)
{
    if (tracking) ++allocations;
    return __libc_malloc(bytes);
}
void* calloc(size_t count, size_t bytes)
{
    if (tracking) ++allocations;
    return __libc_calloc(count, bytes);
}
void* realloc(void* address, size_t bytes)
{
    if (tracking) ++allocations;
    return __libc_realloc(address, bytes);
}
void free(void* address)
{
    if (tracking && address) ++deallocations;
    __libc_free(address);
}
