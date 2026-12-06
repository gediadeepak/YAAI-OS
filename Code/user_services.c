#include "user_services.h"
#include <string.h>
static uint8_t read_buffer[FILE_BYTES];
static int file_error(FileResult r) {
    switch(r) {
    case FILE_OK:return 0;
    case FILE_NOT_FOUND:return -2;
    case FILE_READ_ONLY:return -13;
    case FILE_TOO_LARGE:return -7;
    case FILE_FULL:return -28;
    case FILE_EXISTS:return -17;
    case FILE_INVALID:case FILE_NOT_DIRECTORY:return -22;
    default:return -5;
    }
}
static UserFile *handle(UserFiles *files,unsigned fd) {
    return fd && fd<=USER_F_COUNT && files->handles[fd-1].rights ? &files->handles[fd-1] : 0;
}
static int same(const char *a,const char *b) { while(*a && *a==*b){++a;++b;}return *a==*b; }
static int current(UserFile *file,unsigned *id) {
    FileResult r=files_resolve(file->name,id);
    if(r==FILE_NOT_FOUND && file->id==UINT32_MAX)return 0;
    if(r!=FILE_OK)return file_error(r);
    FileEntry entry;
    if(files_entry(*id,&entry)!=FILE_OK || entry.flags || entry.parent ||
       !same(file->name,entry.name))return -9;
    if(file->id==UINT32_MAX)return -17; // Another writer created the pending name.
    return file->id==*id ? 0 : -9;
}
int user_file_open(UserFiles *files,const char *name,unsigned size,unsigned flags) {
    if(!files || !name || !size || size>=FILE_NAME || !flags || (flags&~7u) ||
       !(flags&3) || ((flags&USER_F_CREATE) && !(flags&USER_F_WRITE)))return -22;
    char normalized[FILE_NAME]={0};
    for(unsigned i=0;i<size;++i){
        char c=name[i];if(c>='A'&&c<='Z')c+=32;
        if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_'))return -22;
        normalized[i]=c;
    }
    if(same(normalized,".")||same(normalized,".."))return -22;
    unsigned slot;
    for(slot=0;slot<USER_F_COUNT && files->handles[slot].rights;++slot){}
    if(slot==USER_F_COUNT)return -24;
    unsigned id=UINT32_MAX;
    FileResult r=files_resolve(normalized,&id);
    if(r!=FILE_OK && (r!=FILE_NOT_FOUND || !(flags&USER_F_CREATE)))return file_error(r);
    if(r==FILE_OK) {
        FileEntry entry;
        if(files_entry(id,&entry)!=FILE_OK || entry.flags || entry.parent)return -22;
    } else id=UINT32_MAX;
    UserFile *file=&files->handles[slot];
    memset(file,0,sizeof(*file));memcpy(file->name,normalized,size);
    file->rights=flags;file->id=id;
    return (int)slot+1;
}
int user_file_read(UserFiles *files,unsigned fd,void *out,unsigned capacity,uint64_t offset,unsigned *total) {
    UserFile *file=handle(files,fd);
    if(!file)return -9;
    if(!(file->rights&USER_F_READ))return -13;
    if(!out || !total || !capacity || capacity>4096 || offset>FILE_BYTES)return -22;
    unsigned id=0;int r=current(file,&id);if(r)return r;
    unsigned size=0;
    if(file->id!=UINT32_MAX) {
        size=sizeof(read_buffer);
        FileResult result=files_read_id(id,read_buffer,&size);
        if(result!=FILE_OK)return file_error(result);
    }
    *total=size;
    unsigned n=offset<size ? size-(unsigned)offset : 0;
    if(n>capacity)n=capacity;
    if(n)memcpy(out,read_buffer+offset,n);
    return (int)n;
}
int user_file_replace(UserFiles *files,unsigned fd,const void *data,unsigned size) {
    UserFile *file=handle(files,fd);if(!file)return -9;
    if(!(file->rights&USER_F_WRITE))return -13;
    if((!data && size)||size>4096)return -22;
    unsigned id=0;int r=current(file,&id);if(r)return r;
    FileResult result=files_write(file->name,data,size);
    if(result!=FILE_OK)return file_error(result);
    if(files_resolve(file->name,&file->id)!=FILE_OK)return -5;
    return (int)size;
}
int user_file_close(UserFiles *files,unsigned fd) {
    UserFile *file=handle(files,fd);if(!file)return -9;
    memset(file,0,sizeof(*file));return 0;
}
int user_mail_post(UserMailbox *box,unsigned sender,const void *data,unsigned size) {
    if(!box||!data||!size||size>USER_MSG_BYTES)return -22;
    if(box->count==USER_MSG_COUNT)return -11;
    UserMessage *message=&box->items[(box->head+box->count)%USER_MSG_COUNT];
    message->sender=sender;message->size=size;memcpy(message->data,data,size);++box->count;
    return (int)size;
}
int user_mail_receive(UserMailbox *box,void *out,unsigned capacity,unsigned *sender) {
    if(!box||!out||!sender||!capacity||capacity>USER_MSG_BYTES)return -22;
    if(!box->count)return -11;
    UserMessage *message=&box->items[box->head];
    if(capacity<message->size)return -7; // Retain the message for a larger receive.
    unsigned n=message->size;*sender=message->sender;memcpy(out,message->data,n);
    memset(message,0,sizeof(*message));box->head=(box->head+1)%USER_MSG_COUNT;--box->count;
    return (int)n;
}
int user_service_request(UserMailbox *box,const void *data,unsigned size) {
    if(size==4 && !memcmp(data,"PING",4)) {
        int r=user_mail_post(box,0,"PONG",4);return r<0 ? r : (int)size;
    }
    if(size==4 && !memcmp(data,"INFO",4)) {
        int r=user_mail_post(box,0,"YAAI services v1",16);return r<0 ? r : (int)size;
    }
    return -22;
}
