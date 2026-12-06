#include "user_process.h"
#include "user_elf.h"
#include "user_services.h"
#include "user_window.h"
#include "memory.h"
#include "screen.h"
#include <stddef.h>
#include <string.h>

#define USER_BASE USER_IMAGE_BASE
#define PAGE_ADDRESS 0x000ffffffffff000ULL
enum { PAGE_COUNT = 6, CODE_PAGE = 4, STACK_PAGE = 5, TASK_COUNT = 4, TIMER_VECTOR = 32 };
typedef struct __attribute__((packed)) { uint16_t limit; uint64_t address; } DescriptorTable;
typedef struct __attribute__((packed)) {
    uint32_t reserved;
    uint64_t rsp[3], reserved2, ist[7], reserved3;
    uint16_t reserved4, iomap;
} TaskState;
typedef struct __attribute__((packed)) {
    uint16_t low, selector;
    uint8_t ist, attributes;
    uint16_t middle;
    uint32_t high, reserved;
} Gate;
// Same order as the register pushes in user_entry.S, followed by the IRET frame.
typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8, rdi, rsi, rbp, rbx, rdx, rcx, rax;
    uint64_t rip, cs, flags, rsp, ss;
    _Alignas(16) unsigned char fx[512];
} UserContext;
typedef struct {
    uint64_t pages[PAGE_COUNT];
    UserContext context;
    UserProcessResult result;
    unsigned id, demo, state;
    uint64_t quanta;
    UserFiles files;
    UserMailbox mailbox;
} UserTask;
_Static_assert(sizeof(TaskState) == 104, "64-bit TSS layout");
_Static_assert(sizeof(Gate) == 16, "64-bit interrupt gate");
_Static_assert(offsetof(UserContext,fx) == 160, "Assembly user context layout");

static _Alignas(16) uint64_t gdt[8192];
static TaskState task_state;
static _Alignas(16) unsigned char entry_stack[16384];
static UserTask tasks[TASK_COUNT], probe;
static UserTask *active;
static unsigned next_id, next_task;
static volatile int timer_seen;
static int timer_checked, timer_available;
static const uint64_t kernel_probe = 0x594141494b45524eULL;
extern const unsigned char user_demo_start[], user_demo_end[];
extern void user_interrupt_entry(void), user_timer_entry(void);
extern void user_resume(const UserContext *context);
// Assembly saves the kernel's FP/SSE state before each entry and restores it on return.
_Alignas(16) unsigned char user_kernel_fx[512];
unsigned char *user_active_fx;

