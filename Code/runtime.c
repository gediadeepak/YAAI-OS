#include <stddef.h>

int memcmp(const void *left, const void *right, size_t size)
{
    const unsigned char *a = left, *b = right;
    for (size_t i = 0; i < size; ++i) {
        if (a[i] != b[i]) return a[i] - b[i];
    }
    return 0;
}

size_t strlen(const char *text)
{
    size_t size = 0;
    while (text[size]) ++size;
    return size;
}

// Freestanding C support routines that the compiler may emit for structure copies.
void *memcpy(void *destination, const void *source, size_t size)
{
    unsigned char *target = destination;
    const unsigned char *bytes = source;
    for (size_t index = 0; index < size; ++index) target[index] = bytes[index];
    return destination;
}

void *memset(void *destination, int value, size_t size)
{
    unsigned char *target = destination;
    for (size_t index = 0; index < size; ++index) target[index] = (unsigned char)value;
    return destination;
}

void *memmove(void *destination, const void *source, size_t size)
{
    unsigned char *target = destination;
    const unsigned char *bytes = source;
    if ((size_t)target <= (size_t)bytes) return memcpy(destination, source, size);
    for (size_t index = size; index > 0; --index) target[index - 1] = bytes[index - 1];
    return destination;
}
