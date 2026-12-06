#include "../boot_info.h"
#include "../console.h"
#include "../exceptions.h"
#include "../user_process.h"
#include "../memory.h"

int memory_test(const BootInfo *boot);
int clock_test(void);
int mouse_test(void);
int gui_test(void);
int network_test(void);
int input_events_test(void);
int storage_test(void);
int settings_test(void);
int settings_ui_test(void);
int launcher_test(void);
int quick_settings_test(void);
int display_mode_test(void);
int files_test(void);
int volumes_test(void);
int editor_test(void);
int folders_test(void);
int apps_test(void);
int browser_test(void);
int boot_update_test(void);
int user_loader_test(const BootInfo *boot);

// Test-only entry, linked into a separate EFI image with isa-debug-exit in QEMU.
_Noreturn void memory_probe_main(const BootInfo *boot)
{
    console_initialize(boot);
    exceptions_initialize();
    int result = memory_test(boot);
    if (result) {
        console_write("MEMORY TEST FAILED AT LINE ");
        console_decimal((uint64_t)result);
        console_write("\n");
    } else {
        console_write("MEMORY TESTS PASSED\n");
        result = clock_test();
        if (result) {
            console_write("CLOCK TEST FAILED AT LINE "); console_decimal((uint64_t)result); console_write("\n");
        } else {
            console_write("CLOCK TESTS PASSED\n");
            result = mouse_test();
            if (result) {
                console_write("MOUSE TEST FAILED AT LINE "); console_decimal((uint64_t)result); console_write("\n");
            } else {
                console_write("MOUSE TESTS PASSED\n");
                result = gui_test();
                if (result) {
                    console_write("GUI TEST FAILED AT LINE "); console_decimal((uint64_t)result); console_write("\n");
                } else {
                    console_write("GUI TESTS PASSED\n");
                    result = network_test();
                    if (result) {
                        console_write("NETWORK TEST FAILED AT LINE "); console_decimal((uint64_t)result); console_write("\n");
                    } else console_write("NETWORK TESTS PASSED\n");
                }
            }
        }
    }
    if (!result) {
        result = input_events_test();
        if (!result) console_write("INPUT EVENT TESTS PASSED\n");
        else { console_write("INPUT EVENT TEST FAILED AT LINE "); console_decimal((uint64_t)result); console_write("\n"); }
    }
    if (!result) {
        result = storage_test();
        if (!result) console_write("STORAGE TESTS PASSED\n");
        else { console_write("STORAGE TEST FAILED AT LINE "); console_decimal((uint64_t)result); console_write("\n"); }
    }
    if (!result) {
        result = settings_test(); if (!result) result = settings_ui_test(); if (!result) result = launcher_test(); if (!result) result = quick_settings_test(); if (!result) result = display_mode_test();
        if (!result) console_write("DISPLAY MODE TESTS PASSED\n");
        else { console_write("DISPLAY MODE TEST FAILED AT LINE "); console_decimal((uint64_t)result); console_write("\n"); }
    }
    if (!result) {
        result = files_test(); if (!result) result = volumes_test(); if (!result) result = editor_test(); if (!result) result = folders_test(); if (!result) result = apps_test(); if (!result) result = browser_test(); if (!result) result = boot_update_test();
        if (!result) console_write("FILESYSTEM TESTS PASSED\n");
        else { console_write("FILESYSTEM TEST FAILED AT LINE "); console_decimal((uint64_t)result); console_write("\n"); }
    }
    if (!result) {
        MemoryStats before = memory_stats();
        for (unsigned mode = 0; mode < USER_DEMO_COUNT; ++mode) {
            UserProcessResult app = user_process_run(mode);
            int fault = (mode >= USER_DEMO_CRASH && mode <= USER_DEMO_STACK_EXECUTE) || mode == USER_DEMO_PRIVILEGED;
            if (!app.started || (fault ? app.exited : !app.exited) || app.exit_code ||
                (fault && app.fault_vector != (mode == USER_DEMO_CRASH ? 6u : mode == USER_DEMO_PRIVILEGED ? 13u : 14u)) ||
                (mode == USER_DEMO_HELLO && (app.writes != 1 || app.output_size != 22)) ||
                (mode == USER_DEMO_BAD_POINTER && app.writes) ||
                (mode == USER_DEMO_KERNEL_READ && !(app.fault_error & 4)) ||
                (mode == USER_DEMO_CODE_WRITE && (app.fault_error & 7) != 7) ||
                (mode == USER_DEMO_STACK_EXECUTE && (app.fault_error & 21) != 21)) {
                result = 1;
                console_write("USER PROCESS TEST FAILED MODE "); console_decimal(mode); console_write("\n");
                break;
            }
            if (memory_stats().free_pages != before.free_pages) { result = 1; break; }
        }
        if (!result) console_write("USER PROCESS TESTS PASSED\n");
    }
    if (!result) {
        MemoryStats before = memory_stats();
        unsigned a=user_task_start(USER_TASK_COUNTER), b=user_task_start(USER_TASK_BUSY_LOOP);
        unsigned c=user_task_start(USER_DEMO_HELLO), d=user_task_start(USER_DEMO_CRASH);
        if (!a || !b || !c || !d || user_task_start(USER_DEMO_HELLO)) result=1;
        for (unsigned i=0; i<16; ++i) user_scheduler_tick();
        UserTaskInfo items[4]; unsigned count=user_task_list(items,4);
        if (count != 4 || items[0].state != USER_TASK_READY || items[1].state != USER_TASK_READY ||
            items[0].quanta < 2 || items[1].quanta < 2 || !items[0].counter || !items[1].counter ||
            items[2].state != USER_TASK_EXITED || items[3].state != USER_TASK_FAULTED) result=1;
        uint64_t counter=items[0].counter, quanta=items[1].quanta;
        if (!user_task_stop(a) || user_task_stop(a) || user_task_stop(0)) result=1;
        for (unsigned i=0; i<4; ++i) user_scheduler_tick();
        user_task_list(items,4);
        if (items[0].state != USER_TASK_STOPPED || items[0].counter != counter ||
            items[1].state != USER_TASK_READY || items[1].quanta <= quanta || !user_task_stop(b)) result=1;
        if (memory_stats().free_pages != before.free_pages || !user_process_run(USER_DEMO_HELLO).exited) result=1;
        console_write(result ? "SCHEDULER TEST FAILED\n" : "SCHEDULER TESTS PASSED\n");
    }
    if (!result) {
        result=user_loader_test(boot);
        if (!result) console_write("ELF LOADER TESTS PASSED\n");
        else { console_write("ELF LOADER TEST FAILED AT LINE "); console_decimal(result); console_write("\n"); }
    }
    uint32_t exit_code = result ? 1 : 0;
    __asm__ volatile("outl %0, %1" : : "a"(exit_code), "Nd"((uint16_t)0xf4));
    for (;;) __asm__ volatile("hlt");
}
