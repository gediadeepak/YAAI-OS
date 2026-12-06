.global _start
.section .text
_start:
    sub $3584,%rsp
    mov %rsp,%rbp
    mov %rsp,%rdi
    xor %eax,%eax
    mov $448,%rcx
    rep stosq
    lea filename(%rip),%rsi
    lea 1152(%rbp),%rdi
    mov $filename_end-filename,%rcx
    rep movsb
    movl $filename_end-filename,1248(%rbp)
    xor %r12,%r12
    xor %r13,%r13
    xor %r14,%r14
    movb $0,1216(%rbp)
    lea filename(%rip),%rdi
    mov $filename_end-filename,%rsi
    mov $7,%rdx
    mov $3,%rax
    int $0x80
    test %rax,%rax
    js failure
    mov %rax,%r13
    mov %r13,%rdi
    mov %rbp,%rsi
    mov $1024,%rdx
    xor %r10,%r10
    mov $4,%rax
    int $0x80
    test %rax,%rax
    js failure
    cmp $1024,%rdx
    ja too_large
    mov %rax,%r12
    xor %rdi,%rdi
    lea ping(%rip),%rsi
    mov $4,%rdx
    mov $7,%rax
    int $0x80
    cmp $4,%rax
    jne failure
connect:
    lea 1088(%rbp),%rdi
    mov $64,%rsi
    mov $8,%rax
    int $0x80
    cmp $-11,%rax
    je connect_yield
    cmp $4,%rax
    jne failure
    test %rdx,%rdx
    jne failure
    cmpl $0x474e4f50,1088(%rbp)
    jne failure
    lea title(%rip),%rdi
    mov $title_end-title,%rsi
    mov $11,%rax
    int $0x80
    test %rax,%rax
    js window_optional
    movl $1,1224(%rbp)
window_optional:
    call render
    jmp input
connect_yield:
    mov $9,%rax
    int $0x80
    jmp connect
input:
    lea 1088(%rbp),%rdi
    mov $64,%rsi
    mov $8,%rax
    int $0x80
    cmp $-11,%rax
    je input_yield
    test %rdx,%rdx
    jne input
    cmp $8,%rax
    je gui_event
    cmp $1,%rax
    jne input
    movzbl 1088(%rbp),%eax
key_event:
    cmpb $1,1217(%rbp)
    je name_key
    cmpb $2,1217(%rbp)
    je confirm_key
    cmp $27,%al
    je escape
    movb $0,1216(%rbp)
    cmp $6,%al
    je save
    cmp $8,%al
    je erase
    cmp $10,%al
    je append
    cmp $32,%al
    jb input
    cmp $126,%al
    ja input
append:
    cmp $1024,%r12
    jae full
    mov %al,(%rbp,%r12)
    inc %r12
    mov $1,%r14
    call render
    jmp input
erase:
    test %r12,%r12
    je input
    dec %r12
    mov $1,%r14
    call render
    jmp input
save:
    mov %r13,%rdi
    mov %rbp,%rsi
    mov %r12,%rdx
    mov $5,%rax
    int $0x80
    mov $2,%r14
    cmp %r12,%rax
    jne save_done
    xor %r14,%r14
save_done:
    cmpb $0,1218(%rbp)
    je save_render
    test %r14,%r14
    je pending
    movb $0,1218(%rbp)
    movb $0,1217(%rbp)
save_render:
    call render
    jmp input
full:
    mov $3,%r14
    call render
    jmp input
input_yield:
    mov $9,%rax
    int $0x80
    jmp input
escape:
    test %r14,%r14
    je close
    cmpl $0,1224(%rbp)
    je legacy_escape
    movb $1,1218(%rbp)
    jmp ask
legacy_escape:
    test %r14,%r14
    je close
    cmpb $1,1216(%rbp)
    je close
    movb $1,1216(%rbp)
    lea confirm(%rip),%rdi
    mov $confirm_end-confirm,%rsi
    call write
    jmp input
