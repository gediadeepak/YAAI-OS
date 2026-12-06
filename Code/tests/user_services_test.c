#include "../user_services.h"
#include "../boot_info.h"
#include "../user_process.h"
#include "../user_elf.h"
#include "../memory.h"
#include <string.h>
#define CHECK(x) do {if(!(x))return __LINE__;}while(0)
static uint8_t image[USER_ELF_MAX];
extern const unsigned char service_probe_start[],service_probe_end[];
static void put16(uint8_t *p,unsigned v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
static void put64(uint8_t *p,uint64_t v){for(unsigned i=0;i<8;++i)p[i]=(uint8_t)(v>>(8*i));}
int user_notes_test(const BootInfo *boot,const BlockDevice *disk);
int user_services_test(const BootInfo *boot,const BlockDevice *disk) {
    UserFiles files={0}, other={0};
    unsigned id,total=0;char output[64]={0};
    CHECK(user_file_open(&files,"service.txt",11,7)==1);
    CHECK(files_resolve("service.txt",&id)==FILE_NOT_FOUND);
    CHECK(user_file_read(&files,1,output,8,0,&total)==0&&!total);
    CHECK(user_file_replace(&files,1,"hello",5)==5);
    CHECK(user_file_read(&files,1,output,3,1,&total)==3&&total==5&&!memcmp(output,"ell",3));
    CHECK(user_file_open(&other,"other.txt",9,7)==1);
    CHECK(user_file_replace(&other,1,"private",7)==7);
    CHECK(user_file_read(&other,1,output,8,0,&total)==7&&!memcmp(output,"private",7));
    CHECK(user_file_close(&files,1)==0&&user_file_close(&files,1)==-9);
    CHECK(user_file_read(&files,1,output,8,0,&total)==-9);
    CHECK(user_file_open(&files,"service.txt",11,1)==1);
    CHECK(user_file_replace(&files,1,"bad",3)==-13);
    CHECK(user_file_open(&files,"../bad",6,7)==-22);
    CHECK(user_file_open(&files,"a/b",3,7)==-22);
    CHECK(user_file_open(&files,"a\0b",3,7)==-22);
    CHECK(user_file_open(&files,"absent",6,1)==-2);
    CHECK(user_file_open(&files,"absent",6,4)==-22);
    CHECK(user_file_open(&files,"absent",6,8)==-22);
    CHECK(user_file_open(&files,"service.txt",11,1)==2);
    CHECK(user_file_open(&files,"service.txt",11,1)==3);
    CHECK(user_file_open(&files,"service.txt",11,1)==4);
    CHECK(user_file_open(&files,"service.txt",11,1)==-24);
    for(unsigned i=1;i<=4;++i)CHECK(user_file_close(&files,i)==0);
    static BlockDevice readonly;readonly=*disk;readonly.writable=0;
    CHECK(files_mount(&readonly)==FILE_OK);
    CHECK(user_file_open(&files,"service.txt",11,3)==1);
    CHECK(user_file_replace(&files,1,"bad",3)==-13);
    CHECK(files_mount(disk)==FILE_OK);
    CHECK(user_file_read(&files,1,output,8,0,&total)==5&&!memcmp(output,"hello",5));
    UserMailbox mailbox={0}, isolated={0};unsigned sender=99;
    CHECK(user_mail_receive(&mailbox,output,64,&sender)==-11);
    CHECK(user_mail_post(&mailbox,5,"ABC",3)==3);
    CHECK(user_mail_receive(&mailbox,output,2,&sender)==-7&&mailbox.count==1);
    CHECK(user_mail_receive(&isolated,output,64,&sender)==-11);
    CHECK(user_mail_receive(&mailbox,output,64,&sender)==3&&sender==5&&!memcmp(output,"ABC",3));
    for(unsigned i=0;i<8;++i)CHECK(user_mail_post(&mailbox,i,"x",1)==1);
    CHECK(user_mail_post(&mailbox,9,"x",1)==-11);
    for(unsigned i=0;i<8;++i)CHECK(user_mail_receive(&mailbox,output,64,&sender)==1&&sender==i);
    CHECK(user_service_request(&mailbox,"PING",4)==4);
    CHECK(user_mail_receive(&mailbox,output,64,&sender)==4&&!sender&&!memcmp(output,"PONG",4));
    CHECK(user_service_request(&mailbox,"INFO",4)==4);
    CHECK(user_mail_receive(&mailbox,output,64,&sender)==16&&!sender);
    CHECK(user_service_request(&mailbox,"NOPE",4)==-22);
    CHECK(user_mail_post(&mailbox,1,output,65)==-22);
    // Execute boundary and IPC assertions through the real CPL3 syscall gate.
    unsigned code=(unsigned)(service_probe_end-service_probe_start);
    CHECK(code&&code<=USER_CODE_MAX);
    memset(image,0,sizeof(image));
    memcpy(image,"\177ELF",4);image[4]=2;image[5]=image[6]=1;
    put16(image+16,2);put16(image+18,62);image[20]=1;
    put64(image+24,USER_IMAGE_BASE);put64(image+32,64);
    put16(image+52,64);put16(image+54,56);put16(image+56,1);
    image[64]=1;image[68]=5;put64(image+72,4096);put64(image+80,USER_IMAGE_BASE);
    put64(image+96,code);put64(image+104,code);put64(image+112,4096);
    memcpy(image+4096,service_probe_start,code);
    MemoryStats before=memory_stats();
    CHECK(user_task_load(image,4096+code,&id)==USER_LOAD_OK);
    for(unsigned i=0;i<16;++i)user_scheduler_tick();
    UserProcessResult result;
    CHECK(user_task_result(id,&result)==USER_TASK_EXITED&&result.exit_code==42);
    CHECK(memory_stats().free_pages==before.free_pages);
    return user_notes_test(boot,disk);
}
