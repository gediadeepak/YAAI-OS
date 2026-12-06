#ifndef YAAI_USER_SERVICES_H
#define YAAI_USER_SERVICES_H
#include <stdint.h>
#include "files.h"
enum { USER_F_READ=1, USER_F_WRITE=2, USER_F_CREATE=4, USER_F_COUNT=4,
       USER_MSG_BYTES=64, USER_MSG_COUNT=8 };
typedef struct { char name[FILE_NAME]; unsigned rights,id; } UserFile;
typedef struct { UserFile handles[USER_F_COUNT]; } UserFiles;
typedef struct { unsigned sender,size; uint8_t data[USER_MSG_BYTES]; } UserMessage;
typedef struct { unsigned head,count; UserMessage items[USER_MSG_COUNT]; } UserMailbox;
int user_file_open(UserFiles *files,const char *name,unsigned size,unsigned flags);
int user_file_read(UserFiles *files,unsigned fd,void *out,unsigned capacity,uint64_t offset,unsigned *total);
int user_file_replace(UserFiles *files,unsigned fd,const void *data,unsigned size);
int user_file_close(UserFiles *files,unsigned fd);
int user_mail_post(UserMailbox *box,unsigned sender,const void *data,unsigned size);
int user_mail_receive(UserMailbox *box,void *out,unsigned capacity,unsigned *sender);
int user_service_request(UserMailbox *box,const void *data,unsigned size);
#endif