close:
    mov %r13,%rdi
    mov $6,%rax
    int $0x80
    lea bye(%rip),%rdi
    mov $bye_end-bye,%rsi
    call write
    xor %rdi,%rdi
    mov $2,%rax
    int $0x80
    ud2
too_large:
    lea large(%rip),%rdi
    mov $large_end-large,%rsi
    jmp error_text
failure:
    lea error(%rip),%rdi
    mov $error_end-error,%rsi
error_text:
    call write
    mov %r13,%rdi
    mov $6,%rax
    int $0x80
    mov $1,%rdi
    mov $2,%rax
    int $0x80
    ud2
render:
    cmpl $0,1224(%rbp)
    jne gui_render
    lea header(%rip),%rdi
    mov $header_end-header,%rsi
    call write
    lea saved(%rip),%rdi
    mov $saved_end-saved,%rsi
    test %r14,%r14
    je status
    lea dirty(%rip),%rdi
    mov $dirty_end-dirty,%rsi
    cmp $1,%r14
    je status
    lea save_error(%rip),%rdi
    mov $save_error_end-save_error,%rsi
    cmp $2,%r14
    je status
    lea limit(%rip),%rdi
    mov $limit_end-limit,%rsi
status:
    call write
    mov %rbp,%rdi
    mov %r12,%rsi
    call write
    ret

gui_event:
    mov 1088(%rbp),%eax
    cmp $3,%eax
    je escape
    cmp $1,%eax
    je gui_key
    cmp $2,%eax
    jne input
    mov 1092(%rbp),%eax
    cmp $1,%eax
    je request_open
    cmp $2,%eax
    je save
    cmp $4,%eax
    je perform_open
    cmp $5,%eax
    je save
    cmp $6,%eax
    je pending
    cmp $7,%eax
    je cancel
    jmp input
gui_key:
    mov 1092(%rbp),%eax
    jmp key_event
confirm_key:
    cmp $6,%al
    je save
    cmp $27,%al
    je cancel
    jmp input
request_open:
    test %r14,%r14
    je enter_open
    movb $2,1218(%rbp)
ask:
    movb $2,1217(%rbp)
    call render
    jmp input
pending:
    movzbl 1218(%rbp),%eax
    movb $0,1218(%rbp)
    movb $0,1217(%rbp)
    cmp $1,%eax
    je close
enter_open:
    lea 1152(%rbp),%rsi
    lea 1184(%rbp),%rdi
    mov $32,%rcx
    rep movsb
    mov 1248(%rbp),%eax
    mov %eax,1220(%rbp)
    movb $1,1217(%rbp)
    movb $0,1219(%rbp)
    call render
    jmp input
cancel:
    movb $0,1217(%rbp)
    movb $0,1218(%rbp)
    call render
    jmp input
name_key:
    cmp $27,%al
    je cancel
    cmp $10,%al
    je perform_open
    mov 1220(%rbp),%ecx
    cmp $8,%al
    je name_erase
    cmp $31,%ecx
    jae input
    cmp $46,%al
    je name_append
    cmp $45,%al
    je name_append
    cmp $95,%al
    je name_append
    cmp $48,%al
    jb input
    cmp $57,%al
    jbe name_append
    cmp $65,%al
    jb input
    cmp $90,%al
    jbe name_append
    cmp $97,%al
    jb input
    cmp $122,%al
    ja input
name_append:
    mov %al,1184(%rbp,%rcx)
    inc %ecx
    mov %ecx,1220(%rbp)
    call render
    jmp input
name_erase:
    test %ecx,%ecx
    je input
    dec %ecx
    mov %ecx,1220(%rbp)
    call render
    jmp input