static void out8(uint16_t port, uint8_t value) {
    __asm__ volatile("outb %0,%1" :: "a"(value), "Nd"(port));
}
static uint64_t msr_read(unsigned number) {
    uint32_t low, high;
    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(number));
    return (uint64_t)high << 32 | low;
}
static void msr_write(unsigned number,uint64_t value) {
    __asm__ volatile("wrmsr" :: "c"(number), "a"((uint32_t)value), "d"((uint32_t)(value >> 32)));
}
static uint64_t efer_read(void) {
    uint32_t low, high;
    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(0xc0000080u));
    return (uint64_t)high << 32 | low;
}
static void efer_write(uint64_t value) {
    __asm__ volatile("wrmsr" :: "c"(0xc0000080u), "a"((uint32_t)value), "d"((uint32_t)(value >> 32)));
}
static void release_pages(UserTask *app) {
    memset(&app->files,0,sizeof(app->files));
    memset(&app->mailbox,0,sizeof(app->mailbox));
    for (unsigned i = 0; i < PAGE_COUNT; ++i) {
        if (app->pages[i]) memory_free_page(app->pages[i]);
        app->pages[i] = 0;
    }
}
static int supported(void) {
    uint64_t flags, cr4;
    __asm__ volatile("pushfq; popq %0; mov %%cr4,%1" : "=r"(flags), "=r"(cr4));
    if ((flags & 0x200) || (cr4 & (1u << 12)) || !(cr4 & (1u << 9))) return 0;
    unsigned a = 0x80000001u, b, c, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    return (d & (1u << 20)) != 0;
}
static int create_image(UserTask *app, unsigned demo, const uint8_t *code, unsigned size, unsigned entry) {
    uint64_t cr3;
    __asm__ volatile("mov %%cr3,%0" : "=r"(cr3));
    memset(app,0,sizeof(*app));
    for (unsigned i = 0; i < PAGE_COUNT; ++i) {
        app->pages[i] = memory_allocate_page();
        if (!app->pages[i]) { release_pages(app); return 0; }
        memset((void *)(uintptr_t)app->pages[i],0,4096);
    }
    uint64_t *root = (void *)(uintptr_t)app->pages[0];
    const uint64_t *previous = (void *)(uintptr_t)(cr3 & PAGE_ADDRESS);
    if (previous[128] & 1) { release_pages(app); return 0; }
    for (unsigned i = 0; i < 512; ++i) root[i] = previous[i] & ~4ULL;
    root[128] = app->pages[1] | 7;
    ((uint64_t *)(uintptr_t)app->pages[1])[0] = app->pages[2] | 7;
    ((uint64_t *)(uintptr_t)app->pages[2])[0] = app->pages[3] | 7;
    uint64_t *leaf = (void *)(uintptr_t)app->pages[3];
    leaf[0] = app->pages[CODE_PAGE] | 5;
    leaf[3] = app->pages[STACK_PAGE] | 7 | (1ULL << 63);
    memcpy((void *)(uintptr_t)app->pages[CODE_PAGE],code,size);
    app->demo = demo;
    app->state = USER_TASK_READY;
    app->result.started = 1;
    app->context.rip = USER_BASE + entry;
    app->context.rsp = USER_BASE + 16384;
    app->context.flags = 2;
    app->context.rdi = demo == UINT32_MAX ? 0 : demo;
    app->context.rsi = demo == UINT32_MAX ? 0 : (uintptr_t)&kernel_probe;
    // Fresh x87/SSE state, with no state copied from another app.
    app->context.fx[0] = 0x7f; app->context.fx[1] = 3;
    app->context.fx[24] = 0x80; app->context.fx[25] = 0x1f;
    return 1;
}
static int create_task(UserTask *app, unsigned demo) {
    size_t size=(size_t)(user_demo_end-user_demo_start);
    if (!size || size>USER_CODE_MAX) return 0;
    return create_image(app,demo,user_demo_start,(unsigned)size,0);
}
UserLoadResult user_task_load(const void *bytes, unsigned size, unsigned *id) {
    if (!id) return USER_LOAD_INVALID;
    *id=0;
    UserElf image;
    if (!user_elf_decode(bytes,size,&image)) return USER_LOAD_INVALID;
    if (active || !supported() || next_id==UINT32_MAX) return USER_LOAD_UNAVAILABLE;
    for (unsigned i=0;i<TASK_COUNT;++i) {
        UserTask *app=&tasks[i];
        if (app->state==USER_TASK_READY) continue;
        if (!create_image(app,UINT32_MAX,image.code,image.file_size,image.entry)) return USER_LOAD_MEMORY;
        app->id=++next_id; *id=app->id;
        serial_write("APPS: ELF loaded into private address space\r\n");
        return USER_LOAD_OK;
    }
    return USER_LOAD_FULL;
}
int user_task_result(unsigned id, UserProcessResult *result) {
    if (!id || !result) return 0;
    for (unsigned i=0;i<TASK_COUNT;++i) if (tasks[i].id==id) { *result=tasks[i].result; return (int)tasks[i].state; }
    return 0;
}
static Gate make_gate(void (*entry)(void), uint16_t cs, unsigned dpl) {
    uintptr_t address = (uintptr_t)entry;
    return (Gate){(uint16_t)address,cs,0,(uint8_t)(0x8e | dpl << 5),
                  (uint16_t)(address >> 16),(uint32_t)(address >> 32),0};
}

