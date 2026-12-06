 .text
.macro SAVE_REGISTERS
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
.endm
.macro RESTORE_REGISTERS
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax
.endm
.globl user_resume
user_resume:
    pushq %rbp
    pushq %rbx
    pushq %rsi
    pushq %rdi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp,user_saved_rsp(%rip)
    fxsave64 user_kernel_fx(%rip)
    fxrstor64 160(%rcx)
    movw 152(%rcx),%ax
    movw %ax,%ds
    movw %ax,%es
    pushq 152(%rcx)
    pushq 144(%rcx)
    pushq 136(%rcx)
    pushq 128(%rcx)
    pushq 120(%rcx)
    movq 0(%rcx),%r15
    movq 8(%rcx),%r14
    movq 16(%rcx),%r13
    movq 24(%rcx),%r12
    movq 32(%rcx),%r11
    movq 40(%rcx),%r10
    movq 48(%rcx),%r9
    movq 56(%rcx),%r8
    movq 64(%rcx),%rdi
    movq 72(%rcx),%rsi
    movq 80(%rcx),%rbp
    movq 88(%rcx),%rbx
    movq 96(%rcx),%rdx
    movq 112(%rcx),%rax
    movq 104(%rcx),%rcx
    iretq

.globl user_kernel_return
user_kernel_return:
    cli
    fxrstor64 user_kernel_fx(%rip)
    movq user_saved_rsp(%rip),%rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rdi
    popq %rsi
    popq %rbx
    popq %rbp
    retq

.globl user_interrupt_entry
user_interrupt_entry:
    cld
    SAVE_REGISTERS
    movq %rsp,%r12
    movq user_active_fx(%rip),%rax
    fxsave64 (%rax)
    fxrstor64 user_kernel_fx(%rip)
    movq %r12,%rcx
    andq $-16,%rsp
    subq $32,%rsp
    call user_process_syscall
    testl %eax,%eax
    jnz user_kernel_return
    movq user_active_fx(%rip),%rax
    fxrstor64 (%rax)
    movq %r12,%rsp
    RESTORE_REGISTERS
    iretq

.globl user_timer_entry
user_timer_entry:
    cld
    SAVE_REGISTERS
    movq %rsp,%r12
    testb $3,128(%r12)
    jz kernel_timer_probe
    movq user_active_fx(%rip),%rax
    fxsave64 (%rax)
    fxrstor64 user_kernel_fx(%rip)
    movq %r12,%rcx
    andq $-16,%rsp
    subq $32,%rsp
    call user_process_timer
    jmp user_kernel_return
kernel_timer_probe:
    // The bounded timer probe interrupts kernel C code, so preserve its FP state too.
    andq $-16,%rsp
    subq $544,%rsp
    fxsave64 32(%rsp)
    movq %r12,%rcx
    call user_process_timer
    fxrstor64 32(%rsp)
    movq %r12,%rsp
    RESTORE_REGISTERS
    iretq

.section .rdata,"dr"
.globl user_demo_start
.globl user_demo_end
user_demo_start:
    cmpq $8,%rdi
    je task_counter
    cmpq $9,%rdi
    je task_busy_loop
    testq %rdi,%rdi
    je demo_hello
    cmpq $1,%rdi
    je demo_crash
    cmpq $2,%rdi
    je demo_kernel_read
    cmpq $3,%rdi
    je demo_code_write
    cmpq $4,%rdi
    je demo_stack_execute
    cmpq $5,%rdi
    je demo_bad_pointer
    cmpq $7,%rdi
    je demo_privileged
    movq $999,%rax
    int $0x80
    cmpq $-38,%rax
    jne demo_crash
    jmp demo_exit
demo_hello:
    leaq demo_message(%rip),%rdi
    movq $demo_message_end-demo_message,%rsi
    movq $1,%rax
    int $0x80
    cmpq $demo_message_end-demo_message,%rax
    jne demo_crash
demo_exit:
    movq $2,%rax
    xorq %rdi,%rdi
    int $0x80
demo_privileged:
    cli
    jmp demo_crash
demo_crash:
    ud2
demo_kernel_read:
    movq (%rsi),%rax
    jmp demo_crash
demo_code_write:
    leaq demo_hello(%rip),%rax
    movb $0,(%rax)
    jmp demo_crash
demo_stack_execute:
    subq $8,%rsp
    movb $0xc3,(%rsp)
    jmp *%rsp
demo_bad_pointer:
    movq %rsi,%rdi
    movq $8,%rsi
    movq $1,%rax
    int $0x80
    cmpq $-1,%rax
    jne demo_crash
    jmp demo_exit

task_counter:
    subq $16,%rsp
    movq $0,(%rsp)
    pcmpeqd %xmm6,%xmm6
task_count_loop:
    incq %r12
    incq (%rsp)
    cmpq (%rsp),%r12
    jne demo_crash
    pmovmskb %xmm6,%eax
    cmpl $65535,%eax
    jne demo_crash
    jmp task_count_loop
task_busy_loop:
    pxor %xmm6,%xmm6
task_spin:
    incq %r13
    pmovmskb %xmm6,%eax
    testl %eax,%eax
    jne demo_crash
    jmp task_spin

demo_message:
    .ascii "Hello from user space\n"
demo_message_end:
user_demo_end:
.bss
.balign 8
user_saved_rsp:
    .quad 0
