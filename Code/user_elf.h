#ifndef YAAI_USER_ELF_H
#define YAAI_USER_ELF_H
#include <stdint.h>
#define USER_IMAGE_BASE UINT64_C(0x0000400000000000)
enum { USER_ELF_MAX = 16384, USER_CODE_MAX = 4096 };
typedef struct { const uint8_t *code; unsigned file_size, memory_size, entry; } UserElf;
// Restricted static ELF64 ABI: one RX segment at USER_IMAGE_BASE, no dynamic loader.
int user_elf_decode(const void *bytes, unsigned size, UserElf *out);
#endif