// IRQ0 alone is enabled during a user quantum. Other devices remain polled.
static void arm_timer(void) {
    out8(0x21,0xff); out8(0xa1,0xff);
    out8(0x20,0x11); out8(0xa0,0x11);
    out8(0x21,32); out8(0xa1,40);
    out8(0x21,4); out8(0xa1,2);
    out8(0x21,1); out8(0xa1,1);
    out8(0x21,0xff); out8(0xa1,0xff);
    // PIT channel 0, one-shot, approximately 5 ms at 1.193182 MHz.
    out8(0x43,0x30);
    out8(0x40,5966 & 255); out8(0x40,5966 >> 8);
    out8(0x21,0xfe);
}
static void mask_timer(void) {
    out8(0x21,0xff); out8(0xa1,0xff);
}
static int check_timer(void) {
    if (timer_checked) return timer_available;
    timer_seen = 0;
    arm_timer();
    __asm__ volatile("sti" ::: "memory");
    for (unsigned i = 0; i < 10000000 && !timer_seen; ++i) __asm__ volatile("pause");
    __asm__ volatile("cli" ::: "memory");
    mask_timer();
    timer_checked = 1;
    timer_available = timer_seen;
    serial_write(timer_available ? "SCHEDULER: IRQ0 timer verified\r\n" : "SCHEDULER: IRQ0 timer unavailable\r\n");
    return timer_available;
}


static void *user_buffer(UserTask *app,uint64_t pointer,uint64_t size,int writable) {
    uint64_t page=pointer&~4095ULL,offset=pointer&4095;
    if(!size || size>4096-offset)return 0;
    uint64_t physical=page==USER_BASE && !writable ? app->pages[CODE_PAGE] :
        page==USER_BASE+12288 ? app->pages[STACK_PAGE] : 0;
    return physical ? (void *)(uintptr_t)(physical+offset) : 0;
}
static int send_message(unsigned sender,unsigned id,const void *bytes,unsigned size) {
    if(!id) return active && active->id==sender ? user_service_request(&active->mailbox,bytes,size) : -2;
    for(unsigned i=0;i<TASK_COUNT;++i) if(tasks[i].id==id && tasks[i].state==USER_TASK_READY)
        return user_mail_post(&tasks[i].mailbox,sender,bytes,size);
    return -2;
}
int user_task_post(unsigned id,const void *bytes,unsigned size) {
    return id ? send_message(0,id,bytes,size) : -2;
}
unsigned user_task_take_output(unsigned id,char *out,unsigned capacity) {
    if(!out || !capacity)return 0;
    for(unsigned i=0;i<TASK_COUNT;++i) if(tasks[i].id==id) {
        UserProcessResult *result=&tasks[i].result;
        unsigned n=result->output_size;if(n>capacity)n=capacity;
        memcpy(out,result->output,n);
        memmove(result->output,result->output+n,result->output_size-n);
        result->output_size-=n;result->output[result->output_size]=0;return n;
    }
    return 0;
}

