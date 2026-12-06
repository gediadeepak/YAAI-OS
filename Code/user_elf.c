#include "user_elf.h"
#include <stddef.h>
static uint16_t u16(const uint8_t *p) { return p[0] | (uint16_t)p[1]<<8; }
static uint32_t u32(const uint8_t *p) { return u16(p) | (uint32_t)u16(p+2)<<16; }
static uint64_t u64(const uint8_t *p) { return u32(p) | (uint64_t)u32(p+4)<<32; }
int user_elf_decode(const void *bytes, unsigned size, UserElf *out) {
    if (out) *out=(UserElf){0};
    if (!bytes || !out || size<64 || size>USER_ELF_MAX) return 0;
    const uint8_t *b=bytes;
    if (b[0]!=127 || b[1]!='E' || b[2]!='L' || b[3]!='F' ||
        b[4]!=2 || b[5]!=1 || b[6]!=1 || b[7]!=0 || b[8]!=0 ||
        u16(b+16)!=2 || u16(b+18)!=62 || u32(b+20)!=1 || u32(b+48)!=0 ||
        u16(b+52)!=64 || u16(b+54)!=56) return 0;
    uint64_t ph=u64(b+32), entry=u64(b+24);
    unsigned count=u16(b+56), loads=0;
    if (!count || count>8 || ph<64 || ph>size || count>(size-ph)/56) return 0;
    UserElf image={0};
    for (unsigned i=0;i<count;++i) {
        const uint8_t *p=b+ph+i*56;
        uint32_t type=u32(p), flags=u32(p+4);
        if (type==0) continue;
        if (type==0x6474e551u) { if (flags!=6) return 0; continue; } // Non-executable stack only.
        if (type!=1 || ++loads!=1 || flags!=5) return 0;
        uint64_t offset=u64(p+8), address=u64(p+16), file=u64(p+32), memory=u64(p+40), align=u64(p+48);
        if (address!=USER_IMAGE_BASE || !file || file>memory || memory>USER_CODE_MAX ||
            offset>size || file>size-offset || (align!=1 && align!=4096) ||
            (align>1 && offset%align!=address%align) ||
            entry<address || entry-address>=file) return 0;
        image=(UserElf){b+offset,(unsigned)file,(unsigned)memory,(unsigned)(entry-address)};
    }
    if (loads!=1) return 0;
    *out=image; return 1;
}
