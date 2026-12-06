// One polled PCnet TCP connection, shared by HTTP and byte-stream callers.
enum { STREAM_CAPACITY = 32768, STREAM_WINDOW = 4096, STREAM_SEND_MAX = 536 };
enum { TCP_SYN = 2, TCP_RST = 4, TCP_FIN = 1, TCP_ACK = 16, TCP_PSH = 8 };
enum { WEB_ARP = 1, WEB_DNS, WEB_SYN, WEB_REQUEST, WEB_RECEIVE };
static struct {
    char bytes[WEB_IMAGE_LIMIT], request[768];
    unsigned size, length, stage, timer, retries, limit;
    unsigned streaming, read_head, sent_offset;
    uint16_t peer_window;
    uint32_t address, hop, seq, ack;
    uint16_t port, local;
    uint8_t peer[6], question[DNS_NAME_SIZE];
    unsigned question_size;
    uint32_t resolver;
    uint16_t dns_id, dns_local;
    int state;
} web;

static void web_end(int state)
{
    web.stage = 0;
    web.state = state;
}

static unsigned stream_window(void)
{
    // Keep a burst smaller than the polled eight-descriptor PCnet receive ring.
    unsigned free = STREAM_CAPACITY - web.size;
    return free < STREAM_WINDOW ? free : STREAM_WINDOW;
}

static int web_segment(unsigned flags, const char *data, unsigned count)
{
    uint8_t packet[14 + 20 + 24 + 768] = {0};
    copy(packet,web.peer,6); copy(packet + 6,mac,6); put16(packet + 12,0x800);
    uint8_t *h = packet + 14, *tcp = h + 20;
    unsigned header = flags & TCP_SYN ? 24 : 20;
    unsigned length = header + count;
    h[0] = 0x45; h[8] = 64; h[9] = 6;
    put16(h + 2,20 + length); put16(h + 6,0x4000);
    put32(h + 12,ip); put32(h + 16,web.address); put16(h + 10,checksum(h,20,0));
    put16(tcp,web.local); put16(tcp + 2,web.port);
    put32(tcp + 4,web.seq); put32(tcp + 8,web.ack);
    tcp[12] = (uint8_t)(header << 2); tcp[13] = (uint8_t)flags;
    unsigned window = web.streaming ? stream_window() : 4096;
    put16(tcp + 14,window);
    if (flags & TCP_SYN) { tcp[20] = 2; tcp[21] = 4; put16(tcp + 22,1024); }
    if (count) copy(tcp + header,(const uint8_t *)data,count);
    uint32_t pseudo = get16(h + 12) + get16(h + 14) + get16(h + 16) + get16(h + 18) + 6 + length;
    put16(tcp + 16,checksum(tcp,length,pseudo));
    return transmit(packet,14 + 20 + length);
}

static uint32_t web_hop(uint32_t address)
{
    return (address & subnet) == (ip & subnet) ? address : gateway;
}

static unsigned dns_query_token(void)
{
    unsigned a = 1, b, features, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(features), "=d"(d));
    if (features & (1u << 30)) {
        for (unsigned i = 0; i < 10; ++i) {
            unsigned value;
            unsigned char valid;
            __asm__ volatile("rdrand %0; setc %1" : "=r"(value), "=qm"(valid));
            if (valid) return value;
        }
    }
    // Older virtual CPUs may lack RDRAND. Mix timing with per-request state.
    __asm__ volatile("rdtsc" : "=a"(a), "=d"(d));
    unsigned value = a ^ d ^ (age * 2654435761u) ^ web.local;
    value ^= value >> 16;
    value *= 0x7feb352du;
    return value ^ (value >> 15);
}

static void web_dns_send(void)
{
    uint8_t packet[42 + DNS_HEADER + DNS_NAME_SIZE + 4] = {0};
    uint8_t *h = packet + 14, *udp = h + 20, *dns = udp + 8;
    unsigned length = 8 + DNS_HEADER + web.question_size + 4;
    copy(packet,web.peer,6); copy(packet + 6,mac,6); put16(packet + 12,0x800);
    h[0] = 0x45; h[8] = 64; h[9] = 17;
    put16(h + 2,20 + length); put16(h + 6,0x4000);
    put32(h + 12,ip); put32(h + 16,web.resolver); put16(h + 10,checksum(h,20,0));
    put16(udp,web.dns_local); put16(udp + 2,DNS_PORT); put16(udp + 4,length);
    put16(dns,web.dns_id); put16(dns + 2,0x0100); put16(dns + 4,1);
    copy(dns + DNS_HEADER,web.question,web.question_size);
    put32(dns + DNS_HEADER + web.question_size,0x00010001);
    uint32_t pseudo = get16(h + 12) + get16(h + 14) + get16(h + 16) + get16(h + 18) + 17 + length;
    uint16_t sum = checksum(udp,length,pseudo);
    put16(udp + 6,sum ? sum : 0xffff);
    transmit(packet,34 + length);
}

