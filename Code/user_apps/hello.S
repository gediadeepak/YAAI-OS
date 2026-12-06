.global _start
.section .text
_start:
    lea message(%rip),%rdi
    mov $message_end-message,%rsi
    mov $1,%rax
    int $0x80
    mov $2,%rax
    mov $7,%rdi
    int $0x80
    ud2
message:
    .ascii "Hello from a separate ELF app on disk!\n"
message_end:
