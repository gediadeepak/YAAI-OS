#include "../user_elf.h"
#include "../user_apps.h"
#include "../files.h"
#include "../memory.h"
#include "../setup.h"
#include <string.h>
#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
static uint8_t copy[USER_ELF_MAX], media[4000][512];
static int read_sector(void *c,uint64_t lba,void *out) {
    (void)c; if(lba>=FILE_V2_SECTORS)return 0;
    if(lba<4000)memcpy(out,media[lba],512); else memset(out,0,512);
    return 1;
}
static int write_sector(void *c,uint64_t lba,const void *in) {
    (void)c;if(lba>=4000)return 0;memcpy(media[lba],in,512);return 1;
}
static int flush(void *c){(void)c;return 1;}
static void put32(uint8_t *p,uint32_t n){for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(n>>(i*8));}
static void put64(uint8_t *p,uint64_t n){put32(p,(uint32_t)n);put32(p+4,(uint32_t)(n>>32));}
static unsigned get32(const uint8_t *p){return p[0]|(unsigned)p[1]<<8|(unsigned)p[2]<<16|(unsigned)p[3]<<24;}
static int finish(unsigned id,int fault) {
    for(unsigned i=0;i<8;++i)user_scheduler_tick();
    UserProcessResult result;
    if(!user_task_result(id,&result)||!result.started)return 0;
    if(fault)return !result.exited&&result.fault_vector==6;
    return result.exited&&result.exit_code==7&&result.writes==1&&result.output_size==sizeof("Hello from a separate ELF app on disk!\n")-1 &&
        !memcmp(result.output,"Hello from a separate ELF app on disk!\n",result.output_size);
}
int user_services_test(const BootInfo *boot,const BlockDevice *disk);
int user_loader_test(const BootInfo *boot) {
    const BootApp *hello=&boot->apps[0], *crash=&boot->apps[1];
    UserElf image;
    CHECK(hello->name&&crash->name&&user_elf_decode(hello->image,hello->size,&image));
    CHECK(image.file_size>0&&image.entry<image.file_size);
    CHECK(!user_elf_decode(0,hello->size,&image)&&!user_elf_decode(hello->image,hello->size,0));
    for(unsigned n=0;n<64;++n)CHECK(!user_elf_decode(hello->image,n,&image));
    CHECK(!user_elf_decode(hello->image,USER_ELF_MAX+1,&image));
    static const unsigned offsets[]={0,4,5,6,7,8,16,18,20,48,52,54,56};
    for(unsigned i=0;i<sizeof(offsets)/sizeof(offsets[0]);++i){
        memcpy(copy,hello->image,hello->size);copy[offsets[i]]^=0xff;
        CHECK(!user_elf_decode(copy,hello->size,&image));
    }
    memcpy(copy,hello->image,hello->size);
    unsigned ph=get32(copy+32);
    static const unsigned segment_offsets[]={0,4,16,32,48};
    for(unsigned i=0;i<sizeof(segment_offsets)/sizeof(segment_offsets[0]);++i){
        memcpy(copy,hello->image,hello->size);copy[ph+segment_offsets[i]]^=0xff;
        CHECK(!user_elf_decode(copy,hello->size,&image));
    }
    memcpy(copy,hello->image,hello->size);put64(copy+32,UINT64_MAX);
    CHECK(!user_elf_decode(copy,hello->size,&image));
    memcpy(copy,hello->image,hello->size);put64(copy+ph+8,UINT64_MAX);
    CHECK(!user_elf_decode(copy,hello->size,&image));
    memcpy(copy,hello->image,hello->size);put64(copy+24,USER_IMAGE_BASE+4096);
    CHECK(!user_elf_decode(copy,hello->size,&image));
    memcpy(copy,hello->image,hello->size);put64(copy+ph+32,UINT64_MAX);put64(copy+ph+40,UINT64_MAX);
    CHECK(!user_elf_decode(copy,hello->size,&image));
    CHECK(user_elf_decode(hello->image,hello->size,&image));
    CHECK(!user_elf_decode(hello->image,(unsigned)(image.code-hello->image)+image.file_size-1,&image));
    // Reject writable/executable code, dynamic loading and duplicate load segments.
    static const unsigned bad_types[]={2,3,7};
    for(unsigned i=0;i<3;++i) {
        memcpy(copy,hello->image,hello->size);put32(copy+ph,bad_types[i]);
        CHECK(!user_elf_decode(copy,hello->size,&image));
    }
    memcpy(copy,hello->image,hello->size);put32(copy+ph+4,7);
    CHECK(!user_elf_decode(copy,hello->size,&image));
    memcpy(copy,hello->image,hello->size);put64(copy+ph+40,4097);
    CHECK(!user_elf_decode(copy,hello->size,&image));
    memcpy(copy,hello->image,hello->size);copy[56]=2;copy[57]=0;memcpy(copy+ph+56,copy+ph,56);
    CHECK(!user_elf_decode(copy,hello->size,&image));
    MemoryStats before=memory_stats();unsigned id=99;
    CHECK(user_task_load(copy,hello->size,&id)==USER_LOAD_INVALID&&!id);
    CHECK(memory_stats().free_pages==before.free_pages);
    // Unsupported fast syscalls and an invalid return stack must not enter firmware or fault the kernel.
    static const uint8_t probes[3][12]={
        {0x0f,0x05,0x0f,0x0b},
        {0x0f,0x34,0x0f,0x0b},
        {0x48,0xbc,0,0,0,0,0,0,0,0x80,0xcd,0x80}
    };
    for(unsigned i=0;i<3;++i) {
        memcpy(copy,hello->image,hello->size);
        CHECK(user_elf_decode(copy,hello->size,&image));
        memcpy(copy+(image.code-copy),probes[i],12);
        CHECK(user_task_load(copy,hello->size,&id)==USER_LOAD_OK);
        for(unsigned n=0;n<8;++n)user_scheduler_tick();
        UserProcessResult result;CHECK(user_task_result(id,&result)==USER_TASK_FAULTED);
        CHECK(!result.exited && (result.fault_vector==6 || result.fault_vector==13));
        CHECK(memory_stats().free_pages==before.free_pages);
    }
    // Independent persistent files. No code from the sample is linked into this test image.
    memset(media,0,sizeof(media));memcpy(media[0],"YAAIFS02",8);
    put32(media[0]+8,2);put32(media[0]+12,512);put32(media[0]+16,64);
    put32(media[0]+20,65536);put64(media[0]+24,FILE_V2_SECTORS);
    put32(media[0]+32,setup_crc32(media[0],512));memcpy(media[1],media[0],512);
    static BlockDevice disk;disk=(BlockDevice){0,FILE_V2_SECTORS,1,read_sector,write_sector,flush};
    CHECK(files_mount(&disk)==FILE_OK);
    user_apps_initialize(boot);
    CHECK(files_resolve("hello.elf",&id)==FILE_OK);
    CHECK(user_app_launch("hello",&id)==USER_LOAD_OK&&finish(id,0));
    CHECK(memory_stats().free_pages==before.free_pages);
    CHECK(user_app_launch("crash.elf",&id)==USER_LOAD_OK&&finish(id,1));
    CHECK(memory_stats().free_pages==before.free_pages);
    // Remount without boot catalog: only the persisted file can supply this run.
    CHECK(files_mount(&disk)==FILE_OK);
    static BootInfo empty;user_apps_initialize(&empty);
    CHECK(user_app_launch("HELLO",&id)==USER_LOAD_OK&&finish(id,0));
    CHECK(user_app_launch("missing",&id)==USER_LOAD_NOT_FOUND);
    CHECK(user_app_launch("../bad",&id)==USER_LOAD_NAME&&!id);
    CHECK(files_write("bad.elf","not an ELF",10)==FILE_OK);
    CHECK(user_app_launch("bad",&id)==USER_LOAD_INVALID);
    CHECK(memory_stats().free_pages==before.free_pages);
    // Invalid replacement must be rejected rather than silently using the boot-media sample.
    CHECK(files_write("hello.elf","bad",3)==FILE_OK);
    user_apps_initialize(boot);
    CHECK(user_app_launch("hello",&id)==USER_LOAD_INVALID);
    // A loaded app owns its code copy and can be killed even if it never exits.
    memcpy(copy,crash->image,crash->size);CHECK(user_elf_decode(copy,crash->size,&image));
    CHECK(image.file_size>=2);
    unsigned code=(unsigned)(image.code-copy);copy[code]=0xeb;copy[code+1]=0xfe;
    CHECK(user_task_load(copy,crash->size,&id)==USER_LOAD_OK);
    memset(copy,0,sizeof(copy));
    for(unsigned i=0;i<4;++i)user_scheduler_tick();
    UserTaskInfo tasks[4];unsigned count=user_task_list(tasks,4), found=0;
    for(unsigned i=0;i<count;++i)if(tasks[i].id==id){CHECK(tasks[i].state==USER_TASK_READY&&tasks[i].quanta>=2);found=1;}
    CHECK(found&&user_task_stop(id)&&memory_stats().free_pages==before.free_pages);
    return user_services_test(boot,&disk);
}