static void web_send(void)
{
    if (web.stage == WEB_ARP) {
        uint8_t p[42] = {0};
        for (unsigned i = 0; i < 6; ++i) p[i] = 255;
        copy(p + 6,mac,6); put16(p + 12,0x806);
        put16(p + 14,1); put16(p + 16,0x800); p[18] = 6; p[19] = 4; put16(p + 20,1);
        copy(p + 22,mac,6); put32(p + 28,ip); put32(p + 38,web.hop);
        transmit(p,sizeof(p));
    } else if (web.stage == WEB_DNS) {
        web_dns_send();
    } else if (web.stage == WEB_SYN) {
        web_segment(TCP_SYN,0,0);
    } else if (web.stage == WEB_REQUEST) {
        web_segment(TCP_ACK | TCP_PSH,web.request + web.sent_offset,web.length - web.sent_offset);
    }
}

static void web_arp(const uint8_t *p, unsigned length)
{
    if (web.stage != WEB_ARP || length < 42 || get16(p + 14) != 1 || get16(p + 16) != 0x800 ||
        p[18] != 6 || p[19] != 4 || get16(p + 20) != 2 || get32(p + 28) != web.hop ||
        get32(p + 38) != ip || !equal(p + 32,mac,6)) return;
    copy(web.peer,p + 22,6);
    web.stage = web.address ? WEB_SYN : WEB_DNS; web.timer = web.retries = 0;
    web_send();
}

static void web_dns_receive(const uint8_t *h, unsigned length)
{
    const uint8_t *udp = h + 20;
    if (web.stage != WEB_DNS || get32(h + 12) != web.resolver ||
        get16(udp) != DNS_PORT || get16(udp + 2) != web.dns_local) return;
    uint32_t resolved;
    int result = dns_answer(udp + 8,length - 8,web.dns_id,web.question,web.question_size,&resolved);
    if (!result) return;
    if (result < 0) { web_end(WEB_DNS_FAILED); return; }
    web.address = resolved;
    web.hop = web_hop(resolved);
    if (!web.hop) { web_end(WEB_FAILED); return; }
    web.stage = WEB_ARP; web.timer = web.retries = 0;
    web_send();
}

static void stream_receive(const uint8_t *tcp, unsigned header, unsigned count, unsigned flags)
{
    uint32_t seq = get32(tcp + 4), ack = get32(tcp + 8);
    unsigned acknowledged = ack - web.seq;
    unsigned pending = web.stage == WEB_REQUEST ? web.length - web.sent_offset : 0;
    if (seq != web.ack || acknowledged > pending) {
        web_segment(TCP_ACK,0,0);
        return;
    }
    web.peer_window = get16(tcp + 14);
    if (acknowledged) {
        web.seq = ack;
        web.sent_offset += acknowledged;
        web.timer = web.retries = 0;
        if (web.sent_offset == web.length) web.stage = WEB_RECEIVE;
    }
    if (count > STREAM_CAPACITY - web.size) {
        web_segment(TCP_ACK,0,0);
        return;
    }
    if (count) {
        unsigned tail = (web.read_head + web.size) % STREAM_CAPACITY;
        for (unsigned i = 0; i < count; ++i)
            web.bytes[(tail + i) % STREAM_CAPACITY] = (char)tcp[header + i];
        web.size += count;
        web.ack += count;
        web.timer = web.retries = 0;
    }
    if (flags & TCP_FIN) {
        ++web.ack;
        web_segment(TCP_ACK,0,0);
        web_segment(TCP_RST | TCP_ACK,0,0);
        web_end(pending == acknowledged ? WEB_READY : WEB_FAILED);
    } else if (count) web_segment(TCP_ACK,0,0);
}

static void web_receive(const uint8_t *h, unsigned length)
{
    const uint8_t *tcp = h + 20;
    if (web.stage < WEB_SYN || length < 20 || get32(h + 12) != web.address ||
        get16(tcp) != web.port || get16(tcp + 2) != web.local) return;
    unsigned header = (tcp[12] >> 4) * 4, flags = tcp[13];
    uint32_t pseudo = get16(h + 12) + get16(h + 14) + get16(h + 16) + get16(h + 18) + 6 + length;
    if (header < 20 || header > length || checksum(tcp,length,pseudo)) return;
    uint32_t seq = get32(tcp + 4), ack = get32(tcp + 8);
    if (web.stage == WEB_SYN) {
        if (ack != web.seq + 1 || !(flags & TCP_ACK)) return;
        if (flags & TCP_RST) { web_end(WEB_FAILED); return; }
        if (!(flags & TCP_SYN)) return;
        ++web.seq; web.ack = seq + 1;
        web.timer = web.retries = 0;
        if (web.streaming) {
            web.peer_window = get16(tcp + 14);
            web.stage = WEB_RECEIVE;
            web_segment(TCP_ACK,0,0);
        } else {
            web.stage = WEB_REQUEST;
            web_send();
        }
        return;
    }
    if (flags & TCP_RST) {
        if (seq == web.ack) web_end(WEB_FAILED);
        return;
    }
    if (!(flags & TCP_ACK) || (flags & TCP_SYN)) return;
    if (web.streaming) {
        stream_receive(tcp,header,length - header,flags);
        return;
    }
    if (web.stage == WEB_REQUEST && ack == web.seq + web.length) {
        web.seq = ack;
        web.stage = WEB_RECEIVE; web.timer = web.retries = 0;
    }
    if (web.stage != WEB_RECEIVE || ack != web.seq) return;
    unsigned count = length - header;
    if (seq != web.ack) {
        web_segment(TCP_ACK,0,0);
        return;
    }
    if (count > web.limit - web.size) {
        web_segment(TCP_RST | TCP_ACK,0,0);
        web_end(WEB_LIMIT);
        return;
    }
    if (count) {
        copy((uint8_t *)web.bytes + web.size,tcp + header,count);
        web.size += count; web.ack += count; web.timer = web.retries = 0;
    }
    if (flags & TCP_FIN) {
        ++web.ack;
        web_segment(TCP_ACK,0,0);
        web_segment(TCP_RST | TCP_ACK,0,0);
        web_end(web.size ? WEB_READY : WEB_FAILED);
    } else if (count) web_segment(TCP_ACK,0,0);
}

