#include "web_image.h"
#include "web_network.h"
#include "memory.h"
#include <stddef.h>
#include <string.h>

// One synchronous image decode at a time. The browser keeps only downscaled pixels.
static _Alignas(16) unsigned char probe_scratch[128 * 1024];
static unsigned char *scratch;
static size_t scratch_capacity, scratch_used;

static void *png_allocate(size_t bytes)
{
    size_t start = (scratch_used + 15) & ~(size_t)15;
    if (start > scratch_capacity || bytes > scratch_capacity - start) return 0;
    scratch_used = start + bytes;
    return scratch + start;
}

static void *png_resize(void *previous, size_t old_size, size_t new_size)
{
    if (previous && (unsigned char *)previous + old_size == scratch + scratch_used &&
        new_size <= scratch_capacity - (size_t)((unsigned char *)previous - scratch)) {
        scratch_used = (size_t)((unsigned char *)previous - scratch) + new_size;
        return previous;
    }
    void *next = png_allocate(new_size);
    if (next && previous) memcpy(next,previous,old_size < new_size ? old_size : new_size);
    return next;
}

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS 2048
#define STBI_ASSERT(expression) ((void)0)
#define STBI_MALLOC(size) png_allocate(size)
#define STBI_REALLOC_SIZED(ptr, old_size, new_size) png_resize(ptr,old_size,new_size)
#define STBI_FREE(ptr) ((void)(ptr))
#define STB_IMAGE_IMPLEMENTATION
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#include "third_party/stb_image.h"
#pragma clang diagnostic pop

int web_decode_image(WebImage *image, const char *bytes, unsigned size)
{
    image->width = image->height = 0;
    if (!size || size > WEB_IMAGE_LIMIT) return 0;
    // The JPEG and GIF header readers allocate their parser state.
    scratch = probe_scratch;
    scratch_capacity = sizeof(probe_scratch);
    scratch_used = 0;
    int width, height, channels;
    const unsigned char *source = (const unsigned char *)bytes;
    if (!stbi_info_from_memory(source,(int)size,&width,&height,&channels) ||
        width < 1 || height < 1 || (unsigned)width * (unsigned)height > 2048u * 1024u) return 0;
    // Budget temporary decompression and conversion buffers within one short-lived allocation.
    size_t budget = (size_t)width * (unsigned)height * 12 + (size_t)size * 4 + 65536;
    if (budget > 24 * 1024 * 1024) budget = 24 * 1024 * 1024;
    uint64_t pages = (budget + MEMORY_PAGE_SIZE - 1) / MEMORY_PAGE_SIZE;
    uint64_t address = memory_allocate_contiguous(pages);
    if (!address) return 0;
    scratch = (unsigned char *)(uintptr_t)address;
    scratch_used = 0;
    scratch_capacity = (size_t)(pages * MEMORY_PAGE_SIZE);
    unsigned char *pixels = stbi_load_from_memory(source,(int)size,&width,&height,&channels,4);
    if (!pixels) {
        for (uint64_t i = 0; i < pages; ++i) memory_free_page(address + i * MEMORY_PAGE_SIZE);
        return 0;
    }
    unsigned w = (unsigned)width, h = (unsigned)height;
    if (w > WEB_IMAGE_WIDTH) { h = h * WEB_IMAGE_WIDTH / w; w = WEB_IMAGE_WIDTH; }
    if (h > WEB_IMAGE_HEIGHT) { w = w * WEB_IMAGE_HEIGHT / h; h = WEB_IMAGE_HEIGHT; }
    if (!w) w = 1;
    if (!h) h = 1;
    for (unsigned y = 0; y < h; ++y) {
        for (unsigned x = 0; x < w; ++x) {
            unsigned at = (y * (unsigned)height / h * (unsigned)width + x * (unsigned)width / w) * 4;
            memcpy(image->rgba + (y * w + x) * 4,pixels + at,4);
        }
    }
    for (uint64_t i = 0; i < pages; ++i) memory_free_page(address + i * MEMORY_PAGE_SIZE);
    image->width = w;
    image->height = h;
    return 1;
}
