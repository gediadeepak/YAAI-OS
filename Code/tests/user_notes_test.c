#include "../user_apps.h"
#include "../user_services.h"
#include "../memory.h"
#include <string.h>
#define CHECK(x) do {if(!(x))return __LINE__;}while(0)
static char output[2048], large[1025];
static void pump(unsigned id,unsigned rounds) {
    char text[255];
    for(unsigned i=0;i<rounds;++i) {
        user_scheduler_tick();user_task_take_output(id,text,sizeof(text));
    }
}
static int key(unsigned id,char c) {
    int result=user_task_post(id,&c,1);pump(id,5);return result==1;
}
int user_window_test(void);
int user_notes_test(const BootInfo *boot,const BlockDevice *disk) {
    user_apps_initialize(boot);
    unsigned id=0,file=0,size=sizeof(output);UserProcessResult result;
    MemoryStats before=memory_stats();
    CHECK(user_app_launch("notes",&id)==USER_LOAD_OK);
    pump(id,8);
    CHECK(user_task_result(id,&result)==USER_TASK_READY);
    CHECK(files_resolve("user-note.txt",&file)==FILE_NOT_FOUND);
    const char *text="typed";
    for(unsigned i=0;text[i];++i)CHECK(key(id,text[i]));
    CHECK(key(id,'x')&&key(id,'\b')&&key(id,6));
    CHECK(files_read("user-note.txt",output,&size)==FILE_OK&&size==5&&!memcmp(output,"typed",5));
    CHECK(key(id,27));
    CHECK(user_task_result(id,&result)==USER_TASK_EXITED&&result.exit_code==0);
    CHECK(memory_stats().free_pages==before.free_pages);
    CHECK(files_mount(disk)==FILE_OK);
    CHECK(user_app_launch("notes",&id)==USER_LOAD_OK);pump(id,8);
    CHECK(key(id,'s')&&key(id,27));
    CHECK(user_task_result(id,&result)==USER_TASK_READY); // First Esc asks before discarding.
    CHECK(key(id,27)&&user_task_result(id,&result)==USER_TASK_EXITED);
    size=sizeof(output);
    CHECK(files_read("user-note.txt",output,&size)==FILE_OK&&size==5&&!memcmp(output,"typed",5));
    memset(large,'x',sizeof(large));
    CHECK(files_write("user-note.txt",large,sizeof(large))==FILE_OK);
    CHECK(user_app_launch("notes",&id)==USER_LOAD_OK);pump(id,16);
    CHECK(user_task_result(id,&result)==USER_TASK_EXITED&&result.exit_code==1);
    size=sizeof(output);CHECK(files_read("user-note.txt",output,&size)==FILE_OK&&size==sizeof(large));
    CHECK(!memcmp(output,large,sizeof(large)));
    CHECK(files_write("user-note.txt","keep",4)==FILE_OK);
    static BlockDevice readonly;readonly=*disk;readonly.writable=0;
    CHECK(files_mount(&readonly)==FILE_OK);
    CHECK(user_app_launch("notes",&id)==USER_LOAD_OK);pump(id,8);
    CHECK(key(id,'x')&&key(id,6)&&user_task_result(id,&result)==USER_TASK_READY);
    CHECK(key(id,27)&&key(id,27));
    CHECK(user_task_result(id,&result)==USER_TASK_EXITED);
    CHECK(files_mount(disk)==FILE_OK);
    size=sizeof(output);
    CHECK(files_read("user-note.txt",output,&size)==FILE_OK&&size==4&&!memcmp(output,"keep",4));
    CHECK(memory_stats().free_pages==before.free_pages);
    return user_window_test();
}