static int user_return_valid(const UserContext *frame) {
    return frame->rip>=USER_BASE && frame->rip<USER_BASE+4096 &&
        frame->rsp>=USER_BASE+12288 && frame->rsp<=USER_BASE+16384;
}
// Returns one when the current task should give control back to the desktop.
int user_process_syscall(UserContext *frame) {
    if (!active) return 1;
    if (!user_return_valid(frame)) {
        active->result.fault_vector=13; active->state=USER_TASK_FAULTED; return 1;
    }
    frame->flags &= ~(0x3000ULL | 0x4000ULL | 0x20000ULL | 0x40000ULL);
    if (frame->rax == 2) {
        active->result.exited = 1;
        active->result.exit_code = frame->rdi;
        active->state = USER_TASK_EXITED;
        return 1;
    }

    if (frame->rax>=3 && frame->rax<=12) {
        int value=-22; void *bytes=0;
        switch(frame->rax) {
        case 3:
            if(frame->rsi && frame->rsi<FILE_NAME && frame->rdx<=7) {
                bytes=user_buffer(active,frame->rdi,frame->rsi,0);
                value=bytes ? user_file_open(&active->files,bytes,(unsigned)frame->rsi,(unsigned)frame->rdx) : -1;
            } break;
        case 4: {
            unsigned total=0;
            if(!frame->rdi || frame->rdi>USER_F_COUNT){value=-9;break;}
            if(!frame->rdx || frame->rdx>4096)break;
            bytes=user_buffer(active,frame->rsi,frame->rdx,1);
            value=bytes ? user_file_read(&active->files,(unsigned)frame->rdi,bytes,(unsigned)frame->rdx,frame->r10,&total) : -1;
            frame->rdx=total;break;
        }
        case 5:
            if(!frame->rdi || frame->rdi>USER_F_COUNT){value=-9;break;}
            if(frame->rdx>4096)break;
            bytes=user_buffer(active,frame->rsi,frame->rdx,0);
            value=bytes || !frame->rdx ? user_file_replace(&active->files,(unsigned)frame->rdi,bytes,(unsigned)frame->rdx) : -1;
            break;
        case 6:
            value=frame->rdi<=USER_F_COUNT ? user_file_close(&active->files,(unsigned)frame->rdi) : -9;break;
        case 7:
            if(frame->rdi>UINT32_MAX){value=-2;break;}
            if(!frame->rdx || frame->rdx>USER_MSG_BYTES)break;
            bytes=user_buffer(active,frame->rsi,frame->rdx,0);
            value=bytes ? send_message(active->id,(unsigned)frame->rdi,bytes,(unsigned)frame->rdx) : -1;break;
        case 8: {
            if(!frame->rsi || frame->rsi>USER_MSG_BYTES)break;
            bytes=user_buffer(active,frame->rdi,frame->rsi,1);
            unsigned sender=0;
            value=bytes ? user_mail_receive(&active->mailbox,bytes,(unsigned)frame->rsi,&sender) : -1;
            frame->rdx=sender;break;
        }
        case 9:
            frame->rax=0;
            memcpy(&active->context,frame,offsetof(UserContext,fx));
            return 1; // Cooperative yield; the task remains READY.
        case 10:frame->rax=active->id;return 0;
        case 11:
            if(!frame->rsi||frame->rsi>40)break;
            bytes=user_buffer(active,frame->rdi,frame->rsi,0);
            value=bytes ? user_window_create(active->id,bytes,(unsigned)frame->rsi) : -1;break;
        case 12:
            if(frame->rsi!=sizeof(UserWindowFrame))break;
            bytes=user_buffer(active,frame->rdi,frame->rsi,0);
            value=bytes ? user_window_present(active->id,bytes,(unsigned)frame->rsi) : -1;break;
        }
        frame->rax=(uint64_t)(int64_t)value;return 0;
    }
    if (frame->rax != 1) { frame->rax = (uint64_t)-38; return 0; }
    uint64_t pointer = frame->rdi, size = frame->rsi;
    UserProcessResult *result = &active->result;
    uint64_t page = pointer & ~4095ULL, offset = pointer & 4095;
    uint64_t physical = page == USER_BASE ? active->pages[CODE_PAGE]
                      : page == USER_BASE + 12288 ? active->pages[STACK_PAGE] : 0;
    if (!size || size > sizeof(result->output) - 1 - result->output_size ||
        size > 4096 - offset || !physical) {
        frame->rax = (uint64_t)-1;
        return 0;
    }
    const char *text = (void *)(uintptr_t)(physical + offset);
    for (uint64_t i = 0; i < size; ++i) result->output[result->output_size++] = text[i];
    result->output[result->output_size] = 0;
    ++result->writes;
    frame->rax = size;
    return 0;
}
void user_process_fault(const uint64_t *frame) {
    if (!active) return;
    active->result.fault_vector = frame[0];
    active->result.fault_error = frame[1];
    if (frame[0] == 14) __asm__ volatile("mov %%cr2,%0" : "=r"(active->result.fault_address));
    active->state = USER_TASK_FAULTED;
}
int user_process_timer(const UserContext *frame) {
    out8(0x20,0x20);
    if (!(frame->cs & 3)) { timer_seen = 1; return 0; }
    mask_timer();
    if (active && !user_return_valid(frame)) {
        active->result.fault_vector=13; active->state=USER_TASK_FAULTED; return 1;
    }
    if (active) {
        // FP/SSE state was saved before entering this C handler.
        memcpy(&active->context,frame,offsetof(UserContext,fx));
        ++active->quanta;
    }
    return 1;
}

