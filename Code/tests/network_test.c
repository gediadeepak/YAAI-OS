#define NETWORK_TEST
#define network_initialize fixture_initialize
#define network_poll fixture_poll
#define network_status fixture_status
#define network_address fixture_address
#define network_web_get fixture_web_get
#define network_web_response fixture_web_response
#define network_web_cancel fixture_web_cancel
#define network_stream_connect fixture_stream_connect
#define network_stream_write fixture_stream_write
#define network_stream_read fixture_stream_read
#define network_stream_status fixture_stream_status
#include "../network.c"
#define CHECK(expression) do { if (!(expression)) return __LINE__; } while (0)

static void stream_peer(uint32_t seq, uint32_t ack, unsigned flags, const char *data, unsigned count)
{
    uint8_t packet[44] = {0};
    uint8_t *tcp = packet + 20;
    put32(packet + 12,web.address); put32(packet + 16,ip);
    put16(tcp,web.port); put16(tcp + 2,web.local);
    put32(tcp + 4,seq); put32(tcp + 8,ack);
    tcp[12] = 0x50; tcp[13] = (uint8_t)flags;
    put16(tcp + 14,4096);
    if (count) copy(tcp + 20,(const uint8_t *)data,count);
    unsigned length = 20 + count;
    uint32_t pseudo = get16(packet + 12) + get16(packet + 14) + get16(packet + 16) + get16(packet + 18) + 6 + length;
    put16(tcp + 16,checksum(tcp,length,pseudo));
    web_receive(packet,length);
}

