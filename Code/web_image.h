#ifndef YAAI_WEB_IMAGE_H
#define YAAI_WEB_IMAGE_H
#include <stdint.h>
enum { WEB_IMAGE_WIDTH = 304, WEB_IMAGE_HEIGHT = 120 };
typedef struct {
    unsigned width, height;
    uint8_t rgba[WEB_IMAGE_WIDTH * WEB_IMAGE_HEIGHT * 4];
} WebImage;
int web_decode_image(WebImage *image, const char *bytes, unsigned size);
#endif
