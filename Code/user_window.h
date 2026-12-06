#ifndef YAAI_USER_WINDOW_H
#define YAAI_USER_WINDOW_H
#include "apps.h"
enum { USER_WINDOW_FIRST=8, USER_WINDOW_COUNT=4, USER_DRAW_COUNT=8, USER_DRAW_TEXT=1152 };
typedef struct { uint32_t type,id; int32_t x,y,width,height; uint32_t offset,length; } UserDraw;
typedef struct { uint32_t version,count,reserved[2]; UserDraw commands[USER_DRAW_COUNT]; char text[USER_DRAW_TEXT]; } UserWindowFrame;
typedef struct { uint32_t type,value; } UserWindowEvent;
int user_window_create(unsigned owner,const char *title,unsigned size);
int user_window_present(unsigned owner,const UserWindowFrame *frame,unsigned size);
int user_window_has(unsigned owner);
void user_windows_bind(WindowManager *manager);
int user_windows_tick(void);
const AppDefinition *user_window_definition(unsigned id);
#endif