static int execute_task(UserTask *app, int timed) {
    if (active || !supported() || app->state != USER_TASK_READY) return 0;
    DescriptorTable previous_gdt, idtr;
    uint16_t kernel_cs, kernel_ds, kernel_es, old_tr;
    uint64_t original_cr3, original_cr4, original_efer, original_sysenter=0;
    __asm__ volatile("sgdt %0; sidt %1; mov %%cs,%2; mov %%ds,%3; mov %%es,%4; str %5"
        : "=m"(previous_gdt), "=m"(idtr), "=r"(kernel_cs), "=r"(kernel_ds), "=r"(kernel_es), "=r"(old_tr));
    unsigned first = ((unsigned)previous_gdt.limit + 8) / 8;
    if (first + 4 > sizeof(gdt) / sizeof(gdt[0]) || idtr.limit < 129 * sizeof(Gate) - 1 ||
        (kernel_cs & 7) || (old_tr & 4)) return 0;
    __asm__ volatile("mov %%cr3,%0; mov %%cr4,%1" : "=r"(original_cr3), "=r"(original_cr4));
    memcpy(gdt,(void *)(uintptr_t)previous_gdt.address,(size_t)previous_gdt.limit + 1);
    gdt[first] = 0x00affa000000ffffULL;
    gdt[first + 1] = 0x00cff2000000ffffULL;
    memset(&task_state,0,sizeof(task_state));
    task_state.rsp[0] = (uintptr_t)(entry_stack + sizeof(entry_stack));
    task_state.iomap = sizeof(task_state);
    uint64_t tss = (uintptr_t)&task_state;
    gdt[first + 2] = (sizeof(task_state) - 1) | (tss & 0xffffff) << 16 | 0x890000000000ULL
                    | ((tss >> 24) & 255) << 56;
    gdt[first + 3] = tss >> 32;
    DescriptorTable next_gdt = {(uint16_t)((first + 4) * 8 - 1),(uintptr_t)gdt};
    Gate *gates = (void *)(uintptr_t)idtr.address;
    Gate previous_call = gates[128], previous_timer = gates[TIMER_VECTOR];
    gates[128] = make_gate(user_interrupt_entry,kernel_cs,3);
    gates[TIMER_VECTOR] = make_gate(user_timer_entry,kernel_cs,0);
    if (timed && !check_timer()) {
        gates[128] = previous_call; gates[TIMER_VECTOR] = previous_timer;
        return 0;
    }
    app->context.cs = (first * 8) | 3;
    app->context.ss = ((first + 1) * 8) | 3;
    app->context.flags = (app->context.flags & ~(0x3000ULL | 0x4000ULL | 0x20000ULL | 0x40000ULL)) | 2;
    if (timed) app->context.flags |= 0x200;
    uint16_t tr = (uint16_t)((first + 2) * 8);
    original_efer = efer_read();
    // Only int 0x80 is implemented. Disable inherited firmware fast-entry paths.
    unsigned a=1,b,c,d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    int has_sysenter=(d & (1u<<11))!=0;
    if (has_sysenter) { original_sysenter=msr_read(0x174); msr_write(0x174,0); }
    efer_write((original_efer | (1u << 11)) & ~1ULL);
    active = app;
    user_active_fx = app->context.fx;
    __asm__ volatile("lgdt %0; ltr %1" :: "m"(next_gdt), "r"(tr) : "memory");
    // Flush global translations; disable AVX for this FXSAVE-based milestone.
    __asm__ volatile("mov %0,%%cr4" :: "r"(original_cr4 & ~(128ULL | (1ULL << 18) | (1ULL << 16))) : "memory");
    __asm__ volatile("mov %0,%%cr3" :: "r"(app->pages[0]) : "memory");
    if (timed) arm_timer();
    user_resume(&app->context);
    if (timed) mask_timer();
    __asm__ volatile("mov %0,%%cr3" :: "r"(original_cr3) : "memory");
    __asm__ volatile("mov %0,%%cr4" :: "r"(original_cr4) : "memory");
    active = 0;
    user_active_fx = 0;
    gates[128] = previous_call; gates[TIMER_VECTOR] = previous_timer;
    if (old_tr && (unsigned)(old_tr & ~7u) + 15 <= previous_gdt.limit) {
        gdt[old_tr / 8] &= ~(1ULL << 41);
        __asm__ volatile("ltr %0" :: "r"(old_tr) : "memory");
    }
    __asm__ volatile("lgdt %0; mov %1,%%ds; mov %2,%%es" :: "m"(previous_gdt), "r"(kernel_ds), "r"(kernel_es) : "memory");
    efer_write(original_efer);
    if (has_sysenter) msr_write(0x174,original_sysenter);
    return 1;
}

