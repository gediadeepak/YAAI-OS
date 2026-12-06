#include "console.h"
#include "platform/platform.h"
#include "settings.h"
#include "shell.h"
#include "memory.h"
#include "clock.h"
#include "brand.h"
#include "files.h"
#if defined(__x86_64__) || defined(_M_X64)
#include "user_process.h"
#include "user_apps.h"
#include "user_window.h"
#endif

static int command_is(const char *input, const char *expected)
{
    while (*input == ' ') ++input;
    while (*expected) {
        char character = *input++;
        if (character >= 'A' && character <= 'Z') character += 'a' - 'A';
        if (character != *expected++) return 0;
    }
    while (*input == ' ') ++input;
    return *input == 0;
}

static void show_memory(void)
{
    MemoryStats stats = memory_stats();
    console_write("MEMORY / 4 KIB PAGES\n");
    console_write("TRACKED RAM     ");
    console_decimal((stats.usable_pages + stats.retained_pages + stats.limited_pages) * 4);
    console_write(" KIB\nIN USE          ");
    console_decimal((stats.retained_pages + stats.allocated_pages) * 4);
    console_write(" KIB\nFREE RAM        "); console_decimal(stats.free_pages * 4);
    console_write(" KIB\nBOOT RESERVED   "); console_decimal(stats.retained_pages * 4);
    console_write(" KIB\nPAGE ALLOCATED  "); console_decimal(stats.allocated_pages * 4);
    console_write(" KIB\nLIMIT RESERVED  "); console_decimal(stats.limited_pages * 4);
    console_write(" KIB\n");
}

static void show_disk(const SetupConfig *config)
{
    if (!setup_valid(config)) { console_write("LIVE SESSION / NO INSTALLATION SETTINGS\n"); return; }
    console_write("DISK CAPACITY  "); console_decimal(config->disk_sectors / 2048);
    console_write(" MIB\nEFI VOLUME     "); console_decimal(config->esp_sectors / 2048);
    console_write(" MIB\nDATA VOLUME    "); console_decimal(config->data_sectors / 2048);
    console_write(" MIB\nUNALLOCATED    "); console_decimal((config->disk_sectors - config->allocated_sectors) / 2048);
    console_write(" MIB\n");
}

static const char *argument(const char *command, const char *word)
{
    while (*command == ' ') ++command;
    while (*word) {
        char c = *command++; if (c >= 'A' && c <= 'Z') c += 32;
        if (c != *word++) return 0;
    }
    if (*command != ' ') return 0;
    while (*command == ' ') ++command;
    return command;
}

#if defined(__x86_64__) || defined(_M_X64)
static unsigned foreground_app;
static void show_app_result(unsigned id) {
    UserProcessResult app;
    int state=user_task_result(id,&app);
    if (!state) return;
    for (unsigned i=0;i<app.output_size;++i) {
        char c=app.output[i];
        char text[2]={c=='\n' || (c>=32 && c<=126) ? c : '?',0};
        console_write(text);
    }
    if (app.exited) { console_write("APP EXIT CODE "); console_decimal(app.exit_code); console_write("\n"); }
    else if (state==USER_TASK_FAULTED) { console_write("APP FAULT CONTAINED / VECTOR "); console_decimal(app.fault_vector); console_write("\n"); }
}
#endif


int shell_app_active(void) {
#if defined(__x86_64__) || defined(_M_X64)
    return foreground_app!=0;
#else
    return 0;
#endif
}
int shell_poll(void) {
#if defined(__x86_64__) || defined(_M_X64)
    if(!foreground_app)return 0;
    if(user_window_has(foreground_app)) {
        foreground_app=0;console_write("Notes opened in its own window.\nYAAI > ");return 1;
    }
    char text[255]; unsigned n=user_task_take_output(foreground_app,text,sizeof(text));
    if(n)console_cursor(0);
    for(unsigned i=0;i<n;++i) {
        if(text[i]=='\f')console_clear();
        else {char echo[2]={text[i]=='\n'||(text[i]>=32&&text[i]<=126)?text[i]:'?',0};console_write(echo);}
    }
    UserProcessResult result;int state=user_task_result(foreground_app,&result);
    if(state!=USER_TASK_READY) {
        foreground_app=0;
        if(state==USER_TASK_EXITED){console_write("\nAPP EXIT CODE ");console_decimal(result.exit_code);}
        else console_write("\nAPP STOPPED OR FAULTED");
        console_write("\nYAAI > ");console_cursor(1);return 1;
    }
    if(n)console_cursor(1);
    return n!=0;
#else
    return 0;
#endif
}