perform_open:
    lea 1184(%rbp),%rdi
    mov 1220(%rbp),%esi
    mov $3,%rdx
    mov $3,%rax
    int $0x80
    test %rax,%rax
    js open_error
    mov %rax,1232(%rbp)
    mov %rax,%rdi
    lea 1552(%rbp),%rsi
    mov $1024,%rdx
    xor %r10,%r10
    mov $4,%rax
    int $0x80
    test %rax,%rax
    js open_read_error
    cmp $1024,%rdx
    ja open_read_error
    mov %rax,1240(%rbp)
    xor %ecx,%ecx
check_text:
    cmp %rax,%rcx
    jae commit_open
    movzbl 1552(%rbp,%rcx),%edx
    cmp $10,%edx
    je next_text
    cmp $32,%edx
    jb open_read_error
    cmp $126,%edx
    ja open_read_error
next_text:
    inc %ecx
    jmp check_text
commit_open:
    mov %r13,%rdi
    mov $6,%rax
    int $0x80
    mov 1232(%rbp),%r13
    mov 1240(%rbp),%r12
    lea 1552(%rbp),%rsi
    mov %rbp,%rdi
    mov %r12,%rcx
    rep movsb
    lea 1184(%rbp),%rsi
    lea 1152(%rbp),%rdi
    mov $32,%rcx
    rep movsb
    mov 1220(%rbp),%eax
    mov %eax,1248(%rbp)
    xor %r14,%r14
    movb $0,1217(%rbp)
    call render
    jmp input
open_read_error:
    mov 1232(%rbp),%rdi
    mov $6,%rax
    int $0x80
open_error:
    movb $1,1219(%rbp)
    call render
    jmp input

write:
    push %rbx
    push %r9
    mov %rdi,%rbx
    mov %rsi,%r9
write_next:
    test %r9,%r9
    je write_done
    mov %r9,%r8
    cmp $120,%r8
    jbe write_chunk
    mov $120,%r8
write_chunk:
    mov %rbx,%rdi
    mov %r8,%rsi
    mov $1,%rax
    int $0x80
    cmp %r8,%rax
    je written
    mov $9,%rax
    int $0x80
    jmp write_next
written:
    add %r8,%rbx
    sub %r8,%r9
    jmp write_next
write_done:
    pop %r9
    pop %rbx
    ret
filename:.ascii "user-note.txt"
filename_end:
ping:.ascii "PING"
header:.ascii "\fYAAI Notes | independent app | IPC connected\nuser-note.txt | F6 Save | Esc Close\n"
header_end:
saved:.ascii "[Saved]\n\n"
saved_end:
dirty:.ascii "[Unsaved]\n\n"
dirty_end:
save_error:.ascii "[Save failed - F6 to retry]\n\n"
save_error_end:
limit:.ascii "[1024-byte limit - Backspace to edit]\n\n"
limit_end:
confirm:.ascii "\nUnsaved changes. F6 to save, Esc again to discard.\n"
confirm_end:
bye:.ascii "\nNotes closed.\n"
bye_end:
large:.ascii "\nNotes: file exceeds 1024 bytes; original preserved.\n"
large_end:
error:.ascii "\nNotes: storage/service error; no document saved.\n"
error_end:


.set FRAME,1280
.set TEXT,1552
gui_render:
    lea FRAME(%rbp),%rdi
    xor %eax,%eax
    mov $1424,%rcx
    rep stosb
    lea normal_frame(%rip),%rsi
    cmpb $1,1217(%rbp)
    jne not_open_frame
    lea open_frame(%rip),%rsi
not_open_frame:
    cmpb $2,1217(%rbp)
    jne frame_chosen
    lea confirm_frame(%rip),%rsi