UserProcessResult user_process_run(unsigned demo) {
    UserProcessResult unavailable = {0};
    if (active || demo >= USER_DEMO_COUNT || !supported() || !create_task(&probe,demo)) return unavailable;
    if (!execute_task(&probe,0)) probe.result = unavailable;
    UserProcessResult result = probe.result;
    release_pages(&probe);
    serial_write(result.exited ? "USER: exited; kernel resumed\r\n" : "USER: fault contained; kernel resumed\r\n");
    return result;
}
unsigned user_task_start(unsigned demo) {
    if (active || demo > USER_TASK_BUSY_LOOP || !supported() || next_id == UINT32_MAX) return 0;
    for (unsigned i = 0; i < TASK_COUNT; ++i) {
        UserTask *app = &tasks[i];
        if (app->state == USER_TASK_READY) continue;
        if (!create_task(app,demo)) return 0;
        app->id = ++next_id;
        serial_write("SCHEDULER: task started\r\n");
        return app->id;
    }
    return 0;
}
int user_task_stop(unsigned id) {
    if (active) return 0;
    for (unsigned i = 0; i < TASK_COUNT; ++i) {
        UserTask *app = &tasks[i];
        if (app->id != id || app->state != USER_TASK_READY) continue;
        app->state = USER_TASK_STOPPED;
        release_pages(app);
        serial_write("SCHEDULER: task stopped\r\n");
        return 1;
    }
    return 0;
}
unsigned user_task_list(UserTaskInfo *out, unsigned capacity) {
    unsigned count = 0;
    for (unsigned i = 0; i < TASK_COUNT && count < capacity; ++i) {
        UserTask *app = &tasks[i];
        if (!app->id) continue;
        out[count++] = (UserTaskInfo){app->id,app->demo,app->state,app->quanta,
            app->demo == USER_TASK_BUSY_LOOP ? app->context.r13 : app->context.r12};
    }
    return count;
}
void user_scheduler_tick(void) {
    if (active) return;
    for (unsigned n = 0; n < TASK_COUNT; ++n) {
        unsigned index = next_task;
        next_task = (next_task + 1) % TASK_COUNT;
        UserTask *app = &tasks[index];
        if (app->state != USER_TASK_READY) continue;
        if (!execute_task(app,1)) app->state = USER_TASK_FAULTED;
        if (app->state != USER_TASK_READY) {
            release_pages(app);
            serial_write("SCHEDULER: task finished\r\n");
        }
        return;
    }
}
