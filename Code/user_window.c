#include "user_window.h"
#include "user_process.h"
#include "shell_ui.h"
#include "screen.h"
#include <string.h>
_Static_assert(sizeof(UserWindowFrame)==1424,"App drawing ABI");
typedef struct { unsigned owner;char title[41];UserWindowFrame frame; } Surface;
static Surface surfaces[USER_WINDOW_COUNT];
static WindowManager *manager;
static int changed;
static Surface *owned(unsigned owner) {
    if(!owner)return 0;
    for(unsigned i=0;i<USER_WINDOW_COUNT;++i)if(surfaces[i].owner==owner)return &surfaces[i];
    return 0;
}
static int event(unsigned slot,unsigned type,unsigned value) {
    if(slot>=USER_WINDOW_COUNT||!surfaces[slot].owner)return 0;
    UserWindowEvent message={type,value};
    if(user_task_post(surfaces[slot].owner,&message,sizeof(message))!=(int)sizeof(message)) {
        // Keep the window alive and make backpressure visible; never discard a close request silently.
        serial_write("WINDOW: event queue full; retry input\r\n");return 0;
    }
    if(type==2)serial_write("WINDOW: button event queued\r\n");
    else if(type==3)serial_write("WINDOW: close event queued\r\n");
    return 1;
}
void user_windows_bind(WindowManager *windows) {manager=windows;memset(surfaces,0,sizeof(surfaces));changed=0;}
int user_window_has(unsigned owner){return owned(owner)!=0;}
int user_window_create(unsigned owner,const char *title,unsigned size) {
    if(!manager)return -19;
    if(!owner||!title||!size||size>40)return -22;
    for(unsigned i=0;i<size;++i)if(title[i]<32||title[i]>126)return -22;
    if(owned(owner))return -17;
    UserProcessResult result;
    if(user_task_result(owner,&result)!=USER_TASK_READY)return -2;
    for(unsigned i=0;i<USER_WINDOW_COUNT;++i)if(!surfaces[i].owner) {
        unsigned id=USER_WINDOW_FIRST+i;
        if(manager->rect[id].width<1||!windows_open(manager,id))return -19;
        surfaces[i].owner=owner;memcpy(surfaces[i].title,title,size);surfaces[i].title[size]=0;
        changed=1;serial_write("WINDOW: independent app opened\r\n");return (int)id;
    }
    return -28;
}
int user_window_present(unsigned owner,const UserWindowFrame *frame,unsigned size) {
    Surface *surface=owned(owner);
    if(!surface)return -9;
    if(!frame||size!=sizeof(*frame)||frame->version!=1||frame->count>USER_DRAW_COUNT||
       frame->reserved[0]||frame->reserved[1])return -22;
    for(unsigned i=0;i<frame->count;++i) {
        const UserDraw *c=&frame->commands[i];
        if(c->type<1||c->type>3||c->x<0||c->y<0||c->x>4096||c->y>4096||
           c->width<1||c->height<1||c->width>4096||c->height>4096||
           c->offset>USER_DRAW_TEXT||c->length>USER_DRAW_TEXT-c->offset||
           (c->type==2&&(!c->id||c->id>255)))return -22;
        if(c->type==2)for(unsigned j=0;j<i;++j)
            if(frame->commands[j].type==2&&frame->commands[j].id==c->id)return -22;
        for(unsigned j=0;j<c->length;++j) {
            unsigned char ch=(unsigned char)frame->text[c->offset+j];
            if(ch!='\n'&&(ch<32||ch>126))return -22;
        }
    }
    memcpy(&surface->frame,frame,sizeof(*frame));changed=1;return 0;
}
static GuiRect clipped(GuiRect view,const UserDraw *c) {
    int x=view.x+c->x,y=view.y+c->y,w=c->width,h=c->height;
    if(x>=view.x+view.width||y>=view.y+view.height)return (GuiRect){0,0,0,0};
    if(w>view.x+view.width-x)w=view.x+view.width-x;
    if(h>view.y+view.height-y)h=view.y+view.height-y;
    return (GuiRect){x,y,w,h};
}
static void draw(unsigned slot,const BootInfo *screen,GuiRect window) {
    Surface *surface=&surfaces[slot];ShellPalette p=shell_palette(screen);
    GuiRect view={window.x+16,window.y+60,window.width-32,window.height-76};
    if(view.width<1||view.height<1)return;
    gui_round_rect(screen,view,8,p.background,255);
    for(unsigned i=0;i<surface->frame.count;++i) {
        const UserDraw *c=&surface->frame.commands[i];GuiRect box=clipped(view,c);
        if(box.width<12||box.height<24)continue;
        unsigned pad=c->type==1?0:c->type==2?6:8;
        if(c->type!=1)gui_round_rect(screen,box,7,c->type==2?p.accent:p.surface,255);
        int x=box.x+(int)pad,y=box.y+(int)pad,cols=(box.width-2*(int)pad)/12,rows=(box.height-2*(int)pad)/24;
        if(cols<1||rows<1)continue;
        const char *text=surface->frame.text+c->offset;unsigned line=0,column=0;
        for(unsigned j=0;j<c->length;++j){if(text[j]=='\n'||++column>=(unsigned)cols){++line;column=0;}}
        unsigned first=c->type==3&&line>=(unsigned)rows?line-(unsigned)rows+1:0;
        line=column=0;
        for(unsigned j=0;j<c->length;++j) {
            char ch=text[j];
            if(ch=='\n'){++line;column=0;continue;}
            if(line>=first&&line<first+(unsigned)rows)
                gui_mono_character(screen,ch,x+(int)column*12,y+(int)(line-first)*24,
                    c->type==2?p.background:p.text,c->type==2?p.accent:c->type==1?p.background:p.surface);
            if(++column>=(unsigned)cols){++line;column=0;}
        }
        if(c->type==3&&line>=first&&line<first+(unsigned)rows)
            gui_line(screen,x+(int)column*12,y+(int)(line-first)*24+18,x+(int)column*12+9,y+(int)(line-first)*24+18,1,p.accent);
    }
}
static void click(unsigned slot,GuiRect window,int x,int y) {
    GuiRect view={window.x+16,window.y+60,window.width-32,window.height-76};
    Surface *surface=&surfaces[slot];
    for(unsigned i=0;i<surface->frame.count;++i)if(surface->frame.commands[i].type==2) {
        GuiRect box=clipped(view,&surface->frame.commands[i]);
        if(x>=box.x&&y>=box.y&&x<box.x+box.width&&y<box.y+box.height){
            event(slot,2,surface->frame.commands[i].id);return;
        }
    }
    if(x>=view.x&&y>=view.y&&x<view.x+view.width&&y<view.y+view.height)
        event(slot,4,((unsigned)(x-view.x)<<16)|(unsigned)(y-view.y));
}
#define WRAPPERS(N) \
 static void draw##N(const BootInfo *s,GuiRect w){draw(N,s,w);} \
 static void key##N(char key){event(N,1,(unsigned char)key);} \
 static void click##N(GuiRect w,int x,int y){click(N,w,x,y);} \
 static int close##N(void){event(N,3,0);return 0;} \
 static int escape##N(void){event(N,1,27);return 1;}
