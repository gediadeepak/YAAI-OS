// A single IPv4 lookup using the recursive resolver advertised by DHCP.
enum { DNS_PORT = 53, DNS_NAME_SIZE = 255, DNS_HEADER = 12, DNS_MAX_ANSWERS = 64 };

static unsigned dns_encode(uint8_t *out, const char *host)
{
    unsigned used = 0;
    while (*host) {
        if (used >= DNS_NAME_SIZE - 2) return 0;
        unsigned label = used++;
        while (*host && *host != '.') {
            char c = *host++;
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') ||
                used - label > 63 || used >= DNS_NAME_SIZE - 1) return 0;
            out[used++] = (uint8_t)c;
        }
        if (used == label + 1 || out[label + 1] == '-' || out[used - 1] == '-') return 0;
        out[label] = (uint8_t)(used - label - 1);
        if (*host) ++host;
    }
    if (!used) return 0;
    out[used++] = 0;
    return used;
}

static unsigned dns_name(const uint8_t *packet, unsigned size, unsigned *offset, uint8_t *out)
{
    unsigned pos = *offset, used = 0;
    int jumped = 0;
    while (pos < size) {
        unsigned length = packet[pos++];
        if ((length & 0xc0) == 0xc0) {
            if (pos >= size) return 0;
            unsigned target = ((length & 63) << 8) | packet[pos++];
            // Compression references earlier names.
            if (target >= pos - 2) return 0;
            if (!jumped) *offset = pos;
            jumped = 1;
            size = pos - 2;
            pos = target;
            continue;
        }
        if (length > 63 || length > size - pos || used + length >= DNS_NAME_SIZE) return 0;
        out[used++] = (uint8_t)length;
        if (!length) {
            if (!jumped) *offset = pos;
            return used;
        }
        while (length--) {
            uint8_t c = packet[pos++];
            out[used++] = c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
        }
    }
    return 0;
}

static int dns_ipv4(uint32_t value)
{
    return (value >> 24) > 0 && (value >> 24) < 224;
}

// Returns zero for an unrelated or malformed reply and -1 for a lookup failure.
static int dns_answer(const uint8_t *packet, unsigned size, uint16_t id,
                      const uint8_t *question, unsigned question_size, uint32_t *address)
{
    if (size < DNS_HEADER || get16(packet) != id || (get16(packet + 2) & 0xf800) != 0x8000 ||
        get16(packet + 4) != 1) return 0;
    uint8_t name[DNS_NAME_SIZE], wanted[DNS_NAME_SIZE];
    unsigned offset = DNS_HEADER;
    unsigned length = dns_name(packet,size,&offset,name);
    if (length != question_size || !equal(name,question,length) || size - offset < 4 ||
        get32(packet + offset) != 0x00010001) return 0;
    unsigned count = get16(packet + 6), answers = offset + 4;
    if ((get16(packet + 2) & 0x020f) || !count || count > DNS_MAX_ANSWERS) return -1;

    copy(wanted,question,question_size);
    unsigned wanted_size = question_size;
    for (unsigned depth = 0; depth < 8; ++depth) {
        offset = answers;
        int alias = 0;
        for (unsigned i = 0; i < count; ++i) {
            length = dns_name(packet,size,&offset,name);
            if (!length || size - offset < 10) return 0;
            unsigned type = get16(packet + offset), class = get16(packet + offset + 2);
            unsigned data_size = get16(packet + offset + 8);
            offset += 10;
            if (data_size > size - offset) return 0;
            if (class == 1 && length == wanted_size && equal(name,wanted,length)) {
                if (type == 1 && data_size == 4 && dns_ipv4(get32(packet + offset))) {
                    *address = get32(packet + offset);
                    return 1;
                }
                if (type == 5) {
                    unsigned next = offset;
                    wanted_size = dns_name(packet,size,&next,wanted);
                    if (!wanted_size || next != offset + data_size) return 0;
                    alias = 1;
                    break;
                }
            }
            offset += data_size;
        }
        if (!alias) break;
    }
    return -1;
}
