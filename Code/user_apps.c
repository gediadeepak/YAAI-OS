#include "user_apps.h"
#include "user_elf.h"
#include "files.h"
#include "screen.h"
#include "setup.h"
#include <string.h>
static int same(const char *a,const char *b) { while (*a && *a==*b) { ++a; ++b; } return *a==*b; }
static const BootInfo *catalog;
static unsigned char buffer[USER_ELF_MAX];
typedef struct { unsigned size,crc; } ShippedApp;
typedef struct { char magic[8];ShippedApp apps[BOOT_APP_COUNT];unsigned crc; } AppManifest;
_Static_assert(sizeof(AppManifest)==36,"App ownership manifest");
void user_apps_initialize(const BootInfo *boot) {
    catalog=boot;
    AppManifest old={0};unsigned length=sizeof(old);
    FileResult manifest_result=files_read("_app-versions.bin",&old,&length);
    int valid=manifest_result==FILE_OK && length==sizeof(old) &&
        !memcmp(old.magic,"YAAIAP01",8) && old.crc==setup_crc32(&old,sizeof(old)-4);
    AppManifest next=valid?old:(AppManifest){0};
    memcpy(next.magic,"YAAIAP01",8);
    int changed=0;
    for(unsigned i=0;i<BOOT_APP_COUNT;++i) {
        const BootApp *app=&boot->apps[i];UserElf image;
        if(!app->name||!user_elf_decode(app->image,app->size,&image))continue;
        unsigned incoming=setup_crc32(app->image,app->size),size=sizeof(buffer);
        FileResult r=files_read(app->name,buffer,&size);
        unsigned crc=r==FILE_OK?setup_crc32(buffer,size):0;
        int current=r==FILE_OK && size==app->size && crc==incoming;
        int owned=valid && r==FILE_OK && size==old.apps[i].size && crc==old.apps[i].crc;
        // One-time migration of the exact terminal Notes build shipped before the manifest.
        int legacy=i==2 && r==FILE_OK && size==7032 && crc==0x1d169a67u;
        if(!current && (r==FILE_NOT_FOUND || owned || legacy)) {
            if(files_write(app->name,app->image,app->size)!=FILE_OK)continue;
            current=1;serial_write("APPS: shipped sample installed/refreshed\r\n");
        }
        if(current && (next.apps[i].size!=app->size || next.apps[i].crc!=incoming)) {
            next.apps[i]=(ShippedApp){app->size,incoming};changed=1;
        }
    }
    if(changed && (valid || manifest_result==FILE_NOT_FOUND)) {
        next.crc=setup_crc32(&next,sizeof(next)-4);
        files_write("_app-versions.bin",&next,sizeof(next));
    }
}

UserLoadResult user_app_launch(const char *name, unsigned *id) {
    if (!id) return USER_LOAD_INVALID;
    *id=0;
    if (!name || !*name) return USER_LOAD_NAME;
    char path[FILE_PATH]; unsigned n=0;
    for (; name[n] && n<sizeof(path)-5;++n) {
        char c=name[n]; if(c>='A' && c<='Z')c+=32;
        if (!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_'||c=='/')) return USER_LOAD_NAME;
        path[n]=c;
    }
    if (name[n] || !n) return USER_LOAD_NAME;
    path[n]=0;
    unsigned start=path[0]=='/' ? 1 : 0;
    for (unsigned i=start;i<=n;++i) if (i==n || path[i]=='/') {
        unsigned length=i-start;
        if (!length || (length==1 && path[start]=='.') ||
            (length==2 && path[start]=='.' && path[start+1]=='.')) return USER_LOAD_NAME;
        start=i+1;
    }
    if (n<4 || !same(path+n-4,".elf")) { memcpy(path+n,".elf",5); }
    unsigned size=sizeof(buffer);
    FileResult result=files_read(path,buffer,&size);
    if (result==FILE_OK) return user_task_load(buffer,size,id);
    // Boot media provides a live-session fallback, never overrides a readable disk file.
    if ((result==FILE_NOT_FOUND || result==FILE_UNAVAILABLE) && catalog) {
        for (unsigned i=0;i<BOOT_APP_COUNT;++i) {
            const BootApp *app=&catalog->apps[i];
            if (app->name && same(path,app->name)) return user_task_load(app->image,app->size,id);
        }
    }
    if (result==FILE_TOO_LARGE) return USER_LOAD_INVALID;
    return result==FILE_NOT_FOUND ? USER_LOAD_NOT_FOUND : USER_LOAD_STORAGE;
}
const char *user_load_error(UserLoadResult result) {
    static const char *const messages[]={"OK","INVALID OR UNSUPPORTED ELF64 APP","USER MODE UNAVAILABLE",
        "ALL TASK SLOTS ARE BUSY","NOT ENOUGH MEMORY","APP NOT FOUND","APP STORAGE UNAVAILABLE","INVALID APP NAME"};
    return (unsigned)result<sizeof(messages)/sizeof(messages[0]) ? messages[result] : "APP LOAD FAILED";
}
