#include "../user_window.h"
#include "../user_apps.h"
#include "../memory.h"
#include <string.h>
#define CHECK(x) do {if(!(x))return __LINE__;}while(0)
static WindowManager manager;
static UserWindowFrame frame;
static uint32_t pixels[640*480+2];
static void pump(unsigned task) {
    char output[255];
    for(unsigned i=0;i<8;++i){user_scheduler_tick();user_task_take_output(task,output,sizeof(output));user_windows_tick();}
}
static void key(unsigned task,unsigned window,char ch){apps_key(window,ch);pump(task);}
static void click(unsigned task,unsigned window,int x,int y) {
    GuiRect box=manager.rect[window];apps_click(window,box,box.x+16+x,box.y+60+y);pump(task);
}
static unsigned hash(void){unsigned value=2166136261u;for(unsigned i=0;i<640*480+2;++i)value=(value^pixels[i])*16777619u;return value;}
int user_window_test(void) {
    MemoryStats before=memory_stats();
    windows_initialize(&manager);
    GuiRect box={20,20,860,560};
    for(unsigned i=8;i<12;++i)CHECK(windows_register(&manager,i,box));
    apps_initialize(&manager);
    unsigned task=0;UserProcessResult result;
    CHECK(user_app_launch("notes",&task)==USER_LOAD_OK);pump(task);
    CHECK(user_window_has(task)&&manager.active==8&&manager.opened[8]);
    CHECK(user_window_create(task,"Duplicate",9)==-17);
    CHECK(user_window_present(task,&frame,sizeof(frame))==-22);
    frame.version=1;frame.count=9;
    CHECK(user_window_present(task,&frame,sizeof(frame))==-22);
    frame.count=1;frame.commands[0]=(UserDraw){1,0,0,0,100,22,1152,1};
    CHECK(user_window_present(task,&frame,sizeof(frame))==-22);
    frame.commands[0]=(UserDraw){1,0,0x7fffffff,0,100,22,0,0};
    CHECK(user_window_present(task,&frame,sizeof(frame))==-22);
    frame.commands[0]=(UserDraw){1,0,0,0,100,22,0,1};frame.text[0]=1;
    CHECK(user_window_present(task,&frame,sizeof(frame))==-22);
    CHECK(user_window_present(task+1000,&frame,sizeof(frame))==-9);
    unsigned other=user_task_start(USER_TASK_BUSY_LOOP);CHECK(other);
    CHECK(user_window_create(other,"Test Surface",12)==9);
    memset(&frame,0,sizeof(frame));frame.version=1;frame.count=1;
    frame.commands[0]=(UserDraw){1,0,0,0,4096,24,0,2};memcpy(frame.text,"OK",2);
    CHECK(user_window_present(other,&frame,sizeof(frame))==0);
    BootInfo screen={0};screen.width=640;screen.height=480;screen.pixels_per_scanline=640;screen.pixel_format=1;screen.framebuffer=pixels+1;
    GuiRect test_box={10,10,400,300};
    for(unsigned i=0;i<640*480+2;++i)pixels[i]=0x12345678;
    apps_draw(9,&screen,test_box);unsigned first=hash();
    frame.text[0]='X';
    for(unsigned i=0;i<640*480+2;++i)pixels[i]=0x12345678;
    apps_draw(9,&screen,test_box);CHECK(hash()==first);
    CHECK(pixels[0]==0x12345678&&pixels[640*480+1]==0x12345678);
    for(unsigned y=0;y<480;++y)for(unsigned x=0;x<640;++x)
        if(x<26||x>=394||y<70||y>=294)CHECK(pixels[1+y*640+x]==0x12345678);
    CHECK(user_task_stop(other));user_windows_tick();
    CHECK(!manager.opened[9]&&!user_window_has(other));
    CHECK(windows_focus(&manager,8));
    windows_hide(&manager,8);CHECK(windows_cycle(&manager,0)==8&&manager.visible[8]);
    key(task,8,'x');
    CHECK(!apps_close(8));pump(task);
    CHECK(user_task_result(task,&result)==USER_TASK_READY&&manager.visible[8]);
    click(task,8,284,160); // Cancel the unsaved-changes prompt.
    click(task,8,150,30); // Save.
    char data[64];unsigned size=sizeof(data);
    CHECK(files_read("user-note.txt",data,&size)==FILE_OK&&size==5&&!memcmp(data,"keepx",5));
    click(task,8,40,30); // Open.
    for(unsigned i=0;i<13;++i)key(task,8,'\b');
    const char *name="other.txt";
    for(unsigned i=0;name[i];++i)key(task,8,name[i]);
    key(task,8,'\n');key(task,8,'!');click(task,8,150,30);
    size=sizeof(data);CHECK(files_read("other.txt",data,&size)==FILE_OK&&size==8&&!memcmp(data,"private!",8));
    click(task,8,40,30);
    for(unsigned i=0;i<9;++i)key(task,8,'\b');
    name="missing.txt";for(unsigned i=0;name[i];++i)key(task,8,name[i]);
    key(task,8,'\n');CHECK(user_task_result(task,&result)==USER_TASK_READY);
    key(task,8,27);key(task,8,'y');
    CHECK(!apps_close(8));pump(task);
    click(task,8,152,160); // Discard only the unsaved y, then close.
    CHECK(user_task_result(task,&result)==USER_TASK_EXITED&&result.exit_code==0);
    CHECK(!manager.opened[8]&&!user_window_has(task));
    size=sizeof(data);CHECK(files_read("other.txt",data,&size)==FILE_OK&&size==8&&!memcmp(data,"private!",8));
    CHECK(memory_stats().free_pages==before.free_pages);
    apps_initialize(0);
    return 0;
}