WRAPPERS(0) WRAPPERS(1) WRAPPERS(2) WRAPPERS(3)
#define DEFINITION(N) {USER_WINDOW_FIRST+N,surfaces[N].title,544,340,0,draw##N,key##N,click##N,0,escape##N,close##N}
static const AppDefinition definitions[USER_WINDOW_COUNT]={DEFINITION(0),DEFINITION(1),DEFINITION(2),DEFINITION(3)};
const AppDefinition *user_window_definition(unsigned id) {
    if(id<USER_WINDOW_FIRST||id>=USER_WINDOW_FIRST+USER_WINDOW_COUNT)return 0;
    return surfaces[id-USER_WINDOW_FIRST].owner?&definitions[id-USER_WINDOW_FIRST]:0;
}
int user_windows_tick(void) {
    int dirty=changed;changed=0;
    for(unsigned i=0;i<USER_WINDOW_COUNT;++i)if(surfaces[i].owner) {
        UserProcessResult result;
        if(user_task_result(surfaces[i].owner,&result)!=USER_TASK_READY) {
            if(manager)windows_close(manager,USER_WINDOW_FIRST+i);
            memset(&surfaces[i],0,sizeof(surfaces[i]));dirty=1;
            serial_write("WINDOW: app exited; surface released\r\n");
        }
    }
    return dirty;
}