frame_chosen:
    lea FRAME(%rbp),%rdi
    mov $176,%rcx
    rep movsb
    cmpb $1,1217(%rbp)
    je draw_open
    cmpb $2,1217(%rbp)
    je draw_confirm
    lea open_word(%rip),%rsi
    lea TEXT(%rbp),%rdi
    mov $4,%rcx
    rep movsb
    lea save_word(%rip),%rsi
    lea TEXT+8(%rbp),%rdi
    mov $4,%rcx
    rep movsb
    lea 1152(%rbp),%rsi
    lea TEXT+32(%rbp),%rdi
    mov 1248(%rbp),%ecx
    mov %ecx,FRAME+108(%rbp)
    rep movsb
    lea saved(%rip),%rsi
    mov $saved_end-saved,%ecx
    test %r14,%r14
    je status_chosen
    lea dirty(%rip),%rsi
    mov $dirty_end-dirty,%ecx
    cmp $1,%r14
    je status_chosen
    lea save_error(%rip),%rsi
    mov $save_error_end-save_error,%ecx
    cmp $2,%r14
    je status_chosen
    lea limit(%rip),%rsi
    mov $limit_end-limit,%ecx
status_chosen:
    lea TEXT+64(%rbp),%rdi
    mov %ecx,FRAME+140(%rbp)
    rep movsb
    mov %rbp,%rsi
    lea TEXT+128(%rbp),%rdi
    mov %r12,%rcx
    mov %ecx,FRAME+172(%rbp)
    rep movsb
    jmp present
draw_open:
    lea open_strings(%rip),%rsi
    lea TEXT(%rbp),%rdi
    mov $open_strings_end-open_strings,%rcx
    rep movsb
    lea 1184(%rbp),%rsi
    lea TEXT+128(%rbp),%rdi
    mov 1220(%rbp),%ecx
    mov %ecx,FRAME+76(%rbp)
    rep movsb
    cmpb $0,1219(%rbp)
    je present
    lea open_problem(%rip),%rsi
    lea TEXT+64(%rbp),%rdi
    mov $open_problem_end-open_problem,%rcx
    mov %ecx,FRAME+172(%rbp)
    rep movsb
    jmp present
draw_confirm:
    lea confirm_strings(%rip),%rsi
    lea TEXT(%rbp),%rdi
    mov $confirm_strings_end-confirm_strings,%rcx
    rep movsb
present:
    lea FRAME(%rbp),%rdi
    mov $1424,%rsi
    mov $12,%rax
    int $0x80
    ret
.macro CMD type,id,x,y,w,h,offset,length
    .long \type,\id,\x,\y,\w,\h,\offset,\length
.endm
normal_frame:
    .long 1,5,0,0
    CMD 2,1,24,16,96,38,0,4
    CMD 2,2,132,16,96,38,8,4
    CMD 1,0,24,72,700,24,32,0
    CMD 1,0,24,104,700,24,64,0
    CMD 3,0,24,144,720,260,128,0
open_frame:
    .long 1,5,0,0
    CMD 1,0,24,20,700,24,0,13
    CMD 3,0,24,64,600,44,128,0
    CMD 2,4,24,132,96,38,16,4
    CMD 2,7,132,132,108,38,24,6
    CMD 1,0,24,192,700,48,64,open_help_end-open_help
confirm_frame:
    .long 1,5,0,0
    CMD 1,0,24,20,700,24,0,15
    CMD 1,0,24,64,700,48,32,29
    CMD 2,5,24,140,96,38,64,4
    CMD 2,6,132,140,120,38,72,7
    CMD 2,7,264,140,108,38,88,6
title:.ascii "YAAI Notes"
title_end:
open_word:.ascii "Open"
save_word:.ascii "Save"
open_strings:
    .ascii "Open document"
    .zero 3
    .ascii "Open"
    .zero 4
    .ascii "Cancel"
    .zero 34
open_help:.ascii "Type a root filename, then Open or Enter"
open_help_end:
open_strings_end:
confirm_strings:
    .ascii "Unsaved changes"
    .zero 17
    .ascii "Save edits before continuing?"
    .zero 3
    .ascii "Save"
    .zero 4
    .ascii "Discard"
    .zero 9
    .ascii "Cancel"
confirm_strings_end:
open_problem:.ascii "Cannot open: text must be ASCII/LF, at most 1024 bytes"
open_problem_end:
