#include "web_tls.h"
#include "network.h"
#include "clock.h"
#include "screen.h"
#include "bearssl.h"
#include "tls_roots.inc"

enum { FRAMING_UNKNOWN, FRAMING_CLOSE, FRAMING_LENGTH, FRAMING_CHUNKED };
static struct {
    br_ssl_client_context client;
    br_x509_minimal_context validator;
    unsigned char io[BR_SSL_BUFSIZE_BIDI];
    char request[768];
    char response[WEB_IMAGE_LIMIT];
    size_t request_size, sent, received, header_at, body_at, expected;
    size_t chunk_read, chunk_write, chunk_size;
    int state, framing, chunk_trailers;
    size_t limit;
} https;

static int seed(br_ssl_engine_context *engine)
{
    unsigned eax = 1, ebx, ecx, edx;
    __asm__ volatile("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    if (!(ecx & (1u << 30))) return 0;
    uint64_t entropy[4];
    volatile uint64_t *wipe = entropy;
    unsigned count = 0;
    for (; count < sizeof(entropy) / sizeof(entropy[0]); ++count) {
        unsigned char valid = 0;
        for (unsigned attempt = 0; attempt < 10 && !valid; ++attempt)
            __asm__ volatile("rdrand %0; setc %1" : "=r"(entropy[count]), "=qm"(valid));
        if (!valid) break;
    }
    int ready = count == sizeof(entropy) / sizeof(entropy[0]);
    if (ready) br_ssl_engine_inject_entropy(engine,entropy,sizeof(entropy));
    for (unsigned i = 0; i < sizeof(entropy) / sizeof(entropy[0]); ++i) wipe[i] = 0;
    return ready;
}

static int set_certificate_time(void)
{
    DateTime time;
    if (!clock_local_time(0,&time)) return 0;
    static const unsigned before_month[] = {0,31,59,90,120,151,181,212,243,273,304,334};
    unsigned year = (unsigned)time.year;
    unsigned days = 365 * year + (year + 3) / 4 - (year + 99) / 100 + (year + 399) / 400;
    days += before_month[time.month - 1] + (unsigned)time.day - 1;
    if (time.month >= 3 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ++days;
    br_x509_minimal_set_time(&https.validator,days,(uint32_t)(time.hour * 3600 + time.minute * 60 + time.second));
    return 1;
}

static void finish(int state)
{
    network_web_cancel();
    https.state = state;
    if (state == WEB_CERT_FAILED) serial_write("BROWSER: certificate rejected\r\n");
    if (state == WEB_READY) serial_write("BROWSER: HTTPS response verified\r\n");
}

int web_tls_get(const char *host, uint16_t port, const char *request, unsigned limit)
{
    static const uint16_t suites[] = {
        BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256, BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
        BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384, BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384
    };
    if (!limit || limit > sizeof(https.response)) return 0;
    https.limit = limit;
    https.request_size = https.sent = https.received = https.header_at = https.body_at = https.expected = 0;
    https.framing = FRAMING_UNKNOWN;
    https.chunk_read = https.chunk_write = https.chunk_size = 0;
    https.chunk_trailers = 0;
    while (request[https.request_size] && https.request_size < sizeof(https.request) - 1) {
        https.request[https.request_size] = request[https.request_size];
        ++https.request_size;
    }
    if (!https.request_size || request[https.request_size]) return 0;
    br_ssl_client_init_full(&https.client,&https.validator,tls_roots,sizeof(tls_roots) / sizeof(tls_roots[0]));
    br_ssl_engine_context *engine = &https.client.eng;
    br_ssl_engine_set_versions(engine,BR_TLS12,BR_TLS12);
    br_ssl_engine_set_suites(engine,suites,sizeof(suites) / sizeof(suites[0]));
    br_ssl_engine_add_flags(engine,BR_OPT_NO_RENEGOTIATION);
    br_ssl_engine_set_buffer(engine,https.io,sizeof(https.io),1);
    if (!set_certificate_time() || !seed(engine)) {
        https.state = WEB_TLS_UNAVAILABLE;
        return 1;
    }
    if (!br_ssl_client_reset(&https.client,host,0)) {
        https.state = WEB_TLS_FAILED;
        return 1;
    }
    if (!network_stream_connect(0,host,port)) return 0;
    https.state = WEB_LOADING;
    return 1;
}

static int header_name(const char *p, const char *end, const char *name)
{
    while (*name && p < end) {
        char c = *p++;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != *name++) return 0;
    }
    return !*name;
}

static int chunked_complete(void)
{
    char *data = https.response;
    while (https.chunk_read < https.received) {
        size_t at = https.chunk_read;
        if (https.chunk_size) {
            if (https.chunk_size + 2 > https.received - at) return 0;
            size_t next = at + https.chunk_size;
            if (data[next] != '\r' || data[next + 1] != '\n') return -1;
            memmove(data + https.chunk_write,data + at,https.chunk_size);
            https.chunk_write += https.chunk_size;
            https.chunk_read = next + 2;
            https.chunk_size = 0;
            continue;
        }
        size_t end = at;
        while (end < https.received && data[end] != '\r') {
            if (data[end] == '\n') return -1;
            ++end;
        }
        if (end + 1 >= https.received) return 0;
        if (data[end + 1] != '\n') return -1;
        https.chunk_read = end + 2;
        if (https.chunk_trailers) {
            if (at != end) continue;
            if (https.chunk_read != https.received) return -1;
            https.received = https.chunk_write;
            return 1;
        }
        size_t first = at, amount = 0;
        while (at < end && data[at] != ';') {
            unsigned char c = (unsigned char)data[at++];
            unsigned hex = c >= '0' && c <= '9' ? (unsigned)(c - '0')
                         : c >= 'A' && c <= 'F' ? (unsigned)(c - 'A' + 10)
                         : c >= 'a' && c <= 'f' ? (unsigned)(c - 'a' + 10) : 16;
            if (hex == 16) return -1;
            if (amount > https.limit / 16) return -2;
            amount = amount * 16 + hex;
        }
        if (at == first) return -1;
        if (amount > https.limit - https.chunk_write) return -2;
        https.chunk_size = amount;
        https.chunk_trailers = !amount;
    }
    return 0;
}

static int response_complete(void)
{
    const char *data = https.response;
    while (!https.body_at && https.header_at + 4 <= https.received) {
        size_t i = https.header_at++;
        if (data[i] == '\r' && data[i+1] == '\n' && data[i+2] == '\r' && data[i+3] == '\n')
            https.body_at = i + 4;
    }
    if (!https.body_at) return 0;
    // Parse framing once. A framed body can finish before the peer closes TLS.
    if (https.framing == FRAMING_UNKNOWN) {
        const char *end = data + https.body_at - 2;
        int content_length = 0, transfer_encoding = 0;
        size_t expected = 0;
        for (const char *p = data; p < end;) {
            const char *line = p;
            while (p < end && *p != '\r') ++p;
            if (p + 1 >= end || p[1] != '\n') return -1;
            const char *next = p + 2;
            if (header_name(line,p,"transfer-encoding:")) {
                if (transfer_encoding) return -1;
                transfer_encoding = 1;
                const char *coding = line + 18, *last = p;
                while (coding < last && (*coding == ' ' || *coding == '\t')) ++coding;
                while (last > coding && (last[-1] == ' ' || last[-1] == '\t')) --last;
                if (last - coding != 7 || !header_name(coding,last,"chunked")) return -1;
            }
            if (header_name(line,p,"content-length:")) {
                if (content_length) return -1;
                content_length = 1;
                line += 15;
                while (line < p && (*line == ' ' || *line == '\t')) ++line;
                if (line == p || *line < '0' || *line > '9') return -1;
                while (line < p && *line >= '0' && *line <= '9') {
                    if (expected > https.limit) return -2;
                    expected = expected * 10 + (size_t)(*line++ - '0');
                }
                while (line < p && (*line == ' ' || *line == '\t')) ++line;
                if (line != p) return -1;
            }
            p = next;
        }
        if (content_length && transfer_encoding) return -1;
        https.framing = transfer_encoding ? FRAMING_CHUNKED : content_length ? FRAMING_LENGTH : FRAMING_CLOSE;
        https.chunk_write = https.chunk_read = https.body_at;
        if (expected > https.limit - https.body_at) return -2;
        https.expected = https.body_at + expected;
    }
    if (https.framing == FRAMING_CHUNKED) return chunked_complete();
    if (https.framing == FRAMING_CLOSE || https.received < https.expected) return 0;
    return https.received == https.expected ? 1 : -1;
}

static void poll_tls(void)
{
    br_ssl_engine_context *engine = &https.client.eng;
    for (unsigned i = 0; i < 24; ++i) {
        unsigned flags = br_ssl_engine_current_state(engine);
        NetworkStreamState tcp = network_stream_status();
        if (flags == BR_SSL_CLOSED) {
            int error = br_ssl_engine_last_error(engine);
            if (error >= BR_ERR_X509_OK && error <= BR_ERR_X509_NOT_TRUSTED) finish(WEB_CERT_FAILED);
            else finish(!error && https.body_at && https.framing == FRAMING_CLOSE ? WEB_READY : WEB_TLS_FAILED);
            return;
        }
        if (tcp == STREAM_FAILED) {
            finish(network_web_response().state == WEB_DNS_FAILED ? WEB_DNS_FAILED : WEB_TLS_FAILED);
            return;
        }
        size_t size;
        unsigned char *bytes;
        if (flags & BR_SSL_SENDREC) {
            bytes = br_ssl_engine_sendrec_buf(engine,&size);
            unsigned sent = network_stream_write(bytes,(unsigned)size);
            if (sent) { br_ssl_engine_sendrec_ack(engine,sent); continue; }
        }
        if ((flags & BR_SSL_SENDAPP) && https.sent < https.request_size) {
            bytes = br_ssl_engine_sendapp_buf(engine,&size);
            if (size > https.request_size - https.sent) size = https.request_size - https.sent;
            for (size_t n = 0; n < size; ++n) bytes[n] = (unsigned char)https.request[https.sent + n];
            https.sent += size;
            br_ssl_engine_sendapp_ack(engine,size);
            br_ssl_engine_flush(engine,0);
            continue;
        }
        if (flags & BR_SSL_RECVAPP) {
            bytes = br_ssl_engine_recvapp_buf(engine,&size);
            if (size > https.limit - https.received) { finish(WEB_LIMIT); return; }
            for (size_t n = 0; n < size; ++n) https.response[https.received + n] = (char)bytes[n];
            https.received += size;
            br_ssl_engine_recvapp_ack(engine,size);
            int complete = response_complete();
            if (complete) {
                finish(complete == 1 ? WEB_READY : complete == -2 ? WEB_LIMIT : WEB_TLS_FAILED);
                return;
            }
            continue;
        }
        if (flags & BR_SSL_RECVREC) {
            bytes = br_ssl_engine_recvrec_buf(engine,&size);
            unsigned received = network_stream_read(bytes,(unsigned)size);
            if (received) { br_ssl_engine_recvrec_ack(engine,received); continue; }
        }
        if (tcp == STREAM_CLOSED || tcp == STREAM_IDLE) finish(WEB_TLS_FAILED);
        return;
    }
}

int web_tls_active(void) { return https.state != WEB_IDLE; }

WebResponse web_tls_response(void)
{
    if (https.state == WEB_LOADING) poll_tls();
    return (WebResponse){https.state,https.response,(unsigned)https.received,https.framing == FRAMING_CHUNKED};
}

void web_tls_cancel(void) { https.state = WEB_IDLE; }
