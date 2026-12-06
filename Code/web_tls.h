#ifndef YAAI_WEB_TLS_H
#define YAAI_WEB_TLS_H
#include "web_network.h"
int web_tls_get(const char *host, uint16_t port, const char *request, unsigned limit);
int web_tls_active(void);
WebResponse web_tls_response(void);
void web_tls_cancel(void);
#endif
