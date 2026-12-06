#ifndef YAAI_USER_PROCESS_H
#define YAAI_USER_PROCESS_H
#include <stdint.h>
enum { USER_DEMO_HELLO, USER_DEMO_CRASH, USER_DEMO_KERNEL_READ, USER_DEMO_CODE_WRITE,
       USER_DEMO_STACK_EXECUTE, USER_DEMO_BAD_POINTER, USER_DEMO_BAD_SYSCALL, USER_DEMO_PRIVILEGED,
       USER_DEMO_COUNT, USER_TASK_COUNTER = USER_DEMO_COUNT, USER_TASK_BUSY_LOOP };
typedef struct {
    int started, exited;
    uint64_t exit_code, fault_vector, fault_error, fault_address;
    unsigned writes, output_size;
    char output[256];
} UserProcessResult;
enum { USER_TASK_READY = 1, USER_TASK_EXITED, USER_TASK_FAULTED, USER_TASK_STOPPED };
typedef struct {
    unsigned id, demo, state;
    uint64_t quanta, counter;
} UserTaskInfo;
// Bounded embedded probes execute synchronously. Background tasks use the timer.
UserProcessResult user_process_run(unsigned demo);
typedef enum { USER_LOAD_OK, USER_LOAD_INVALID, USER_LOAD_UNAVAILABLE, USER_LOAD_FULL,
    USER_LOAD_MEMORY, USER_LOAD_NOT_FOUND, USER_LOAD_STORAGE, USER_LOAD_NAME } UserLoadResult;
UserLoadResult user_task_load(const void *bytes, unsigned size, unsigned *id);
int user_task_result(unsigned id, UserProcessResult *result);
int user_task_post(unsigned id,const void *bytes,unsigned size);
unsigned user_task_take_output(unsigned id,char *out,unsigned capacity);
unsigned user_task_start(unsigned demo);
int user_task_stop(unsigned id);
unsigned user_task_list(UserTaskInfo *out, unsigned capacity);
void user_scheduler_tick(void);
#endif
