#ifndef NETWORK_H
#define NETWORK_H
#include "web_network.h"
int network_web_get(uint32_t address, const char *host, uint16_t port, const char *request, unsigned limit);
WebResponse network_web_response(void);

// One shared connection. Reads drain buffered data even after the peer closes.
int network_stream_connect(uint32_t address, const char *host, uint16_t port);
unsigned network_stream_write(const void *bytes, unsigned size);
unsigned network_stream_read(void *bytes, unsigned size);
typedef enum { STREAM_IDLE, STREAM_CONNECTING, STREAM_OPEN, STREAM_CLOSED, STREAM_FAILED } NetworkStreamState;
NetworkStreamState network_stream_status(void);
void network_web_cancel(void);
void network_initialize(void);
void network_poll(void);
const char *network_status(void);
const char *network_address(void);
#endif