static void web_poll(void)
{
    if (!web.stage) return;
    if (!ip || (++web.timer >= 40 && ++web.retries >= 8)) {
        web_end(web.address ? WEB_FAILED : WEB_DNS_FAILED);
    } else if (web.timer >= 40) {
        web.timer = 0;
        web_send();
    }
}

static int web_connect(uint32_t address, const char *host, uint16_t port, int streaming)
{
    if (!io || !ip || !port || (!address && !host)) return 0;
    network_web_cancel();
    web.streaming = streaming;
    web.read_head = web.sent_offset = web.length = web.peer_window = 0;
    if (host) {
        web.question_size = dns_encode(web.question,host);
        if (!web.question_size) { web_end(WEB_DNS_FAILED); return 1; }
        if (!dns_server) { web_end(WEB_DNS_FAILED); return 1; }
        address = 0;
    }
    web.address = address; web.port = port;
    web.resolver = dns_server;
    web.hop = web_hop(host ? web.resolver : address);
    if (!web.hop) return 0;
    web.local = web.local < 49152 || web.local == 65535 ? 49152 : (uint16_t)(web.local + 1);
    if (host) {
        unsigned token = dns_query_token();
        web.dns_id = (uint16_t)token;
        web.dns_local = (uint16_t)(49152 + (token >> 18));
    }
    web.seq = (uint32_t)(age * 2654435761u + web.local);
    web.ack = web.size = web.timer = web.retries = 0;
    web.state = WEB_LOADING; web.stage = WEB_ARP;
    web_send();
    return 1;
}

int network_web_get(uint32_t address, const char *host, uint16_t port, const char *request, unsigned limit)
{
    if (!limit || limit > sizeof(web.bytes)) return 0;
    unsigned length = 0;
    while (length < sizeof(web.request) && request[length]) ++length;
    if (!length || length == sizeof(web.request) || !web_connect(address,host,port,0)) return 0;
    web.length = length;
    web.limit = limit;
    copy((uint8_t *)web.request,(const uint8_t *)request,length);
    return 1;
}

int network_stream_connect(uint32_t address, const char *host, uint16_t port)
{
    return web_connect(address,host,port,1);
}

unsigned network_stream_write(const void *bytes, unsigned size)
{
    if (!web.streaming || web.stage != WEB_RECEIVE || !web.peer_window || !size) return 0;
    if (size > STREAM_SEND_MAX) size = STREAM_SEND_MAX;
    if (size > web.peer_window) size = web.peer_window;
    copy((uint8_t *)web.request,bytes,size);
    web.length = size;
    web.sent_offset = web.timer = web.retries = 0;
    web.stage = WEB_REQUEST;
    web_send();
    return size;
}

unsigned network_stream_read(void *bytes, unsigned size)
{
    if (!web.streaming) return 0;
    if (size > web.size) size = web.size;
    uint8_t *out = bytes;
    for (unsigned i = 0; i < size; ++i) out[i] = (uint8_t)web.bytes[(web.read_head + i) % STREAM_CAPACITY];
    web.read_head = (web.read_head + size) % STREAM_CAPACITY;
    unsigned previous_window = stream_window();
    web.size -= size;
    unsigned window = stream_window();
    if (web.stage >= WEB_REQUEST && window > previous_window &&
        (!previous_window || window - previous_window >= STREAM_SEND_MAX))
        web_segment(TCP_ACK,0,0);
    return size;
}

NetworkStreamState network_stream_status(void)
{
    if (!web.streaming || web.state == WEB_IDLE) return STREAM_IDLE;
    if (web.state == WEB_READY) return STREAM_CLOSED;
    if (web.state != WEB_LOADING) return STREAM_FAILED;
    return web.stage >= WEB_REQUEST ? STREAM_OPEN : STREAM_CONNECTING;
}

WebResponse network_web_response(void) { return (WebResponse){web.state,web.bytes,web.size,0}; }

void network_web_cancel(void)
{
    if (web.stage >= WEB_REQUEST) web_segment(TCP_RST | TCP_ACK,0,0);
    web_end(WEB_IDLE);
    web.size = 0;
}
