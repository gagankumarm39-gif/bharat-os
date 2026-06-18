/*
 * Bharat OS - minimal freestanding string / memory helpers.
 *
 * GCC emits implicit calls to mem* even with -ffreestanding, so these must
 * exist. strlen is used by the formatting code.
 */
#ifndef BHARAT_STRING_H
#define BHARAT_STRING_H

#include <stddef.h>

void  *memcpy(void *restrict dest, const void *restrict src, size_t n);
void  *memset(void *dest, int c, size_t n);
void  *memmove(void *dest, const void *src, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);

#endif /* BHARAT_STRING_H */
