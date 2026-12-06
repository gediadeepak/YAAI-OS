#ifndef YAAI_WEB_NETWORK_H
#define YAAI_WEB_NETWORK_H
#include <stdint.h>

enum { WEB_IDLE, WEB_LOADING, WEB_READY, WEB_FAILED, WEB_LIMIT, WEB_DNS_FAILED, WEB_TLS_FAILED, WEB_CERT_FAILED, WEB_TLS_UNAVAILABLE };

enum { WEB_PAGE_LIMIT = 32768, WEB_IMAGE_LIMIT = 2 * 1024 * 1024 };

typedef struct {
    int state;
    const char *bytes;
    unsigned size;
    int dechunked;
} WebResponse;

int platform_web_get(uint32_t address, const char *host, uint16_t port, const char *request, unsigned limit);
int platform_web_get_secure(const char *host, uint16_t port, const char *request, unsigned limit);
WebResponse platform_web_response(void);
void platform_web_cancel(void);

#endif