int network_test(void)
{
    uint8_t ack[262] = {0};
    ack[0] = 2; ack[1] = 1; ack[2] = 6;
    put32(ack + 4,transaction); put32(ack + 16,0x0a00020f);
    for (unsigned i = 0; i < 6; ++i) mac[i] = (uint8_t)(i + 1);
    copy(ack + 28,mac,6); put32(ack + 236,0x63825363);
    ack[240] = 53; ack[241] = 1; ack[242] = 5;
    ack[243] = 54; ack[244] = 4; put32(ack + 245,0x0a000202);
    ack[249] = 51; ack[250] = 4; put32(ack + 251,3600); ack[255] = 6; ack[256] = 4; put32(ack + 257,0x0a000203); ack[261] = 255;
    phase = 2; offered = 0x0a00020f; server = 0x0a000202; ip = 0;
    dhcp(ack,239); CHECK(!ip);
    ack[244] = 255; dhcp(ack,sizeof ack); CHECK(!ip); ack[244] = 4;
    ack[4] ^= 1; dhcp(ack,sizeof ack); CHECK(!ip); ack[4] ^= 1;
    ack[28] ^= 1; dhcp(ack,sizeof ack); CHECK(!ip); ack[28] ^= 1;
    dhcp(ack,261); CHECK(!ip); // Missing end option.
    put32(ack + 245,0x0a000203); dhcp(ack,sizeof ack); CHECK(!ip); put32(ack + 245,server);
    put32(ack + 251,0); dhcp(ack,sizeof ack); CHECK(!ip); put32(ack + 251,3600);
    dhcp(ack,sizeof ack); CHECK(ip == offered && phase == 3 && lease == 3600 && dns_server == 0x0a000203);
    CHECK(equal((const uint8_t *)address_text,(const uint8_t *)"10.0.2.15",10));
    const uint8_t sample[] = {0x45,0,0,0x14,0,0,0,0,64,1,0x66,0xe7,10,0,2,2,10,0,2,15};
    uint8_t header[20]; copy(header,sample,20); put16(header + 10,0);
    put16(header + 10,checksum(header,20,0)); CHECK(!checksum(header,20,0));
    header[19] ^= 1; CHECK(checksum(header,20,0));
    for (unsigned length = 0; length < sizeof ack; ++length) dhcp(ack,length);
    static Descriptor ring[8];
    static uint8_t buffers[8][2048];
    transmit_ring = ring; transmit_index = 0;
    for (unsigned i = 0; i < 8; ++i) transmit_buffers[i] = buffers[i];
    uint8_t arp[42] = {0};
    const uint8_t peer[] = {0x52,0x54,0,0x12,0x34,0x56};
    copy(arp + 6,peer,6); put16(arp + 12,0x806); put16(arp + 14,1);
    put16(arp + 16,0x800); arp[18] = 6; arp[19] = 4; put16(arp + 20,1);
    copy(arp + 22,peer,6); put32(arp + 28,server); put32(arp + 38,ip);
    incoming(arp,41); CHECK(!transmit_index);
    incoming(arp,42); CHECK(transmit_index == 1 && ring[0].flags == 0x8300);
    CHECK(equal(buffers[0],peer,6) && equal(buffers[0] + 22,mac,6));
    CHECK(get16(buffers[0] + 20) == 2 && get32(buffers[0] + 28) == ip && get32(buffers[0] + 38) == server);
    uint8_t ping[42] = {0};
    copy(ping + 6,peer,6); put16(ping + 12,0x800);
    ping[14] = 0x45; put16(ping + 16,28); ping[22] = 64; ping[23] = 1;
    put32(ping + 26,server); put32(ping + 30,ip);
    put16(ping + 24,checksum(ping + 14,20,0)); ping[34] = 8;
    put16(ping + 36,checksum(ping + 34,8,0));
    incoming(ping,42); CHECK(transmit_index == 2 && !buffers[1][34]);
    CHECK(!checksum(buffers[1] + 14,20,0) && !checksum(buffers[1] + 34,8,0));
    CHECK(get32(buffers[1] + 26) == ip && get32(buffers[1] + 30) == server);
    ping[41] ^= 1; incoming(ping,42); CHECK(transmit_index == 2);
    // Resolve an HTTP hostname through DHCP DNS before opening TCP.
    io = 1;
    CHECK(network_web_get(0,"Example.test",80,"GET / HTTP/1.0\r\nHost: Example.test\r\n\r\n",WEB_PAGE_LIMIT));
    CHECK(web.stage == WEB_ARP && get32(buffers[2] + 38) == dns_server);
    put16(arp + 20,2); put32(arp + 28,dns_server); copy(arp + 32,mac,6);
    incoming(arp,sizeof arp);
    CHECK(web.stage == WEB_DNS && get16(buffers[3] + 36) == DNS_PORT);
    const uint8_t *query = buffers[3] + 42;
    unsigned query_size = get16(buffers[3] + 38) - 8;
    CHECK(get16(query + 2) == 0x0100 && query[13] == 'e');

    uint8_t reply[128] = {0};
    copy(reply,buffers[3],42);
    put32(reply + 26,dns_server); put32(reply + 30,ip);
    put16(reply + 34,DNS_PORT); put16(reply + 36,web.dns_local);
    put16(reply + 40,0);
    uint8_t *dns = reply + 42;
    copy(dns,query,query_size);
    put16(dns + 2,0x8180); put16(dns + 6,2);
    uint8_t *rr = dns + query_size;
    put16(rr,0xc00c); put16(rr + 2,5); put16(rr + 4,1);
    unsigned alias_size = dns_encode(rr + 12,"origin.test");
    CHECK(alias_size);
    put16(rr + 10,alias_size);
    unsigned alias_at = query_size + 12;
    rr += 12 + alias_size;
    put16(rr,0xc000 | alias_at); put16(rr + 2,1); put16(rr + 4,1); put16(rr + 10,4);
    put32(rr + 12,0x0a00022a);
    unsigned reply_size = (unsigned)(rr + 16 - reply);
    put16(reply + 16,reply_size - 14); put16(reply + 38,reply_size - 34);
    put16(reply + 24,0); put16(reply + 24,checksum(reply + 14,20,0));

    dns[1] ^= 1; incoming(reply,reply_size); CHECK(web.stage == WEB_DNS); dns[1] ^= 1;
    dns[13] ^= 1; incoming(reply,reply_size); CHECK(web.stage == WEB_DNS); dns[13] ^= 1;
    incoming(reply,reply_size - 1); CHECK(web.stage == WEB_DNS);
    incoming(reply,reply_size);
    CHECK(web.stage == WEB_ARP && web.address == 0x0a00022a && get32(buffers[4] + 38) == web.address);
    put32(arp + 28,web.address);
    incoming(arp,sizeof arp);
    CHECK(web.stage == WEB_SYN && get16(buffers[5] + 36) == 80);
    network_web_cancel();
    // Exchange multiple binary messages on one connection, including a partial ACK.
    for (unsigned i = 0; i < 8; ++i) ring[i].flags = 0;
    CHECK(network_stream_connect(0x0a00022a,0,443));
    CHECK(network_stream_status() == STREAM_CONNECTING && !network_stream_write("a",1));
    incoming(arp,sizeof arp);
    stream_peer(500,web.seq + 1,TCP_SYN | TCP_ACK,0,0);
    CHECK(network_stream_status() == STREAM_OPEN);
    CHECK(network_stream_write("a\0b",3) == 3);
    CHECK(!network_stream_write("x",1));
    stream_peer(501,web.seq + 1,TCP_ACK,"w\0",2);
    CHECK(web.sent_offset == 1 && network_stream_status() == STREAM_OPEN);
    for (unsigned i = 0; i < 8; ++i) ring[i].flags = 0;
    unsigned retransmit = transmit_index;
    for (unsigned i = 0; i < 40; ++i) web_poll();
    CHECK(transmit_index == ((retransmit + 1) & 7));
    CHECK(buffers[retransmit][54] == 0 && buffers[retransmit][55] == 'b');
    uint8_t stream_data[4];
    CHECK(network_stream_read(stream_data,1) == 1 && stream_data[0] == 'w');
    stream_peer(503,web.seq + 2,TCP_ACK,"x",1);
    CHECK(network_stream_read(stream_data,4) == 2 && stream_data[0] == 0 && stream_data[1] == 'x');
    CHECK(network_stream_write("ok",2) == 2);
    stream_peer(504,web.seq + 2,TCP_ACK | TCP_FIN,"yz",2);
    CHECK(network_stream_status() == STREAM_CLOSED && !network_stream_write("x",1));
    CHECK(network_stream_read(stream_data,4) == 2 && stream_data[0] == 'y' && stream_data[1] == 'z');
    network_web_cancel();
    CHECK(network_stream_status() == STREAM_IDLE);
    dns_server = 0;
    CHECK(network_web_get(0,"example.test",80,"GET / HTTP/1.0\r\n\r\n",WEB_PAGE_LIMIT));
    CHECK(network_web_response().state == WEB_DNS_FAILED);
    return 0;
}