static void execute(const char *command, const BootInfo *boot)
{
    if (command_is(command, "")) return;
    if (command_is(command, "help")) {
        console_write("HELP  - SHOW COMMANDS\nABOUT - ABOUT YAAI OS\nCLEAR - CLEAR THE CONSOLE\n"
                      "MEM   - SHOW MEMORY USAGE\nDISK  - SHOW INSTALLED DISK LAYOUT\nDATE  - SHOW LOCAL DATE AND TIME\n"
                      "RUN name - LAUNCH AN ELF APP\nTASKSTART / TASKS / KILL id - BACKGROUND TASKS (X86-64)\nFILES - LIST DOCUMENTS\nCAT name.txt - READ A DOCUMENT\nUSERTEST - RUN ISOLATED APP AND CRASH CHECKS (X86-64)\nF4 OPENS FILES AND NOTES; F6 SAVES\n");
    } else if (command_is(command,"run") || argument(command,"run")) {
#if defined(__x86_64__) || defined(_M_X64)
        const char *name=argument(command,"run"); unsigned id=0;
        if (!name || !*name) { console_write("USAGE: RUN app-name (FOR EXAMPLE RUN hello)\n"); return; }
        UserLoadResult result=user_app_launch(name,&id);
        if (result!=USER_LOAD_OK) { console_write(user_load_error(result)); console_write("\n"); return; }
        console_write("LOADED APP AS TASK "); console_decimal(id); console_write("\n");
        if(command_is(name,"notes") || command_is(name,"notes.elf")) {
            foreground_app=id;
            for(unsigned i=0;i<4;++i)user_scheduler_tick();
            return;
        }
        // Give a small app its first slice; long-running apps remain scheduled in the background.
        for (unsigned i=0;i<4;++i) user_scheduler_tick();
        show_app_result(id);
        console_write("TYPE TASKS FOR STATUS; KILL id TO STOP A RUNNING APP\n");
#else
        console_write("ELF APP LOADING IS AVAILABLE ON X86-64\n");
#endif
    } else if (command_is(command, "taskstart") || command_is(command, "tasks") || argument(command,"kill")) {
#if defined(__x86_64__) || defined(_M_X64)
        if (command_is(command,"taskstart")) {
            unsigned first = user_task_start(USER_TASK_COUNTER);
            unsigned second = first ? user_task_start(USER_TASK_BUSY_LOOP) : 0;
            if (!second) { if (first) user_task_stop(first); console_write("TASK SLOTS OR TIMER UNAVAILABLE\n"); }
            else { console_write("STARTED TASKS "); console_decimal(first); console_write(" AND "); console_decimal(second);
                   console_write("\nTYPE TASKS TO CHECK PROGRESS; KILL id TO STOP\n"); }
        } else if (command_is(command,"tasks")) {
            UserTaskInfo items[4]; unsigned count = user_task_list(items,4);
            console_write("ID / STATE / QUANTA / COUNTER\n");
            for (unsigned i=0; i<count; ++i) {
                static const char *const states[] = {"UNKNOWN","READY","EXITED","FAULTED","STOPPED"};
                console_decimal(items[i].id); console_write(" / ");
                console_write(items[i].state <= USER_TASK_STOPPED ? states[items[i].state] : states[0]);
                console_write(" / "); console_decimal(items[i].quanta);
                console_write(" / "); console_decimal(items[i].counter); console_write("\n");
                if (items[i].demo==UINT32_MAX) show_app_result(items[i].id);
            }
            if (!count) console_write("NO TASKS. TYPE TASKSTART.\n");
        } else {
            const char *text=argument(command,"kill"); uint64_t id=0; int valid=*text >= '0' && *text <= '9';
            while (*text >= '0' && *text <= '9') {
                id=id*10+(unsigned)(*text++-'0');
                if (id > UINT32_MAX) { valid=0; break; }
            }
            while (*text == ' ') ++text;
            if (!valid || *text || !id) console_write("USAGE: KILL id\n");
            else console_write(user_task_stop((unsigned)id) ? "TASK STOPPED\n" : "NO RUNNING TASK WITH THAT ID\n");
        }
#else
        console_write("USER TASK SCHEDULING IS AVAILABLE ON X86-64\n");
#endif
    } else if (command_is(command, "usertest")) {
#if defined(__x86_64__) || defined(_M_X64)
        for (unsigned mode = 0; mode < USER_DEMO_COUNT; ++mode) {
            UserProcessResult app = user_process_run(mode);
            static const char *const labels[] = {
                "NORMAL EXIT", "INVALID OPCODE", "KERNEL MEMORY READ", "PROTECTED CODE WRITE",
                "STACK EXECUTION", "INVALID SYSCALL POINTER", "UNKNOWN SYSCALL", "PRIVILEGED INSTRUCTION"
            };
            console_write(labels[mode]);
            if (!app.started) { console_write(" / UNAVAILABLE\n"); break; }
            if (app.output_size) { console_write("\n"); console_write(app.output); }
            if (app.exited) { console_write(" / EXIT "); console_decimal(app.exit_code); }
            else { console_write(" / FAULT CONTAINED, VECTOR "); console_decimal(app.fault_vector); }
            console_write("\n");
        }
        console_write("KERNEL AND TERMINAL STILL RUNNING\n");
#else
        console_write("USER-MODE DEMO IS AVAILABLE ON X86-64\n");
#endif
    } else if (command_is(command, "about")) {
        console_write(OS_NAME " - VERSION I\n" OS_TAGLINE "\nPLATFORM: ");
        console_write(platform_name()); console_write("\n");
    } else if (command_is(command, "clear")) {
        console_clear();
    } else if (command_is(command, "mem")) {
        show_memory();
    } else if (command_is(command, "disk")) {
        show_disk(&boot->setup);
    } else if (command_is(command, "date")) {
        clock_print(settings_current()->zone);
    } else if (command_is(command,"files")) {
        FileEntry entries[FILE_COUNT]; unsigned count = 0;
        FileResult result = files_list(entries,FILE_COUNT,&count);
        if (result != FILE_OK) { console_write(files_error(result)); console_write("\n"); }
        else {
            console_write("DOCUMENTS\n");
            for (unsigned i = 0; i < count; ++i) {
                console_write(entries[i].name);
                if(entries[i].flags&FILE_DIRECTORY)console_write("/ [FOLDER]\n");
                else{console_write("  ");console_decimal(entries[i].size);console_write(" BYTES\n");}
            }
            if (!count) console_write("NO DOCUMENTS YET. PRESS F4 TO CREATE ONE.\n");
        }
    } else if (argument(command,"cat")) {
        static char bytes[FILE_BYTES + 1]; unsigned size = FILE_BYTES;
        FileResult result = files_read(argument(command,"cat"),bytes,&size);
        if (result != FILE_OK) console_write(files_error(result));
        else {
            for (unsigned i = 0; i < size; ++i) if (bytes[i] != '\n' && (bytes[i] < 32 || bytes[i] > 126)) bytes[i] = '?';
            bytes[size] = 0; console_write(bytes);
        }
        console_write("\n");
    } else {
        console_write("UNKNOWN COMMAND. TYPE HELP.\n");
    }
}

static const BootInfo *active_boot;
static char command[128];
static unsigned length, limit;

void shell_begin(const BootInfo *boot)
{
    active_boot = boot;
    console_clear();
    console_write("WELCOME TO YAAI OS\n\n");
    show_memory();
    console_write("\n");
    if (setup_valid(&boot->setup)) show_disk(&boot->setup);
    clock_print(settings_current()->zone);
    console_write("\nTYPE HELP TO SEE THE COMMANDS.\n\n");
    length = 0;
    // Keep input on one line so Backspace cannot reach earlier output.
    limit = console_columns() > 9 ? console_columns() - 9 : 0;
    if (limit > sizeof(command) - 1) limit = sizeof(command) - 1;
    console_write("YAAI > ");
    console_cursor(1);
}

void shell_key(char character)
{
    if (!character || !active_boot) return;
    console_cursor(0);
#if defined(__x86_64__) || defined(_M_X64)
    if(foreground_app) {
        if(character=='\n'||character=='\b'||character==6||character==27||(character>=32&&character<=126)) {
            if(user_task_post(foreground_app,&character,1)<0)console_write("\nINPUT QUEUE FULL; RETRY KEY\n");
        }
        console_cursor(1);return;
    }
#endif
    if (character == '\n') {
        command[length] = 0;
        console_write("\n");
        execute(command, active_boot);
        length = 0;
        if(!shell_app_active())console_write("YAAI > ");
    } else if (character == '\b') {
        if (length) { --length; console_backspace(); }
    } else if (character >= 32 && character <= 126 && length < limit) {
        command[length++] = character;
        char echo[2] = {character, 0};
        console_write(echo);
    }
    console_cursor(1);
}

_Noreturn void shell_run(const BootInfo *boot)
{
    int serial_only = !platform_input_initialize(boot->width, boot->height);
    if (serial_only && !platform_serial_console_available()) {
        console_write("PLATFORM INPUT INITIALIZATION FAILED.\n");
        platform_halt();
    }
    shell_begin(boot);
    if (serial_only) console_write("Using COM1 for input. Type help in the serial terminal.\n");
    for (;;) {
        shell_key(serial_only ? platform_serial_console_read() : platform_key_read());
        platform_scheduler_tick();
        shell_poll();
        platform_idle();
    }
}
